INCLUDES = -I../include/ -I/usr/include/intelfpgaup/
CFLAGS = -Wall -std=gnu99
LIBS = -lintelfpgaup -lm -pthread -lrt

part5: part5.c
	gcc $(CFLAGS) $(INCLUDES) \
		-o part5 \
		part5.c \
		../physical.c \
		$(LIBS)

clean:
	rm -f part5
