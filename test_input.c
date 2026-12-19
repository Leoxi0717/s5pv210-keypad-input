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

static const char *keyname(int code)
{
    if (code >= KEY_0 && code <= KEY_9) {
        static char buf[2];
        buf[0] = '0' + (code - KEY_0);
        buf[1] = 0;
        return buf;
    }
    if (code >= KEY_A && code <= KEY_D) {
        static char buf[2];
        buf[0] = 'A' + (code - KEY_A);
        buf[1] = 0;
        return buf;
    }
    if (code == KEY_KPASTERISK) return "*";
    if (code == KEY_KPSLASH) return "#";
    return "?";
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
