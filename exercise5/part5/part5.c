#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "defines.h"

/**  your part 5 user code here  **/

/* Part V: hardware-interactive animation.
 *
 * Controls (hardware):
 *   KEY0 -> increase speed (faster)
 *   KEY1 -> decrease speed (slower)
 *   KEY2 -> increase object count
 *   KEY3 -> decrease object count
 *   SW   -> if ANY switch is ON, lines are NOT drawn (only when all SW == 0 show lines)
 */

#define MAX_OBJS 12
#define MIN_OBJS 2

#define MAX_X 80
#define MAX_Y 24

#define MIN_DELAY_NS 50000000L  // 50 ms = fastest
#define MAX_DELAY_NS 500000000L // 500 ms = slowest
#define DELAY_STEP_NS 50000000L // 50 ms steps

volatile sig_atomic_t stop = 0;
void catchSIGINT(int signum)
{
    (void)signum;
    stop = 1;
}

void plot_pixel(int x, int y, int color, char c)
{
    printf("\033[%2dm\033[%d;%dH%c", color, y, x, c);
}

void draw_line(int x0, int y0, int x1, int y1, char ch, int color)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int e2;

    while (1)
    {
        plot_pixel(x0, y0, color, ch);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

static const int palette[] = {RED, GREEN, YELLOW, BLUE, MAGENTA, CYAN};
static const int palette_count = sizeof(palette) / sizeof(palette[0]);

int rand_color()
{
    return palette[rand() % palette_count];
}

int read_int_from_dev(const char *path)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        return -1;
    char buf[32] = {0};
    ssize_t r = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (r <= 0)
        return -1;
    // parse as hex or decimal depending on driver output; try both
    // Trim whitespace
    char *p = buf;
    while (*p && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t'))
        ++p;
    if (strncmp(p, "0x", 2) == 0 || strncmp(p, "0X", 2) == 0)
    {
        return (int)strtol(p, NULL, 0);
    }
    else
    {
        return (int)strtol(p, NULL, 10);
    }
}

int main(void)
{
    struct timespec delay = {0, 200000000L}; // 0.2s default
    int n_objs = 6;                          // default object count
    int x[MAX_OBJS], y[MAX_OBJS];
    int dx[MAX_OBJS], dy[MAX_OBJS];
    int line_color[MAX_OBJS];
    int i;

    const char *KEY_DEV = "/dev/IntelFPGAUP/KEY";
    const char *SW_DEV = "/dev/IntelFPGAUP/SW";

    int prev_key_state = 0;

    srand((unsigned)time(NULL));

    signal(SIGINT, catchSIGINT);

    for (i = 0; i < n_objs; ++i)
    {
        x[i] = (rand() % (MAX_X - 2)) + 2;
        y[i] = (rand() % (MAX_Y - 2)) + 2;
        dx[i] = (rand() & 1) ? 1 : -1;
        dy[i] = (rand() & 1) ? 1 : -1;
        line_color[i] = rand_color();
    }

    printf("\e[2J");   // clear the screen
    printf("\e[?25l"); // hide the cursor
    fflush(stdout);

    while (!stop)
    {
        int key_state = read_int_from_dev(KEY_DEV);
        int sw_state = read_int_from_dev(SW_DEV);

        if (key_state < 0)
            key_state = 0;
        if (sw_state < 0)
            sw_state = 0;

        int newly_pressed = (~prev_key_state) & key_state;

        // KEY0: increase speed (faster) -> decrease delay
        if (newly_pressed & 0x1)
        {
            long ns = delay.tv_nsec - DELAY_STEP_NS;
            if (ns < MIN_DELAY_NS)
                ns = MIN_DELAY_NS;
            delay.tv_nsec = ns;
        }
        // KEY1: decrease speed (slower) -> increase delay
        if (newly_pressed & 0x2)
        {
            long ns = delay.tv_nsec + DELAY_STEP_NS;
            if (ns > MAX_DELAY_NS)
                ns = MAX_DELAY_NS;
            delay.tv_nsec = ns;
        }
        // KEY2: increase object count
        if (newly_pressed & 0x4)
        {
            if (n_objs < MAX_OBJS)
            {
                // init new object
                x[n_objs] = (rand() % (MAX_X - 2)) + 2;
                y[n_objs] = (rand() % (MAX_Y - 2)) + 2;
                dx[n_objs] = (rand() & 1) ? 1 : -1;
                dy[n_objs] = (rand() & 1) ? 1 : -1;
                n_objs++;
            }
        }
        // KEY3: decrease object count
        if (newly_pressed & 0x8)
        {
            if (n_objs > MIN_OBJS)
            {
                n_objs--;
            }
        }

        prev_key_state = key_state;
        int show_lines = (sw_state == 0); // if any SW on => sw_state != 0 => hide lines

        printf("\033[2J"); // clear the screen

        // draw lines
        if (show_lines)
        {
            for (i = 0; i < n_objs - 1; ++i)
            {
                draw_line(x[i], y[i], x[i + 1], y[i + 1], '*', line_color[i]);
            }
            draw_line(x[n_objs - 1], y[n_objs - 1], x[0], y[0], '*', line_color[n_objs - 1]);
        }

        // draw objects
        for (i = 0; i < n_objs; ++i)
        {
            plot_pixel(x[i], y[i], WHITE, 'X');
        }

        // status line at bottom
        printf("\033[%d;1H", MAX_Y);
        printf("\033[%2dm", WHITE);
        printf("Objs:%d  Delay(ms):%ld  Lines:%s  KEY:0x%X  SW:0x%X   (Ctrl-C to quit)",
               n_objs, delay.tv_nsec / 1000000L, show_lines ? "ON" : "OFF", key_state, sw_state);
        fflush(stdout);

        // update positions and bounce
        for (i = 0; i < n_objs; ++i)
        {
            x[i] += dx[i];
            y[i] += dy[i];
            if (x[i] <= 1)
            {
                x[i] = 1;
                dx[i] = 1;
            }
            if (x[i] >= MAX_X)
            {
                x[i] = MAX_X;
                dx[i] = -1;
            }
            if (y[i] <= 1)
            {
                y[i] = 1;
                dy[i] = 1;
            }
            if (y[i] >= MAX_Y)
            {
                y[i] = MAX_Y;
                dy[i] = -1;
            }
        }

        // re-randomize line colors occasionally
        if ((rand() % 100) < 5)
        {
            int idx = rand() % n_objs;
            line_color[idx] = rand_color();
        }

        nanosleep(&delay, NULL);
    }

    printf("\033[2J");           // clear the screen
    printf("\033[%2dm", WHITE);  // reset foreground color
    printf("\033[%d;%dH", 1, 1); // move cursor to upper left
    printf("\033[?25h");         // show the cursor
    fflush(stdout);

    return 0;
}
