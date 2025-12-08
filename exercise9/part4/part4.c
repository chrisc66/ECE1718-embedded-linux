#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include "address_map_arm.h"
#include "physical.h"
#include "defines.h"

#define SCREEN_X RES_X
#define SCREEN_Y RES_Y
#define MIN_SWEEP_MS 100
#define MAX_SWEEP_MS 1000
#define SWEEP_STEP_MS 100

static volatile unsigned int *LW_ptr;
static volatile unsigned int *SW_ptr;
static volatile unsigned int *LEDR_ptr;
static volatile unsigned int *HEX30_ptr;
static volatile unsigned int *HEX54_ptr;
static volatile unsigned int *ADC_ptr;
static volatile unsigned int *KEY_ptr;
static volatile short *VGA_ptr;

static int sample_buffer[NUM_SAMPLES];
static volatile int sample_index = 0;
static volatile int stop_requested = 0;
static int sweep_ms = 100;
static timer_t interval_timer_id;
static struct itimerspec interval_timer_start;
static const struct itimerspec interval_timer_stop = {
    .it_interval = {.tv_sec = 0, .tv_nsec = 0},
    .it_value = {.tv_sec = 0, .tv_nsec = 0}};

static inline int adc_read(void)
{
    return ADC_ptr[0] & 0xFFF;
}

static void handle_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static long compute_sample_period_ns(int sweep_duration_ms)
{
    long sweep_ns = (long)sweep_duration_ms * 1000000L;
    long sample_ns = sweep_ns / NUM_SAMPLES;
    if (sample_ns <= 0)
        sample_ns = 1;
    return sample_ns;
}

static void update_timer_start_spec(long sample_ns)
{
    interval_timer_start.it_interval.tv_sec = sample_ns / 1000000000L;
    interval_timer_start.it_interval.tv_nsec = sample_ns % 1000000000L;
    interval_timer_start.it_value = interval_timer_start.it_interval;

    if (interval_timer_start.it_value.tv_sec == 0 && interval_timer_start.it_value.tv_nsec == 0)
    {
        interval_timer_start.it_value.tv_nsec = 1;
    }
}

static void timeout_handler(int signo)
{
    (void)signo;

    if (sample_index < NUM_SAMPLES)
    {
        sample_buffer[sample_index++] = adc_read();
    }
}

static void plot_pixel(int x, int y, short color)
{
    if (x < 0 || x >= SCREEN_X)
        return;
    if (y < 0 || y >= SCREEN_Y)
        return;
    VGA_ptr[(y << 9) | x] = color;
}

static void clear_screen(short color)
{
    int y;
    for (y = 0; y < SCREEN_Y; y++)
    {
        int x;
        for (x = 0; x < SCREEN_X; x++)
        {
            plot_pixel(x, y, color);
        }
    }
}

static void draw_waveform(void)
{
    clear_screen(0x0000);

    int x;
    for (x = 1; x < NUM_SAMPLES; x++)
    {
        int v0 = sample_buffer[x - 1];
        int v1 = sample_buffer[x];

        int scaled0 = (v0 * 33) / 50;
        int scaled1 = (v1 * 33) / 50;
        int y0 = 239 - (scaled0 * 239 / 4095);
        int y1 = 239 - (scaled1 * 239 / 4095);

        int ys = y0 < y1 ? y0 : y1;
        int ye = y0 > y1 ? y0 : y1;

        int y;
        for (y = ys; y <= ye; y++)
        {
            plot_pixel(x, y, 0xFFFF);
        }
    }
}

static void configure_sweep_from_keys(void)
{
    unsigned int edge = *(KEY_ptr + 3) & 0x3U;
    int updated = 0;
    if (!edge)
        return;
    if (edge & 0x1U)
    {
        if (sweep_ms + SWEEP_STEP_MS <= MAX_SWEEP_MS)
        {
            sweep_ms += SWEEP_STEP_MS;
            updated = 1;
        }
    }
    if (edge & 0x2U)
    {
        if (sweep_ms - SWEEP_STEP_MS >= MIN_SWEEP_MS)
        {
            sweep_ms -= SWEEP_STEP_MS;
            updated = 1;
        }
    }

    *(KEY_ptr + 3) = edge;

    if (updated)
    {
        long sample_ns = compute_sample_period_ns(sweep_ms);
        update_timer_start_spec(sample_ns);
        printf("Sweep duration set to %d ms (sample %ld ns)\n", sweep_ms, sample_ns);
        fflush(stdout);
    }
}

