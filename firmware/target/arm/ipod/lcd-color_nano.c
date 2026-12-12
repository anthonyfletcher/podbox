/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Rockbox driver for iPod LCDs
 *
 * Based on code from the ipodlinux project - http://ipodlinux.org/
 * Adapted for Rockbox in November 2005
 *
 * Original file: linux/arch/armnommu/mach-ipod/fb.c
 *
 * Copyright (c) 2003-2005 Bernard Leach (leachbj@bouncycastle.org)
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#include "config.h"
#include "cpu.h"
#include "lcd.h"
#include "kernel.h"
#include "system.h"
#include "hwcompat.h"
#include "backlight-target.h"
#include "backlight.h"
#include "lcd-ipodcolor-swap.h"
#include "lcd-slide.h"
#include "lcd-colour.h"

/* LCD command codes for HD66789R */
#define LCD_CNTL_RAM_ADDR_SET           0x21
#define LCD_CNTL_WRITE_TO_GRAM          0x22
#define LCD_CNTL_HORIZ_RAM_ADDR_POS     0x44
#define LCD_CNTL_VERT_RAM_ADDR_POS      0x45

#if CONFIG_LCD == LCD_IPODCOLOR
/* lcd_type 0 and 2: the panel is portrait, 176 by 220, and refreshes its
   lines one after another, each one of our columns, from our right edge
   leftwards. Register 0x18 sets the order it takes pixels in: ROWS, along
   our rows, where each row crosses the refresh and a changing picture shows
   in diagonal pieces for a frame; or COLUMNS, along the panel's own lines,
   which the refresh then shows whole, the old one or the new. The order and
   its pacing below are RockWheel's (github.com/ssarkisy/RockWheel). */
#define LCD_TYPE0_ENTRY_MODE            0x18
#define LCD_TYPE0_ENTRY_ROWS            0x6
#define LCD_TYPE0_ENTRY_COLUMNS         0x0
#endif

/*** globals ***/
int lcd_type = 1; /* 0,2 = "old" Color/Photo; 1,3 = similar to HD66789R */

static inline void lcd_wait_write(void)
{
    while (LCD2_PORT & LCD2_BUSY_MASK);
}

static void lcd_cmd_data(unsigned cmd, unsigned data)
{
    if ((lcd_type&1) == 0) {  /* 16 bit transfers */
        lcd_wait_write();
        LCD2_PORT = LCD2_CMD_MASK | cmd;
        lcd_wait_write();
        LCD2_PORT = LCD2_CMD_MASK | data;
    } else {
        lcd_wait_write();
        LCD2_PORT = LCD2_CMD_MASK;
        LCD2_PORT = LCD2_CMD_MASK | cmd;
        lcd_wait_write();
        LCD2_PORT = LCD2_DATA_MASK | (data >> 8);
        LCD2_PORT = LCD2_DATA_MASK | (data & 0xff);
    }
}

/*** hardware configuration ***/

#ifdef HAVE_LCD_CONTRAST
void lcd_set_contrast(int val)
{
  /* TODO: Implement lcd_set_contrast() */
  (void)val;
}
#endif

#ifdef HAVE_LCD_INVERT
void lcd_set_invert_display(bool yesno)
{
#ifdef IPOD_NANO    /* this has only been tested on the ipod nano */
    lcd_cmd_data(0x07, 0x73 | (yesno ? 0 : (1<<2)));
#endif
}
#endif

#ifdef HAVE_LCD_FLIP
/* turn the display upside down (call lcd_update() afterwards) */
void lcd_set_flip(bool yesno)
{
  /* TODO: Implement lcd_set_flip() */
  (void)yesno;
}
#endif

