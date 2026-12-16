obj-m += proc.o
CC := x86_64-linux-gnu-gcc
 
all:
	$(MAKE) -C /lib/modules/$(shell uname -r)/build M=$(CURDIR) CC=$(CC) modules
clean:
	$(MAKE) -C /lib/modules/$(shell uname -r)/build M=$(CURDIR) clean

.PHONY: all clean