#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>

/**  your part 3 user code here  **/

/* part3.c - Lab 6 Part III user program
 * Animate a horizontal line bouncing vertically using /dev/video and sync.
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>

static volatile int stop = 0;
void handle_sigint(int s)
{
    (void)s;
    stop = 1;
}

int main(void)
{
    int fd = open("/dev/video", O_RDWR);
    if (fd < 0)
    {
        perror("open /dev/video");
        return 1;
    }

    char buf[64];
    ssize_t r = read(fd, buf, sizeof(buf) - 1);
    int screen_x = 320, screen_y = 240;
    if (r > 0)
    {
        buf[r] = '\0';
        if (sscanf(buf, "%d %d", &screen_x, &screen_y) != 2)
        {
            fprintf(stderr, "Warning: failed to parse resolution, using %d x %d\n", screen_x, screen_y);
        }
        else
        {
            printf("Screen: %d x %d\n", screen_x, screen_y);
        }
    }

    signal(SIGINT, handle_sigint);

    int y = 0, dir = 1;
    int color = 0xF800; /* red */
    char cmd[128];

    /* start: clear screen */
    write(fd, "clear\n", 6);

    while (!stop)
    {
        /* draw line at y */
        int n = snprintf(cmd, sizeof(cmd), "line %d,%d %d,%d 0x%04X\n", 0, y, screen_x - 1, y, color & 0xFFFF);
        if (n <= 0)
            break;
        if (write(fd, cmd, n) != n)
        {
            perror("write line");
            break;
        }

        /* wait for v-sync (blocks until controller finishes swap) */
        if (write(fd, "sync\n", 5) < 0)
        {
            perror("write sync");
            break;
        }

        /* erase line at y (draw in black) */
        n = snprintf(cmd, sizeof(cmd), "line %d,%d %d,%d 0x%04X\n", 0, y, screen_x - 1, y, 0x0000);
        if (n <= 0)
            break;
        if (write(fd, cmd, n) != n)
        {
            perror("write erase");
            break;
        }

        /* update y for bounce */
        y += dir;
        if (y >= screen_y - 1)
        {
            y = screen_y - 1;
            dir = -1;
        }
        else if (y <= 0)
        {
            y = 0;
            dir = 1;
        }
    }

    /* clean up: clear screen and exit */
    write(fd, "clear\n", 6);
    close(fd);
    printf("Exiting part3\n");
    return 0;
}
