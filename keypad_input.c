/*
 * keypad_input.c —— input 子系统版 4x4 矩阵键盘驱动（S5PV210 / Linux 3.0.8）
 *
 * 与字符设备版的区别：
 *   字符设备版：驱动里建 /dev/keypad，用户 read() 拿按键 → 用户要 open 特定设备节点
 *   input 版  ：驱动注册成标准输入设备（/dev/input/eventX），
 *               按键用 input_report_key() + input_sync() 上报，
 *               用户用 evdev 接口读 struct input_event（和读鼠标/键盘一模一样）
 *
 * 为什么不用 GPIO 中断：
 *   S5PV210 的 GPH2 是 EINT16~19，但 EINT16-31 共用一个中断号 IRQ_EINT16_31，
 *   要在中断里读 pend 寄存器区分；4x4 矩阵按下列只能知道"某列有键"，
 *   还得逐行扫描定位 + 消抖。整套逻辑复杂且板子不在手无法验证。
 *   本驱动沿用已在板验证过的 10ms 定时器扫描 + 连续 3 次消抖，
 *   输入子系统的核心价值（事件上报、evdev、keycode）一样展示完整。
 *
 * 硬件：行 GPH3[0:3] 输出，列 GPH2[0:3] 输入上拉，GPIO 基址 0xE0200000
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/timer.h>
#include <linux/spinlock.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/input.h>

#define GPIO_BASE_PHYS 0xE0200000UL
#define GPIO_MAP_SIZE  0x1000
#define GPH2CON_OFF 0x0C40
#define GPH2DAT_OFF 0x0C44
#define GPH2PUD_OFF 0x0C48
#define GPH3CON_OFF 0x0C60
#define GPH3DAT_OFF 0x0C64
#define GPH3PUD_OFF 0x0C68

static void __iomem *gpio_base, *gph2con, *gph2dat, *gph2pud;
static void __iomem *gph3con, *gph3dat, *gph3pud;

static const char keymap[4][4] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'}
};

static struct input_dev *keypad_input;
static struct timer_list scan_timer;
static DEFINE_SPINLOCK(scan_lock);
static char cand_key;
static int  cand_cnt;
static char last_key;

/*
 * ASCII → 标准 Linux keycode
 *
 * 注意：KEY_0~KEY_9 和 KEY_A~KEY_D 在 Linux 的 keycode 里【不是连续的】，
 * 不能写成 KEY_0 + (ch - '0')。实际值（linux/input.h）：
 *   KEY_1=2 ... KEY_9=10, KEY_0=11   （0 排在 9 后面）
 *   KEY_A=30, KEY_S=31, KEY_D=32, KEY_F=33 ... KEY_C=46, KEY_B=48 （QWERTY 顺序）
 * 所以这里逐个显式映射。
 */
static int ascii_to_keycode(char ch)
{
    switch (ch) {
    case '0': return KEY_0;
    case '1': return KEY_1;
    case '2': return KEY_2;
    case '3': return KEY_3;
    case '4': return KEY_4;
    case '5': return KEY_5;
    case '6': return KEY_6;
    case '7': return KEY_7;
    case '8': return KEY_8;
    case '9': return KEY_9;
    case 'A': return KEY_A;
    case 'B': return KEY_B;
    case 'C': return KEY_C;
    case 'D': return KEY_D;
    case '*': return KEY_KPASTERISK;
    case '#': return KEY_KPSLASH;   /* 标准键码无 '#'，借用小键盘斜杠 */
    default:  return 0;
    }
}

/* 调用者持 scan_lock */
static char keypad_scan_locked(void)
{
    int r, c;
    u32 rowbits, v;

    for (r = 0; r < 4; r++) {
        rowbits = 0x0f & ~(1 << r);
        v = readl(gph3dat);
        writel((v & ~0x0f) | rowbits, gph3dat);
        udelay(60);
        for (c = 0; c < 4; c++) {
            if (((readl(gph2dat) >> c) & 1) == 0) {
                v = readl(gph3dat);
                writel(v | 0x0f, gph3dat);
                return keymap[r][c];
            }
        }
    }
    v = readl(gph3dat);
    writel(v | 0x0f, gph3dat);
    return 0;
}

