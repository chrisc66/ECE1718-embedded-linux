#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <asm/io.h>
#include "../include/address_map_arm.h"
#include "../include/interrupt_ID.h"

/** timer.c
 * Lab 2 Part 2
 * Kernel module realtime clock on DE1-SoC Timer0 interrupt
 * - displays time MM:SS:DD on HEX5..HEX0
 * - services the IRQ to increment time (hundredths), update HEX displays
 * - prints time to kernel log and terminal if KEY1 is pressed (polled inside ISR)
 */

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("Lab2 Part2 - Timer0 realtime clock (MM:SS:DD) on HEX + terminal");

static void __iomem *LW_virtual = NULL;
static void __iomem *timer_base = NULL;
static void __iomem *hex0_base = NULL; // HEX3..HEX0
static void __iomem *hex1_base = NULL; // HEX5..HEX4
static void __iomem *key_base = NULL;  // KEYs

static const u8 seven_seg_table[16] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
    0x7F, 0x67, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

static int minutes = 0;
static int seconds = 0;
static int hund = 0;

static bool key1_state = false;
static u8 key1_debounce = 0;

#define TIMER_COUNTER_VALUE 1000000u
#define KEY_DEBOUNCE_TICKS 3

static void update_hex_display(void)
{
    u8 patt[6];
    patt[0] = seven_seg_table[hund % 10];
    patt[1] = seven_seg_table[(hund / 10) % 10];
    patt[2] = seven_seg_table[seconds % 10];
    patt[3] = seven_seg_table[(seconds / 10) % 10];
    patt[4] = seven_seg_table[minutes % 10];
    patt[5] = seven_seg_table[(minutes / 10) % 10];

    iowrite32(patt[0] | (patt[1] << 8) | (patt[2] << 16) | (patt[3] << 24), hex0_base);
    iowrite32(patt[4] | (patt[5] << 8), hex1_base);
}

static irqreturn_t timer_isr(int irq, void *dev_id)
{
    u32 keyv;

    iowrite32(0x0, timer_base + 0x0);

    hund++;
    if (hund >= 100)
    {
        hund = 0;
        seconds++;
        if (seconds >= 60)
        {
            seconds = 0;
            minutes++;
            if (minutes >= 60)
                minutes = 0;
        }
    }

    update_hex_display();

    // Only print if KEY1 is pressed (debounced rising edge)
    if (key_base)
    {
        bool raw_pressed;

        keyv = ioread32(key_base) & 0xF;
        raw_pressed = (keyv & 0x2) ? true : false;

        if (raw_pressed != key1_state)
        {
            if (++key1_debounce >= KEY_DEBOUNCE_TICKS)
            {
                key1_state = raw_pressed;
                key1_debounce = 0;

                if (key1_state)
                {
                    printk(KERN_ALERT "TIME %02d:%02d:%02d\n", minutes, seconds, hund);
                }
            }
        }
        else
        {
            key1_debounce = 0;
        }
    }

    return IRQ_HANDLED;
}

static int __init timer_init(void)
{
    int ret;

    LW_virtual = ioremap_nocache(LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (!LW_virtual)
    {
        pr_err("timer: ioremap failed\n");
        return -ENOMEM;
    }

    timer_base = LW_virtual + TIMER0_BASE;
    hex0_base = LW_virtual + HEX3_HEX0_BASE;
    hex1_base = LW_virtual + HEX5_HEX4_BASE;
    key_base = LW_virtual + KEY_BASE;

    // load start value into counter
    iowrite32(TIMER_COUNTER_VALUE & 0xFFFF, timer_base + 0x8);
    iowrite32((TIMER_COUNTER_VALUE >> 16) & 0xFFFF, timer_base + 0xC);
    // start: START=1, CONT=1, ITO=1
    iowrite32(0x7, timer_base + 0x4);

    minutes = seconds = hund = 0;
    update_hex_display();

    ret = request_irq(TIMER0_IRQ, timer_isr,
                      IRQF_SHARED, "timer0_irq_handler",
                      (void *)timer_isr);
    if (ret)
    {
        pr_err("timer: request_irq failed (%d)\n", ret);
        iowrite32(0x0, timer_base + 0x4);
        iounmap(LW_virtual);
        return ret;
    }

    pr_info("timer: loaded, IRQ %d active\n", TIMER0_IRQ);
    return 0;
}

static void __exit timer_exit(void)
{
    if (timer_base)
        iowrite32(0x0, timer_base + 0x4);

    free_irq(TIMER0_IRQ, (void *)timer_isr);

    if (hex0_base)
        iowrite32(0x0, hex0_base);
    if (hex1_base)
        iowrite32(0x0, hex1_base);

    if (LW_virtual)
        iounmap(LW_virtual);

    pr_info("timer: unloaded\n");
}

module_init(timer_init);
module_exit(timer_exit);
