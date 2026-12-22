obj-m += blacklist.o

KDIR := /lib/modules/$(shell uname -r)/build
CC := x86_64-linux-gnu-gcc
PWD := $(CURDIR)

all:
	$(MAKE) -C $(KDIR) M=$(PWD) CC=$(CC) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

.PHONY: all clean