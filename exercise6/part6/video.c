#include <linux/fs.h>         // struct file, struct file_operations
#include <linux/init.h>       // for __init, see code
#include <linux/module.h>     // for module init and exit macros
#include <linux/miscdevice.h> // for misc_device_register and struct miscdev
#include <linux/uaccess.h>    // for copy_to_user, see code
#include <linux/string.h>
#include <asm/io.h> // for mmap
#include "../include/address_map_arm.h"

/**  your part 6 kernel code here  **/

/* video.c - /dev/video character device driver for DE1-SoC VGA
 *
 * Supports:
 *   read  -> returns "XXX YYY" (screen_x screen_y)
 *   write -> "clear"                  : clear the pixel buffer to color 0
 *            "pixel x,y color"        : set pixel (x,y) to color (hex or decimal)
 *            "line x0,y0 x1,y1 color" : draw line from (x0,y0) to (x1,y1) in color
 *            "sync"                   : request buffer swap and wait for S bit clear
 *            "erase"                  : clear character buffer
 *            "text col,row string"    : write string at (col,row) in character buffer
 */

#include <linux/slab.h>
#include <linux/delay.h>

MODULE_LICENSE("UNLICENSED");
MODULE_AUTHOR("Student");
MODULE_DESCRIPTION("VGA video character driver (/dev/video)");

#define PIXEL_CTRL_OFFSET 0x00003020UL      // pixel controller register base offset relative to LW bridge base
#define PIXEL_BUFFER_BASE_PHYS 0xC8000000UL // default front buffer base (FPGA on-chip memory)
#define PIXEL_BUFFER_SIZE 0x00040000UL      // 256 KB; lab suggested use up to 0x3FFFF, allocate 0x40000

#define PIXEL_ROW_STRIDE_BYTES 1024
#define PIXEL_WORDS_PER_ROW (PIXEL_ROW_STRIDE_BYTES / 2) // 512
#define MAX_CMD_LEN 128
#define VIDEO_READ_BYTES 16

#define PIXEL_CTRL_BUFFER_REG_IDX 0 // base + 0x00 -> Buffer register (0xFF203020)
#define PIXEL_CTRL_BACKBUFFER_IDX 1 // base + 0x04 -> Back buffer register (0xFF203024)
#define PIXEL_CTRL_RESOLUTION_IDX 2 // base + 0x08 -> Resolution register (0xFF203028)
#define PIXEL_CTRL_STATUS_IDX 3     // base + 0x0C -> Status register (0xFF20302C)

static void __iomem *lw_virtual = NULL;
static volatile uint32_t __iomem *pixel_ctrl_ptr = NULL;
static void __iomem *pixel_buffer_virt = NULL;
static void __iomem *char_buffer_virt = NULL;
static int screen_x = 320;
static int screen_y = 240;

static void get_screen_specs(volatile uint32_t __iomem *pixel_ctrl);
static void clear_screen(void);
static void plot_pixel(int x, int y, uint16_t color);
static void draw_line(int x0, int y0, int x1, int y1, uint16_t color);
static void clear_text(void);
static void write_text(int row, int col, const char *text);

static ssize_t video_read(struct file *filp, char __user *buf, size_t count, loff_t *ppos)
{
    char out[VIDEO_READ_BYTES];
    int len;

    // prepare resolution string "320 240"
    len = snprintf(out, sizeof(out), "%d %d\n", screen_x, screen_y);
    if (len < 0)
    {
        return -EFAULT;
    }

    if (*ppos != 0)
    {
        // EOF after one read
        return 0;
    }

    if (count < (size_t)len)
    {
        return -EINVAL;
    }

    if (copy_to_user(buf, out, len))
    {
        return -EFAULT;
    }

    *ppos += len;
    return len;
}

