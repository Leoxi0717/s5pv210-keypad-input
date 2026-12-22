# S5PV210 keypad · input 子系统版

基于 **Linux 3.0.8-FriendlyARM**。这是「驱动三件套」第 3 个：**把键盘注册成标准 Linux 输入设备**。

## 这个项目展示什么

前两个项目：字符设备（用户 `read('/dev/keypad')`）、块设备（文件系统挂载）。
这个：**input 子系统**——你的键盘和鼠标、触摸屏走同一套内核接口 `/dev/input/eventX`。

| | 字符设备版 | input 版（本仓库） |
|---|---|---|
| 设备节点 | `/dev/keypad`（私有） | `/dev/input/eventX`（**标准**） |
| 用户接口 | `read()` 拿到 1 字节 ASCII | `read()` 拿到 `struct input_event` |
| 事件语义 | 自定义（自己定义 0-9 是 ASCII） | 标准 keycode（KEY_0、KEY_A…） |
| 上层 | 你的 test_keypad 程序 | evdev / X11 / Android 都能直接认 |

## 关键：input_event 结构

```c
struct input_event {
    struct timeval time;   /* 事件时间 */
    __u16 type;            /* EV_KEY / EV_REL / EV_ABS ... */
    __u16 code;            /* KEY_0=11, KEY_A=30 ... */
    __s32 value;           /* 1=按下, 0=松开, 2=长按重复 */
};
```

驱动上报：

```c
input_report_key(keypad_input, KEY_1, 1);  /* 按下 */
input_sync(keypad_input);                  /* 同步，告诉内核一组事件结束 */
input_report_key(keypad_input, KEY_1, 0);  /* 松开 */
input_sync(keypad_input);
```

用户态读：

```c
read(fd, &ev, sizeof(ev));       /* 直接拿到标准事件 */
if (ev.type == EV_KEY && ev.value == 1)
    printf("key=%d\n", ev.code);
```

## 为什么没用 GPIO 中断

**这是诚实的设计选择，面试被问到要能讲清楚**：

- S5PV210 的 GPH2[0:3] 对应 EINT16~19，但 **EINT16-31 共用一个中断号** `IRQ_EINT16_31`，要在 ISR 里读 EINT pend 寄存器区分是哪根线
- 4x4 矩阵按下一个键，中断只能告诉你「第 N 列有键按下」，**定位到具体哪个键还得逐行扫描**
- 消抖不能在中断上下文做（`msleep` 不能睡，`mdelay` 卡死系统）
- 板子不在手，中断方案写完无法验证

所以沿用已在板验证过的 **10ms 定时器扫描 + 连续 3 次消抖**，input 子系统的核心价值（事件上报、evdev、keycode、input_sync）展示完整。**这不是偷懒，是工程判断**——先把机制跑通，中断优化等有板子再上。

## keycode 映射

Linux 的 keycode 按键盘扫描码的历史顺序编号，**不是连续的**：`KEY_1=2 … KEY_9=10, KEY_0=11`（0 排在 9 后面）；`KEY_A=30, KEY_D=32, KEY_C=46, KEY_B=48`（QWERTY 顺序）。所以驱动里不能用 `KEY_0 + (ch - '0')` 这种加减法，测试程序也不能用 `code >= KEY_0 && code <= KEY_9` 区间判断，必须逐个显式映射：

```
'0' → KEY_0(11)   '1' → KEY_1(2)    '2' → KEY_2(3)    '3' → KEY_3(4)   '4' → KEY_4(5)
'5' → KEY_5(6)    '6' → KEY_6(7)    '7' → KEY_7(8)    '8' → KEY_8(9)   '9' → KEY_9(10)
'A' → KEY_A(30)   'B' → KEY_B(48)   'C' → KEY_C(46)   'D' → KEY_D(32)
'*' → KEY_KPASTERISK(55)             '#' → KEY_KPSLASH(98)   /* 标准无 '#'，借用小键盘斜杠 */
```

## 编译

```sh
export ARCH=arm CROSS_COMPILE=arm-linux-
make        # keypad_input.ko
make app    # test_input (静态链接)
```

vermagic `3.0.8-FriendlyARM preempt mod_unload ARMv7`。

## 上板运行

```sh
insmod keypad_input.ko
dmesg | tail -3                     # keypad-input: loaded
cat /proc/bus/input/devices         # 找 name=s5pv210-keypad-input 的 eventX
./test_input /dev/input/event0      # eventX 按实际改

# 按键盘 → 串口打印 EV_KEY press: code=2 key=1
rmmod keypad_input
```

**验收标志**：evdev 程序能收到 `EV_KEY press`，且 code 和 key 名字对得上（按 `1` → `code=2 key=1`，按 `0` → `code=11 key=0`，按 `B` → `code=48 key=B`，按 `D` → `code=32 key=D`）。

## 目录

```
keypad_input.c             input 子系统驱动
keypad_input_白话讲解.md    30 分钟讲解
test_input.c               evdev 用户态测试
keypad_input.ko            编译好的模块
test_input                 编译好的测试程序
Makefile
README.md
```
