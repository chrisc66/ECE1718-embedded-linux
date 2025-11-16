#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <signal.h>

#include "accel_wrappers.h"

extern int accel_FD;

#define WIDTH 30
#define HEIGHT 10

static void disable_buffering(void)
{
    struct termios t;
    tcgetattr(STDIN_FILENO, &t);
    t.c_lflag &= ~ICANON;
    t.c_lflag &= ~ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &t);
}

static void restore_terminal(void)
{
    struct termios t;
    tcgetattr(STDIN_FILENO, &t);
    t.c_lflag |= ICANON;
    t.c_lflag |= ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &t);
}

static void clear_screen(void)
{
    printf("\033[2J\033[H");
    fflush(stdout);
}

static void move_cursor(int r, int c)
{
    printf("\033[%d;%dH", r, c);
}

static int map_to_range(int v, int in_min, int in_max, int out_min, int out_max)
{
    if (v < in_min)
        v = in_min;
    if (v > in_max)
        v = in_max;

    float ratio = (float)(v - in_min) / (float)(in_max - in_min);
    int out = out_min + (int)(ratio * (out_max - out_min));

    if (out < out_min)
        out = out_min;
    if (out > out_max)
        out = out_max;

    return out;
}

static void draw_frame_once(void)
{
    for (int r = 0; r < HEIGHT; r++)
    {
        move_cursor(4 + r, 1);
        for (int c = 0; c < WIDTH; c++)
        {
            if (r == 0 || r == HEIGHT - 1 || c == 0 || c == WIDTH - 1)
                putchar('#');
            else
                putchar(' ');
        }
    }
    fflush(stdout);
}

static int oldx = -1, oldy = -1;

static void draw_bubble(int bx, int by)
{
    // erase old bubble
    if (oldx >= 0 && oldy >= 0)
    {
        move_cursor(4 + oldy, 1 + oldx);
        putchar(' ');
    }

    // draw new bubble
    move_cursor(4 + by, 1 + bx);
    putchar('O');

    fflush(stdout);

    oldx = bx;
    oldy = by;
}

static volatile sig_atomic_t stop = 0;
static void handle_sigint(int sig)
{
    (void)sig;
    stop = 1;
}

int main(void)
{
    int t, x, y, z, mg;

    printf("[1] part3 user program started\n");
    disable_buffering();
    setvbuf(stdout, NULL, _IONBF, 0);

    if (!accel_open())
    {
        printf("Error: cannot open /dev/accel\n");
        clear_screen();
        restore_terminal();
        return -1;
    }

    printf("[2] accel opened\n");

    FILE *fp = fdopen(accel_FD, "r");
    if (!fp)
    {
        perror("fdopen");
        clear_screen();
        restore_terminal();
        return -1;
    }

    // clear terminal and draw static frame
    printf("\033[2J\033[H");
    printf("INT  X   Y   Z   mg\n(Use Ctrl-C to exit)\n");

    draw_frame_once();
    usleep(150000);

    signal(SIGINT, handle_sigint);

    while (!stop)
    {

        if (fscanf(fp, "%d %d %d %d %d",
                   &t, &x, &y, &z, &mg) != 5)
        {
            clearerr(fp);
            usleep(5000);
            continue;
        }

        // update info text
        move_cursor(1, 1);
        printf("INT=%d  X=%d  Y=%d  Z=%d  mg=%d   ", t, x, y, z, mg);

        // convert accel to position
        int bx = map_to_range(x, -256, 256, 1, WIDTH - 2);
        int by = map_to_range(y, -256, 256, 1, HEIGHT - 2);

        draw_bubble(bx, by);

        usleep(30000);
    }

    /* Cleanup terminal on exit */
    clear_screen();
    restore_terminal();
    printf("\n");
    return 0;
}
