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
#ifdef HAVE_LCD_SHADOW_GREY
#include <string.h>
#include "lcd-shadow-grey.h"
#include "lcd-slide.h"
#endif

/* LCD command codes for HD66753 */

#define R_START_OSC             0x00
#define R_DRV_OUTPUT_CONTROL    0x01
#define R_DRV_WAVEFORM_CONTROL  0x02
#define R_POWER_CONTROL         0x03
#define R_CONTRAST_CONTROL      0x04
#define R_ENTRY_MODE            0x05
#define R_ROTATION              0x06
#define R_DISPLAY_CONTROL       0x07
#define R_CURSOR_CONTROL        0x08
#define R_HORIZONTAL_CURSOR_POS 0x0b
#define R_VERTICAL_CURSOR_POS   0x0c
#define R_1ST_SCR_DRV_POS       0x0d
#define R_2ND_SCR_DRV_POS       0x0e
#define R_RAM_WRITE_MASK        0x10
#define R_RAM_ADDR_SET          0x11
#define R_RAM_DATA              0x12

#ifdef HAVE_BACKLIGHT_INVERSION
/* The backlight makes the LCD appear negative on the 1st/2nd gen */
static bool lcd_inverted = false;
static bool lcd_backlit = false;
#if NUM_CORES > 1
/* invert_display() and the lcd_blit_* functions need to be corelocked */
static struct corelock cl IBSS_ATTR;
#endif
static void invert_display(void);
#endif

#if defined(IPOD_1G2G) || defined(IPOD_3G)
#define POWER_REG_H 0x1120   /* 1/7 Bias, 5x step-up @ clk/8 */
#else
#define POWER_REG_H 0x1200   /* 1/7 Bias, 6x step-up @ clk/32 */
#endif

#define CONTRAST_REG_H 0x400

#if defined(IPOD_1G2G)
#define DEFAULT_CONTRAST 45
#elif defined(IPOD_3G)
#define DEFAULT_CONTRAST 50
#elif defined(IPOD_MINI) || defined(IPOD_MINI2G)
#define DEFAULT_CONTRAST 42
#elif defined(IPOD_4G)
#define DEFAULT_CONTRAST 35
#endif

/* needed for flip */
static int addr_offset;
#if defined(IPOD_MINI) || defined(IPOD_MINI2G)
static int pix_offset;
void lcd_write_data_shifted(const fb_data* p_bytes, int count);
#endif

/* wait for LCD with timeout */
static inline void lcd_wait_write(void)
{
    while (LCD1_CONTROL & LCD1_BUSY_MASK);
}

/* send LCD command */
static void lcd_prepare_cmd(unsigned cmd)
{
    lcd_wait_write();
#ifdef IPOD_MINI2G
    LCD1_CMD = cmd | 0x740000;
#else
    LCD1_CMD = 0;
    lcd_wait_write();
    LCD1_CMD = cmd;
#endif
}

/* send LCD command and data */
static void lcd_cmd_and_data(unsigned cmd, unsigned data)
{
    lcd_wait_write();
#ifdef IPOD_MINI2G
    LCD1_CMD = cmd | 0x740000;
    lcd_wait_write();
    LCD1_CMD = data | 0x760000;
#else
    LCD1_CMD = 0;
    lcd_wait_write();
    LCD1_CMD = cmd;
    lcd_wait_write();
    LCD1_DATA = data >> 8;
    lcd_wait_write();
    LCD1_DATA = data & 0xff;
#endif
}

/* LCD init */
void lcd_init_device(void)
{
#if (NUM_CORES > 1) && defined(HAVE_BACKLIGHT_INVERSION)
    corelock_init(&cl);
#endif
#ifdef IPOD_MINI2G /* serial LCD hookup */
    lcd_wait_write();
    LCD1_CONTROL = 0x01730084; /* fastest setting */
#elif defined(IPOD_1G2G) || defined(IPOD_3G)
    LCD1_CONTROL = (LCD1_CONTROL & 0x0002) | 0x0084; 
                   /* fastest setting, keep backlight bit */
#else
    LCD1_CONTROL = 0x0084; /* fastest setting */
#endif

    lcd_cmd_and_data(R_DRV_WAVEFORM_CONTROL, 0x48);
                     /* C waveform, no EOR, 9 lines inversion */
    lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H | 0xc);
    lcd_cmd_and_data(R_DISPLAY_CONTROL, 0x0019);
    lcd_set_contrast(DEFAULT_CONTRAST);
