#include <linux/fs.h>         // struct file, struct file_operations
#include <linux/init.h>       // for __init, see code
#include <linux/module.h>     // for module init and exit macros
#include <linux/miscdevice.h> // for misc_device_register and struct miscdev
#include <linux/uaccess.h>    // for copy_to_user, see code
#include <asm/io.h>           // for mmap
#include "../include/address_map_arm_vm.h"

/**  your part 3 kernel code here  **/

// Part III: /dev/LEDR and /dev/HEX (write-only)
// - echo a hex value (e.g., "3FF") > /dev/LEDR updates the 10 LEDs
// - echo a 6-digit decimal string (e.g., "012345") > /dev/HEX shows 0..9 on HEX5..HEX0

static void __iomem *lw;
static void __iomem *ledr_port;
static void __iomem *hex_lo;
static void __iomem *hex_hi;

// 7-seg patterns for 0..9 only
static const u8 seg[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66,
    0x6D, 0x7D, 0x07, 0x7F, 0x67};

static int dev_open(struct inode *inode, struct file *file)
{
    return 0;
}
static int dev_release(struct inode *inode, struct file *file)
{
    return 0;
}

static ssize_t ledr_write(struct file *filp, const char __user *buffer,
                          size_t length, loff_t *offset)
{
    char buf[8] = {0};
    unsigned long val;

    if (length >= sizeof(buf))
        length = sizeof(buf) - 1;
    if (copy_from_user(buf, buffer, length))
        return -EFAULT;

    if (kstrtoul(buf, 16, &val))
        return -EINVAL;

    iowrite32(val & 0x3FF, ledr_port);
    return length;
}

static ssize_t hex_write(struct file *filp, const char __user *buffer,
                         size_t length, loff_t *offset)
{
    char in[16] = {0};
    char d[6] = {'0', '0', '0', '0', '0', '0'};
    int i, j = 0;

    if (length >= sizeof(in))
        length = sizeof(in) - 1;
    if (copy_from_user(in, buffer, length))
        return -EFAULT;

    for (i = 0; i < length && j < 6; ++i)
        if (in[i] >= '0' && in[i] <= '9')
            d[j++] = in[i];

    u8 p[6];
    for (i = 0; i < 6; ++i)
        p[i] = seg[d[i] - '0'];

    // Reversed order: input d[0] -> HEX5 ... d[5] -> HEX0
    iowrite32((p[5]) | (p[4] << 8) | (p[3] << 16) | (p[2] << 24), hex_lo);
    iowrite32((p[1]) | (p[0] << 8), hex_hi);

    return length;
}

static const struct file_operations ledr_fops = {
    .owner = THIS_MODULE,
    .open = dev_open,
    .release = dev_release,
    .write = ledr_write,
};

static const struct file_operations hex_fops = {
    .owner = THIS_MODULE,
    .open = dev_open,
    .release = dev_release,
    .write = hex_write,
};

static struct miscdevice ledr_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "LEDR",
    .fops = &ledr_fops,
    .mode = 0222,
};
static struct miscdevice hex_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "HEX",
    .fops = &hex_fops,
    .mode = 0222,
};

static int __init init_ledr_hex(void)
{
    int err;
    lw = ioremap_nocache(LW_BRIDGE_BASE, LW_BRIDGE_SPAN);

    if (!lw)
        return -ENOMEM;

    ledr_port = lw + LEDR_BASE;
    hex_lo = lw + HEX3_HEX0_BASE;
    hex_hi = lw + HEX5_HEX4_BASE;

    // clear outputs
    iowrite32(0, ledr_port);
    iowrite32(0, hex_lo);
    iowrite32(0, hex_hi);

    err = misc_register(&ledr_dev);
    if (err)
        goto fail;

    err = misc_register(&hex_dev);
    if (err)
    {
        misc_deregister(&ledr_dev);
        goto fail;
    }

    pr_info("LEDR_HEX: /dev/LEDR and /dev/HEX ready\n");
    return 0;

fail:
    iounmap(lw);
    return -EINVAL;
}

static void __exit exit_ledr_hex(void)
{
    if (hex_lo)
    {
        iowrite32(0, hex_lo);
        iowrite32(0, hex_hi);
    }

    if (ledr_port)
        iowrite32(0, ledr_port);

    misc_deregister(&hex_dev);
    misc_deregister(&ledr_dev);

    if (lw)
        iounmap(lw);

    pr_info("LEDR_HEX removed\n");
}

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Lab3 Part III: LEDR + HEX misc drivers");
module_init(init_ledr_hex);
module_exit(exit_ledr_hex);
