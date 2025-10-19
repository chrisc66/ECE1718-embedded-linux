#include <linux/kernel.h>
#include <linux/interrupt.h>
#include <linux/fs.h>         // struct file, struct file_operations
#include <linux/init.h>       // for __init, see code
#include <linux/module.h>     // for module init and exit macros
#include <linux/miscdevice.h> // for misc_device_register and struct miscdev
#include <linux/uaccess.h>    // for copy_to_user, see code
#include <asm/io.h>           // for mmap

#include "../include/address_map_arm.h"
#include "../include/interrupt_ID.h"

/**  your part 1 kernel code here  **/

/*
 * stopwatch.c  -- Lab 4 Part 1
 *
 * - /dev/stopwatch misc character device
 * - open/read/release supported
 * - counts down from 59:59:99 at 100 Hz using TIMER0 interrupt (10 ms tick)
 * - hidden 'disp' flag present but no HEX output in Part 1
 */

#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Lab4 Part 1, read-only stopwatch");

#define TIMER_COUNT_10MS 1000000u

static void __iomem *lw_base = NULL;
static void __iomem *timer_base = NULL;

static spinlock_t time_lock;
static int mm = 59;
static int ss = 59;
static int dd = 99;
static int running = 1;
static int disp_enabled = 1;

static irqreturn_t timer0_isr(int irq, void *dev_id)
{
    iowrite32(0x0, timer_base + 0x0);
    spin_lock(&time_lock);

    if (running)
    {
        if (mm == 0 && ss == 0 && dd == 0)
        {
            running = 0;
        }
        else
        {
            if (dd == 0)
            {
                dd = 99;
                if (ss == 0)
                {
                    ss = 59;
                    if (mm == 0)
                    {
                        mm = 0;
                        ss = 0;
                        dd = 0;
                        running = 0;
                    }
                    else
                    {
                        mm--;
                    }
                }
                else
                {
                    ss--;
                }
            }
            else
            {
                dd--;
            }
            // Stop at zero
            if (mm == 0 && ss == 0 && dd == 0)
                running = 0;
        }
    }
    spin_unlock(&time_lock);

    return IRQ_HANDLED;
}

static ssize_t stopwatch_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
    char kbuf[16];
    int len;

    if (*ppos > 0)
        return 0; // EOF

    spin_lock(&time_lock);
    len = snprintf(kbuf, sizeof(kbuf), "%02d:%02d:%02d\n", mm, ss, dd);
    spin_unlock(&time_lock);

    if (len <= 0)
        return 0;

    if (len > count)
        return -EINVAL;

    if (copy_to_user(buf, kbuf, len))
        return -EFAULT;

    *ppos = len;
    return len;
}

static int stopwatch_open(struct inode *inode, struct file *file)
{
    try_module_get(THIS_MODULE);
    return 0;
}

static int stopwatch_release(struct inode *inode, struct file *file)
{
    module_put(THIS_MODULE);
    return 0;
}

static const struct file_operations stopwatch_fops = {
    .owner = THIS_MODULE,
    .read = stopwatch_read,
    .open = stopwatch_open,
    .release = stopwatch_release,
};

static struct miscdevice stopwatch_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "stopwatch",
    .fops = &stopwatch_fops,
    .mode = 0666,
};

static int __init stopwatch_init(void)
{
    int ret;

    spin_lock_init(&time_lock);

    lw_base = ioremap_nocache(LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (!lw_base)
    {
        pr_err("stopwatch: ioremap_nocache failed\n");
        return -ENOMEM;
    }

    timer_base = lw_base + TIMER0_BASE;

    // program timer reload
    iowrite32(TIMER_COUNT_10MS & 0xFFFF, timer_base + 0x8);
    iowrite32((TIMER_COUNT_10MS >> 16) & 0xFFFF, timer_base + 0xC);

    // start timer: START=1, CONT=1, ITO=1 -> 0x7
    iowrite32(0x7, timer_base + 0x4);

    // initial stopwatch state: 59:59:99 and running
    spin_lock(&time_lock);
    mm = 59;
    ss = 59;
    dd = 99;
    running = 1;
    disp_enabled = 1; // disabled until 'disp' command
    
    spin_unlock(&time_lock);

    ret = misc_register(&stopwatch_dev);
    if (ret)
    {
        pr_err("stopwatch: misc_register failed (%d)\n", ret);
        iowrite32(0x0, timer_base + 0x4);
        iounmap(lw_base);
        return ret;
    }

    ret = request_irq(TIMER0_IRQ, timer0_isr, IRQF_SHARED, "stopwatch_timer", (void *)timer0_isr);
    if (ret)
    {
        pr_err("stopwatch: request_irq failed (%d)\n", ret);
        misc_deregister(&stopwatch_dev);
        iowrite32(0x0, timer_base + 0x4);
        iounmap(lw_base);
        return ret;
    }

    pr_info("stopwatch: module loaded, /dev/stopwatch ready (Timer0 IRQ %d)\n", TIMER0_IRQ);
    return 0;
}

static void __exit stopwatch_exit(void)
{
    if (timer_base)
        iowrite32(0x0, timer_base + 0x4);

    free_irq(TIMER0_IRQ, (void *)timer0_isr);
    misc_deregister(&stopwatch_dev);

    if (lw_base)
    {
        iounmap(lw_base);
    }

    pr_info("stopwatch: module unloaded\n");
}

module_init(stopwatch_init);
module_exit(stopwatch_exit);
