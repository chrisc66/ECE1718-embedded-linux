#include <linux/fs.h>         // struct file, struct file_operations
#include <linux/init.h>       // for __init, see code
#include <linux/module.h>     // for module init and exit macros
#include <linux/miscdevice.h> // for misc_device_register and struct miscdev
#include <linux/uaccess.h>    // for copy_to_user, see code
#include <asm/io.h>           // for mmap
#include "../include/address_map_arm_vm.h"

/**  your part 2 kernel code here  **/

// Part II: two misc devices /dev/KEY and /dev/SW (read-only)
// - KEY returns edge-capture (hex ASCII), and clears the bits on read
// - SW returns the 10-bit slider value (hex ASCII)

// KEY register offsets
#define PIO_IRQ_MASK 0x8
#define PIO_EDGE 0xC

static void __iomem *lw;
static void __iomem *key_port;
static void __iomem *sw_port;

static int dev_open(struct inode *inode, struct file *file)
{
    return 0;
}

static int dev_release(struct inode *inode, struct file *file)
{
    return 0;
}

static ssize_t key_read(struct file *filp, char __user *buffer,
                        size_t length, loff_t *offset)
{
    char msg[8];
    u32 edge = ioread32(key_port + PIO_EDGE) & 0xF;
    size_t n;

    // clear any captured edges so user sees new presses next read
    if (edge)
        iowrite32(edge, key_port + PIO_EDGE);

    n = scnprintf(msg, sizeof(msg), "%X\n", edge);

    if (*offset >= n)
        return 0;

    if (length < n)
        n = length;

    if (copy_to_user(buffer, msg, n))
        return -EFAULT;

    *offset = n;
    return n;
}

static ssize_t sw_read(struct file *filp, char __user *buffer,
                       size_t length, loff_t *offset)
{
    char msg[8];
    u32 v = ioread32(sw_port) & 0x3FF;
    size_t n = scnprintf(msg, sizeof(msg), "%X\n", v);

    if (*offset >= n)
        return 0;

    if (length < n)
        n = length;

    if (copy_to_user(buffer, msg, n))
        return -EFAULT;

    *offset = n;
    return n;
}

static const struct file_operations key_fops = {
    .owner = THIS_MODULE,
    .open = dev_open,
    .release = dev_release,
    .read = key_read,
};

static const struct file_operations sw_fops = {
    .owner = THIS_MODULE,
    .open = dev_open,
    .release = dev_release,
    .read = sw_read,
};

static struct miscdevice key_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "KEY",
    .fops = &key_fops,
    .mode = 0444,
};

static struct miscdevice sw_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "SW",
    .fops = &sw_fops,
    .mode = 0444,
};

static int __init init_drivers(void)
{
    int err;

    lw = ioremap_nocache(LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (!lw)
        return -ENOMEM;

    key_port = lw + KEY_BASE;
    sw_port = lw + SW_BASE;

    // enable KEY edge-capture interrupts so EDGE register collects presses
    iowrite32(0xF, key_port + PIO_IRQ_MASK);
    // clear any stale edges
    iowrite32(0xF, key_port + PIO_EDGE);

    err = misc_register(&key_dev);
    if (err)
    {
        pr_err("/dev/KEY register failed\n");
        goto fail;
    }

    err = misc_register(&sw_dev);
    if (err)
    {
        pr_err("/dev/SW register failed\n");
        goto fail2;
    }

    pr_info("KEY_SW: /dev/KEY and /dev/SW ready\n");
    return 0;

fail2:
    misc_deregister(&key_dev);
fail:
    iounmap(lw);
    return err;
}

static void __exit exit_drivers(void)
{
    misc_deregister(&sw_dev);
    misc_deregister(&key_dev);

    if (lw)
        iounmap(lw);

    pr_info("KEY_SW: removed\n");
}

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Lab3 Part II: KEY and SW misc drivers");
module_init(init_drivers);
module_exit(exit_drivers);