/* LCD init */
void lcd_init_device(void)
{  
#if CONFIG_LCD == LCD_IPODCOLOR
    if (IPOD_HW_REVISION == 0x60000) {
        lcd_type = 0;
    } else {
        lcd_type = (GPIOA_INPUT_VAL & 0x2) | ((GPIOA_INPUT_VAL & 0x10) >> 4);
    }
    if ((lcd_type&1) == 0) {
        lcd_cmd_data(0xef, 0x0);
        lcd_cmd_data(0x01, 0x0);
        lcd_cmd_data(0x80, 0x1);
        lcd_cmd_data(0x10, 0xc);
        lcd_cmd_data(0x18, 0x6);
        lcd_cmd_data(0x7e, 0x4);
        lcd_cmd_data(0x7e, 0x5);
        lcd_cmd_data(0x7f, 0x1);
    }
#elif CONFIG_LCD == LCD_IPODNANO
    /* iPodLinux doesn't appear have any LCD init code for the Nano */
#endif
}

#ifdef HAVE_LCD_SHUTDOWN
void lcd_shutdown(void) {
    /* Immediately switch off the backlight to avoid flashing. */
#if defined(IPOD_NANO)
    _backlight_hw_enable(false);
#elif defined(IPOD_COLOR)
    backlight_hw_off();
#endif

    if ((lcd_type&1) == 0) {
        /* lcd_type 0 and 2 */
        lcd_cmd_data(0x00EF, 0x0000);
        lcd_cmd_data(0x0080, 0x0000); udelay(1000);
        lcd_cmd_data(0x0001, 0x0001);
    } else if (lcd_type == 1) {
        /* lcd_type 1 */
        lcd_cmd_data(0x0007, 0x0236); sleep( 40*HZ/1000);
        lcd_cmd_data(0x0007, 0x0226); sleep( 40*HZ/1000);
        lcd_cmd_data(0x0007, 0x0204);
        lcd_cmd_data(0x0010, 0x7574); sleep(200*HZ/1000);
        lcd_cmd_data(0x0010, 0x7504); sleep( 50*HZ/1000);
        lcd_cmd_data(0x0010, 0x0501);
    } else {
        /* lcd_type 3 */
        lcd_cmd_data(0x0007, 0x4016); sleep( 20*HZ/1000);
        lcd_cmd_data(0x0059, 0x0011); sleep( 20*HZ/1000);
        lcd_cmd_data(0x0059, 0x0003); sleep( 20*HZ/1000);
        lcd_cmd_data(0x0059, 0x0002); sleep( 20*HZ/1000);
        lcd_cmd_data(0x0010, 0x6360); sleep(200*HZ/1000);
        lcd_cmd_data(0x0010, 0x6300); sleep( 50*HZ/1000);
        lcd_cmd_data(0x0010, 0x0300);
        lcd_cmd_data(0x0059, 0x0000);
        lcd_cmd_data(0x0007, 0x4004);
        lcd_cmd_data(0x0010, 0x0301);
    }
}
#endif

/* Helper function to set up drawing region and start drawing */
static void lcd_setup_drawing_region(int x, int y, int width, int height)
{
    int y0, x0, y1, x1;
    
    /* calculate the drawing region */
#if CONFIG_LCD == LCD_IPODNANO
    y0 = x;                         /* start horiz */
    y1 = (x + width) - 1;           /* max horiz */
    x0 = y;                         /* start vert */
    x1 = (y + height) - 1;          /* max vert */
#elif CONFIG_LCD == LCD_IPODCOLOR
    y0 = y;                         /* start vert */
    y1 = (y + height) - 1;          /* end vert */
    x1 = (LCD_WIDTH - 1) - x;       /* end horiz */
    x0 = (x1 - width) + 1;          /* start horiz */
#endif

    /* setup the drawing region */
    if ((lcd_type&1) == 0) {
#if CONFIG_LCD == LCD_IPODCOLOR
        /* lcd_update_rect() leaves the panel taking columns */
        lcd_cmd_data(LCD_TYPE0_ENTRY_MODE, LCD_TYPE0_ENTRY_ROWS);
#endif
        /* x0 and x1 need to be swapped until 
         * proper direction setup is added */
        lcd_cmd_data(0x12, y0);      /* start vert */
        lcd_cmd_data(0x13, x1);      /* start horiz */
        lcd_cmd_data(0x15, y1);      /* end vert */
        lcd_cmd_data(0x16, x0);      /* end horiz */
    } else {
        /* max horiz << 8 | start horiz */
        lcd_cmd_data(LCD_CNTL_HORIZ_RAM_ADDR_POS, (y1 << 8) | y0);
        /* max vert << 8 | start vert */
        lcd_cmd_data(LCD_CNTL_VERT_RAM_ADDR_POS, (x1 << 8) | x0);

        /* start vert = max vert */
#if CONFIG_LCD == LCD_IPODCOLOR
        x0 = x1;
#endif

        /* position cursor (set AD0-AD15) */
        /* start vert << 8 | start horiz */
        lcd_cmd_data(LCD_CNTL_RAM_ADDR_SET, ((x0 << 8) | y0));

        /* start drawing */
        lcd_wait_write();
        LCD2_PORT = LCD2_CMD_MASK;
        LCD2_PORT = (LCD2_CMD_MASK|LCD_CNTL_WRITE_TO_GRAM);
    }
}

