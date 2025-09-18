#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <asm/io.h>
#include "../include/address_map_arm.h"
#include "../include/interrupt_ID.h"

/** your part 3 kernel code here **/

/*
 * stopwatch.c
 * Lab 2 Part 3
 * Kernel module stopwatch using DE1-SoC Timer0 + KEY interrupts
 *  - Timer0 IRQ (10 ms tick) decrements stopwatch MM:SS:DD when running
 *  - KEY0 toggles running/pause
 *  - KEY1 sets DD from SW (0..99)
 *  - KEY2 sets SS from SW (0..59)
 *  - KEY3 sets MM from SW (0..59)
 */

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Lab2 Part3 - Stopwatch using Timer0 + KEYs");

#define TIMER_TICKS 1000000u

/* Virtual mapping base pointer */
static void __iomem *LW_virtual;

/* Virtual addresses (within LW_virtual) */
static void __iomem *timer_base; /* TIMER0_BASE */
static void __iomem *hex0_base;  /* HEX3_HEX0_BASE */
static void __iomem *hex1_base;  /* HEX5_HEX4_BASE */
static void __iomem *key_base;   /* KEY_BASE */
static void __iomem *sw_base;    /* SW_BASE */

/* stopwatch state (MM:SS:DD) */
static unsigned int mm = 59, ss = 59, dd = 99;
static int running = 1;

/* Protect time state in ISR */
static spinlock_t time_lock;

/* standard 7-seg table (0..F) */
static const u8 seven_seg_table[16] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
    0x7F, 0x67, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

/* write current mm:ss:dd into HEX registers */
static void update_hex_display_locked(void)
{
    u8 patt[6];

    patt[0] = seven_seg_table[dd % 10];
    patt[1] = seven_seg_table[(dd / 10) % 10];
    patt[2] = seven_seg_table[ss % 10];
    patt[3] = seven_seg_table[(ss / 10) % 10];
    patt[4] = seven_seg_table[mm % 10];
    patt[5] = seven_seg_table[(mm / 10) % 10];

    iowrite32(patt[0] | (patt[1] << 8) | (patt[2] << 16) | (patt[3] << 24), hex0_base);
    iowrite32(patt[4] | (patt[5] << 8), hex1_base);
}

