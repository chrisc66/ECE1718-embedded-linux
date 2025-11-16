#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <asm/io.h>

#include "../include/address_map_arm.h"
#include "../include/ADXL345.h"

MODULE_LICENSE("GPL");

extern volatile unsigned int *SYSMGR_virtual;
extern volatile unsigned int *I2C0_virtual;

volatile unsigned int *SYSMGR_ptr;
volatile unsigned int *I2C0_ptr;

static int accel_open(struct inode *inode, struct file *filp)
{
    return 0;
}

static int accel_release(struct inode *inode, struct file *filp)
{
    return 0;
}

static ssize_t accel_read(struct file *filp, char *buffer,
                          size_t count, loff_t *ppos)
{
    char msg[64];
    size_t len;
    int16_t xyz[3];
    uint8_t intsrc;
    int R;

    /* Present data only once per open/read stream to allow tools like 'cat' to exit.
     * Subsequent reads after the first will return 0 (EOF semantics). */
    if (*ppos > 0)
        return 0;

    ADXL345_REG_READ(ADXL345_REG_INT_SOURCE, &intsrc);
    R = (intsrc & 0x80) ? 1 : 0;

    /* Read XYZ */
    ADXL345_XYZ_Read(xyz);

    len = snprintf(msg, sizeof(msg), "%d %d %d %d %d\n",
                   R, xyz[0], xyz[1], xyz[2], 4);

    /* Don't send more than 'count' bytes */
    if (len > count)
        len = count;

    if (copy_to_user(buffer, msg, len))
        return -EFAULT;

    *ppos += len; /* mark as read so next read returns 0 */
    return len;
}

/* File operations */
static const struct file_operations accel_fops = {
    .owner = THIS_MODULE,
    .read = accel_read,
    .open = accel_open,
    .release = accel_release,
};

static struct miscdevice accel_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "accel",
    .fops = &accel_fops,
    .mode = 0666,
};

static int __init start_accel(void)
{
    uint8_t devid;

    /* Map physical address */
    I2C0_ptr = ioremap_nocache(I2C0_BASE, I2C0_SPAN);
    SYSMGR_ptr = ioremap_nocache(SYSMGR_BASE, SYSMGR_SPAN);

    if (!I2C0_ptr || !SYSMGR_ptr)
    {
        printk(KERN_ERR "accel: ioremap failed!\n");
        return -ENOMEM;
    }

    SYSMGR_virtual = SYSMGR_ptr;
    I2C0_virtual = I2C0_ptr;

    Pinmux_Config();
    I2C0_Init();

    do
    {
        ADXL345_REG_READ(ADXL345_REG_DEVID, &devid);
    } while (devid != 0xE5);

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
