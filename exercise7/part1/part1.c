#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <signal.h>

#include "../include/ADXL345.h"
#include "../include/address_map_arm.h"
#include "../include/physical.h"

// graceful exit
static int keep_running = 1;
void handle_sigint(int sig)
{
    keep_running = 0;
}

int main(void)
{
    signal(SIGINT, handle_sigint); // allow Ctrl+C to exit safely

    if (map_mem() < 0)
    {
        printf("ERROR: failed to map memory\n");
        return -1;
    }
    printf("Memory mapped\n");

    // ---- Initialize ----
    Pinmux_Config();
    printf("Pinmux configured\n");

    I2C0_Init();
    printf("I2C initialized\n");

    ADXL345_Init();
    printf("ADXL345 initialized\n");

    // ---- Read device ID ----
    uint8_t id = 0;
    int retry = 0;

    while (1)
    {
        ADXL345_IdRead(&id);

        if (id == 0xE5)
        {
            printf("ADXL345 detected! ID = 0x%02X\n", id);
            break;
        }
        else if (id == 0x19)
        {
            printf("ADXL343 detected! ID = 0x%02X\n", id);
            break;
        }

        retry++;
        printf("Device ID = 0x%02X (invalid), retry %d...\n", id, retry);

        if (retry > 50)
        {
            printf("ERROR: Cannot detect accelerometer after multiple retries.\n");
            return 1;
        }

        usleep(20000);
    }

    if (id == 0xE5)
    {
        printf("ADXL345 detected (0xE5)\n");
    }
    else if (id == 0x19)
    {
        printf("ADXL343 detected (0x19)\n");
    }
    else if (id == 0x1A)
    {
        printf("ADXL341 detected (0x1A)\n");
    }
    else
    {
        printf("ERROR: unknown device ID! Exiting...\n");
        unmap_mem();
        return -1;
    }

    printf("Starting XYZ read (Ctrl+C to stop)...\n");

    // ---- Continuous XYZ Reading ----
    int16_t xyz[3];

    while (keep_running)
    {
        ADXL345_XYZ_Read(xyz);

        printf("X=%6d   Y=%6d   Z=%6d\n",
               xyz[0], xyz[1], xyz[2]);

        usleep(100000); // 100 ms
    }

    printf("Stopping...\n");
    unmap_mem();
    return 0;
}
