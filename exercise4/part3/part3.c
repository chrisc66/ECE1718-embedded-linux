#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

/**  your part 3 code here  **/

/*
 * stopwatch controller - Lab 4 Part 3
 *
 * - KEY0 toggles run/pause
 * - KEY1 sets DD from SW (clamped to 0..99)
 * - KEY2 sets SS from SW (clamped to 0..59)
 * - KEY3 sets MM from SW (clamped to 0..59)
 * - writes SW to /dev/LEDR (hex) to reflect slider
 */

#include <intelfpgaup/KEY.h>
#include <intelfpgaup/LEDR.h>
#include <intelfpgaup/SW.h>

volatile sig_atomic_t stop = 0;
void catchSIGINT(int signum)
{
    (void)signum;
    stop = 1;
}

static void mirror_switches_to_leds(int sw_val)
{
    LEDR_set(sw_val & 0x3FF);
}

static int read_stopwatch_time(int *mm, int *ss, int *dd)
{
    int fd_r = open("/dev/stopwatch", O_RDONLY);
    if (fd_r < 0)
        return -1;
    char buf[32];
    ssize_t n = read(fd_r, buf, sizeof(buf) - 1);
    close(fd_r);

    if (n <= 0)
        return -1;

    buf[n] = '\0';
    if (sscanf(buf, "%d:%d:%d", mm, ss, dd) != 3)
        return -1;

    return 0;
}

static int write_stopwatch_cmd(int fd_sw, const char *cmd)
{
    ssize_t len = (ssize_t)strlen(cmd);
    ssize_t n = write(fd_sw, cmd, len);
    if (n != len)
    {
        fprintf(stderr, "WARN: write '%s' -> %zd (errno=%d: %s)\n", cmd, n, errno, strerror(errno));
        return -1;
    }
    return 0;
}

static void write_stopwatch_time(int fd_sw, int mm, int ss, int dd)
{
    char out[32];
    if (mm < 0)
        mm = 0;
    if (mm > 59)
        mm = 59;
    if (ss < 0)
        ss = 0;
    if (ss > 59)
        ss = 59;
    if (dd < 0)
        dd = 0;
    if (dd > 99)
        dd = 99;
    snprintf(out, sizeof(out), "%02d:%02d:%02d\n", mm, ss, dd);
    (void)write(fd_sw, out, strlen(out));
}

int main(void)
{
    if (!KEY_open())
    {
        fprintf(stderr, "Failed to open KEY driver.\n");
        return 1;
    }

    if (!SW_open())
    {
        fprintf(stderr, "Failed to open SW driver.\n");
        KEY_close();
        return 1;
    }

    if (!LEDR_open())
    {
        fprintf(stderr, "Failed to open LEDR driver.\n");
        SW_close();
        KEY_close();
        return 1;
    }

    int fd_stopwatch = open("/dev/stopwatch", O_RDWR);
    if (fd_stopwatch < 0)
    {
        fprintf(stderr, "Failed to open /dev/stopwatch (%s).\n", strerror(errno));
        LEDR_close();
        SW_close();
        KEY_close();
        return 1;
    }

    signal(SIGINT, catchSIGINT);

    printf("Stopwatch controller ready.\n");
    printf("KEY0=toggle run/pause\n");
    printf("KEY1=DD, KEY2=SS, KEY3=MM from switches\n");
    printf("Ctrl+C to exit.\n");

    struct timespec ts = {.tv_sec = 0, .tv_nsec = 20 * 1000000L};
    int last_keys = 0;
    int last_sw = -1;
    int running = 1;

    while (!stop)
    {
        int keys = 0;
        KEY_read(&keys);

        int sw_val = 0;
        SW_read(&sw_val);

        if (sw_val != last_sw)
        {
            mirror_switches_to_leds(sw_val);
            last_sw = sw_val;
        }

        int rising = keys & ~last_keys;
        if (rising)
        {
            mirror_switches_to_leds(sw_val);
            int mm, ss, dd;
            if (read_stopwatch_time(&mm, &ss, &dd) != 0)
            {
                printf("Failed to read stopwatch time.\n");
                mm = ss = dd = 0;
            }

            // KEY 0: toggle run/stop
            if (rising & 0x1)
            {
                running = !running;
                write_stopwatch_cmd(fd_stopwatch, running ? "run" : "stop");
                printf("KEY0: %s\n", running ? "run" : "stop");
            }

            // KEY 1 -> DD
            if (rising & 0x2)
            {
                int new_dd = sw_val;
                if (new_dd > 99)
                    new_dd = 99;
                if (new_dd < 0)
                    new_dd = 0;
                dd = new_dd;
                write_stopwatch_time(fd_stopwatch, mm, ss, dd);
                printf("KEY1: DD=%02d (%02d:%02d:%02d)\n", dd, mm, ss, dd);
            }

            // KEY 2 -> SS
            if (rising & 0x4)
            {
                int new_ss = sw_val;
                if (new_ss > 59)
                    new_ss = 59;
                if (new_ss < 0)
                    new_ss = 0;
                ss = new_ss;
                write_stopwatch_time(fd_stopwatch, mm, ss, dd);
                printf("KEY2: SS=%02d (%02d:%02d:%02d)\n", ss, mm, ss, dd);
            }

            // KEY 3 -> MM
            if (rising & 0x8)
            {
                int new_mm = sw_val;
                if (new_mm > 59)
                    new_mm = 59;
                if (new_mm < 0)
                    new_mm = 0;
                mm = new_mm;
                write_stopwatch_time(fd_stopwatch, mm, ss, dd);
                printf("KEY3: MM=%02d (%02d:%02d:%02d)\n", mm, mm, ss, dd);
            }

            fflush(stdout);
        }

        last_keys = keys;
        nanosleep(&ts, NULL);
    }

    printf("Exiting...\n");
    LEDR_set(0);

    close(fd_stopwatch);
    LEDR_close();
    SW_close();
    KEY_close();
    return 0;
}
