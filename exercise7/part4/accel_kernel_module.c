#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <asm/io.h>
#include <linux/types.h>
#include <linux/delay.h>

#include "../include/address_map_arm.h"
#include "../include/ADXL345.h"

MODULE_LICENSE("GPL");

extern volatile unsigned int *SYSMGR_virtual;
extern volatile unsigned int *I2C0_virtual;

static volatile unsigned int *SYSMGR_ptr;
static volatile unsigned int *I2C0_ptr;

static ssize_t accel_read(struct file *filp, char __user *buffer,
                          size_t count, loff_t *ppos)
{
    char msg[64];
    int16_t xyz[3];
    uint8_t intsrc;
    size_t len;

    if (*ppos > 0)
        return 0;

    ADXL345_REG_READ(ADXL345_REG_INT_SOURCE, &intsrc);
    ADXL345_XYZ_Read(xyz);

    len = snprintf(msg, sizeof(msg), "%u %d %d %d %d\n",
                   intsrc, xyz[0], xyz[1], xyz[2], 31);

    if (len > count)
        len = count;

    if (copy_to_user(buffer, msg, len))
        return -EFAULT;

    *ppos += len;
    return len;
}

static ssize_t accel_write(struct file *filp, const char __user *buffer,
                           size_t count, loff_t *ppos)
{
    char c;

    if (copy_from_user(&c, buffer, 1))
        return -EFAULT;

    printk(KERN_INFO "accel(part4): write %c\n", c);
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
    uint8_t id = 0;
    int retry = 0;

    I2C0_ptr = ioremap_nocache(I2C0_BASE, I2C0_SPAN);
    SYSMGR_ptr = ioremap_nocache(SYSMGR_BASE, SYSMGR_SPAN);

    I2C0_virtual = I2C0_ptr;
    SYSMGR_virtual = SYSMGR_ptr;

    Pinmux_Config();
    I2C0_Init();

    while (1)
    {
        ADXL345_IdRead(&id);

        if (id == 0xE5)
        {
            printk(KERN_INFO "ADXL345 detected (0xE5)\n");
            break;
        }
        else if (id == 0x19)
        {
            printk(KERN_INFO "ADXL343 detected (0x19)\n");
            break;
        }

        retry++;
        printk(KERN_INFO "Invalid ID = 0x%02X, retry %d...\n", id, retry);

        if (retry > 50)
        {
            printk(KERN_ERR "ERROR: cannot detect accelerometer.\n");
            return -ENODEV;
        }

        msleep(20);
    }

    ADXL345_Init();

    // TAP CONFIG
    ADXL345_REG_WRITE(0x1D, 0x10); // threshold
    ADXL345_REG_WRITE(0x21, 0x0A); // duration
    ADXL345_REG_WRITE(0x22, 0x50); // latent
    ADXL345_REG_WRITE(0x23, 0x78); // window
    ADXL345_REG_WRITE(0x2A, 0x07); // tap axes
    ADXL345_REG_WRITE(0x2E, 0x60); // enable tap + double tap

    {
        uint8_t throwaway;
        ADXL345_REG_READ(0x30, &throwaway);
    }

    if (misc_register(&accel_device))
        return -EBUSY;

    printk(KERN_INFO "accel(part4): module loaded\n");
    return 0;
}

static void __exit stop_accel(void)
{
    misc_deregister(&accel_device);
    iounmap(I2C0_ptr);
    iounmap(SYSMGR_ptr);
    printk(KERN_INFO "accel(part4): module unloaded\n");
}

module_init(start_accel);
module_exit(stop_accel);
