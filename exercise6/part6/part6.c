#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

/**  your part 6 user code here  **/

/* part6.c – Lab 6 Part VI
 * Full integration: animation + KEY/SW control + character buffer status
 * Reuses /dev/video and /dev/mem from previous parts
 */

#include <sys/mman.h>
#include <stdarg.h>
#include "../include/address_map_arm.h"

#define MAX_OBJS 10
#define CHAR_COLS 80
#define CHAR_ROWS 60

static volatile int stop = 0;
void handle_sigint(int sig)
{
    (void)sig;
    stop = 1;
}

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
    return;
}

#define SWAP(a, b) \
    int t = a;     \
    a = b;         \
    b = t;

static void draw_box(int fd, int x1, int y1, int x2, int y2, unsigned short color)
{
    if (x1 > x2)
    {
        SWAP(x1, x2);
    }
    if (y1 > y2)
    {
        SWAP(y1, y2);
    }

    if (x2 >= 320)
    {
        x2 = 319;
    }
    if (y2 >= 240)
    {
        y2 = 239;
    }

    int y;
    for (y = y1; y <= y2; y++)
    {
        send_cmd(fd, "line %d,%d %d,%d 0x%04X", x1, y, x2, y, color);
    }

    return;
}

int main(void)
{
    int video_fd;
    int screen_x = 320, screen_y = 240;
    unsigned long frame_count = 0;
    char buf[64];
    int i;

    if ((video_fd = open("/dev/video", O_RDWR)) == -1)
    {
        perror("open /dev/video");
        return -1;
    }

    ssize_t r = read(video_fd, buf, sizeof(buf) - 1);
    if (r > 0)
    {
        buf[r] = '\0';
        sscanf(buf, "%d %d", &screen_x, &screen_y);
    }
    printf("Screen: %d x %d\n", screen_x, screen_y);

    // open /dev/mem to access switches & keys
    int fd_mem = open("/dev/mem", (O_RDWR | O_SYNC));
    if (fd_mem == -1)
    {
        perror("open /dev/mem");
        return -1;
    }

    void *lw_virtual = mmap(NULL, LW_BRIDGE_SPAN, (PROT_READ | PROT_WRITE),
                            MAP_SHARED, fd_mem, LW_BRIDGE_BASE);
    if (lw_virtual == MAP_FAILED)
    {
        perror("mmap lw bridge");
        close(fd_mem);
        return -1;
    }

    volatile unsigned int *KEY_ptr = (volatile unsigned int *)((char *)lw_virtual + KEY_BASE);
    volatile unsigned int *SW_ptr = (volatile unsigned int *)((char *)lw_virtual + SW_BASE);

    signal(SIGINT, handle_sigint);

    struct timespec delay = {0, 20000000L}; // 20 ms
    int paused = 0;
    int n_objs = 3;
    unsigned short colors[MAX_OBJS] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0x881F, 0x07FF, 0xF81F, 0xFFFF, 0x73AE, 0xFBA0};
    int x[MAX_OBJS] = {50, 120, 200, 250, 280, 100, 240, 20, 180, 260};
    int y[MAX_OBJS] = {40, 100, 160, 50, 80, 120, 160, 200, 210, 20};
    int dx[MAX_OBJS] = {2, -2, 2, -2, 2, -2, 2, -2, 2, -2};
    int dy[MAX_OBJS] = {1, 1, -1, -1, 1, 1, -1, -1, 1, 1};
    int box_w = 20, box_h = 15;
    int show_lines = 1;

    send_cmd(video_fd, "clear");
    send_cmd(video_fd, "sync");

    while (!stop)
    {
        unsigned key_val = *KEY_ptr;
        unsigned sw_val = *SW_ptr;

        show_lines = (sw_val == 0);

        // KEY0: increase speed (reduce delay)
        if (key_val & 0x1)
        {
            if (delay.tv_nsec > 10000000L)
            {
                delay.tv_nsec -= 10000000L;
            }
            usleep(200000);
        }
        // KEY1: decrease speed (increase delay)
        if (key_val & 0x2)
        {
            if (delay.tv_nsec < 200000000L)
            {
                delay.tv_nsec += 10000000L;
            }
            usleep(200000);
        }
        // KEY2: increase number of objects
        if (key_val & 0x4)
        {
            if (n_objs < MAX_OBJS)
            {
                n_objs++;
            }
            usleep(200000);
        }
        // KEY3: decrease number of objects
        if (key_val & 0x8)
        {
            if (n_objs > 1)
            {
                n_objs--;
            }
            usleep(200000);
        }

        if (!paused)
        {
            send_cmd(video_fd, "clear");

            // draw objects
            for (i = 0; i < n_objs; i++)
            {
                draw_box(video_fd, x[i], y[i], x[i] + box_w, y[i] + box_h, colors[i]);
            }

            // draw connecting lines
            if (show_lines && n_objs > 1)
            {
                for (i = 0; i < n_objs - 1; i++)
                {
                    send_cmd(video_fd, "line %d,%d %d,%d 0xFFFF",
                             x[i] + box_w / 2, y[i] + box_h / 2,
                             x[i + 1] + box_w / 2, y[i + 1] + box_h / 2);
                }
                send_cmd(video_fd, "line %d,%d %d,%d 0xFFFF",
                         x[0] + box_w / 2, y[0] + box_h / 2,
                         x[n_objs - 1] + box_w / 2, y[n_objs - 1] + box_h / 2);
            }

            send_cmd(video_fd, "sync");

            // move boxes
            for (i = 0; i < n_objs; i++)
            {
                x[i] += dx[i];
                y[i] += dy[i];
                if (x[i] <= 0 || x[i] + box_w >= screen_x)
                    dx[i] = -dx[i];
                if (y[i] <= 0 || y[i] + box_h >= screen_y)
                    dy[i] = -dy[i];
            }
        }

        // update status text
        frame_count++;
        char msg[80];
        snprintf(msg, sizeof(msg), "Frame:%lu Objs:%d Speed:%ldms %s", frame_count, n_objs, delay.tv_nsec / 1000000, paused ? "PAUSED" : "RUNNING");
        send_cmd(video_fd, "erase");
        send_cmd(video_fd, "text 0,0 %s", msg);

        nanosleep(&delay, NULL);
    }

    printf("Exiting ...\n");
    send_cmd(video_fd, "clear");
    send_cmd(video_fd, "erase");
    send_cmd(video_fd, "sync");

    munmap((void *)lw_virtual, LW_BRIDGE_SPAN);
    close(fd_mem);
    close(video_fd);

    return 0;
}
