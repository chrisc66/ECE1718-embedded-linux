#include <stdio.h>
#include <unistd.h>
#include <time.h>
#include <stdlib.h>
#include <signal.h>

#include "address_map_arm.h"
#include "physical.h"

#define NUM_SAMPLES 320
#define NS_PER_SAMPLE 312500 // 0.3125 ms (100 ms / 320)
#define SCREEN_X 320
#define SCREEN_Y 240

volatile unsigned int *LW;
volatile unsigned int *SW_ptr;
volatile unsigned int *LEDR_ptr;
volatile unsigned int *ADC_ptr;
volatile unsigned int *HEX30_ptr;
volatile unsigned int *HEX54_ptr;
volatile short *VGA_ptr;

static int sample_buffer[NUM_SAMPLES];
static volatile int sample_index = 0;
static volatile int stop = 0;
static timer_t interval_timer_id;
static const struct itimerspec interval_timer_start = {
    .it_interval = {.tv_sec = 0, .tv_nsec = NS_PER_SAMPLE},
    .it_value = {.tv_sec = 0, .tv_nsec = NS_PER_SAMPLE}};
static const struct itimerspec interval_timer_stop = {
    .it_interval = {.tv_sec = 0, .tv_nsec = 0},
    .it_value = {.tv_sec = 0, .tv_nsec = 0}};

static int adc_read(void);

void handle_sigint(int sig)
{
    (void)sig;
    stop = 1;
}

static void timeout_handler(int signo)
{
    (void)signo;

    if (sample_index < NUM_SAMPLES)
    {
        sample_buffer[sample_index++] = adc_read();
    }
}

void plot_pixel(int x, int y, short color)
{
    if (x < 0 || x >= SCREEN_X)
        return;
    if (y < 0 || y >= SCREEN_Y)
        return;
    VGA_ptr[(y << 9) | x] = color; // y * 512 + x
}

void clear_screen(short color)
{
    for (int y = 0; y < SCREEN_Y; y++)
    {
        for (int x = 0; x < SCREEN_X; x++)
        {
            plot_pixel(x, y, color);
        }
    }
}

void draw_waveform(void)
{
    clear_screen(0x0000);

    for (int x = 1; x < NUM_SAMPLES; x++)
    {
        int v0 = sample_buffer[x - 1];
        int v1 = sample_buffer[x];

        int scaled0 = (v0 * 33) / 50; // approximate 3.3 V -> 5 V scaling
        int scaled1 = (v1 * 33) / 50;
        int y0 = 239 - (scaled0 * 239 / 4095);
        int y1 = 239 - (scaled1 * 239 / 4095);

        int ys = y0 < y1 ? y0 : y1;
        int ye = y0 > y1 ? y0 : y1;

        for (int y = ys; y <= ye; y++)
        {
            plot_pixel(x, y, 0xFFFF);
        }
    }
}

static int adc_read(void)
{
    return ADC_ptr[0] & 0xFFF; // CH0
}

int main(void)
{
    printf("Part3 SIMPLE Oscilloscope starting...\n");

    int fd = open_physical(-1);
    if (fd == -1)
    {
        printf("open_physical failed\n");
        return 1;
    }

    LW = (unsigned int *)map_physical(fd, LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (LW == NULL)
    {
        printf("map_physical LW failed\n");
        return 1;
    }

    SW_ptr = LW + (SW_BASE >> 2);
    LEDR_ptr = LW + (LEDR_BASE >> 2);
    HEX30_ptr = LW + (HEX3_HEX0_BASE >> 2);
    HEX54_ptr = LW + (HEX5_HEX4_BASE >> 2);
    ADC_ptr = LW + (ADC_BASE >> 2);

    VGA_ptr = (short *)map_physical(fd, FPGA_ONCHIP_BASE, FPGA_ONCHIP_SPAN);
    if (VGA_ptr == NULL)
    {
        printf("map_physical VGA failed\n");
        return 1;
    }

    printf("Self-test: LEDR9 + HEX + diagonal line...\n");
    *LEDR_ptr = 0x200;
    *HEX30_ptr = 0xFFFFFFFF;
    *HEX54_ptr = 0xFFFFFFFF;

    clear_screen(0x0000);
    for (int i = 0; i < 240; i++)
    {
        plot_pixel(i, i, 0xFFFF);
    }

    printf("If you see LEDR9, HEX all on, and diagonal line, press Enter to start.\n");
    getchar();
    printf("Starting oscilloscope...\n");

    struct sigaction act;
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    act.sa_flags = 0;
    act.sa_mask = set;
    act.sa_handler = timeout_handler;
    sigaction(SIGALRM, &act, NULL);

    signal(SIGINT, handle_sigint);

    timer_create(CLOCK_MONOTONIC, NULL, &interval_timer_id);

    while (!stop)
    {
        int sw = *SW_ptr;
        *LEDR_ptr = sw;

        int trigger_rising = (sw & 0x1) ? 1 : 0;

        int prev = adc_read();
        while (!stop)
        {
            int cur = adc_read();
            if (trigger_rising)
            {
                if (cur > prev && cur >= 2048)
                    break;
            }
            else
            {
                if (cur < prev && cur <= 2048)
                    break;
            }
            prev = cur;
        }
        if (stop)
            break;

        sample_index = 0;

        timer_settime(interval_timer_id, 0, &interval_timer_start, NULL);

        while (!stop && sample_index < NUM_SAMPLES)
        {
            struct timespec ts = {.tv_sec = 0, .tv_nsec = 1000000};
            nanosleep(&ts, NULL);
        }

        timer_settime(interval_timer_id, 0, &interval_timer_stop, NULL);

        draw_waveform();
        usleep(200000);
    }

    timer_settime(interval_timer_id, 0, &interval_timer_stop, NULL);
    timer_delete(interval_timer_id);

    clear_screen(0x0000);
    unmap_physical(VGA_ptr, FPGA_ONCHIP_SPAN);
    unmap_physical(LW, LW_BRIDGE_SPAN);
    close_physical(fd);

    return 0;
}
