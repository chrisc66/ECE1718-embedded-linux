#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <asm/io.h>
#include <linux/delay.h>

#include "../include/address_map_arm.h"
#include "../include/ADXL345.h"

MODULE_LICENSE("GPL");

extern volatile unsigned int *SYSMGR_virtual;
extern volatile unsigned int *I2C0_virtual;

volatile unsigned int *SYSMGR_ptr;
volatile unsigned int *I2C0_ptr;

static char control_char = 'C';
static int i2c_safe_reg_read(uint8_t addr, uint8_t *val)
{
    int timeout = 0;

    // wait until TX FIFO is available
    while ((*(I2C0_ptr + I2C0_STATUS) & 0x08))
        if (timeout++ > 200000)
            return -1;

    // send register addr
    *(I2C0_ptr + I2C0_DATA_CMD) = addr;

    timeout = 0;
    while ((*(I2C0_ptr + I2C0_STATUS) & 0x08))
        if (timeout++ > 200000)
            return -1;

    // read request
    *(I2C0_ptr + I2C0_DATA_CMD) = (1 << 8);

    timeout = 0;
    while ((*(I2C0_ptr + I2C0_RXFLR) == 0))
        if (timeout++ > 200000)
            return -1;

    *val = (*(I2C0_ptr + I2C0_DATA_CMD)) & 0xFF;
    return 0;
}

static int i2c_safe_xyz_read(int16_t xyz[3])
{
    uint8_t buf[6];
    int i;
    int timeout = 0;

    // write start address
    while ((*(I2C0_ptr + I2C0_STATUS) & 0x08))
        if (timeout++ > 200000)
            return -1;

    *(I2C0_ptr + I2C0_DATA_CMD) = ADXL345_REG_DATAX0;

    // queue read request
    for (i = 0; i < 6; i++)
    {
        timeout = 0;
        while ((*(I2C0_ptr + I2C0_STATUS) & 0x08))
            if (timeout++ > 200000)
                return -1;

        *(I2C0_ptr + I2C0_DATA_CMD) = 0x100;
    }

    // read bytes
    for (i = 0; i < 6; i++)
    {
        timeout = 0;
        while ((*(I2C0_ptr + I2C0_RXFLR) == 0))
            if (timeout++ > 200000)
                return -1;

        buf[i] = (*(I2C0_ptr + I2C0_DATA_CMD)) & 0xFF;
    }

    xyz[0] = (buf[1] << 8) | buf[0];
    xyz[1] = (buf[3] << 8) | buf[2];
    xyz[2] = (buf[5] << 8) | buf[4];
    return 0;
}

static ssize_t accel_read(struct file *filp, char *buffer,
                          size_t count, loff_t *ppos)
{
    char msg[64];
    size_t len;
    uint8_t intsrc;
    int16_t xyz[3];

    if (*ppos > 0)
        return 0;

    ADXL345_REG_READ(ADXL345_REG_INT_SOURCE, &intsrc);
    ADXL345_XYZ_Read(xyz);

    len = snprintf(msg, sizeof(msg), "%d %d %d %d %d\n",
                   (int)intsrc, xyz[0], xyz[1], xyz[2], 31);

    if (len > count)
        len = count;

    if (copy_to_user(buffer, msg, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

static ssize_t accel_write(struct file *filp, const char *buffer,
                           size_t count, loff_t *ppos)
{
    char c;
    if (copy_from_user(&c, buffer, 1))
        return -EFAULT;

    control_char = c;
    printk(KERN_INFO "accel: write control char = %c\n", c);
    return 1;
}

static const struct file_operations accel_fops = {
    .owner = THIS_MODULE,
    .read = accel_read,
    .write = accel_write,
};

static struct miscdevice accel_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "accel",
    .fops = &accel_fops,
    .mode = 0666,
};

static int __init start_accel(void)
{
    uint8_t devid = 0;
    int retries = 0;

    I2C0_ptr = ioremap_nocache(I2C0_BASE, I2C0_SPAN);
    SYSMGR_ptr = ioremap_nocache(SYSMGR_BASE, SYSMGR_SPAN);

    SYSMGR_virtual = SYSMGR_ptr;
    I2C0_virtual = I2C0_ptr;

    Pinmux_Config();
    I2C0_Init();

    printk(KERN_INFO "accel: reading DEVID...\n");

    while (retries < 500000)
    {
        ADXL345_REG_READ(ADXL345_REG_DEVID, &devid);
        if (devid == 0xE5)
            break;
        retries++;
        udelay(5);
    }

    printk(KERN_INFO "accel: DEVID read = 0x%02X after %d tries\n",
           devid, retries);

    if (devid != 0xE5)
        printk(KERN_ERR "accel: WARNING — DEVID never became 0xE5, continuing anyway\n");

    ADXL345_Init();

    misc_register(&accel_device);
    printk(KERN_INFO "accel: module loaded\n");
    return 0;
}

static void __exit stop_accel(void)
{
    misc_deregister(&accel_device);
    iounmap(I2C0_ptr);
    iounmap(SYSMGR_ptr);
    printk(KERN_INFO "accel: module unloaded\n");
}

module_init(start_accel);
module_exit(stop_accel);
