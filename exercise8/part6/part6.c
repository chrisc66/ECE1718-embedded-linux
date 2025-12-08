#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <linux/input.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sched.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "../include/address_map_arm.h"
#include "../include/physical.h"

#define SAMPLE_RATE 8000.0
#define PI 3.141592653589793
#define MAX_EVENTS 5000


static int    tone_volume[13] = {0};
static double tone_phase[13]  = {0.0};
static double fade_factor     = 0.9995;   

static pthread_mutex_t mutex_tone;
static int keycode_to_tone[256];

static const double freqs[13] = {
    261.63, 277.18, 293.66, 311.13, 329.63,
    349.23, 369.99, 392.00, 415.30, 440.00,
    466.16, 493.88, 523.25
};


struct RecEvt {
    long long t_cs;   
    int       tone;   
    int       press;  
};

static struct RecEvt rec[MAX_EVENTS];
static int   rec_cnt    = 0;
static int   recording  = 0;
static int   playing    = 0;
static long long rec_start_cs = 0;

static int fd_audio = -1;
static int fd_key   = -1;
static int fd_led   = -1;
static int fd_hex   = -1;
static int fd_video = -1;

static int set_aff(int core)
{
    cpu_set_t c;
    CPU_ZERO(&c);
    CPU_SET(core, &c);
    return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &c);
}

static long long now_cs(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 100 + ts.tv_nsec / 10000000;
}


