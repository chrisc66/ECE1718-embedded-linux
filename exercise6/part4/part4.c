#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

/**  your part 4 user code here  **/

/* part4.c - Lab 6 Part IV user program
 * Animated double-buffered boxes using video kernel driver.
 */

#include <stdarg.h>

static volatile int stop = 0;
void handle_sigint(int sig)
{
    (void)sig;
    stop = 1;
}

// helper to send a formatted command string
static void send_cmd(int fd, const char *fmt, ...)
{
    char cmd[128];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);
    if (len > 0)
    {
        write(fd, cmd, len);
    }
}

// draw a filled rectangle box
static void draw_box(int fd, int x1, int y1, int x2, int y2, unsigned short color)
{
    if (x1 > x2)
    {
        int t = x1;
        x1 = x2;
        x2 = t;
    }
    if (y1 > y2)
    {
        int t = y1;
        y1 = y2;
        y2 = t;
    }

    int y;
    for (y = y1; y <= y2; y++)
    {
        send_cmd(fd, "line %d,%d %d,%d 0x%04X\n", x1, y, x2, y, color);
    }
}

int main(void)
{
    int fd = open("/dev/video", O_RDWR);
    if (fd < 0)
    {
        perror("open /dev/video");
        return 1;
    }

    // read resolution
    int screen_x = 320, screen_y = 240;
    char buf[64];
    ssize_t r = read(fd, buf, sizeof(buf) - 1);
    if (r > 0)
    {
        buf[r] = '\0';
        sscanf(buf, "%d %d", &screen_x, &screen_y);
    }
    printf("Screen: %d x %d\n", screen_x, screen_y);

    signal(SIGINT, handle_sigint);

    // initial state
    int box_w = 30, box_h = 20;
    int x = 50, y = 50;
    int dx = 2, dy = 1;
    unsigned short color = 0xF800; // red

    send_cmd(fd, "clear\n");
    write(fd, "sync\n", 5);

    while (!stop)
    {
        send_cmd(fd, "clear\n");
        draw_box(fd, x, y, x + box_w, y + box_h, color);
        write(fd, "sync\n", 5);

        // move box
        x += dx;
        y += dy;
        if (x <= 0 || x + box_w >= screen_x)
        {
            dx = -dx;
            color ^= 0xFFFF; // bitwise invert color
        }
        if (y <= 0 || y + box_h >= screen_y)
        {
            dy = -dy;
            color ^= 0x07E0; // bitwise invert green
        }

        usleep(10000); // 10 ms
    }

    // clear on exit
    printf("Exiting ...\n");
    send_cmd(fd, "clear\n");
    write(fd, "sync\n", 5);
    close(fd);
    return 0;
}
