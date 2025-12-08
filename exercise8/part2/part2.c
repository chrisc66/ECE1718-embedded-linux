#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

#include "../include/address_map_arm.h"

#define PI 3.141592653589793
#define SAMPLE_RATE 8000.0     // same with part1
#define DURATION_SEC 1.0       // 1 second

static const double freqs[13] = {
    261.63, // 0: C
    277.18, // 1: C#
    293.66, // 2: D
    311.13, // 3: D#
    329.63, // 4: E
    349.23, // 5: F
    369.99, // 6: F#
    392.00, // 7: G
    415.30, // 8: G#
    440.00, // 9: A
    466.16, // 10: A#
    493.88, // 11: B
    523.25  // 12: high C
};

int main(int argc, char *argv[])
{
    if (argc != 2) {
        printf("Usage: %s <13-bit string of 0/1>\n", argv[0]);
        printf("Example: %s 1000100100000  (plays C, E, G)\n", argv[0]);
        return 1;
    }

    char *pattern = argv[1];
    if (strlen(pattern) != 13) {
        printf("Error: pattern must be exactly 13 characters long.\n");
        return 1;
    }

    int active[13] = {0};
    int active_count = 0;

    for (int i = 0; i < 13; i++) {
        if (pattern[i] == '1') {
            active[i] = 1;
            active_count++;
        } else if (pattern[i] == '0') {
            active[i] = 0;
        } else {
            printf("Error: pattern may only contain '0' and '1'.\n");
            return 1;
        }
    }

    if (active_count == 0) {
        printf("No notes selected (all zeros). Nothing to play.\n");
        return 0;
    }


    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd == -1) {
        perror("open /dev/mem failed");
        return 1;
    }

    void *lw_base = mmap(NULL, LW_BRIDGE_SPAN,
                         PROT_READ | PROT_WRITE,
                         MAP_SHARED, fd, LW_BRIDGE_BASE);
    if (lw_base == MAP_FAILED) {
        perror("mmap failed");
        close(fd);
        return 1;
    }

    volatile unsigned int *audio_ptr =
        (unsigned int *)((char *)lw_base + AUDIO_BASE);

    printf("Playing chord for 1 second...\n");

  
    audio_ptr[0] = 0x4;
    audio_ptr[0] = 0x0;

    
    double phase[13] = {0.0};
    double inc[13];
    for (int i = 0; i < 13; i++) {
        inc[i] = 2.0 * PI * freqs[i] / SAMPLE_RATE;
    }

    int total_samples = (int)(SAMPLE_RATE * DURATION_SEC);

    for (int n = 0; n < total_samples; n++) {

        
        unsigned int fifospace;
        unsigned int ws_lc, ws_rc;
        do {
            fifospace = audio_ptr[1];
            ws_lc = (fifospace >> 24) & 0xFF;   // WSLC
            ws_rc = (fifospace >> 16) & 0xFF;   // WSRC
        } while (ws_lc == 0 || ws_rc == 0);


        double mixed = 0.0;
        for (int i = 0; i < 13; i++) {
            if (active[i]) {
                mixed += sin(phase[i]);
                phase[i] += inc[i];
                if (phase[i] > 2.0 * PI)
                    phase[i] -= 2.0 * PI;
            }
        }

        double scale = 80000000.0 / active_count;
        int sample = (int)(mixed * scale);

        audio_ptr[2] = sample;  // Left
        audio_ptr[3] = sample;  // Right
    }

    printf("Done.\n");

    munmap(lw_base, LW_BRIDGE_SPAN);
    close(fd);
    return 0;
}
