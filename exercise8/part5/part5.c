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
#include <time.h>

#include "../include/address_map_arm.h"
#include "../include/physical.h"

#define SAMPLE_RATE 8000.0
#define PI 3.141592653589793

int tone_volume[13] = {0};
double tone_phase[13] = {0};
double fade_factor = 0.998;

pthread_mutex_t mutex_tone;

volatile unsigned int *audio_ptr;



int keycode_to_tone[256];


double freqs[13] = {
    261.63, 277.18, 293.66, 311.13,
    329.63, 349.23, 369.99, 392.00,
    415.30, 440.00, 466.16, 493.88,
    523.25
};


typedef struct {
    int tone;       // 0–12
    int pressed;    // 1=press, 0=release
    long time_ms;   
} event_t;

event_t record_buf[5000];
int record_len = 0;
int recording = 0;

long start_time_ms;


long now_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ts.tv_sec * 1000L) + (ts.tv_nsec / 1000000L);
}

int set_processor_affinity(unsigned int core)
{
    cpu_set_t cpuset;
    pthread_t t = pthread_self();

    CPU_ZERO(&cpuset);
    CPU_SET(core, &cpuset);

    return pthread_setaffinity_np(t, sizeof(cpu_set_t), &cpuset);
}


void init_keymap()
{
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
    set_processor_affinity(1);

    double inc[13];
    for (int i = 0; i < 13; i++)
        inc[i] = 2 * PI * freqs[i] / SAMPLE_RATE;

    while (1) {

        unsigned int fifospace = audio_ptr[1];
        unsigned int ws_l = (fifospace >> 24) & 0xFF;
        unsigned int ws_r = (fifospace >> 16) & 0xFF;

        if (ws_l > 0 && ws_r > 0) {

            double mixed = 0.0;

            pthread_mutex_lock(&mutex_tone);
            for (int i = 0; i < 13; i++) {
                if (tone_volume[i] > 1) {
                    mixed += (tone_volume[i] / 1000.0) * sin(tone_phase[i]);
                    tone_phase[i] += inc[i];
                    tone_volume[i] *= fade_factor;
                }
            }
            pthread_mutex_unlock(&mutex_tone);

            int sample = (int)(mixed * 80000000);
            audio_ptr[2] = sample;
            audio_ptr[3] = sample;
        }
    }

    return NULL;
}

// VGA
void *video_thread(void *arg)
{
    set_processor_affinity(0);

    int fd = open("/dev/IntelFPGAUP/video", O_WRONLY);
    if (fd < 0) {
        printf("Cannot open /dev/IntelFPGAUP/video\n");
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



int read_keys(int fd_key)
{
    char buf[8];
    int rd = read(fd_key, buf, sizeof(buf));
    if (rd <= 0) return -1;

    return buf[0] - '0';  
}


int main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: %s <keyboard device>\n", argv[0]);
        return 1;
    }


    int fd_kbd = open(argv[1], O_RDONLY | O_NONBLOCK);
    if (fd_kbd < 0) {
        printf("Cannot open keyboard %s\n", argv[1]);
        return 1;
    }


    int fd_key = open("/dev/IntelFPGAUP/KEY", O_RDONLY | O_NONBLOCK);
    int fd_led = open("/dev/IntelFPGAUP/LEDR", O_WRONLY);
    int fd_hex = open("/dev/IntelFPGAUP/HEX", O_WRONLY);


    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    void *lw = mmap(NULL, LW_BRIDGE_SPAN,
                    PROT_READ | PROT_WRITE,
                    MAP_SHARED, fd, LW_BRIDGE_BASE);

    audio_ptr = (unsigned int *)((char*)lw + AUDIO_BASE);
    audio_ptr[0] = 0x4;
    audio_ptr[0] = 0x0;

    set_processor_affinity(0);
    init_keymap();
    pthread_mutex_init(&mutex_tone, NULL);

    pthread_t tid_audio, tid_video;
    pthread_create(&tid_audio, NULL, audio_thread, NULL);
    pthread_create(&tid_video, NULL, video_thread, NULL);

    printf("Part5 running.\n");
    printf("KEY0 = record, KEY1 = playback\n");

    struct input_event ev;


    while (1) {

        int key = read_keys(fd_key);

        if (key == 1) {  // KEY0
            if (!recording) {
                // start recording
                recording = 1;
                record_len = 0;
                start_time_ms = now_ms();
                write(fd_led, "1\n", 2);
                printf("[REC] Start recording\n");
            } else {
                // stop recording
                recording = 0;
                write(fd_led, "0\n", 2);
                printf("[REC] Stop (%d events)\n", record_len);
            }
            usleep(300000);
        }

        if (key == 2) {  // KEY1 
            if (record_len > 0) {
                printf("[PLAY] Start\n");

                write(fd_led, "2\n", 2);

                long play_start = now_ms();

                for (int i = 0; i < record_len; i++) {

                    
                    while (now_ms() - play_start < record_buf[i].time_ms)
                        usleep(1000);

                    pthread_mutex_lock(&mutex_tone);
                    if (record_buf[i].pressed)
                        tone_volume[record_buf[i].tone] = 1000;
                    else
                        tone_volume[record_buf[i].tone] = 0;
                    pthread_mutex_unlock(&mutex_tone);
                }

                write(fd_led, "0\n", 2);
                printf("[PLAY] Done\n");
            }
            usleep(300000);
        }


        if (read(fd_kbd, &ev, sizeof(ev)) > 0) {
            if (ev.type == EV_KEY) {
                int tone = keycode_to_tone[ev.code];
                if (tone >= 0) {

                    pthread_mutex_lock(&mutex_tone);
                    if (ev.value == 1)
                        tone_volume[tone] = 1000;
                    if (ev.value == 0)
                        tone_volume[tone] = 0;
                    pthread_mutex_unlock(&mutex_tone);

                    if (recording) {
                        long t = now_ms() - start_time_ms;
                        record_buf[record_len++] =
                            (event_t){tone, ev.value == 1, t};
                    }
                }
            }
        }

        usleep(5000);
    }

    return 0;
}