/* Line write helper function for lcd_yuv_blit. Writes two lines of yuv420. */
extern void lcd_write_yuv420_lines(unsigned char const * const src[3],
                                   const unsigned int lcd_baseadress,
                                   int width,
                                   int stride);

/* Performance function to blit a YUV bitmap directly to the LCD */
void lcd_blit_yuv(unsigned char * const src[3],
                  int src_x, int src_y, int stride,
                  int x, int y, int width, int height)
{
    int z;
    unsigned char const * yuv_src[3];

    width  = (width  + 1) & ~1; /* ensure width is even  */
    height = (height + 1) & ~1; /* ensure height is even */

    lcd_setup_drawing_region(x, y, width, height);

    z = stride * src_y;
    yuv_src[0] = src[0] + z + src_x;
    yuv_src[1] = src[1] + (z >> 2) + (src_x >> 1);
    yuv_src[2] = src[2] + (yuv_src[1] - src[1]);

    while (height > 0) {
        int r, h, pixels_to_write;

        pixels_to_write = (width * height) * 2;
        h = height;

        /* calculate how much we can do in one go */
        if (pixels_to_write > 0x10000) {
            h = ((0x10000/2) / width) & ~1; /* ensure h is even */
            pixels_to_write = (width * h) * 2;
        }
        
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL1;
        LCD2_BLOCK_CONFIG = LCD_BLOCK_CONFIG | (pixels_to_write - 1);
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL2;

        r = h>>1; /* lcd_write_yuv420_lines writes two lines at once */
        do {
            lcd_write_yuv420_lines(yuv_src, LCD2_BASE, width, stride);
            yuv_src[0] += stride << 1;
            yuv_src[1] += stride >> 1;
            yuv_src[2] += stride >> 1;
        } while (--r > 0);
        
        /* transfer of pixels_to_write bytes finished */
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_READY));
        LCD2_BLOCK_CONFIG = 0;
        
        height -= h;
    }
}

#ifdef HAVE_LCD_PHOTO_LAB
bool lcd_lab_raw;
unsigned long lcd_lab_xor[LCD_LAB_TARGETS];

/* lcd_write_line() without the swap */
static void lcd_write_line_raw(int count, unsigned long *src)
{
    do {
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_TXOK)); /* FIFO wait */
        LCD2_BLOCK_DATA = *src++;                     /* output 2 pixels */
        count -= 2;
    } while (count > 0);
}
#endif

/* Helper function writes 'count' consecutive pixels from src to LCD IF */
static void lcd_write_line(int count, unsigned long *src)
{
#ifdef HAVE_LCD_PHOTO_LAB
    if (lcd_lab_raw)
    {
        lcd_write_line_raw(count, src);
        return;
    }
#endif
#ifdef HAVE_LCD_COLOUR_MODE
    unsigned int colour = lcd_colour;
    if (colour)
    {
        do {
            unsigned long p = lcd_panel_pair(lcd_colour_pair(*src++, colour));
            while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_TXOK)); /* FIFO wait */
            LCD2_BLOCK_DATA = p;                          /* output 2 pixels */
            count -= 2;
        } while (count > 0);
        return;
    }
