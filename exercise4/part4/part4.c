#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

/**  your part 4 code here  **/

/*
 * Game - Lab 4 Part 4
 *
 * - KEY0 to start game
 * - KEY1 sets DD from SW (clamped to 0..99)
 * - KEY2 sets SS from SW (clamped to 0..59)
 * - KEY3 sets MM from SW (clamped to 0..59)
 * 
 * - Presents timed arithmetic problems using select() with timeout based on stopwatch remaining time
 */

#include <stdarg.h>
#include <intelfpgaup/KEY.h>
#include <intelfpgaup/LEDR.h>
#include <intelfpgaup/SW.h>

volatile sig_atomic_t stop = 0;
void catchSIGINT(int signum)
{
    (void)signum;
    stop = 1;
}

static long read_stopwatch_hundredths(int *out_mm, int *out_ss, int *out_dd)
{
    char buf[64];
    int fd_r = open("/dev/stopwatch", O_RDONLY);
    if (fd_r < 0)
    {
        fprintf(stderr, "ERROR: open /dev/stopwatch for read failed: %s\n", strerror(errno));
        return -1;
    }
    ssize_t n = read(fd_r, buf, sizeof(buf) - 1);
    close(fd_r);

    if (n <= 0)
    {
        fprintf(stderr, "ERROR: failed to read stopwatch time: %s\n", strerror(errno));
        return -1;
    }
    buf[n] = '\0';

    int mm = 0, ss = 0, dd = 0;
    if (sscanf(buf, "%d:%d:%d", &mm, &ss, &dd) != 3)
    {
        fprintf(stderr, "ERROR: failed to parse stopwatch time '%s'\n", buf);
        return -1;
    }

    if (out_mm)
        *out_mm = mm;
    if (out_ss)
        *out_ss = ss;
    if (out_dd)
        *out_dd = dd;

    long total = ((mm * 60) + ss) * 100 + dd;
    return total;
}

static int write_stopwatch_cmd_fmt(int fd, const char *fmt, ...)
{
    char cmd[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);

    size_t len = strlen(cmd);
    if (len == 0)
    {
        fprintf(stderr, "ERROR: empty command\n");
        return -1;
    }

    if (cmd[len - 1] != '\n')
    {
        if (len + 1 >= sizeof(cmd))
        {
            fprintf(stderr, "ERROR: command too long to append newline\n");
            return -1;
        }
        cmd[len] = '\n';
        cmd[len + 1] = '\0';
        len++;
    }

    ssize_t w = write(fd, cmd, len);
    if (w != (ssize_t)len)
    {
        fprintf(stderr, "ERROR: failed to write %zd/%zu: %s\n", w, len, strerror(errno));
        return -1;
    }
    return 0;
}