// Timer ISR: triggered every 10 ms
static irqreturn_t timer_isr(int irq, void *dev_id)
{
    unsigned long flags;

    // clear timer T0 value
    iowrite32(0x0, timer_base + 0x0);

    spin_lock_irqsave(&time_lock, flags);
    if (running)
    {
        if (!(mm == 0 && ss == 0 && dd == 0))
        {
            if (dd == 0)
            {
                dd = 99;
                if (ss == 0)
                {
                    ss = 59;
                    if (mm > 0)
                        mm--;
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
        }
    }
    update_hex_display_locked();
    spin_unlock_irqrestore(&time_lock, flags);

    return IRQ_HANDLED;
}

// KEYS ISR: handle KEY0..KEY3 presses
static irqreturn_t keys_isr(int irq, void *dev_id)
{
    u32 edge;
    unsigned long flags;

    edge = ioread32(key_base + 0xC) & 0xF;
    if (!edge)
        return IRQ_HANDLED;

    iowrite32(edge, key_base + 0xC);

    // KEY0: pause & resume
    if (edge & 0x1)
    {
        spin_lock_irqsave(&time_lock, flags);
        running = !running;
        spin_unlock_irqrestore(&time_lock, flags);
        printk(KERN_ALERT "stopwatch: KEY0 -> running=%d\n", running);
    }
    // KEY1: set DD
    if (edge & 0x2)
    {
        u32 swv = ioread32(sw_base) & 0x3FF;
        u32 val = (swv > 99) ? 99 : swv;
        spin_lock_irqsave(&time_lock, flags);
        dd = val;
        update_hex_display_locked();
        spin_unlock_irqrestore(&time_lock, flags);
        printk(KERN_ALERT "stopwatch: KEY1 -> DD=%02u (SW=%u)\n", val, swv);
    }
    // KEY2: set SS
    if (edge & 0x4)
    {
        u32 swv = ioread32(sw_base) & 0x3FF;
        u32 val = (swv > 59) ? 59 : swv;
        spin_lock_irqsave(&time_lock, flags);
        ss = val;
        update_hex_display_locked();
        spin_unlock_irqrestore(&time_lock, flags);
        printk(KERN_ALERT "stopwatch: KEY2 -> SS=%02u (SW=%u)\n", val, swv);
    }
    // KEY3: set MM
    if (edge & 0x8)
    {
        u32 swv = ioread32(sw_base) & 0x3FF;
        u32 val = (swv > 59) ? 59 : swv;
        spin_lock_irqsave(&time_lock, flags);
        mm = val;
        update_hex_display_locked();
        spin_unlock_irqrestore(&time_lock, flags);
        printk(KERN_ALERT "stopwatch: KEY3 -> MM=%02u (SW=%u)\n", val, swv);
    }

    return IRQ_HANDLED;
}

static int __init part3_init(void)
{
    int ret;

    printk(KERN_ALERT "stopwatch: loading\n");

    LW_virtual = ioremap_nocache(LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (!LW_virtual)
    {
        printk(KERN_ALERT "stopwatch: ioremap failed\n");
        return -ENOMEM;
    }

    timer_base = LW_virtual + TIMER0_BASE;
    hex0_base = LW_virtual + HEX3_HEX0_BASE;
    hex1_base = LW_virtual + HEX5_HEX4_BASE;
    key_base = LW_virtual + KEY_BASE;
    sw_base = LW_virtual + SW_BASE;

    iowrite32(TIMER_TICKS & 0xFFFF, timer_base + 0x8);
    iowrite32((TIMER_TICKS >> 16) & 0xFFFF, timer_base + 0xC);
    iowrite32(0x7, timer_base + 0x4); // start

    mm = 59;
    ss = 59;
    dd = 99;
    spin_lock_init(&time_lock);
    update_hex_display_locked();

    iowrite32(0xF, key_base + 0xC); // clear
    iowrite32(0xF, key_base + 0x8); // mask

    ret = request_irq(TIMER0_IRQ, timer_isr, IRQF_SHARED,
                      "stopwatch_timer", (void *)timer_isr);
    if (ret)
    {
        printk(KERN_ALERT "stopwatch: request_irq timer failed\n");
        goto fail;
    }

    ret = request_irq(KEY_IRQ, keys_isr, IRQF_SHARED,
                      "stopwatch_keys", (void *)keys_isr);
    if (ret)
    {
        printk(KERN_ALERT "stopwatch: request_irq keys failed\n");
        free_irq(TIMER0_IRQ, (void *)timer_isr);
        goto fail;
    }

    printk(KERN_ALERT "stopwatch: loaded (timer IRQ %d, keys IRQ %d)\n",
           TIMER0_IRQ, KEY_IRQ);
    return 0;

fail:
    if (timer_base)
        iowrite32(0x0, timer_base + 0x4);
    if (LW_virtual)
    {
        iounmap(LW_virtual);
        LW_virtual = NULL;
    }
    return ret;
}

static void __exit part3_exit(void)
{
    printk(KERN_ALERT "stopwatch: unloading\n");

    if (timer_base)
        iowrite32(0x0, timer_base + 0x4);

    free_irq(TIMER0_IRQ, (void *)timer_isr);
    free_irq(KEY_IRQ, (void *)keys_isr);

    if (hex0_base)
        iowrite32(0x0, hex0_base);
    if (hex1_base)
        iowrite32(0x0, hex1_base);
    if (LW_virtual)
    {
        iounmap(LW_virtual);
        LW_virtual = NULL;
    }

    printk(KERN_ALERT "stopwatch: unloaded\n");
}

module_init(part3_init);
module_exit(part3_exit);