#endif
    do {
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_TXOK)); /* FIFO wait */
        LCD2_BLOCK_DATA = lcd_panel_pair(*src++);     /* output 2 pixels */
        count -= 2;
    } while (count > 0);
}

#ifdef HAVE_LCD_ENABLE
/* Off, the panel is black and takes no updates. Panels of lcd_type 0 and 2
 * go to standby too, by Apple's firmware's sequence (RockWheel found it;
 * Rockbox's FS#10034 gives it for type 2); 1 and 3 have none known and stay
 * powered, which on this panel, readable unlit, would otherwise show the
 * last picture while the iPod sleeps. */
static bool lcd_on = true;

bool lcd_active(void)
{
    return lcd_on;
}

/* Out of standby; the panel keeps the registers lcd_init_device() set */
static void lcd_power_on(void)
{
    if ((lcd_type & 1) == 0)
    {
        lcd_cmd_data(0xef, 0x0);
        lcd_cmd_data(0x01, 0x0);
        lcd_cmd_data(0x80, 0x1); udelay(1000);
        lcd_cmd_data(0x7e, 0x5);
        lcd_cmd_data(0x7f, 0x1);
    }
    lcd_on = true;
}

/* Black over the whole panel, the framebuffer left as it is */
static void lcd_blank(void)
{
    static unsigned long black[LCD_WIDTH/2];

    lcd_setup_drawing_region(0, 0, LCD_WIDTH, LCD_HEIGHT);
    for (int y = 0; y < LCD_HEIGHT; y++)
    {
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL1;
        LCD2_BLOCK_CONFIG = LCD_BLOCK_CONFIG | (LCD_WIDTH * 2 - 1);
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL2;
        lcd_write_line(LCD_WIDTH, black);
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_READY));
        LCD2_BLOCK_CONFIG = 0;
    }
}

void lcd_enable(bool on)
{
    if (on == lcd_on)
        return;
    if (on)
    {
        lcd_power_on();
        lcd_end_hold();
        lcd_update();
        send_event(LCD_EVENT_ACTIVATION, NULL);
    }
    else
    {
        lcd_blank();
        lcd_on = false;
        if ((lcd_type & 1) == 0)
        {
            lcd_cmd_data(0x00EF, 0x0000);
            lcd_cmd_data(0x0080, 0x0000); udelay(1000);
            lcd_cmd_data(0x0001, 0x0001);
        }
    }
}
#endif /* HAVE_LCD_ENABLE */

#if CONFIG_LCD == LCD_IPODCOLOR
static void lcd_update_rect_columns(int x, int y, int width, int height,
    const fb_data *(*column)(int px, int y, int height, int *stride));

/* The frame lcd_slide_rect() is sending, for slide_column() */
static struct
{
    int x, y, height, split, left_x, right_x;
    const fb_data *left, *right;
} slide;

/* A transition's column at px, from row y: each row's pixel from the screen
   its side of the split shows, and the screen's own in a row the pairs take
   in past the rectangle */
static const fb_data *slide_column(int px, int y, int height, int *stride)
{
    static fb_data col[LCD_HEIGHT];
    int i = px - slide.x;

    for (int r = 0; r < height; r++)
    {
        int row = y + r, at = row * LCD_WIDTH;
        col[r] = row < slide.y || row >= slide.y + slide.height
                 ? *FBADDR(px, row)
                 : i < slide.split ? slide.left[at + slide.left_x + i]
                 : slide.right[at + slide.right_x + i - slide.split];
    }
    *stride = 1;
    return col;
}
#endif

