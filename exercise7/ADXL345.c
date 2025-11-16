#ifdef KERNEL
#include <linux/types.h>
#include <linux/delay.h>   
#else
#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#endif

#include "ADXL345.h"
#include "address_map_arm.h"

#ifndef KERNEL
#include "physical.h"
#endif


#define ADXL345_I2C_ADDR 0x53     // 7-bit address

volatile unsigned int * SYSMGR_virtual;
volatile unsigned int * I2C0_virtual;

#ifndef KERNEL
int fd = -1;
#endif


#ifndef KERNEL
int map_mem() {
    if ((fd = open_physical(fd)) == -1)
        return -1;

    SYSMGR_virtual = map_physical(fd, SYSMGR_BASE, SYSMGR_SPAN);
    if (SYSMGR_virtual == NULL) return -1;

    I2C0_virtual = map_physical(fd, I2C0_BASE, I2C0_SPAN);
    if (I2C0_virtual == NULL) return -1;

    return 0;
}

void unmap_mem() {
    unmap_physical((void*)SYSMGR_virtual, SYSMGR_SPAN);
    unmap_physical((void*)I2C0_virtual, I2C0_SPAN);
    close_physical(fd);
}
#endif


void Pinmux_Config() {
    *(SYSMGR_virtual + SYSMGR_I2C0USEFPGA) = 0;   
    *(SYSMGR_virtual + SYSMGR_GENERALIO7) = 1;    
    *(SYSMGR_virtual + SYSMGR_GENERALIO8) = 1;    

}


void I2C0_Init() {
    *(I2C0_virtual + I2C0_ENABLE) = 0;

    *(I2C0_virtual + I2C0_CON) =
        (1 << 0) |   
        (1 << 5);    

    *(I2C0_virtual + I2C0_TAR) = ADXL345_I2C_ADDR;

    *(I2C0_virtual + I2C0_ENABLE) = 1;

    #ifdef KERNEL
    udelay(1000);   
#else
    usleep(1000);   
#endif

}


void ADXL345_REG_WRITE(uint8_t addr, uint8_t data) {

    while (*(I2C0_virtual + I2C0_STATUS) & 0x08);    // TX FIFO full
    *(I2C0_virtual + I2C0_DATA_CMD) = addr;

    while (*(I2C0_virtual + I2C0_STATUS) & 0x08);
    *(I2C0_virtual + I2C0_DATA_CMD) = data;
}


void ADXL345_REG_READ(uint8_t address, uint8_t *value)
{
    
    while (*(I2C0_virtual + I2C0_STATUS) & 0x08);
    *(I2C0_virtual + I2C0_DATA_CMD) = address;
    while (*(I2C0_virtual + I2C0_STATUS) & 0x08);
    *(I2C0_virtual + I2C0_DATA_CMD) = (1 << 8);  
    while (*(I2C0_virtual + I2C0_RXFLR) == 0);

    *value = (*(I2C0_virtual + I2C0_DATA_CMD)) & 0xFF;
}


void ADXL345_REG_MULTI_READ(uint8_t addr, uint8_t values[], uint8_t len) {
    int i;

    while (*(I2C0_virtual + I2C0_STATUS) & 0x08);
    *(I2C0_virtual + I2C0_DATA_CMD) = addr;

    for (i = 0; i < len; i++) {
        while (*(I2C0_virtual + I2C0_STATUS) & 0x08);
        *(I2C0_virtual + I2C0_DATA_CMD) = 0x100;
    }

    for (i = 0; i < len; i++) {
        while (*(I2C0_virtual + I2C0_RXFLR) == 0);
        values[i] = (*(I2C0_virtual + I2C0_DATA_CMD) & 0xFF);
    }
}


void ADXL345_Init() {
    ADXL345_REG_WRITE(ADXL345_REG_POWER_CTL,  0x08);
    ADXL345_REG_WRITE(ADXL345_REG_DATA_FORMAT, 0x0B);
    ADXL345_REG_WRITE(ADXL345_REG_BW_RATE,     0x0A);
}


void ADXL345_XYZ_Read(int16_t szData16[3])
{
    uint8_t buf[6];
    ADXL345_REG_MULTI_READ(ADXL345_REG_DATAX0, buf, 6);

    szData16[0] = (buf[1] << 8) | buf[0];
    szData16[1] = (buf[3] << 8) | buf[2];
    szData16[2] = (buf[5] << 8) | buf[4];
}


void ADXL345_IdRead(uint8_t *pId)
{
    ADXL345_REG_READ(ADXL345_REG_DEVID, pId);
}
