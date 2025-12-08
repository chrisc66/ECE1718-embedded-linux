#include <stdio.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

#include "../include/address_map_arm.h"

#define PI 3.141592653589793
#define SAMPLE_RATE 8000.0          
#define DURATION_MS 300             

static const double freqs[13] = {
    261.626, 277.183, 293.665, 311.127, 329.628, 349.228,
    369.994, 391.995, 415.305, 440.000, 466.164, 493.883, 523.251
};

int main(void)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd == -1) {
        perror("open /dev/mem failed");
        return 1;
    }

    void *lw_base = mmap(NULL, LW_BRIDGE_SPAN,
                         PROT_READ | PROT_WRITE,
                         MAP_SHARED, fd, LW_BRIDGE_BASE);
    if (lw_base == MAP_FAILED) {
        perror("mmap lw bridge failed");
        close(fd);
        return 1;
    }

    volatile unsigned int *audio_ptr =
        (unsigned int *)((char *)lw_base + AUDIO_BASE);

    printf("Playing tones...\n");

    audio_ptr[0] = 0x4;   // set CW = 1
    audio_ptr[0] = 0x0;   // set CW = 0

    for (int t = 0; t < 13; ++t) {

        double freq  = freqs[t];
        double phase = 0.0;
        double inc   = 2.0 * PI * freq / SAMPLE_RATE;
        int samples  = (int)(SAMPLE_RATE * DURATION_MS / 1000.0);

        for (int i = 0; i < samples; ++i) {


            unsigned int fifospace;
            unsigned int ws_lc, ws_rc;

            do {
                fifospace = audio_ptr[1];

                // 31:24 = WSLC (write space left)
                // 23:16 = WSRC (write space right)
                ws_lc = (fifospace >> 24) & 0xFF;
                ws_rc = (fifospace >> 16) & 0xFF;
            } while (ws_lc == 0 || ws_rc == 0);

            int sample = (int)(sin(phase) * 0x7FFFFFFF*0.01);
            phase += inc;

            audio_ptr[2] = sample;   // Leftdata
            audio_ptr[3] = sample;   // Rightdata
        }
    }

    printf("Done.\n");

    munmap(lw_base, LW_BRIDGE_SPAN);
    close(fd);
    return 0;
}
