#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "../include/accel_wrappers.h"

// number of characters to read from /dev/accel
#define accel_BYTES 64

int main(int argc, char *argv[])
{
    int accel_FD;             // file descriptor for /dev/accel
    char buffer[accel_BYTES]; // read buffer

    // Open the character device driver
    accel_FD = open("/dev/accel", O_RDONLY);
    if (accel_FD == -1)
    {
        printf("Error opening /dev/accel: %s\n", strerror(errno));
        return -1;
    }

    printf("Reading acceleration data (Ctrl+C to stop)...\n");

    while (1)
    {
        int bytes = read(accel_FD, buffer, accel_BYTES);
        if (bytes == 0)
        {
            close(accel_FD);
            usleep(5000);
            accel_FD = open("/dev/accel", O_RDONLY);
            if (accel_FD == -1)
            {
                printf("Error reopening /dev/accel: %s\n", strerror(errno));
                break;
            }
            continue;
        }
        if (bytes < 0)
        {
            printf("Read error: %s\n", strerror(errno));
            break;
        }

        if (bytes >= accel_BYTES)
            bytes = accel_BYTES - 1;
        buffer[bytes] = '\0';

        int R, x, y, z, scale;
        if (sscanf(buffer, "%d %d %d %d %d", &R, &x, &y, &z, &scale) != 5)
        {
            continue;
        }

        if (R == 1)
        {
            printf("Accel (mg): X=%d  Y=%d  Z=%d  scale=%d\n", x, y, z, scale);
        }

        usleep(50000); // 50 ms → 20 Hz display refresh
    }

    close(accel_FD);
    return 0;
}