static ssize_t video_write(struct file *filp, const char __user *buf, size_t count, loff_t *ppos)
{
    char *kbuf;
    ssize_t ret = count;
    unsigned int color;
    int scanned;

    if (count == 0 || count > MAX_CMD_LEN - 1)
    {
        return -EINVAL;
    }

    kbuf = kmalloc(count + 1, GFP_KERNEL);
    if (!kbuf)
    {
        return -ENOMEM;
    }

    if (copy_from_user(kbuf, buf, count))
    {
        kfree(kbuf);
        return -EFAULT;
    }

    kbuf[count] = '\0';
    strim(kbuf); // trim leading/trailing whitespace

    // clear
    if (strncmp(kbuf, "clear", 5) == 0)
    {
        clear_screen();
    }
    // pixel x,y color
    else if (strncmp(kbuf, "pixel", 5) == 0)
    {
        // Remove leading "pixel" and parse
        char *args = kbuf + 5;
        int x;
        int y;
        while (*args == ' ' || *args == '\t')
        {
            args++;
        }
        scanned = sscanf(args, "%d,%d %x", &x, &y, &color);
        if (scanned == 3)
        {
            if (x >= 0 && x < screen_x && y >= 0 && y < screen_y)
            {
                plot_pixel(x, y, (uint16_t)(color & 0xFFFF));
            }
            else
            {
                pr_warn("video: pixel coordinates out of range (%d,%d)\n", x, y);
            }
        }
        else
        {
            pr_warn("video: bad pixel command format. Use: pixel x,y color\n");
            ret = -EINVAL;
        }
    }
    // line x0,y0 x1,y1 color
    else if (strncmp(kbuf, "line", 4) == 0)
    {
        // Remove leading "line" and parse
        char *args = kbuf + 4;
        int x0;
        int y0;
        int x1;
        int y1;
        while (*args == ' ' || *args == '\t')
        {
            args++;
        }

        scanned = sscanf(args, "%d,%d %d,%d %x", &x0, &y0, &x1, &y1, &color);
        if (scanned == 5)
        {
            draw_line(x0, y0, x1, y1, (uint16_t)(color & 0xFFFF));
        }
        else
        {
            pr_warn("video: bad line command format. Use: line x0,y0 x1,y1 color\n");
            ret = -EINVAL;
        }
    }
    // sync
    else if (strncmp(kbuf, "sync", 4) == 0)
    {
        // Request buffer swap and wait for S bit clear
        // Write 1 to buffer register to request swap
        if (!pixel_ctrl_ptr)
        {
            pr_warn("video: sync called but pixel_ctrl_ptr is NULL\n");
            ret = -EIO;
        }
        else
        {
            iowrite32(1, &pixel_ctrl_ptr[PIXEL_CTRL_BUFFER_REG_IDX]);

            // Poll status register's S bit (assume bit0 indicates swap busy when 1).
            // Wait until it becomes 0 or timeout.
            {
                const int timeout_ms = 500; // total wait up to ~500 ms
                int waited = 0;
                uint32_t status;
                // Busy-wait with short sleeps to avoid hogging CPU
                do
                {
                    status = ioread32(&pixel_ctrl_ptr[PIXEL_CTRL_STATUS_IDX]);
                    if ((status & 0x1) == 0)
                    {
                        break; // S bit cleared
                    }
                    msleep(1);
                    waited++;
                } while (waited < timeout_ms);

                if ((status & 0x1) != 0)
                {
                    pr_warn("video: sync timeout after %d ms, status=0x%08x\n", waited, status);
                    ret = -ETIMEDOUT;
                }
            }
        }
    }
    // erase
    else if (strncmp(kbuf, "erase", 5) == 0)
    {
        clear_text();
    }
    // text x,y msg
    else if (strncmp(kbuf, "text", 4) == 0)
    {
        int x, y;
        int consumed = 0;
        char msg[100];
        int n;
        const char *rest;
        n = sscanf(kbuf + 4, " %d,%d %n", &x, &y, &consumed); // kernel vsscanf supports %n
        if (n >= 2)
        {
            rest = kbuf + 4 + consumed;
            if (*rest)
            {
                strlcpy(msg, rest, sizeof(msg));
                write_text(x, y, msg);
            }
            else
            {
                pr_warn("video: text command received with empty msg\n");
            }
        }
        else
        {
            pr_warn("video: bad text command format (expected: text x,y string)\n");
        }
    }
    else
    {
        pr_warn("video: unknown command '%s'\n", kbuf);
        ret = -EINVAL;
    }

    kfree(kbuf);
    return ret;
}

static int video_open(struct inode *inode, struct file *file)
{
    return 0; // nothing to initialize
}

static int video_release(struct inode *inode, struct file *file)
{
    return 0; // nothing to clean up
}

static const struct file_operations video_fops = {
    .owner = THIS_MODULE,
    .read = video_read,
    .write = video_write,
    .open = video_open,
    .release = video_release,
};

static struct miscdevice video_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "video",
    .fops = &video_fops,
};

static void get_screen_specs(volatile uint32_t __iomem *pixel_ctrl)
{
    uint32_t res;
    if (!pixel_ctrl)
    {
        pr_err("video: get_screen_specs: pixel_ctrl is NULL\n");
        return;
    }

    // Resolution register at index 2 from pixel_ctrl base */
    res = ioread32(&pixel_ctrl[PIXEL_CTRL_RESOLUTION_IDX]);
    screen_x = (int)(res & 0xFFFF);         // lower 16 bits: X
    screen_y = (int)((res >> 16) & 0xFFFF); // upper 16 bits: Y

    // sanity defaults if read looks invalid
    if (screen_x <= 0)
    {
        screen_x = 320;
    }
    if (screen_y <= 0)
    {
        screen_y = 240;
    }

    pr_info("video: screen resolution read from controller: %d x %d\n", screen_x, screen_y);
    return;
}