#ifdef HAVE_BACKLIGHT_INVERSION
    invert_display();
#endif
    lcd_set_flip(false);
    lcd_cmd_and_data(R_ENTRY_MODE, 0x0000);
}

/*** hardware configuration ***/

int lcd_default_contrast(void)
{
    return DEFAULT_CONTRAST;
}

/* Rockbox stores the contrast as 0..63 - we add 64 to it */
void lcd_set_contrast(int val)
{
    if (val < 0) val = 0;
    else if (val > 63) val = 63;

    lcd_cmd_and_data(R_CONTRAST_CONTROL, CONTRAST_REG_H | (val + 64));
}

#ifdef HAVE_BACKLIGHT_INVERSION
static void invert_display(void)
{
    static bool last_invert = false;
    bool new_invert = lcd_inverted ^ lcd_backlit;

    if (new_invert != last_invert)
    {
        int oldlevel = disable_irq_save();
#if NUM_CORES > 1
        corelock_lock(&cl);
        lcd_cmd_and_data(R_DISPLAY_CONTROL, new_invert? 0x0027 : 0x0019);
        corelock_unlock(&cl);
#else
        lcd_cmd_and_data(R_DISPLAY_CONTROL, new_invert? 0x0027 : 0x0019);
#endif
        restore_irq(oldlevel);
        last_invert = new_invert;
    }
}

void lcd_set_invert_display(bool yesno)
{
    lcd_inverted = yesno;
    invert_display();
}

void lcd_set_backlight_inversion(bool yesno)
{
    lcd_backlit = yesno;
    invert_display();
}
#else
void lcd_set_invert_display(bool yesno)
{
    lcd_cmd_and_data(R_DISPLAY_CONTROL, yesno ? 0x0027 : 0x0019);
}
#endif

/* turn the display upside down (call lcd_update() afterwards) */
void lcd_set_flip(bool yesno)
{
#if defined(IPOD_MINI) || defined(IPOD_MINI2G)
    if (yesno) 
    {    /* 168x112, inverse COM order */
        lcd_cmd_and_data(R_DRV_OUTPUT_CONTROL, 0x020d);
        lcd_cmd_and_data(R_1ST_SCR_DRV_POS, 0x8316);    /* 22..131 */
        addr_offset = (22 << 5) | (20 - 4);
        pix_offset = -2;
    }
    else 
    {   /* 168x112,  inverse SEG order */
        lcd_cmd_and_data(R_DRV_OUTPUT_CONTROL, 0x010d);
        lcd_cmd_and_data(R_1ST_SCR_DRV_POS, 0x6d00);    /* 0..109 */
        addr_offset = 20;
        pix_offset = 0;
    }
#else
    if (yesno) 
    {   /* 168x128, inverse SEG & COM order */
        lcd_cmd_and_data(R_DRV_OUTPUT_CONTROL, 0x030f);
        lcd_cmd_and_data(R_1ST_SCR_DRV_POS, 0x8304);    /* 4..131 */
        addr_offset = (4 << 5) | (20 - 1);
    } 
    else 
    {   /* 168x128 */
        lcd_cmd_and_data(R_DRV_OUTPUT_CONTROL, 0x000f);
        lcd_cmd_and_data(R_1ST_SCR_DRV_POS, 0x7f00);    /* 0..127 */
        addr_offset = 20;
    }
#endif
}

#ifdef HAVE_LCD_SHADOW_GREY
/* The panel takes 8-pixel groups. The mini's 138 is not a whole number of
 * them, and flipped its screen starts 2 pixels into a group, so its groups
 * run from -1: SHADOW_U0 is the index of group 0 in the arrays. A group's
 * pixels off the screen are sent white. */
