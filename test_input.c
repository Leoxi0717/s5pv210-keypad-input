/*
 * test_input.c —— evdev 测试程序（读标准输入事件）
 *
 * 用法：./test_input /dev/input/eventX
 *   eventX 用 `cat /proc/bus/input/devices` 找 name = s5pv210-keypad-input 的那个
 *
 * 关键点：这里不 open 我们驱动的专用节点，而是 open 标准 /dev/input/eventX，
 *         read() 出来的是内核统一的 struct input_event。和读鼠标、键盘完全同一套 API。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>

/*
 * keycode → 键名。Linux 的 KEY_0~KEY_9、KEY_A~KEY_D 不是连续编号
 * （KEY_1=2…KEY_9=10, KEY_0=11；KEY_A=30, KEY_D=32, KEY_C=46, KEY_B=48），
 * 所以不能用 KEY_0 + 偏移 来推算，只能逐个对应。
 */
static const char *keyname(int code)
{
    switch (code) {
    case KEY_0: return "0";
    case KEY_1: return "1";
    case KEY_2: return "2";
    case KEY_3: return "3";
    case KEY_4: return "4";
    case KEY_5: return "5";
    case KEY_6: return "6";
    case KEY_7: return "7";
    case KEY_8: return "8";
    case KEY_9: return "9";
    case KEY_A: return "A";
    case KEY_B: return "B";
    case KEY_C: return "C";
    case KEY_D: return "D";
    case KEY_KPASTERISK: return "*";
    case KEY_KPSLASH: return "#";
    default: return "?";
    }
}

int main(int argc, char **argv)
{
    const char *dev = (argc > 1) ? argv[1] : "/dev/input/event0";
    struct input_event ev;
    int fd;

    fd = open(dev, O_RDONLY);
    if (fd < 0) {
        perror("open input device");
        fprintf(stderr, "找设备名: cat /proc/bus/input/devices\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IONBF, 0);   /* 立即输出，重定向到文件也能实时看到 */

    printf("evdev test start, dev=%s\n", dev);
    printf("按键盘任意键（Ctrl+C 退出）\n");

    while (1) {
        int n = read(fd, &ev, sizeof(ev));
        if (n != sizeof(ev)) {
            if (n < 0) perror("read");
            continue;
        }
        if (ev.type == EV_KEY && ev.value == 1)   /* 只关心按键按下 */
            printf("EV_KEY press: code=%d key=%s\n", ev.code, keyname(ev.code));
    }
    close(fd);
    return 0;
}