static void clear_screen(void)
{
    uint16_t __iomem *pix_ptr;
    int row, col;
    uint32_t words_per_row = PIXEL_WORDS_PER_ROW;
    if (!pixel_buffer_virt)
    {
        pr_err("video: clear_screen: pixel_buffer_virt is NULL\n");
        return;
    }

    pix_ptr = (uint16_t __iomem *)pixel_buffer_virt;

    // set entire mapped buffer to color 0
    for (row = 0; row < screen_y; ++row)
    {
        uint16_t __iomem *rowptr = (uint16_t __iomem *)(pix_ptr + (row * words_per_row));
        for (col = 0; col < screen_x; ++col)
        {
            iowrite16(0x0000, &rowptr[col]);
        }
    }

    return;
}

static void plot_pixel(int x, int y, uint16_t color)
{
    uint32_t words_per_row = PIXEL_WORDS_PER_ROW;
    uint16_t __iomem *pix_ptr;
    if (!pixel_buffer_virt)
    {
        pr_err("video: plot_pixel: pixel_buffer_virt is NULL\n");
        return;
    }

    if (x < 0 || x >= screen_x || y < 0 || y >= screen_y)
    {
        pr_warn("video: plot_pixel: coordinates out of range (%d,%d)\n", x, y);
        return;
    }

    pix_ptr = (uint16_t __iomem *)pixel_buffer_virt;
    iowrite16(color, &pix_ptr[(y * words_per_row) + x]); // index = y * words_per_row + x

    return;
}

static void draw_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    int e2;

    for (;;)
    {
        plot_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1)
        {
            break;
        }
        e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }

    return;
}

#define CHAR_COLS 80
#define CHAR_ROWS 60

static void clear_text(void)
{
    if (!char_buffer_virt)
    {
        return;
    }

    uint8_t __iomem *cptr;
    cptr = (uint8_t __iomem *)char_buffer_virt;
    int i;
    for (i = 0; i < CHAR_COLS * CHAR_ROWS; i++)
    {
        iowrite8(0x20, &cptr[i]);
    }

    return;
}

static void write_text(int col, int row, const char *str)
{
    if (!char_buffer_virt)
    {
        return;
    }

    if (col < 0 || row < 0 || col >= CHAR_COLS || row >= CHAR_ROWS)
    {
        return;
    }

    uint8_t __iomem *cptr;
    cptr = (uint8_t __iomem *)char_buffer_virt + (row * CHAR_COLS + col);
    while (*str && col++ < CHAR_COLS)
    {
        iowrite8(*str++, cptr++);
    }

    return;
}

static int __init start_video(void)
{
    int ret;
    pr_info("video: start_video init\n");

    lw_virtual = ioremap_nocache(LW_BRIDGE_BASE, 0x00005000);
    if (!lw_virtual)
    {
        pr_err("video: ioremap_nocache failed for LW bridge\n");
        return -ENOMEM;
    }

    pixel_ctrl_ptr = (volatile uint32_t __iomem *)(lw_virtual + PIXEL_CTRL_OFFSET);
    get_screen_specs(pixel_ctrl_ptr);

    pixel_buffer_virt = ioremap_nocache(PIXEL_BUFFER_BASE_PHYS, PIXEL_BUFFER_SIZE);
    if (!pixel_buffer_virt)
    {
        pr_err("video: ioremap_nocache failed for pixel buffer\n");
        iounmap(lw_virtual);
        return -ENOMEM;
    }

    char_buffer_virt = ioremap_nocache(FPGA_CHAR_BASE, FPGA_CHAR_SPAN);
    if (!char_buffer_virt)
    {
        pr_warn("video: ioremap failed for char buffer\n");
        iounmap(pixel_buffer_virt);
        iounmap(lw_virtual);
        return -ENOMEM;
    }
    else
    {
        int i;
        uint8_t __iomem *cptr = (uint8_t __iomem *)char_buffer_virt;
        for (i = 0; i < (CHAR_COLS * CHAR_ROWS); i++)
        {
            iowrite8(0x20, &cptr[i]); // fill with spaces
        }
    }

    clear_screen();
    ret = misc_register(&video_dev);
    if (ret)
    {
        pr_err("video: misc_register failed\n");
        iounmap(pixel_buffer_virt);
        iounmap(lw_virtual);
        return ret;
    }

    pr_info("video: /dev/%s registered\n", video_dev.name);
    return 0;
}

static void __exit stop_video(void)
{
    pr_info("video: stop_video exit\n");
    misc_deregister(&video_dev);

    if (pixel_buffer_virt)
    {
        iounmap(pixel_buffer_virt);
    }
    if (lw_virtual)
    {
        iounmap(lw_virtual);
    }
    if (char_buffer_virt)
    {
        iounmap(char_buffer_virt);
    }

    pr_info("video: unregistered and unmapped\n");
    return;
}

module_init(start_video);
module_exit(stop_video);
