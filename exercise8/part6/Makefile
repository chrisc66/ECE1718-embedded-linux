INCLUDES = -I../include -I/usr/include/intelfpgaup/
CFLAGS   = -Wall -std=gnu99 -pthread
LIBS     = -lintelfpgaup -lm -lrt

part6: part6.c
	gcc $(CFLAGS) $(INCLUDES) -o part6 \
	    part6.c \
	    ../physical.c \
	    $(LIBS)

.PHONY: clean
clean:
	rm -f part6
