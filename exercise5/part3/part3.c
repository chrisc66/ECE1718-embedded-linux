#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include "defines.h"

/**  your part 3 user code here  **/

/* Part 3: Bouncing line animation */

#include <stdio.h>
#include <time.h>
#include <unistd.h>

volatile sig_atomic_t stop = 0;
void catchSIGINT(int signum)
{
    (void)signum;
    stop = 1;
}

void draw_line(int y)
{
    int x;
    printf("\e[2J"); // clear screen
    for (x = 1; x <= 80; ++x)
        printf("\e[%d;%dH-", y, x);
    fflush(stdout);
}

int main()
{
    struct timespec delay = {0, 100000000L}; // 0.1 s
    int y = 5, dir = 1;

    signal(SIGINT, catchSIGINT);

    printf("\e[2J");   // clear the screen
    printf("\e[?25l"); // hide the cursor

    while (!stop)
    {
        draw_line(y);
        nanosleep(&delay, NULL);
        y += dir;
        if (y >= 24 || y <= 1)
            dir = -dir;
    }

    printf("\e[2J");           // clear the screen
    printf("\e[%2dm", WHITE);  // reset foreground color
    printf("\e[%d;%dH", 1, 1); // move cursor to upper left
    printf("\e[?25h");         // show the cursor
    fflush(stdout);

    return 0;
}
