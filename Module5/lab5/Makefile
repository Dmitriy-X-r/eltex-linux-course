obj-m += kernel_module.o

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)
CC := x86_64-linux-gnu-gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g

all: module userspace

module:
	$(MAKE) -C $(KDIR) M=$(PWD) CC=$(CC) modules

userspace: userspace.c
	$(CC) $(CFLAGS) -o userspace userspace.c

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f userspace

.PHONY: all module userspace clean