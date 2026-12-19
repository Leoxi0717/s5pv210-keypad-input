# input 子系统版 · 白话讲解（照着讲 30 分钟）

## 一句话开头

「这个键盘驱动我没建自己的 `/dev/keypad`，而是**注册成 Linux 标准输入设备**——和鼠标、键盘、触摸屏走同一套 `/dev/input/eventX` 接口。用户程序读的是统一的 `struct input_event`，不是我自定义的格式。」

## 1. 为什么要有 input 子系统（5 分钟）

想象没有 input 子系统会怎样：
- 键盘驱动自己建 `/dev/mykeyboard`，定义读出来 1 字节是 ASCII
- 鼠标驱动自己建 `/dev/mymouse`，读出来 3 个字节是 x/y/按键
- 每个应用都要知道每个设备的私有格式 → 一团乱麻

Linux 的做法：**所有输入设备统一抽象成「事件」**。

```
键盘 / 鼠标 / 触摸屏 / 游戏手柄
          ↓ 各自驱动
     input 子系统（统一事件格式）
          ↓
     /dev/input/eventX
          ↓
     应用层统一 read(struct input_event)
```

一套 API 通吃所有输入设备。这就是子系统的价值：**抽象共性，统一接口**。

## 2. struct input_event —— 事件的通用语言（5 分钟）

```c
struct input_event {
    struct timeval time;   /* 什么时候发生的 */
    __u16 type;            /* 什么类型：EV_KEY(按键) / EV_REL(相对位移) / EV_ABS(绝对坐标) */
    __u16 code;            /* 具体哪个：KEY_1 / BTN_LEFT / ABS_X ... */
    __s32 value;           /* 值：按键 1=按下 0=松开；鼠标 ±1；触摸坐标值 */
};
```

**一个按键动作在内核眼里是两条事件**：按下（value=1）+ 松开（value=0）。

## 3. 驱动这边做了什么（8 分钟）

**第一步：分配 + 声明能力**

```c
keypad_input = input_allocate_device();
set_bit(EV_KEY, keypad_input->evbit);        /* 我支持按键类事件 */
set_bit(KEY_0, keypad_input->keybit);        /* 我支持 KEY_0 这个键 */
set_bit(KEY_1, keypad_input->keybit);        /* ... 把所有 16 个键登记一遍 */
```

`evbit` 说「我支持哪类事件」，`keybit` 说「这类事件里我支持哪些具体键」。这是**能力声明**，内核靠它知道该给这个设备挂什么处理。

**第二步：注册**

```c
input_register_device(keypad_input);   /* /dev/input/eventX 出现 */
```

**第三步：上报（最核心）**

```c
input_report_key(keypad_input, KEY_1, 1);   /* 按下 */
input_sync(keypad_input);                   /* 同步点 */
input_report_key(keypad_input, KEY_1, 0);   /* 松开 */
input_sync(keypad_input);
```

`input_sync()` 很关键：它告诉内核「这一组事件是一个完整动作」。比如触摸屏上报 `ABS_X` 和 `ABS_Y` 后调 sync，内核才知道这是一个坐标点，而不是两个独立事件。

## 4. 用户态怎么读（5 分钟）

```c
fd = open("/dev/input/event0", O_RDONLY);
read(fd, &ev, sizeof(ev));           /* 一次读一个 input_event */
if (ev.type == EV_KEY && ev.value == 1)
    printf("按下了 code=%d\n", ev.code);
```

**注意**：用户程序完全不知道这是 S5PV210 的矩阵键盘，它只知道「有个输入设备上报了 KEY_1」。换个 USB 键盘，这段代码一行不改。

## 5. 为什么不硬上中断（4 分钟）—— 诚实且加分

面试官问「按键为什么用轮询不用中断」：

> 我评估过。S5PV210 的 GPH2 是 EINT16-19，但 EINT16-31 共用一个中断号，ISR 里要读 pend 寄存器区分；而且 4x4 矩阵键盘按下一个键，中断只知道「某列有键」，定位还要逐行扫描，消抖又不能在中断上下文里 sleep。整套下来复杂度高、且当时板子不在手没法验证。
>
> 我的判断是：input 子系统的核心考察点是**事件上报机制和 evdev 接口**，这部分我完整实现了；中断是优化项，不是这个项目要证明的东西。如果有板子，下一步可以把定时器扫描换成中断 + workqueue 下半部。

**这段回答比硬吹「我用了中断」强得多**——展示了你懂权衡、懂中断上下文限制、知道 workqueue 下半部是什么。

## 6. 面试常问 & 怎么答（3 分钟）

**Q：input 子系统的分层？**
> 驱动层（上报事件）→ 核心层（input.c，事件分发）→ evdev 接口层（/dev/input/eventX）→ 应用层。

**Q：input_sync 的作用？**
> 标记一组事件的结束。多点触摸、鼠标移动+按键这种多个事件才算一个动作的场景必须用它，否则上层会把半个动作当完整动作处理。

**Q：和字符设备版比，好处是什么？**
> 标准化。应用不需要知道硬件细节，任何输入设备对应用来说都是 input_event；而且能被 X11、Android 这类现成框架直接识别，字符设备版不行。

## 7. 收尾一句

「同一个键盘，我做了三个版本：字符设备版证明我会写驱动，platform 版证明我懂驱动模型，input 版证明我理解内核的子系统抽象。功能一样，展示的能力层层递进。」

---

**上板截图留两个**：`cat /proc/bus/input/devices` 里 `name=s5pv210-keypad-input` 那行，和 evdev 打印的 `EV_KEY press: code=2 key=1`。