bool lcd_slide_rect(int x, int y, int width, int height, int split,
                    const fb_data *left, int left_x,
                    const fb_data *right, int right_x)
{
    /* static: a whole row is too much for the UI thread's stack */
    static fb_data mix[LCD_WIDTH] __attribute__((aligned(4)));
    int x0 = x & ~1, w0 = ((x + width + 1) & ~1) - x0;

    if (width <= 0 || height <= 0)
        return true;
#ifdef HAVE_LCD_ENABLE
    if (!lcd_on)
        return false;
#endif
    if (y + height > LCD_HEIGHT)
        height = LCD_HEIGHT - y;
#if CONFIG_LCD == LCD_IPODCOLOR
    if ((lcd_type & 1) == 0)
    {
        slide.x = x;
        slide.y = y;
        slide.height = height;
        slide.split = split;
        slide.left = left;
        slide.left_x = left_x;
        slide.right = right;
        slide.right_x = right_x;
        lcd_update_rect_columns(x, y, width, height, slide_column);
        return true;
    }
#endif

    lcd_setup_drawing_region(x0, y, w0, height);
    for (int r = y; r < y + height; r++)
    {
        const fb_data *l = left + r * LCD_WIDTH + left_x;
        const fb_data *rt = right + r * LCD_WIDTH + right_x;
        const fb_data *fb = FBADDR(0, r);

        /* An end pixel outside the rectangle, sent to keep the pairs
           aligned, keeps the screen's own. */
        for (int px = x0; px < x0 + w0; px++)
        {
            int i = px - x;
            mix[px] = i < 0 || i >= width ? fb[px]
                    : i < split ? l[i] : rt[i - split];
        }
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL1;
        LCD2_BLOCK_CONFIG = LCD_BLOCK_CONFIG | (w0 * 2 - 1);
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL2;
        lcd_write_line(w0, (unsigned long *)(mix + x0));
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_READY));
        LCD2_BLOCK_CONFIG = 0;
    }
    return true;
}

#if CONFIG_LCD == LCD_IPODCOLOR
/* The rectangle within the screen; false if nothing's left of it */
static bool clip_rect(int *x, int *y, int *width, int *height)
{
    if (*x < 0)
    {
        *width += *x;
        *x = 0;
    }
    if (*y < 0)
    {
        *height += *y;
        *y = 0;
    }
    if (*x + *width > LCD_WIDTH)
        *width = LCD_WIDTH - *x;
    if (*y + *height > LCD_HEIGHT)
        *height = LCD_HEIGHT - *y;
    return *width > 0 && *height > 0;
}

/* Writes 'pairs' pairs of pixels down a column, from 'src', 'stride' apart,
   to LCD IF. Not inlined: its loop stays in registers then */
static NO_INLINE void lcd_write_column(const fb_data *src, int stride,
                                       int pairs)
{
#ifdef HAVE_LCD_COLOUR_MODE
    unsigned int colour = lcd_colour;
#endif
    do {
        unsigned long p = src[0] | ((unsigned long)src[stride] << 16);
        src += 2*stride;
#ifdef HAVE_LCD_COLOUR_MODE
        if (colour)
            p = lcd_colour_pair(p, colour);
#endif
#ifdef HAVE_LCD_PHOTO_LAB
        if (!lcd_lab_raw)
#endif
            p = lcd_panel_pair(p);
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_TXOK)); /* FIFO wait */
        LCD2_BLOCK_DATA = p;                          /* output 2 pixels */
    } while (--pairs);
}

/* The panel's region for a rectangle sent column by column, in the order
   the panel refreshes them */
static void lcd_columns_region(int x, int y, int width, int height)
{
    lcd_cmd_data(LCD_TYPE0_ENTRY_MODE, LCD_TYPE0_ENTRY_COLUMNS);
    lcd_cmd_data(0x12, y);                                 /* start vert */
    lcd_cmd_data(0x13, (LCD_WIDTH - 1) - (x + width - 1)); /* start horiz */
    lcd_cmd_data(0x15, y + height - 1);                    /* end vert */
    lcd_cmd_data(0x16, (LCD_WIDTH - 1) - x);               /* end horiz */
}

/* The panel's frame time. A write that crosses the screen as fast as the
   refresh does never meets it, wherever each starts, so each column gets
   1/LCD_WIDTH of a frame; at 16.0 or 17 ms the two meet now and then, and
   that frame shows the picture cut along a column. */
