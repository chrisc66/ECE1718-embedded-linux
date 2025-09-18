#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <signal.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include "address_map_arm.h"
#include "physical.h"

/*
 * part1.c
 * Lab 2 Part 1
 * User program scrolling "Intel SoC FPGA" on HEX displays + terminal box
 * - pause/resume using KEY0
 * - terminal shows scrolling text in red inside fixed VT100 box
 * - exits cleanly on Ctrl+C
 */

#define SEG_6 0b1000000
#define SEG_5 0b0100000
#define SEG_4 0b0010000
#define SEG_3 0b0001000
#define SEG_2 0b0000100
#define SEG_1 0b0000010
#define SEG_0 0b0000001

static int fd = -1;
static void *LW_virtual = NULL;
static volatile unsigned int *HEX3_HEX0_ptr = NULL;
static volatile unsigned int *HEX5_HEX4_ptr = NULL;
static volatile sig_atomic_t keep_running = 1;

/* Ctrl+C handler */
void handle_sigint(int sig)
{
    (void)sig; // unused
    keep_running = 0;

    if (HEX3_HEX0_ptr)
        *HEX3_HEX0_ptr = 0;
    if (HEX5_HEX4_ptr)
        *HEX5_HEX4_ptr = 0;

    if (LW_virtual)
    {
        unmap_physical((void *)LW_virtual, LW_BRIDGE_SPAN);
        LW_virtual = NULL;
    }
    if (fd != -1)
    {
        close_physical(fd);
        fd = -1;
    }

    printf("\nExiting cleanly after Ctrl+C\n");
    exit(0);
}

// Common letters used in "Intel SoC FPGA"
unsigned char seven_seg_decode(char c)
{
    switch (c)
    {
    case ' ':
        return 0x00;
    case 'i':
        return SEG_2;
    case 'n':
        return SEG_2 | SEG_4 | SEG_6;
    case 't':
        return SEG_3 | SEG_4 | SEG_5 | SEG_6;
    case 'e':
        return SEG_0 | SEG_3 | SEG_4 | SEG_5 | SEG_6;
    case 'l':
        return SEG_3 | SEG_4 | SEG_5;
    case 'S':
        return SEG_0 | SEG_2 | SEG_3 | SEG_5 | SEG_6;
    case 'o':
        return SEG_2 | SEG_3 | SEG_4 | SEG_6;
    case 'C':
        return SEG_0 | SEG_3 | SEG_4 | SEG_5;
    case 'F':
        return SEG_0 | SEG_4 | SEG_5 | SEG_6;
    case 'P':
        return SEG_0 | SEG_1 | SEG_4 | SEG_5 | SEG_6;
    case 'G':
        return SEG_0 | SEG_2 | SEG_3 | SEG_4 | SEG_5;
    case 'A':
        return SEG_0 | SEG_1 | SEG_2 | SEG_4 | SEG_5 | SEG_6;
    default:
        return 0x00;
    }
}

int main(void)
{
    if ((fd = open_physical(fd)) == -1)
        return -1;
    if (!(LW_virtual = map_physical(fd, LW_BRIDGE_BASE, LW_BRIDGE_SPAN)))
        return -1;

    HEX3_HEX0_ptr = (unsigned int *)(LW_virtual + HEX3_HEX0_BASE);
    HEX5_HEX4_ptr = (unsigned int *)(LW_virtual + HEX5_HEX4_BASE);
    volatile unsigned int *KEY_ptr = (unsigned int *)(LW_virtual + KEY_BASE);

    *(KEY_ptr + 2) = 0xF; // enable interrupts for KEY0..3

    char text[] = "Intel SoC FPGA "; // with trailing spaces
    int text_len = strlen(text);
    unsigned char msg[text_len];

    int i;
    for (i = 0; i < text_len; i++)
        msg[i] = seven_seg_decode(text[i]);

    int pos = 0;
    int paused = 0;

    struct sigaction sa;
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);

    struct timespec ts;
    ts.tv_sec = 1;
    ts.tv_nsec = 0;

    printf("\033[2J");
    fflush(stdout);

    while (keep_running)
    {
        unsigned int edge = *(KEY_ptr + 3); // KEY0
        if (edge & 0x1)
        {
            paused = !paused;
            *(KEY_ptr + 3) = 0x1; // clear KEY0 edge
        }

        if (!paused)
        {
            // Write to DE1-SoC HEX display
            unsigned char patterns[6];
            for (i = 0; i < 6; i++)
                patterns[i] = msg[(pos + i) % text_len];

            unsigned int low = (patterns[5]) |
                               (patterns[4] << 8) |
                               (patterns[3] << 16) |
                               (patterns[2] << 24);
            unsigned int high = (patterns[1]) |
                                (patterns[0] << 8);

            *HEX3_HEX0_ptr = low;
            *HEX5_HEX4_ptr = high;

            // Write to terminal
            char substring[7];
            for (i = 0; i < 6; i++)
                substring[i] = text[(pos + i) % text_len];
            substring[6] = '\0';

            printf("\033[H"); // move to row 1 col 1
            printf("+------+\n");
            printf("|");
            printf("\033[31m%s\033[0m", substring); // red text
            printf("|\n");
            printf("+------+\n");
            fflush(stdout);

            pos = (pos + 1) % text_len;
        }

        nanosleep(&ts, NULL);
    }

    handle_sigint(0);
    return 0;
}
