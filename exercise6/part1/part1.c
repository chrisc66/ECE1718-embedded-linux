#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

/**  your part 1 user code here  **/

/* Part I: User program fills the screen with a color
 * - Opens /dev/video
 * - Reads resolution string ("320 240")
 * - Fills the entire VGA pixel buffer with a given color via "pixel x,y color" writes
 */

#define VIDEO_BYTES 16
#define CMD_BUF 64

int main(int argc, char *argv[])
{
    int fd;
    char buf[VIDEO_BYTES + 1];
    int screen_x = 320, screen_y = 240;
    char cmd[CMD_BUF];
    unsigned int color = 0x07E0; // green 0x07E0 (5-6-5)

    if (argc > 1)
    {
        color = (unsigned int)strtoul(argv[1], NULL, 0);
        printf("Using color 0x%X\n", color);
    }

    fd = open("/dev/video", O_RDWR);
    if (fd < 0)
    {
        perror("open /dev/video");
        return 1;
    }

    // read resolution
    ssize_t r = read(fd, buf, VIDEO_BYTES);
    if (r > 0)
    {
        buf[r] = '\0';
        if (sscanf(buf, "%d %d", &screen_x, &screen_y) != 2)
        {
            fprintf(stderr, "Failed to parse resolution, got: '%s'\n", buf);
        }
        else
        {
            printf("Screen: %d x %d\n", screen_x, screen_y);
        }
    }
    else
    {
        perror("read /dev/video");
    }

    // fill entire screen with color
    printf("Filling screen with color 0x%X ...\n", color);
    int x, y;
    for (y = 0; y < screen_y; ++y)
    {
        for (x = 0; x < screen_x; ++x)
        {
            int n = snprintf(cmd, sizeof(cmd), "pixel %d,%d 0x%04X\n", x, y, color & 0xFFFF);
            if (n <= 0)
            {
                fprintf(stderr, "snprintf error\n");
                close(fd);
                return 1;
            }
            if (write(fd, cmd, n) != n)
            {
                perror("write pixel");
                close(fd);
                return 1;
            }
        }
    }

    printf("Done filling screen.\n");
    close(fd);

    return 0;
}