#define LCD_FRAME_US        16667
/* Paced from this height. A thinner bar isn't: from one step to the next
   only its end changes, so a cut through it can't show */
#define LCD_PACE_HEIGHT     12
/* The LCD bus at the CPU's clock: a pixel in about 26 of its cycles, a
   screen in 12 ms at 80 MHz and 31 at 30 */
#define LCD_BUS_CYCLES_PX   26

/* The framebuffer's column at px, from row y */
static const fb_data *fb_column(int px, int y, int height, int *stride)
{
    (void)height;
    *stride = LCD_WIDTH;
    return FBADDR(px, y);
}

/* lcd_type 0 and 2: the rectangle column by column, in the order the panel
   refreshes them, at the panel's pace, each column from column() */
static void lcd_update_rect_columns(int x, int y, int width, int height,
    const fb_data *(*column)(int px, int y, int height, int *stride))
{
    /* paced where a cut could be seen: not in a bar, nor with the light
       off, unless boosted for a whole screen, as for a button's redraw,
       which may come before the backlight thread lights the screen */
    bool pace = height >= LCD_PACE_HEIGHT;
#if defined(HAVE_BACKLIGHT) && !defined(BOOTLOADER)
    if (pace && !is_backlight_on(true))
        pace = cpu_frequency == CPUFREQ_MAX &&
               width == LCD_WIDTH && height == LCD_HEIGHT;
#endif

    /* the pixels go in pairs down each column */
    height += y & 1;
    y &= ~1;
    height = (height + 1) & ~1;
    if (y + height > LCD_HEIGHT)
        height = LCD_HEIGHT - y;

    /* a column's slot, in 1/16 us */
    const unsigned long step = (LCD_FRAME_US << 4) / LCD_WIDTH;

#if defined(HAVE_ADJUSTABLE_CPU_FREQ) && !defined(BOOTLOADER)
    /* boosted if its columns don't fit their slots at this clock, as a
       whole screen's don't at 30 MHz. Not with interrupts off (a panic's
       screen), nor on the COP, where nothing needs the pace */
    const bool boost = pace && cpu_frequency != CPUFREQ_MAX &&
                       irq_enabled() && CURRENT_CORE == CPU &&
                       (unsigned long)height * (LCD_BUS_CYCLES_PX << 4) >
                       step * (cpu_frequency / 1000000);
    if (boost)
        cpu_boost(true);
#endif

    lcd_columns_region(x, y, width, height);

    /* horiz runs against our x: the rightmost column goes first */
    int px = x + width - 1;
    const int column_bytes = height * sizeof(fb_data);
    unsigned long slot = USEC_TIMER << 4;

    while (width > 0) {
        int c, columns = width;

        /* calculate how much we can do in one go */
        if (columns * column_bytes > 0x10000)
            columns = 0x10000 / column_bytes;

        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL1;
        LCD2_BLOCK_CONFIG = LCD_BLOCK_CONFIG | (columns * column_bytes - 1);
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL2;

        for (c = 0; c < columns; c++, px--) {
            int stride;
            const fb_data *src = column(px, y, height, &stride);
            lcd_write_column(src, stride, height / 2);

            /* to the next column's slot, if there's one */
            slot += step;
            if (pace && (c < columns - 1 || width > columns))
                while ((long)(slot - (USEC_TIMER << 4)) > 0);
        }

        /* transfer of the block finished */
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_READY));
        LCD2_BLOCK_CONFIG = 0;

        width -= columns;
    }

#if defined(HAVE_ADJUSTABLE_CPU_FREQ) && !defined(BOOTLOADER)
    if (boost)
        cpu_boost(false);
#endif
}
#endif /* CONFIG_LCD == LCD_IPODCOLOR */