int main(void)
{
    int fd;
    long initial_sample_ns;
    struct sigaction act;
    int screen_diag_limit;
    int i;
    int sw;
    int trigger_rising;
    int prev;
    int cur;
    struct timespec wait_ts;

    printf("Part4 Oscilloscope with adjustable sweep\n");

    fd = open_physical(-1);
    if (fd == -1)
    {
        fprintf(stderr, "open_physical failed\n");
        return 1;
    }

    LW_ptr = map_physical(fd, LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (LW_ptr == NULL)
    {
        fprintf(stderr, "map_physical LW failed\n");
        close_physical(fd);
        return 1;
    }

    SW_ptr = LW_ptr + (SW_BASE >> 2);
    LEDR_ptr = LW_ptr + (LEDR_BASE >> 2);
    HEX30_ptr = LW_ptr + (HEX3_HEX0_BASE >> 2);
    HEX54_ptr = LW_ptr + (HEX5_HEX4_BASE >> 2);
    ADC_ptr = LW_ptr + (ADC_BASE >> 2);
    KEY_ptr = LW_ptr + (KEY_BASE >> 2);

    VGA_ptr = map_physical(fd, FPGA_ONCHIP_BASE, FPGA_ONCHIP_SPAN);
    if (VGA_ptr == NULL)
    {
        fprintf(stderr, "map_physical VGA failed\n");
        unmap_physical((void *)LW_ptr, LW_BRIDGE_SPAN);
        close_physical(fd);
        return 1;
    }

    *(KEY_ptr + 3) = 0xF;

    signal(SIGINT, handle_sigint);

    sigemptyset(&act.sa_mask);
    act.sa_flags = 0;
    act.sa_handler = timeout_handler;
    if (sigaction(SIGALRM, &act, NULL) == -1)
    {
        perror("sigaction");
        return 1;
    }

    if (timer_create(CLOCK_MONOTONIC, NULL, &interval_timer_id) == -1)
    {
        perror("timer_create");
        return 1;
    }

    initial_sample_ns = compute_sample_period_ns(sweep_ms);
    update_timer_start_spec(initial_sample_ns);

    printf("Self-test: LEDR9 + HEX + diagonal line...\n");
    *LEDR_ptr = 0x200;
    *HEX30_ptr = 0xFFFFFFFF;
    *HEX54_ptr = 0xFFFFFFFF;

    clear_screen(0x0000);
    screen_diag_limit = SCREEN_Y;
    if (SCREEN_X < screen_diag_limit)
        screen_diag_limit = SCREEN_X;
    for (i = 0; i < screen_diag_limit; i++)
    {
        plot_pixel(i, i, 0xFFFF);
    }

    printf("If you see LEDR9, HEX all on, and diagonal line, press Enter to start.\n");
    getchar();
    printf("Starting oscilloscope with %d ms sweep. Use KEY0/KEY1 to adjust.\n", sweep_ms);

    while (!stop_requested)
    {
        configure_sweep_from_keys();

        sw = *SW_ptr & 0x3FF;
        *LEDR_ptr = sw;

        trigger_rising = (sw & 0x1) ? 1 : 0;

        prev = adc_read();
        while (!stop_requested)
        {
            configure_sweep_from_keys();
            cur = adc_read();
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
        if (stop_requested)
            break;

        sample_index = 0;

        if (timer_settime(interval_timer_id, 0, &interval_timer_start, NULL) == -1)
        {
            perror("timer_settime start");
            break;
        }

        wait_ts.tv_sec = 0;
        wait_ts.tv_nsec = 1000000;
        while (!stop_requested && sample_index < NUM_SAMPLES)
        {
            configure_sweep_from_keys();
            nanosleep(&wait_ts, NULL);
        }

        timer_settime(interval_timer_id, 0, &interval_timer_stop, NULL);

        draw_waveform();
        usleep(200000);
    }

    timer_settime(interval_timer_id, 0, &interval_timer_stop, NULL);
    timer_delete(interval_timer_id);

    clear_screen(0x0000);
    unmap_physical((void *)VGA_ptr, FPGA_ONCHIP_SPAN);
    unmap_physical((void *)LW_ptr, LW_BRIDGE_SPAN);
    close_physical(fd);

    return 0;
}
