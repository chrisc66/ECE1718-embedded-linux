#include <stdio.h>
#include <stdlib.h>
#include <linux/input.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <math.h>

#include "../include/address_map_arm.h"
#include "../include/physical.h"

#define SAMPLE_RATE 8000.0
#define PI 3.141592653589793

//this part running as following
//Usage: ./part3 <keyboard device path>
// ls -l /dev/input/by-id/
// ./part3 /dev/input/by-id/usb-Logitech_USB_Receiver-event-kbd

/*
insmod /home/root/Linux_Libraries/drivers/audio.ko
insmod /home/root/Linux_Libraries/drivers/KEY.ko
insmod /home/root/Linux_Libraries/drivers/LEDR.ko
insmod /home/root/Linux_Libraries/drivers/HEX.ko
insmod /home/root/Linux_Libraries/drivers/video.ko
*/

int tone_volume[13] = {0};   
double tone_phase[13] = {0};
double fade_factor[13] = {0.999};  

pthread_mutex_t mutex_tone;

double freqs[13] = {
    261.63, 277.18, 293.66, 311.13,
    329.63, 349.23, 369.99, 392.00,
    415.30, 440.00, 466.16, 493.88,
    523.25
};

// Figure 3 & Linux keycodes
int keycode_to_tone[256];

void init_keymap() {
    for (int i = 0; i < 256; i++)
        keycode_to_tone[i] = -1;

    keycode_to_tone[KEY_Q] = 0;   // C
    keycode_to_tone[KEY_2] = 1;   // C#
    keycode_to_tone[KEY_W] = 2;   // D
    keycode_to_tone[KEY_3] = 3;   // D#
    keycode_to_tone[KEY_E] = 4;   // E
    keycode_to_tone[KEY_R] = 5;   // F
    keycode_to_tone[KEY_5] = 6;   // F#
    keycode_to_tone[KEY_T] = 7;   // G
    keycode_to_tone[KEY_6] = 8;   // G#
    keycode_to_tone[KEY_Y] = 9;   // A
    keycode_to_tone[KEY_7] = 10;  // A#
    keycode_to_tone[KEY_U] = 11;  // B
    keycode_to_tone[KEY_I] = 12;  // High C
}

volatile unsigned int *audio_ptr;


void *audio_thread(void *arg)
{
    double inc[13];
    for (int i = 0; i < 13; i++)
        inc[i] = 2 * PI * freqs[i] / SAMPLE_RATE;

    while (1) {

        unsigned int fifospace = audio_ptr[1];
        unsigned int ws_l = (fifospace >> 24) & 0xFF;
        unsigned int ws_r = (fifospace >> 16) & 0xFF;

        if (ws_l > 0 && ws_r > 0) {

            double mixed = 0;

            pthread_mutex_lock(&mutex_tone);
            for (int i = 0; i < 13; i++) {
                if (tone_volume[i] > 0) {
                    mixed += (tone_volume[i] / 1000.0) * sin(tone_phase[i]);
                    tone_phase[i] += inc[i];
                    tone_volume[i] *= fade_factor[0];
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



int main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: %s <keyboard device path>\n", argv[0]);
        printf("Example: %s /dev/input/by-id/usb-Logitech_USB_Receiver-event-kbd\n", argv[0]);
        return 1;
    }

    
    int fd_kbd = open(argv[1], O_RDONLY | O_NONBLOCK);
    if (fd_kbd == -1) {
        printf("Cannot open keyboard: %s\n", argv[1]);
        return 1;
    }

    init_keymap();
    pthread_mutex_init(&mutex_tone, NULL);

    
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    void *lw = mmap(NULL, LW_BRIDGE_SPAN, PROT_READ|PROT_WRITE,
                    MAP_SHARED, fd, LW_BRIDGE_BASE);
    audio_ptr = (unsigned int *)((char*)lw + AUDIO_BASE);

    
    audio_ptr[0] = 0x4;
    audio_ptr[0] = 0x0;

    pthread_t tid_audio;
    pthread_create(&tid_audio, NULL, audio_thread, NULL);

    printf("Part3 running.\n");
    printf("Press Q,W,E,R,T,Y,U,I,2,3,5,6,7 to play piano keys.\n");
    printf("Ctrl+C to exit.\n");

    struct input_event ev;

    while (1) {
        if (read(fd_kbd, &ev, sizeof(ev)) > 0) {
            if (ev.type == EV_KEY) {
                int tone = keycode_to_tone[ev.code];

                if (tone >= 0) {
                    pthread_mutex_lock(&mutex_tone);

                    if (ev.value == 1)       // key press
                        tone_volume[tone] = 1000;
                    else if (ev.value == 0)  // key release
                        ;  

                    pthread_mutex_unlock(&mutex_tone);
                }
            }
        }
    }

    return 0;
}