static void mirror_switches_to_leds(int sw_val)
{
    LEDR_set(sw_val & 0x3FF);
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
    printf("Part 4 game\n");
    printf(" - Use SW + KEY1..KEY3 to set DD/SS/MM before starting\n");
    printf(" - KEY0 starts the game; then answer math problems in terminal\n");
    printf(" - Correct: stopwatch reset to initial preset and next question starts\n");
    printf(" - Wrong: you can retry until time expires\n");
    printf(" - Press Ctrl+C to quit\n\n");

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

    write_stopwatch_cmd_fmt(fd_stopwatch, "stop");
    write_stopwatch_cmd_fmt(fd_stopwatch, "01:00:00");
    write_stopwatch_cmd_fmt(fd_stopwatch, "disp");

    printf("Game controller ready.\n");
    printf("KEY0=start\n");
    printf("KEY1=DD, KEY2=SS, KEY3=MM from switches\n");
    printf("Ctrl+C to exit.\n");

    struct timespec ts = {.tv_sec = 0, .tv_nsec = 20 * 1000000L};
    int last_keys = 0;
    int last_sw = -1;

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
            if (read_stopwatch_hundredths(&mm, &ss, &dd) < 0)
            {
                printf("Failed to read stopwatch time.\n");
                mm = ss = dd = 0;
            }

            // KEY 0: start game
            if (rising & 0x1)
            {
                write_stopwatch_cmd_fmt(fd_stopwatch, "run");
                printf("KEY0 pressed: starting game\n");
                break;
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

    if (stop)
    {
        printf("Exiting...\n");
        write_stopwatch_cmd_fmt(fd_stopwatch, "nodisp");
        LEDR_close();
        SW_close();
        KEY_close();
        return 0;
    }

    int init_mm = 0, init_ss = 0, init_dd = 0;
    long init_hund = read_stopwatch_hundredths(&init_mm, &init_ss, &init_dd);
    printf("Starting game with preset %02d:%02d:%02d\n", init_mm, init_ss, init_dd);

    srand(time(NULL));

    int correct = 0;
    double total_time = 0.0;

    while (!stop)
    {
        int level = correct / 3;
        int max = 10 + level * 10;
        if (max > 100)
            max = 100;
        int a = rand() % max;
        int b = rand() % max;
        long answer = (long)a + (long)b;
        char prompt[128];
        snprintf(prompt, sizeof(prompt), "%d + %d = ", a, b);

        long remaining = read_stopwatch_hundredths(NULL, NULL, NULL);
        if (remaining <= 0)
        {
            printf("Time already expired. Game over.\n");
            break;
        }

        struct timeval tv;
        tv.tv_sec = remaining / 100;
        tv.tv_usec = (remaining % 100) * 10000;

        printf("%s", prompt);
        fflush(stdout);

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        struct timeval tv_copy = tv;

        int sel = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv_copy);
        if (sel > 0 && FD_ISSET(STDIN_FILENO, &rfds))
        {
            char line[128];
            if (fgets(line, sizeof(line), stdin) == NULL)
            {
                printf("\nInput error. Exiting.\n");
                break;
            }
            long user;
            if (sscanf(line, "%ld", &user) != 1)
            {
                printf("Invalid number. Try again while time remains.\n");
            }
            else
            {
                if (user == answer)
                {
                    long rem_after = read_stopwatch_hundredths(NULL, NULL, NULL);
                    if (rem_after < 0)
                        rem_after = 0;
                    long used = remaining - rem_after;
                    double used_s = (double)used / 100.0;
                    correct++;
                    total_time += used_s;
                    printf("Correct! Time used %.2f s. Total correct: %d\n", used_s, correct);
                    continue;
                }
                else
                {
                    printf("Wrong. Try again: ");
                    fflush(stdout);

                    while (!stop)
                    {
                        long rem2 = read_stopwatch_hundredths(NULL, NULL, NULL);
                        if (rem2 <= 0)
                        {
                            printf("\nTime expired!\n");
                            goto GAME_OVER;
                        }

                        struct timeval tv2;
                        tv2.tv_sec = rem2 / 100;
                        tv2.tv_usec = (rem2 % 100) * 10000;
                        FD_ZERO(&rfds);
                        FD_SET(STDIN_FILENO, &rfds);
                        struct timeval tv2_copy = tv2;
                        int s2 = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv2_copy);
                        if (s2 > 0 && FD_ISSET(STDIN_FILENO, &rfds))
                        {
                            if (fgets(line, sizeof(line), stdin) == NULL)
                            {
                                printf("\nInput error\n");
                                goto GAME_OVER;
                            }
                            if (sscanf(line, "%ld", &user) != 1)
                            {
                                printf("Try again: ");
                                fflush(stdout);
                                continue;
                            }
                            if (user == answer)
                            {
                                long rem_after = read_stopwatch_hundredths(NULL, NULL, NULL);
                                if (rem_after < 0)
                                    rem_after = 0;
                                long used = remaining - rem_after;
                                double used_s = (double)used / 100.0;
                                correct++;
                                total_time += used_s;
                                printf("Correct! Time used %.2f s. Total correct: %d\n", used_s, correct);
                                break;
                            }
                            else
                            {
                                printf("Wrong. Try again: ");
                                fflush(stdout);
                                continue;
                            }
                        }
                        else
                        {
                            printf("\nTime expired!\n");
                            goto GAME_OVER;
                        }
                    }
                    continue;
                }
            }
        }
        else
        {
            printf("\nTime expired!\n");
            break;
        }
    }

GAME_OVER:
    LEDR_set(0);
    write_stopwatch_cmd_fmt(fd_stopwatch, "stop");
    write_stopwatch_cmd_fmt(fd_stopwatch, "nodisp");

    if (correct > 0)
    {
        double avg = total_time / correct;
        printf("Game over. Number of correct answers: %d, avg time: %.2f s\n", correct, avg);
    }
    else
    {
        printf("Game over. Number of correct answers: 0\n");
    }

    LEDR_close();
    SW_close();
    KEY_close();
    return 0;
}
