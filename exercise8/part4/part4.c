#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <linux/input.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sched.h>
#include <sys/mman.h>
#include <math.h>
#include <string.h>

#include "../include/address_map_arm.h"
#include "../include/physical.h"

#define SAMPLE_RATE 8000.0
#define PI 3.141592653589793


int tone_volume[13] = {0};
double tone_phase[13] = {0};
double fade_factor = 0.9993;


pthread_mutex_t mutex_tone;

volatile unsigned int *audio_ptr;

int keycode_to_tone[256];

double freqs[13] = {
    261.63, 277.18, 293.66, 311.13,
    329.63, 349.23, 369.99, 392.00,
    415.30, 440.00, 466.16, 493.88,
    523.25
};


int set_aff(int core) {
    cpu_set_t c;
    CPU_ZERO(&c);
    CPU_SET(core, &c);
    return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &c);
}


void init_keymap() {
    for (int i = 0; i < 256; i++)
        keycode_to_tone[i] = -1;

    keycode_to_tone[KEY_Q] = 0;
    keycode_to_tone[KEY_2] = 1;
    keycode_to_tone[KEY_W] = 2;
    keycode_to_tone[KEY_3] = 3;
    keycode_to_tone[KEY_E] = 4;
    keycode_to_tone[KEY_R] = 5;
    keycode_to_tone[KEY_5] = 6;
    keycode_to_tone[KEY_T] = 7;
    keycode_to_tone[KEY_6] = 8;
    keycode_to_tone[KEY_Y] = 9;
    keycode_to_tone[KEY_7] = 10;
    keycode_to_tone[KEY_U] = 11;
    keycode_to_tone[KEY_I] = 12;
}

void *audio_thread(void *arg)
{
    set_aff(1);

    double inc[13];
    for (int i = 0; i < 13; i++)
        inc[i] = 2 * PI * freqs[i] / SAMPLE_RATE;

    while (1) {

        unsigned int space = audio_ptr[1];
        unsigned ws_l = (space >> 24) & 0xFF;
        unsigned ws_r = (space >> 16) & 0xFF;

        if (ws_l > 0 && ws_r > 0) {

            double mix = 0.0;

            pthread_mutex_lock(&mutex_tone);
            for (int i = 0; i < 13; i++) {
                if (tone_volume[i] > 1) {
                    mix += (tone_volume[i] / 1000.0) * sin(tone_phase[i]);
                    tone_phase[i] += inc[i];
                    tone_volume[i] *= fade_factor;
                }
            }
            pthread_mutex_unlock(&mutex_tone);

            int sample = (int)(mix * 80000000);

            audio_ptr[2] = sample;
            audio_ptr[3] = sample;
        }
    }
    return NULL;
}


void *video_thread(void *arg)
{
    set_aff(0);

    int fd = open("/dev/IntelFPGAUP/video", O_WRONLY);
    if (fd < 0) {
        printf("Cannot open video device\n");
        return NULL;
    }

    const int width  = 320;
    const int height = 240;

    char cmd[128];

    while (1)
    {
        write(fd, "clear\n", 6);

        pthread_mutex_lock(&mutex_tone);

        int prev_y = -1;

        for (int x = 0; x < width; x++) {

            double t = (double)x / (width * 20);   
            double sum = 0;

            for (int i = 0; i < 13; i++) {
                if (tone_volume[i] > 1) {
                    sum += (tone_volume[i] / 1000.0) *
                           sin(tone_phase[i] + 2 * PI * freqs[i] * t);
                }
            }

            int y = (int)(sum * 60 + height / 2);

            if (y < 0) y = 0;
            if (y >= height) y = height - 1;

            if (prev_y >= 0) {
                snprintf(cmd, sizeof(cmd),
                         "line %d,%d %d,%d FFFF\n",
                         x - 1, prev_y, x, y);
                write(fd, cmd, strlen(cmd));
            }

            prev_y = y;
        }

        pthread_mutex_unlock(&mutex_tone);

        write(fd, "sync\n", 5);

        usleep(16000);
    }

    return NULL;
}


int main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: %s <keyboard>\n", argv[0]);
        return 1;
    }

    int fd_k = open(argv[1], O_RDONLY | O_NONBLOCK);
    if (fd_k < 0) {
        printf("Cannot open keyboard input\n");
        return 1;
    }

    set_aff(0);
    init_keymap();
    pthread_mutex_init(&mutex_tone, NULL);

    int fd_mem = open("/dev/mem", O_RDWR | O_SYNC);
    void *lw = mmap(NULL, LW_BRIDGE_SPAN, PROT_READ | PROT_WRITE,
                    MAP_SHARED, fd_mem, LW_BRIDGE_BASE);

    audio_ptr = (unsigned int*)((char*)lw + AUDIO_BASE);

    audio_ptr[0] = 0x4;
    audio_ptr[0] = 0x0;

    pthread_t ta, tv;
    pthread_create(&ta, NULL, audio_thread, NULL);
    pthread_create(&tv, NULL, video_thread, NULL);

    printf("Part4 running.\n");

    struct input_event ev;

    while (1) {
        if (read(fd_k, &ev, sizeof(ev)) > 0) {
            if (ev.type == EV_KEY && ev.value == 1) {  

                int t = keycode_to_tone[ev.code];
                if (t >= 0) {
                    pthread_mutex_lock(&mutex_tone);
                    tone_volume[t] = 1000;
                    pthread_mutex_unlock(&mutex_tone);
                }
            }
        }
    }

    return 0;
}