/* Update a fraction of the display. */
void lcd_update_rect(int x, int y, int width, int height)
{
    unsigned long *addr;

#ifdef HAVE_LCD_ENABLE
    /* Off, lcd_enable() sends the whole screen as it wakes. Anything drawn
       with interrupts off wakes the panel itself, as nothing else will. */
    if (!lcd_on)
    {
        if (irq_enabled())
            return;
        lcd_power_on();
    }
#endif
    if (lcd_hold_rect(x, y, width, height))
        return;
#if CONFIG_LCD == LCD_IPODCOLOR
    if ((lcd_type & 1) == 0)
    {
        if (clip_rect(&x, &y, &width, &height))
            lcd_update_rect_columns(x, y, width, height, fb_column);
        return;
    }
#endif

    /* Ensure both x and width are even to be able to read 32-bit aligned 
     * data from lcd_framebuffer */
    x     =  x & ~1;            /* use the smaller even number */
    width = (width + 1) & ~1;   /* use the bigger even number  */

    lcd_setup_drawing_region(x, y, width, height);

    addr = (unsigned long*)FBADDR(x, y);

    while (height > 0) {
        int r, h, pixels_to_write;

        pixels_to_write = (width * height) * 2;
        h = height;

        /* calculate how much we can do in one go */
        if (pixels_to_write > 0x10000) {
            h = ((0x10000/2) / width) & ~1; /* ensure h is even */
            pixels_to_write = (width * h) * 2;
        }

        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL1;
        LCD2_BLOCK_CONFIG = LCD_BLOCK_CONFIG | (pixels_to_write - 1);
        LCD2_BLOCK_CTRL   = LCD_BLOCK_CTRL2;

        if (LCD_WIDTH == width) {
            /* for each row and column in a single call */
            lcd_write_line(h*width, addr);
            addr += LCD_WIDTH/2*h;
        } else {
            /* for each row */
            for (r = 0; r < h; r++) {
                lcd_write_line(width, addr);
                addr += LCD_WIDTH/2;
            }
        }

        /* transfer of pixels_to_write bytes finished */
        while (!(LCD2_BLOCK_CTRL & LCD2_BLOCK_READY));
        LCD2_BLOCK_CONFIG = 0;

        height -= h;
    }
}

/* Update the display.
   This must be called after all other LCD functions that change the display. */
void lcd_update(void)
{
    lcd_update_rect(0, 0, LCD_WIDTH, LCD_HEIGHT);
}

#ifdef HAVE_LCD_PHOTO_LAB
/* The bridge's control word, at LCD2_BASE */
#define LCD2_CTRL (*(volatile unsigned long *)LCD2_BASE)

static unsigned long lab_base_orig;
static bool lab_base_read;

int lcd_lab_type(void)
{
    return lcd_type;
}

unsigned long lcd_lab_base(void)
{
    if (!lab_base_read)
    {
        lab_base_orig = LCD2_CTRL;
        lab_base_read = true;
    }
    return lab_base_orig;
}

unsigned long lcd_lab_entry(void)
{
    /* 0x6 is lcd_init_device()'s; 0x1030 the HD66789R's reset value */
    return (lcd_type & 1) == 0 ? 0x6 : 0x1030;
}

void lcd_lab_set_raw(bool raw)
{
    lcd_lab_raw = raw;
}

void lcd_lab_set_xor(enum lcd_lab_target target, unsigned long xor)
{
    lcd_lab_xor[target] = xor;
    if (target == LCD_LAB_BASE)
        LCD2_CTRL = lcd_lab_base() ^ xor;
    else if (target == LCD_LAB_ENTRY)
        lcd_cmd_data((lcd_type & 1) == 0 ? 0x18 : 0x03,
                     lcd_lab_entry() ^ xor);
}

void lcd_lab_reset(void)
{
    lcd_lab_raw = false;
    for (int t = 0; t < LCD_LAB_TARGETS; t++)
    {
        /* the entry mode of types 1 and 3 left as it is unless flipped:
           its true value is unknown */
        if (lcd_lab_xor[t] || t != LCD_LAB_ENTRY)
            lcd_lab_set_xor(t, 0);
    }
}
#endif /* HAVE_LCD_PHOTO_LAB */
