#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <signal.h>

#include "../include/address_map_arm.h"
#include "../include/physical.h"

static volatile int stop = 0;
void handle_sigint(int sig)
{
    (void)sig;
    stop = 1;
}

int main()
{
    int fd;
    void *lw_virtual_base;

    if ((fd = open("/dev/mem", (O_RDWR | O_SYNC))) == -1)
    {
        perror("ERROR opening /dev/mem");
        return -1;
    }

    lw_virtual_base = mmap(NULL, LW_BRIDGE_SPAN,
                           PROT_READ | PROT_WRITE,
                           MAP_SHARED, fd, LW_BRIDGE_BASE);

    if (lw_virtual_base == MAP_FAILED)
    {
        perror("ERROR mapping LW bridge");
        close(fd);
        return -1;
    }

    volatile uint32_t *ADC_ptr = (uint32_t *)(lw_virtual_base + ADC_BASE);

    signal(SIGINT, handle_sigint);

    printf("Part1 running... Reading ADC CH0\n");

    while (!stop)
    {
        ADC_ptr[0] = 0;
        uint32_t value = ADC_ptr[0] & 0xFFF;

        printf("ADC CH0 = %u\n", value);

        usleep(200000);
    }

    munmap(lw_virtual_base, LW_BRIDGE_SPAN);
    close(fd);
    return 0;
}