#if defined(IPOD_MINI) || defined(IPOD_MINI2G)
#define SHADOW_PIX_OFFSET pix_offset
#define SHADOW_U0         1
#else
#define SHADOW_PIX_OFFSET 0
#define SHADOW_U0         0
#endif
#define SHADOW_UNITS      ((LCD_WIDTH + 7) / 8 + SHADOW_U0)
#define SHADOW_BYTES      (2 * SHADOW_UNITS)
#define SHADOW_PAD        0xffff

/* The LCD lab's controls: the drive fields that change how the panel looks
 * and how fast it settles. Bias and step-up stay as lcd_init_device() set
 * them -- they set the voltages, and a wrong pair over-drives the glass. */
void lcd_lab_set_contrast(int ct)
{
    lcd_cmd_and_data(R_CONTRAST_CONTROL, CONTRAST_REG_H | (ct & 0x7f));
}

void lcd_lab_set_waveform(bool c_waveform, bool eor, int lines)
{
    lcd_cmd_and_data(R_DRV_WAVEFORM_CONTROL,
                     (c_waveform ? 0x40 : 0) | (eor ? 0x20 : 0)
                     | ((lines - 1) & 0x1f));
}

/* 1..3; 0 would switch the drivers off */
void lcd_lab_set_opamp(int level)
{
    lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H | ((level & 3) << 2));
}

/* Overdrive: a pixel changing to one of the two middle levels is sent at the
 * end it is heading for first, and at its own level od_ticks later, so the
 * slow panel starts moving sooner. 0 is off. sent is what the panel holds,
 * to know which pixels change. */
static int od_ticks;
static unsigned char sent[LCD_HEIGHT][SHADOW_BYTES];

int lcd_lab_set_overdrive(int ticks)
{
    int was = od_ticks;
    od_ticks = ticks;
    return was;
}
#endif

#ifdef HAVE_LCD_ENABLE
static bool lcd_on = true;

bool lcd_active(void)
{
    return lcd_on;
}

/* The panel out of standby, and updates let through. With interrupts off (a
   panic or hang screen) the oscillator's wait spins rather than sleeps. */
static void lcd_power_up(void)
{
    lcd_cmd_and_data(R_START_OSC, 1);                   /* start oscillation */
    if (irq_enabled())
        sleep(HZ/10);
    else
        udelay(1000000/10);
    lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H);     /*clear standby mode */
    lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H | 0xc);
                                                   /* enable opamp & booster */
    lcd_on = true;
}

void lcd_enable(bool on)
{
    if (on == lcd_on)
        return;
    if (on)
    {
        lcd_power_up();
#ifdef HAVE_LCD_SHADOW_GREY
        lcd_end_hold();
#endif
        lcd_update();
        send_event(LCD_EVENT_ACTIVATION, NULL);
    }
    else
    {
        lcd_on = false;
        lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H);
                                               /* switch off opamp & booster */
        lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H | 0x1);
                                                       /* enter standby mode */
    }
}
#endif /* HAVE_LCD_ENABLE */

/*** update functions ***/

/* Helper function. */
void lcd_mono_data(const unsigned char *data, int count);

/* Performance function that works with an external buffer
   note that x, bwidtht and stride are in 8-pixel units! */
void lcd_blit_mono(const unsigned char *data, int bx, int y, int bwidth,
                   int height, int stride)
{
#if (NUM_CORES > 1) && defined(HAVE_BACKLIGHT_INVERSION)
    corelock_lock(&cl);
#endif
    while (height--)
    {
        lcd_cmd_and_data(R_RAM_ADDR_SET, (y++ << 5) + addr_offset - bx);
        lcd_prepare_cmd(R_RAM_DATA);
        lcd_mono_data(data, bwidth);
        data += stride;
    }
#if (NUM_CORES > 1) && defined(HAVE_BACKLIGHT_INVERSION)
    corelock_unlock(&cl);
#endif
}

/* Helper function for lcd_grey_phase_blit(). */
void lcd_grey_data(unsigned char *values, unsigned char *phases, int count);

/* Performance function that works with an external buffer
   note that bx and bwidth are in 8-pixel units! */
