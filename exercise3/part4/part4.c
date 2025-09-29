#include <stdio.h>
#include <signal.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

/**  your part 4 user code here  **/

// Part IV user program:
// - open /dev/KEY, /dev/SW (read) and /dev/LEDR, /dev/HEX (write)
// - whenever a KEY press is detected, read SW value,
//   write it to LEDR, and add to a running sum shown on HEX (decimal)

volatile sig_atomic_t stop;
void catchSIGINT(int signum)
{
    stop = 1;
}

static int read_hex_from_path(const char *path)
{
    char buf[64];
    int val = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;

    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);

    if (n > 0)
    {
        buf[n] = '\0';
        if (sscanf(buf, "%x", &val) != 1)
            sscanf(buf, "%d", &val); // fallback decimal
    }

    return val;
}

static void write_ledr_fd(int fd, int value)
{
    char out[32];
    // LEDR driver expects hex string (e.g. "3FF")
    snprintf(out, sizeof(out), "%X\n", value & 0x3FF);
    write(fd, out, strlen(out));
}

static void write_hex6_fd(int fd, int value)
{
    char out[32];

    if (value < 0)
        value = 0;

    if (value > 999999)
        value = value % 1000000;

    snprintf(out, sizeof(out), "%06d\n", value);
    write(fd, out, strlen(out));
}

int main(void)
{
    int fd_key = open("/dev/KEY", O_RDONLY);
    int fd_sw = open("/dev/SW", O_RDONLY);
    int fd_led = open("/dev/LEDR", O_WRONLY);
    int fd_hex = open("/dev/HEX", O_WRONLY);

    if (fd_key < 0 || fd_sw < 0 || fd_led < 0 || fd_hex < 0)
    {
        fprintf(stderr, "Error opening device files. Make sure the drivers are loaded.\n");
        if (fd_key >= 0)
            close(fd_key);
        if (fd_sw >= 0)
            close(fd_sw);
        if (fd_led >= 0)
            close(fd_led);
        if (fd_hex >= 0)
            close(fd_hex);
        return 1;
    }

    printf("Press KEY to capture SW -> LEDR, and accumulate on HEX.\n");

    signal(SIGINT, catchSIGINT);

    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 20 * 1000000L; // 20 ms poll interval

    int last_key = 0;
    int i = 0;
    int sum = 0;

    while (!stop)
    {
        int key = read_hex_from_path("/dev/KEY");

        // detect rising edge key press
        if (key != 0 && last_key == 0)
        {
            i++;

            int sw = read_hex_from_path("/dev/SW");

            write_ledr_fd(fd_led, sw);
            sum += sw;
            write_hex6_fd(fd_hex, sum);

            printf("%d, KEY=0x%X(%d) SW=0x%X(%d) sum=%d\n", i, key, key, sw, sw, sum);
            fflush(stdout);
        }

        last_key = key;
        nanosleep(&ts, NULL);
    }

    printf("Exiting...\n");

    write_ledr_fd(fd_led, 0);
    write_hex6_fd(fd_hex, 0);

    close(fd_key);
    close(fd_sw);
    close(fd_led);
    close(fd_hex);

    return 0;
}
