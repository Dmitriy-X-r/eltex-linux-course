obj-m += hello.o
CC := x86_64-linux-gnu-gcc

all:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) CC=$(CC) modules

clean:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) clean