# input 子系统版键盘驱动 Makefile
# 用法： make       （编译 keypad_input.ko）
#        make app   （编译 evdev 测试程序 test_input）
#        make clean

KDIR ?= /home/lab/kbuild/linux-3.0.8
ARCH ?= arm
CROSS_COMPILE ?= arm-linux-

obj-m := keypad_input.o

all:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(PWD) modules

app:
	$(CROSS_COMPILE)gcc -static -o test_input test_input.c

clean:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) M=$(PWD) clean
	rm -f test_input
