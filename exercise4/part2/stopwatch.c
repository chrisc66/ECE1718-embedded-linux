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

/**  your part 2 kernel code here  **/

/*
 * stopwatch.c  -- Lab 4 Part 2
 *
 * - /dev/stopwatch misc character device
 * - open/read/release/write supported
 * - counts down from 59:59:99 at 100 Hz using TIMER0 interrupt (10 ms tick)
 * - write commands supported:
 *     "stop"        -> pause countdown
 *     "run"         -> resume countdown (won't restart at 00:00:00)
 *     "MM:SS:DD"    -> set time (clamped)
 *     "disp"        -> enable HEX display
 *     "nodisp"      -> disable HEX display (clear HEX)
 */

#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Lab4 Part 2, read-write stopwatch");

#define TIMER_COUNT_10MS 1000000u

static const u8 seg7[16] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
    0x7F, 0x67, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

static void __iomem *lw_base = NULL;
static void __iomem *timer_base = NULL;
static void __iomem *hex_lo = NULL; /* HEX3..HEX0 */
static void __iomem *hex_hi = NULL; /* HEX5..HEX4 */

static spinlock_t time_lock;

static int mm = 59;
static int ss = 59;
static int dd = 99;
static int running = 1;
static int disp_enabled = 1;

static irqreturn_t timer0_isr(int irq, void *dev_id);

static void write_hex_from_state_locked(void)
{
    u8 p[6];

    p[0] = seg7[dd % 10];
    p[1] = seg7[(dd / 10) % 10];
    p[2] = seg7[ss % 10];
    p[3] = seg7[(ss / 10) % 10];
    p[4] = seg7[mm % 10];
    p[5] = seg7[(mm / 10) % 10];

    iowrite32((p[0]) | (p[1] << 8) | (p[2] << 16) | (p[3] << 24), hex_lo);
    iowrite32((p[4]) | (p[5] << 8), hex_hi);
}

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
            if (mm == 0 && ss == 0 && dd == 0)
                running = 0;
        }
    }

    if (disp_enabled)
    {
        write_hex_from_state_locked();
    }

    spin_unlock(&time_lock);

    return IRQ_HANDLED;
}

static int parse_time_string(const char *s, int *out_mm, int *out_ss, int *out_dd)
{
    int a = 0, b = 0, c = 0;
    if (sscanf(s, "%d:%d:%d", &a, &b, &c) == 3)
    {
        if (a < 0)
            a = 0;
        if (b < 0)
            b = 0;
        if (c < 0)
            c = 0;
        if (a > 99)
            a = 99;
        if (b > 59)
            b = 59;
        if (c > 99)
            c = 99;
        *out_mm = a;
        *out_ss = b;
        *out_dd = c;
        return 0;
    }
    return -EINVAL;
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

static ssize_t stopwatch_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    char *kbuf;
    ssize_t ret = count;
    size_t n;
    if (count == 0)
        return 0;
    if (count > 64)
        count = 64;

    kbuf = kzalloc(count + 1, GFP_KERNEL);
    if (!kbuf)
        return -ENOMEM;

    if (copy_from_user(kbuf, buf, count))
    {
        kfree(kbuf);
        return -EFAULT;
    }

    // trim trailing newline/CR/space
    n = strlen(kbuf);
    while (n > 0 && (kbuf[n - 1] == '\n' || kbuf[n - 1] == '\r' || kbuf[n - 1] == ' ' || kbuf[n - 1] == '\t'))
    {
        kbuf[n - 1] = '\0';
        n--;
    }

    if (strcmp(kbuf, "stop") == 0)
    {
        spin_lock(&time_lock);
        running = 0;
        spin_unlock(&time_lock);
    }
    else if (strcmp(kbuf, "run") == 0)
    {
        spin_lock(&time_lock);
        // only resume if time not zero
        if (!(mm == 0 && ss == 0 && dd == 0))
            running = 1;
        spin_unlock(&time_lock);
    }
    else if (strcmp(kbuf, "disp") == 0)
    {
        spin_lock(&time_lock);
        disp_enabled = 1;
        write_hex_from_state_locked();
        spin_unlock(&time_lock);
    }
    else if (strcmp(kbuf, "nodisp") == 0)
    {
        spin_lock(&time_lock);
        disp_enabled = 0;
        // clear HEX registers
        iowrite32(0x0, hex_lo);
        iowrite32(0x0, hex_hi);
        spin_unlock(&time_lock);
    }
    else
    {
        int a, b, c;
        if (parse_time_string(kbuf, &a, &b, &c) == 0)
        {
            spin_lock(&time_lock);
            mm = a;
            ss = b;
            dd = c;

            if (disp_enabled)
                write_hex_from_state_locked();
            spin_unlock(&time_lock);
        }
        else
        {
            ret = -EINVAL;
        }
    }

    kfree(kbuf);
    return ret;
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
    .write = stopwatch_write,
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
    hex_lo = lw_base + HEX3_HEX0_BASE;
    hex_hi = lw_base + HEX5_HEX4_BASE;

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
    
    // clear HEXs initially
    iowrite32(0x0, hex_lo);
    iowrite32(0x0, hex_hi);
    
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

    // clear HEXs
    if (hex_lo)
        iowrite32(0x0, hex_lo);
    if (hex_hi)
        iowrite32(0x0, hex_hi);

    if (lw_base)
    {
        iounmap(lw_base);
        lw_base = NULL;
    }

    pr_info("stopwatch: module unloaded\n");
}

module_init(stopwatch_init);
module_exit(stopwatch_exit);