static void keypad_timer_func(unsigned long data)
{
    char k, report_key = 0;
    unsigned long flags;

    spin_lock_irqsave(&scan_lock, flags);
    k = keypad_scan_locked();

    if (k == cand_key) {
        if (cand_cnt < 10) cand_cnt++;
    } else {
        cand_key = k;
        cand_cnt = 0;
    }

    /* 连续 3 次一致（≈30ms）且和上次按下的键不同 → 上报按下事件 */
    if (cand_key) {
        if (cand_cnt >= 3 && cand_key != last_key) {
            last_key = cand_key;
            report_key = cand_key;
        }
    } else if (cand_cnt >= 8) {
        last_key = 0;   /* 连续 8 次(≈80ms)无键才确认松手，滤掉触点抖动 */
    }
    spin_unlock_irqrestore(&scan_lock, flags);

    if (report_key) {
        int code = ascii_to_keycode(report_key);
        /* 关键区别：不再 read()，而是主动上报标准输入事件 */
        input_report_key(keypad_input, code, 1);   /* 按下 */
        input_sync(keypad_input);
        input_report_key(keypad_input, code, 0);   /* 松开（短按） */
        input_sync(keypad_input);
        pr_info("keypad-input: report '%c' (code=%d)\n", report_key, code);
    }

    mod_timer(&scan_timer, jiffies + msecs_to_jiffies(10));
}

static void keypad_gpio_init(void)
{
    u32 v;
    writel(0x00001111, gph3con);   /* GPH3[0:3] 输出 */
    writel(0x00000000, gph3pud);
    writel(0x00110000, gph2con);   /* GPH2[0:3] 输入 */
    writel(0x000000aa, gph2pud);   /* 上拉 */
    v = readl(gph3dat);
    writel(v | 0x0f, gph3dat);
}

static int __init keypad_input_init(void)
{
    int ret;

    gpio_base = ioremap(GPIO_BASE_PHYS, GPIO_MAP_SIZE);
    if (!gpio_base) return -ENOMEM;
    gph2con = gpio_base + GPH2CON_OFF; gph2dat = gpio_base + GPH2DAT_OFF;
    gph2pud = gpio_base + GPH2PUD_OFF; gph3con = gpio_base + GPH3CON_OFF;
    gph3dat = gpio_base + GPH3DAT_OFF; gph3pud = gpio_base + GPH3PUD_OFF;
    keypad_gpio_init();

    /* 1. 分配 input 设备 */
    keypad_input = input_allocate_device();
    if (!keypad_input) {
        ret = -ENOMEM;
        goto err_unmap;
    }
    keypad_input->name = "s5pv210-keypad-input";
    keypad_input->phys = "keypad/input0";
    keypad_input->id.bustype = BUS_HOST;
    keypad_input->id.vendor  = 0x0001;
    keypad_input->id.product = 0x0001;
    keypad_input->id.version = 0x0100;

    /* 2. 声明支持按键事件，并登记所有 keycode（逐个显式登记，不能循环累加） */
    set_bit(EV_KEY, keypad_input->evbit);
    set_bit(KEY_0, keypad_input->keybit); set_bit(KEY_1, keypad_input->keybit);
    set_bit(KEY_2, keypad_input->keybit); set_bit(KEY_3, keypad_input->keybit);
    set_bit(KEY_4, keypad_input->keybit); set_bit(KEY_5, keypad_input->keybit);
    set_bit(KEY_6, keypad_input->keybit); set_bit(KEY_7, keypad_input->keybit);
    set_bit(KEY_8, keypad_input->keybit); set_bit(KEY_9, keypad_input->keybit);
    set_bit(KEY_A, keypad_input->keybit); set_bit(KEY_B, keypad_input->keybit);
    set_bit(KEY_C, keypad_input->keybit); set_bit(KEY_D, keypad_input->keybit);
    set_bit(KEY_KPASTERISK, keypad_input->keybit);
    set_bit(KEY_KPSLASH,    keypad_input->keybit);

    /* 3. 注册 → /dev/input/eventX 出现 */
    ret = input_register_device(keypad_input);
    if (ret) {
        pr_err("keypad-input: input_register_device failed (%d)\n", ret);
        goto err_free;
    }

    setup_timer(&scan_timer, keypad_timer_func, 0);
    mod_timer(&scan_timer, jiffies + msecs_to_jiffies(10));

    pr_info("keypad-input: loaded, /dev/input/eventX ready\n");
    return 0;

err_free:
    input_free_device(keypad_input);
err_unmap:
    iounmap(gpio_base);
    return ret;
}

static void __exit keypad_input_exit(void)
{
    del_timer_sync(&scan_timer);
    input_unregister_device(keypad_input);   /* 内部会 free，不要重复 input_free_device */
    iounmap(gpio_base);
    pr_info("keypad-input: unloaded\n");
}

module_init(keypad_input_init);
module_exit(keypad_input_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("lab");
MODULE_DESCRIPTION("S5PV210 keypad as a standard Linux input device");
