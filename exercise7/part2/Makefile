obj-m := accel.o
accel-objs := accel_kernel_module.o ../ADXL345.o

all: accel part2

accel:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) \
	KCPPFLAGS="-DKERNEL -I$(PWD)/../include" modules

part2: part2.c ../accel_wrappers.c
	gcc -I. -I../include -Wall -o part2 ../accel_wrappers.c part2.c

clean:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) clean
	rm -f part2 ../ADXL345.o
