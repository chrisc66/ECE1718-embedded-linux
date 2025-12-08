#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>

#include "../include/address_map_arm.h"
#include "../include/interrupt_ID.h"

static void __iomem *lw_base = NULL;
static volatile unsigned int *SW_ptr = NULL;
static volatile unsigned int *LEDR_ptr = NULL;
static volatile unsigned int *HEX3_0_ptr = NULL;
static volatile unsigned int *JP1_ptr = NULL;    // JP1 data/direction
static volatile unsigned int *TIMER0_ptr = NULL; // interval timer

#define TIMER_STATUS 0  // base + 0x0
#define TIMER_CONTROL 1 // base + 0x4
#define TIMER_PERIODL 2 // base + 0x8
#define TIMER_PERIODH 3 // base + 0xC
#define JP1_DATA 0      // base + 0x0
#define JP1_DIR 1       // base + 0x4

static int current_freq = 10; // 10 ~ 160

static unsigned int jp1_d0_level = 0;

static const unsigned char seg7_code[10] =
    {
        0x3F,
        0x06,
        0x5B,
        0x4F,
        0x66,
        0x6D,
        0x7D,
        0x07,
        0x7F,
        0x6F};

static void display_freq_on_hex(int freq)
{
    int d0, d1, d2;
    unsigned int hex_value;

    if (freq < 0)
        freq = 0;
    if (freq > 999)
        freq = 999;

    d0 = freq % 10;
    d1 = (freq / 10) % 10;
    d2 = (freq / 100) % 10;

    hex_value = 0x00 << 24;
    hex_value |= seg7_code[d2] << 16;
    hex_value |= seg7_code[d1] << 8;
    hex_value |= seg7_code[d0];

    *HEX3_0_ptr = hex_value;
}

static void update_from_switches(void)
{
    unsigned int sw_raw = *SW_ptr & 0x3FF;     // SW9..0
    unsigned int sw_sel = (sw_raw >> 6) & 0xF; // SW9..6
    int freq;

    freq = 10 + sw_sel * 10;

    current_freq = freq;
    *LEDR_ptr = sw_raw;

    display_freq_on_hex(freq);
}

static void set_timer_frequency(int freq)
{
    unsigned int period;

    if (freq <= 0)
        freq = 10;
    if (freq > 160)
        freq = 160;

    period = 50000000 / (2 * freq);

    TIMER0_ptr[TIMER_PERIODL] = period & 0xFFFF;
    TIMER0_ptr[TIMER_PERIODH] = period >> 16;
    TIMER0_ptr[TIMER_STATUS] = 0;
    TIMER0_ptr[TIMER_CONTROL] = 0x7;
}

static irqreturn_t timer0_ISR(int irq, void *dev_id)
{
    unsigned int sw_raw, sw_sel;
    int new_freq;

    TIMER0_ptr[TIMER_STATUS] = 0;

    jp1_d0_level ^= 0x1;
    JP1_ptr[JP1_DATA] = (JP1_ptr[JP1_DATA] & ~0x1) | (jp1_d0_level & 0x1);

    sw_raw = *SW_ptr & 0x3FF;
    sw_sel = (sw_raw >> 6) & 0xF;
    new_freq = 10 + sw_sel * 10;

    if (new_freq != current_freq)
    {
        current_freq = new_freq;
        *LEDR_ptr = sw_raw;
        display_freq_on_hex(new_freq);
        set_timer_frequency(new_freq);
    }

    return IRQ_HANDLED;
}

static int __init signal_gen_init(void)
{
    int ret;

    printk(KERN_INFO "Lab9 Part2: signal_generator module loaded.\n");

    lw_base = ioremap_nocache(LW_BRIDGE_BASE, LW_BRIDGE_SPAN);
    if (!lw_base)
    {
        printk(KERN_ERR "signal_generator: ioremap_nocache failed.\n");
        return -ENOMEM;
    }

    SW_ptr = (unsigned int *)(lw_base + SW_BASE);
    LEDR_ptr = (unsigned int *)(lw_base + LEDR_BASE);
    HEX3_0_ptr = (unsigned int *)(lw_base + HEX3_HEX0_BASE);
    JP1_ptr = (unsigned int *)(lw_base + GPIO0_BASE);
    TIMER0_ptr = (unsigned int *)(lw_base + TIMER0_BASE);

    JP1_ptr[JP1_DIR] = (JP1_ptr[JP1_DIR] & ~0x1) | 0x1;
    JP1_ptr[JP1_DATA] &= ~0x1;
    jp1_d0_level = 0;

    update_from_switches();
    set_timer_frequency(current_freq);

    ret = request_irq(TIMER0_IRQ, timer0_ISR, 0,
                      "lab9_signal_generator", NULL);
    if (ret)
    {
        printk(KERN_ERR "signal_generator: request_irq failed (%d)\n", ret);
        TIMER0_ptr[TIMER_CONTROL] = 0;
        iounmap(lw_base);
        return ret;
    }

    return 0;
}

static void __exit signal_gen_exit(void)
{
    if (TIMER0_ptr)
    {
        TIMER0_ptr[TIMER_CONTROL] = 0;
        TIMER0_ptr[TIMER_STATUS] = 0;
    }

    if (JP1_ptr)
    {
        JP1_ptr[JP1_DATA] &= ~0x1;
    }
    if (LEDR_ptr)
    {
        *LEDR_ptr = 0;
    }
    if (HEX3_0_ptr)
    {
        *HEX3_0_ptr = 0;
    }

    free_irq(TIMER0_IRQ, NULL);

    if (lw_base)
        iounmap(lw_base);

    printk(KERN_INFO "Lab9 Part2: signal_generator module removed.\n");
}

MODULE_LICENSE("GPL");
MODULE_AUTHOR("ECE1718 Lab9");
MODULE_DESCRIPTION("Square wave generator on JP1 D0 using FPGA Timer0");

module_init(signal_gen_init);
module_exit(signal_gen_exit);