static void init_keymap(void)
{
    for (int i = 0; i < 256; ++i)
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


static inline void audio_cmd_line(const char *s)
{
    write(fd_audio, s, strlen(s));
}

void *audio_thread(void *arg)
{
    set_aff(1);

    double inc[13];
    for (int i = 0; i < 13; ++i)
        inc[i] = 2.0 * PI * freqs[i] / SAMPLE_RATE;

    
    write(fd_audio, "init\n", 5);
    write(fd_audio, "rate 8000\n", 10);

    char buf[64];

    while (1) {
        double mix = 0.0;

        pthread_mutex_lock(&mutex_tone);

        for (int i = 0; i < 13; ++i) {
            if (tone_volume[i] > 1) {
                double amp = tone_volume[i] / 3000.0;
                mix += amp * sin(tone_phase[i]);
                tone_phase[i] += inc[i];
                tone_volume[i] = (int)(tone_volume[i] * fade_factor);
            }
        }

        pthread_mutex_unlock(&mutex_tone);

        if (mix > 1.0) mix = 1.0;
        if (mix < -1.0) mix = -1.0;

        int s = (int)(mix * 50000000.0);


        write(fd_audio, "waitw\n", 6);

        int len = snprintf(buf, sizeof(buf), "left %d\n", s);
        write(fd_audio, buf, len);

        len = snprintf(buf, sizeof(buf), "right %d\n", s);
        write(fd_audio, buf, len);
    }

    return NULL;
}


void *video_thread(void *arg)
{
    set_aff(0);

    const int width = 320;
    const int height = 240;

    char cmd[128];

    while (1) {
        write(fd_video, "clear\n", 6);

        pthread_mutex_lock(&mutex_tone);

        int prev_y = -1;

        for (int x = 0; x < width; x++) {

            double t = (double)x / (width*50);
            double sum = 0;

            for (int i = 0; i < 13; i++){
                if (tone_volume[i] > 1){
                    sum += (tone_volume[i] / 1000.0) *
                           sin(tone_phase[i] + 2 * PI * freqs[i] * t);
                }
            }

            int y = (int)(sum * 20 + height / 2);

            if (y < 0) y = 0;
            if (y >= height) y = height - 1;

            if (prev_y >= 0) {
                
                snprintf(cmd, sizeof(cmd),
                         "line %d,%d %d,%d FFFF\n",
                         x-1, prev_y, x, y);
                write(fd_video, cmd, strlen(cmd));
            }

            prev_y = y;
        }

        pthread_mutex_unlock(&mutex_tone);

        write(fd_video, "sync\n", 5);

        usleep(16000); 
    }

    return NULL;
}

static void hex_print(long long cs)
{
    if (fd_hex < 0) return;
    int h = (int)(cs / 100);  
    if (h < 0) h = 0;
    if (h > 999999) h = 999999;

    char buf[32];
    int len = snprintf(buf, sizeof(buf), "%06d\n", h);
    write(fd_hex, buf, len);
}


static void play_recording(void)
{
    if (rec_cnt <= 0) return;

    playing = 1;
    if (fd_led >= 0) write(fd_led, "2\n", 2);

    long long start = now_cs();
    int idx = 0;

    while (idx < rec_cnt) {
        long long t = now_cs() - start;
        hex_print(t);

        while (idx < rec_cnt && rec[idx].t_cs <= t) {
            pthread_mutex_lock(&mutex_tone);
            if (rec[idx].press) {
                tone_volume[rec[idx].tone] = 3000;
                tone_phase[rec[idx].tone] = 0.0;
            }
            pthread_mutex_unlock(&mutex_tone);
            ++idx;
        }

        usleep(1000);   
    }

    playing = 0;
    if (fd_led >= 0) write(fd_led, "0\n", 2);
}


int main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: %s <keyboard event device>\n", argv[0]);
        return 1;
    }

    int fd_kbd = open(argv[1], O_RDONLY | O_NONBLOCK);
    if (fd_kbd < 0) {
        perror("open keyboard");
        return 1;
    }

    fd_audio = open("/dev/IntelFPGAUP/audio", O_RDWR);
    if (fd_audio < 0) {
        perror("open audio");
        return 1;
    }
    fd_key   = open("/dev/IntelFPGAUP/KEY",  O_RDONLY | O_NONBLOCK);
    fd_led   = open("/dev/IntelFPGAUP/LEDR", O_RDWR);
    fd_hex   = open("/dev/IntelFPGAUP/HEX",  O_RDWR);
    fd_video = open("/dev/IntelFPGAUP/video", O_RDWR);
    if (fd_video < 0) {
        perror("open video");
        return 1;
    }

    init_keymap();
    pthread_mutex_init(&mutex_tone, NULL);

    pthread_t tid_audio, tid_video;
    pthread_create(&tid_audio, NULL, audio_thread, NULL);
    pthread_create(&tid_video, NULL, video_thread, NULL);

    printf("Part6 running.\n");
    printf("PC keyboard plays notes; KEY0: record on/off, KEY1: playback.\n");

    struct input_event ev;
    long long last_cs = now_cs();

    while (1) {
    
        ssize_t n = read(fd_kbd, &ev, sizeof(ev));
        if (n == (ssize_t)sizeof(ev)) {
            if (ev.type == EV_KEY && ev.value == 1) {   
                int t = keycode_to_tone[ev.code];
                if (t >= 0) {
                    pthread_mutex_lock(&mutex_tone);
                    tone_volume[t] = 3000;
                    tone_phase[t] = 0.0;
                    pthread_mutex_unlock(&mutex_tone);

                    if (recording && rec_cnt < MAX_EVENTS) {
                        long long tc = now_cs() - rec_start_cs;
                        rec[rec_cnt].t_cs  = tc;
                        rec[rec_cnt].tone  = t;
                        rec[rec_cnt].press = 1;
                        ++rec_cnt;
                    }
                }
            }
        }


        if (fd_key >= 0) {
            char kb[8];
            int rn = read(fd_key, kb, sizeof(kb));
            if (rn > 0) {
                char key_char = kb[0];
                if (key_char == '1') {   // KEY0
                    if (!recording && !playing) {
                        recording = 1;
                        rec_cnt = 0;
                        rec_start_cs = now_cs();
                        if (fd_led >= 0) write(fd_led, "1\n", 2);
                    } else if (recording) {
                        recording = 0;
                        if (fd_led >= 0) write(fd_led, "0\n", 2);
                    }
                } else if (key_char == '2') {  // KEY1
                    if (!recording && !playing && rec_cnt > 0) {
                        play_recording();
                    }
                }
            }
        }

       
        long long cs = now_cs();
        if (recording && cs - last_cs >= 10) {  
            hex_print(cs - rec_start_cs);
            last_cs = cs;
        }

        usleep(2000);  
    }

    return 0;
}