void lcd_blit_grey_phase(unsigned char *values, unsigned char *phases,
                         int bx, int y, int bwidth, int height, int stride)
{
#if (NUM_CORES > 1) && defined(HAVE_BACKLIGHT_INVERSION)
    corelock_lock(&cl);
#endif
    while (height--)
    {
        lcd_cmd_and_data(R_RAM_ADDR_SET, (y++ << 5) + addr_offset - bx);
        lcd_prepare_cmd(R_RAM_DATA);
        lcd_grey_data(values, phases, bwidth);
        values += stride;
        phases += stride;
    }
#if (NUM_CORES > 1) && defined(HAVE_BACKLIGHT_INVERSION)
    corelock_unlock(&cl);
#endif
}

#ifdef HAVE_LCD_SHADOW_GREY
/* Sends one panel row of `units` 8-pixel groups, already converted, from
 * pixel 8*ux */
static void lcd_shadow_send_row(const unsigned char *row, int ux, int y,
                                int units)
{
    lcd_cmd_and_data(R_RAM_ADDR_SET, (y << 5) + addr_offset - ux);
    lcd_prepare_cmd(R_RAM_DATA);
    lcd_write_data((const fb_data *)row, units);
}

/* The RGB565 pixels of panel groups ux.. from line, a screen row: the row
 * itself where the groups lie within it, else a copy padded to them */
static const fb_data *lcd_shadow_src(const fb_data *line, int ux, int units)
{
    static fb_data stage[8 * SHADOW_UNITS];
    const int p0 = 8*ux - SHADOW_PIX_OFFSET;

    if (p0 >= 0 && p0 + 8*units <= LCD_WIDTH)
        return line + p0;
    for (int i = 0; i < 8*units; i++)
    {
        int sx = p0 + i;
        stage[i] = sx >= 0 && sx < LCD_WIDTH ? line[sx] : SHADOW_PAD;
    }
    return stage;
}

/* Converts panel groups ux.. of screen row y, from line, its first pixel */
static void lcd_shadow_convert(unsigned char *dst, const fb_data *line,
                               int ux, int y, int units)
{
    lcd_shadow_grey_row(dst, lcd_shadow_src(line, ux, units), 8*ux, y, units);
}

/* Converts and sends one panel row: line is that row's first pixel in an
 * RGB565 screen */
static void lcd_shadow_write_row(const fb_data *line, int ux, int y,
                                 int units)
{
    unsigned char row[SHADOW_BYTES];

    lcd_shadow_convert(row, line, ux, y, units);
    memcpy(&sent[y][2*(ux + SHADOW_U0)], row, 2*units);
    lcd_shadow_send_row(row, ux, y, units);
}

/* row as overdrive first sends it, against was: each pixel bound for a
 * middle level from another taken to the end it moves toward. True when
 * any was. */
static bool lcd_shadow_overshoot(unsigned char *out, const unsigned char *row,
                                 const unsigned char *was, int bytes)
{
    bool any = false;

    for (int i = 0; i < bytes; i++)
    {
        unsigned b = 0;

        for (int s = 6; s >= 0; s -= 2)
        {
            unsigned from = was[i] >> s & 3, to = row[i] >> s & 3;

            if (to != from && to != 0 && to != 3)
            {
                to = to > from ? 3 : 0;
                any = true;
            }
            b = b << 2 | to;
        }
        out[i] = b;
    }
    return any;
}

/* Rows y0..y1 with overdrive: each sent pushed, then those that were pushed
 * sent as they are once the panel has started moving */
static void lcd_shadow_overdrive(void *(*fbaddr)(int x, int y), int ux,
                                 int y0, int y1, int units)
{
    static unsigned char rows[LCD_HEIGHT][SHADOW_BYTES];
    static bool pushed[LCD_HEIGHT];
    unsigned char push[SHADOW_BYTES];
    bool any = false;

    for (int y = y0; y <= y1; y++)
    {
        unsigned char *was = &sent[y][2*(ux + SHADOW_U0)];

        lcd_shadow_convert(rows[y], (const fb_data *)fbaddr(0, y), ux, y,
                           units);
        pushed[y] = lcd_shadow_overshoot(push, rows[y], was, 2*units);
        any |= pushed[y];
        lcd_shadow_send_row(pushed[y] ? push : rows[y], ux, y, units);
        memcpy(was, rows[y], 2*units);
    }
    if (!any)
        return;
    sleep(od_ticks);
    for (int y = y0; y <= y1; y++)
        if (pushed[y])
            lcd_shadow_send_row(rows[y], ux, y, units);
}

