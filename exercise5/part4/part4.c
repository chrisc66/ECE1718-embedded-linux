#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include "defines.h"

/**  your part 4 user code here  **/

/* Part 4: multiple objects bouncing and connected by lines */

#include <unistd.h>

#define MAX_OBJS 12
#define MIN_OBJS 2

#define MAX_X 80
#define MAX_Y 24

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

int main(void)
{
    struct timespec delay = {0, 200000000L}; // 0.2s default
    int n_objs = 6;                          // default object count
    int x[MAX_OBJS], y[MAX_OBJS];
    int dx[MAX_OBJS], dy[MAX_OBJS];
    int line_color[MAX_OBJS];
    int i;

    srand((unsigned)(time(NULL)));

    signal(SIGINT, catchSIGINT);

    for (i = 0; i < n_objs; ++i)
    {
        x[i] = (rand() % (MAX_X - 2)) + 2;
        y[i] = (rand() % (MAX_Y - 2)) + 2;
        dx[i] = (rand() & 1) ? 1 : -1;
        dy[i] = (rand() & 1) ? 1 : -1;
        line_color[i] = rand_color();
    }

    printf("\033[2J");   // clear the screen
    printf("\033[?25l"); // hide the cursor
    fflush(stdout);

    while (!stop)
    {
        printf("\033[2J"); // clear the screen

        // draw lines
        for (i = 0; i < n_objs - 1; ++i)
        {
            draw_line(x[i], y[i], x[i + 1], y[i + 1], '*', line_color[i]);
        }
        draw_line(x[n_objs - 1], y[n_objs - 1], x[0], y[0], '*', line_color[n_objs - 1]);

        // draw objects
        for (i = 0; i < n_objs; ++i)
        {
            plot_pixel(x[i], y[i], WHITE, 'X');
        }

        // status line at bottom
        printf("\033[%d;1H", MAX_Y);
        printf("\033[%2dm", WHITE);
        printf(" Objs:%d  Delay(ms):%ld  (Ctrl-C to quit)", n_objs, delay.tv_nsec / 1000000L);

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
