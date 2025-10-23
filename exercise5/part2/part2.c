#include <stdio.h>
#include "defines.h"

/**  your part 2 user code here  **/

/* Part 2: Bresenham's line drawing algorithm */

#include <stdlib.h>
#define WHITE 37
#define YELLOW 33

void plot_pixel(int x, int y, char color, char c)
{
    printf("\e[%2dm\e[%d;%dH%c", color, y, x, c);
    fflush(stdout);
}

void draw_line(int x0, int y0, int x1, int y1, char c, char color)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int e2;

    for (;;)
    {
        plot_pixel(x0, y0, color, c);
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

int main()
{
    printf("\e[2J");   // clear the screen
    printf("\e[?25l"); // hide the cursor

    draw_line(5, 5, 70, 20, '*', YELLOW);
    draw_line(5, 5, 20, 20, '*', GREEN);
    draw_line(10, 20, 50, 3, '*', BLUE);
    getchar();

    printf("\e[2J");           // clear the screen
    printf("\e[%2dm", WHITE);  // reset foreground color
    printf("\e[%d;%dH", 1, 1); // move cursor to upper left
    printf("\e[?25h");         // show the cursor
    fflush(stdout);

    return 0;
}