bool lcd_slide_rect(int x, int y, int width, int height, int split,
                    const fb_data *left, int left_x,
                    const fb_data *right, int right_x)
{
    static fb_data mix[LCD_WIDTH];
    const int px = x + SHADOW_PIX_OFFSET;
    const int ux = px >> 3, units = ((px + width + 7) >> 3) - ux;

    if (width <= 0 || height <= 0)
        return true;
    if (!lcd_on)
        return false;
    for (int r = y; r < y + height && r < LCD_HEIGHT; r++)
    {
        const fb_data *l = left + r * LCD_WIDTH + left_x;
        const fb_data *rt = right + r * LCD_WIDTH + right_x;
        const fb_data *fb = FBADDR(0, r);

        /* Pixels of the end groups outside the rectangle keep the screen. */
        for (int sx = MAX(8*ux - SHADOW_PIX_OFFSET, 0);
             sx < MIN(8*(ux + units) - SHADOW_PIX_OFFSET, LCD_WIDTH); sx++)
        {
            int i = sx - x;
            mix[sx] = i < 0 || i >= width ? fb[sx]
                    : i < split ? l[i] : rt[i - split];
        }
        lcd_shadow_write_row(mix, ux, r, units);
    }
    return true;
}
#endif /* HAVE_LCD_SHADOW_GREY */

void lcd_update_rect(int x, int y, int width, int height)
{
    int xmax, ymax;

#ifdef HAVE_LCD_ENABLE
    /* In standby, lcd_enable() sends the whole screen as it wakes. Anything
       drawn with interrupts off wakes the panel itself, as nothing else
       will. */
    if (!lcd_on)
    {
        if (irq_enabled())
            return;
        lcd_power_up();
    }
#endif
#ifdef HAVE_LCD_SHADOW_GREY
    if (lcd_hold_rect(x, y, width, height))
        return;
#endif
    if (x + width > LCD_WIDTH)
        width = LCD_WIDTH - x;
    if (width <= 0)
        return;
    
    ymax = y + height - 1;
    if (ymax >= LCD_HEIGHT)
        ymax = LCD_HEIGHT - 1;

#if defined(IPOD_MINI) || defined(IPOD_MINI2G)
    x += pix_offset;
#endif
     /* writing is done in 16-bit units (8 pixels) */
    xmax = (x + width - 1) >> 3;
    x >>= 3;
    width = xmax - x + 1;

    void* (*fbaddr)(int x, int y) = FB_CURRENTVP_BUFFER->get_address_fn;
#ifdef HAVE_LCD_SHADOW_GREY
    /* No overdrive with interrupts off: a panic screen cannot sleep. */
    if (od_ticks && irq_enabled())
    {
        lcd_shadow_overdrive(fbaddr, x, y, ymax, width);
        return;
    }
#endif
    for (; y <= ymax; y++)
    {
#ifdef HAVE_LCD_SHADOW_GREY
        lcd_shadow_write_row(fbaddr(0, y), x, y, width);
        continue;
#endif
        lcd_cmd_and_data(R_RAM_ADDR_SET, (y << 5) + addr_offset - x);
        lcd_prepare_cmd(R_RAM_DATA);
        fb_data *data = fbaddr(2*x,y);
#if defined(IPOD_MINI) || defined(IPOD_MINI2G)
        if (pix_offset == -2)
            lcd_write_data_shifted(data, width);
        else
#endif
            lcd_write_data(data, width);
    }
}

/* Update the display. */
void lcd_update(void)
{
    lcd_update_rect(0, 0, LCD_WIDTH, LCD_HEIGHT);
}

#ifdef HAVE_LCD_SHUTDOWN
/* LCD powerdown */
void lcd_shutdown(void)
{
    lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H | 0x00); /* Turn off op amp power */
    lcd_cmd_and_data(R_POWER_CONTROL, POWER_REG_H | 0x02); /* Put LCD driver in standby */
}
#endif
