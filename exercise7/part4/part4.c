#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <termios.h>
#include <sys/time.h>
#include <signal.h>
#include "accel_wrappers.h"

extern int accel_FD;

#define WIDTH 30
#define HEIGHT 10

long ms_now()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (tv.tv_sec * 1000L) + (tv.tv_usec / 1000);
}

int detect_tap(int z)
{
    static int baseline = 0;
    static int noise = 5;
    static long last_tap_time = 0;
    static int tap_pending = 0;
    long now = ms_now();

    if (baseline == 0)
    {
        baseline = z;
        return 0;
    }

    int diff = abs(z - baseline);
    if (diff < 50)
    {
        noise = (noise * 9 + diff) / 10;
        baseline = (baseline * 9 + z) / 10;
    }

    int threshold = noise * 5;
    if (threshold < 40)
        threshold = 40;
    if (threshold > 120)
        threshold = 120;

    // tap
    if (diff > threshold)
    {

        // 20ms ignore to avoid bounce
        if (now - last_tap_time < 20)
            return 0;

        if (tap_pending)
        {
            if (now - last_tap_time <= 200)
            {
                // double tap
                tap_pending = 0;
                last_tap_time = now;
                return 2;
            }
            else
            {
                tap_pending = 1;
                last_tap_time = now;
                return 1;
            }
        }

        tap_pending = 1;
        last_tap_time = now;
        return 1;
    }

    // If more than 40ms without a second tap, clear pending
    if (tap_pending && (now - last_tap_time > 40))
    {
        tap_pending = 0;
    }

    return 0;
}

void disable_buffering(void)
{
    struct termios t;
    tcgetattr(STDIN_FILENO, &t);
    t.c_lflag &= ~ICANON;
    t.c_lflag &= ~ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &t);
}

void restore_terminal(void)
{
    struct termios t;
    tcgetattr(STDIN_FILENO, &t);
    t.c_lflag |= ICANON;
    t.c_lflag |= ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &t);
}

void move_cursor(int r, int c)
{
    printf("\033[%d;%dH", r, c);
}

int map_to_range(int v, int in_min, int in_max, int out_min, int out_max)
{
    if (v < in_min)
        v = in_min;
    if (v > in_max)
        v = in_max;
    float r = (float)(v - in_min) / (in_max - in_min);
    return out_min + (int)(r * (out_max - out_min));
}

static void clear_screen(void)
{
    printf("\033[2J\033[H");
    fflush(stdout);
}

void draw_frame_once(void)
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
}

void draw_bubble(int oldx, int oldy, int bx, int by, int color)
{
    move_cursor(4 + oldy, 1 + oldx);
    putchar(' ');

    move_cursor(4 + by, 1 + bx);
    if (color)
        printf("\033[31mO\033[0m");
    else
        putchar('O');

    fflush(stdout);
}

int main(void)
{
    int t, x, y, z, mg;
    int color_mode = 0;
    long last_double = -1000;
    int bx = 1, by = 1;
    int oldx = 1, oldy = 1;
    static volatile sig_atomic_t stop = 0;
    void handle_sigint(int sig)
    {
        (void)sig;
        stop = 1;
    }

    printf("[1] part4 user program started\n");
    disable_buffering();

    if (!accel_open())
    {
        printf("Cannot open /dev/accel\n");
        clear_screen();
        restore_terminal();
        return -1;
    }

    printf("[2] accel opened\n\n");
    printf("TAP DEMO: single->toggle color, double->show msg\n");

    FILE *fp = fdopen(accel_FD, "r");
    if (!fp)
    {
        perror("fdopen");
        clear_screen();
        restore_terminal();
        return -1;
    }

    printf("\033[2J\033[H");
    draw_frame_once();
    usleep(100000);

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

        int tap = detect_tap(z);

        if (tap == 1)
        {
            color_mode ^= 1; // color change
        }

        if (tap == 2)
        {
            last_double = ms_now();
        }

        oldx = bx;
        oldy = by;

        bx = map_to_range(x, -256, 256, 1, WIDTH - 2);
        by = map_to_range(y, -256, 256, 1, HEIGHT - 2);

        draw_bubble(oldx, oldy, bx, by, color_mode);

        long now = ms_now();
        move_cursor(HEIGHT + 6, 1);

        if (now - last_double < 600)
        {
            printf("DOUBLE TAP detected!");
        }
        else
        {
            printf("                       ");
        }

        usleep(30000);
    }

    /* Cleanup terminal on exit */
    clear_screen();
    restore_terminal();
    printf("\n");
    return 0;
}
