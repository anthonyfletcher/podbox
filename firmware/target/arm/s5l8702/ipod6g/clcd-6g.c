/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * S5L8702 display compositor video presentation (iPod classic)
 *
 * Copyright (C) 2026 Viktor Krapivin
 * Copyright (C) 2026 PodBox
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

/*
 * The compositor at 0x38900000 (clock gate 7) reads an NV12 or I420
 * picture into its YUV window, window 5, scales it with its polyphase
 * filters, converts it with its BT.601 matrix (left at the power-on
 * values, as Apple's firmware leaves them) and streams it through the LCD
 * interface to the panel. The structure follows clcd-nano4g.c; the
 * registers are those Apple's 2.0.5 firmware writes, a different layout
 * from the Nano 4G's.
 *
 * The bars around the picture are the background colour (+0x024), black.
 * The overlay strip is RGB window 0, read straight from the caller's
 * RGB565 strip, opaque, above the picture.
 *
 * The compositor is brought up by the first frame and stays enabled until
 * clcd_video_off(), which a video's end calls. For each frame the
 * LCD interface is taken from the LCD driver, switched to the compositor
 * (+0x70), the panel window is set and the transfer kicked (+0x80); the
 * LCD driver gets the interface back once the transfer has ended.
 */

#include "config.h"
#include "system.h"
#include "kernel.h"
#include "s5l87xx.h"
#include "clocking-s5l8702.h"
#include "lcd-s5l8702.h"
#include "hw_video_display.h"
#include "clcd-6g.h"

#define CLCD(off)           (*(volatile uint32_t *)(0x38900000u + (off)))
#define LCDIF(off)          (*(volatile uint32_t *)(0x38300000u + (off)))
#define CLCD_CLOCK_GATE     7
#define FRAME_TIMEOUT_US    250000u
#define SCREEN_W            LCD_WIDTH
#define SCREEN_H            LCD_HEIGHT

/* Window enable bits in +0x008: windows 0..4 are bits 6..2, window 5 bit 7 */
#define WIN_ENABLE_MASK     0xfcu
#define WIN0_ENABLE         0x40u
#define WIN5_ENABLE         0x80u

struct clcd_transfer
{
    bool pending, done, enabled;
    int result;
    uint32_t submitted, saved_mode, mux, size, timing, kick, fmt, ctl;
    const uint16_t *overlay;                /* NULL: none */
    int overlay_y, overlay_h;
};

static struct clcd_transfer clcd;

static bool physical_plane(const uint8_t *ptr, unsigned stride,
                           unsigned rows, unsigned width, uint32_t *physical)
{
    uintptr_t p = (uintptr_t)ptr;
    if (p >= 0x48000000u && p < 0x4c000000u)
        p -= 0x40000000u;
    if ((p & 15) || p < 0x08000000u || p >= 0x0c000000u)
        return false;
    if ((rows - 1) * stride + width > 0x0c000000u - p)
        return false;
    *physical = p;
    return true;
}

/* Linear interpolation over nine phases, unit gain 128, the two centre
 * taps of each phase; tap 2k in the high halfword, 2k + 1 in the low */
static void linear_filter(unsigned base, unsigned taps)
{
    for (unsigned phase = 0; phase < 9; phase++)
    for (unsigned pair = 0; pair < taps / 2; pair++)
    {
        uint32_t value = 0;
        for (unsigned half = 0; half < 2; half++)
        {
            unsigned tap = pair * 2 + half;
            unsigned weight = tap == taps / 2 - 1 ? 128 - phase * 8 :
                              tap == taps / 2 ? phase * 8 : 0;
            value |= weight << ((1 - half) * 16);
        }
        CLCD(base + (phase * (taps / 2) + pair) * 4) = value;
    }
}

/* Apple's bring-up order (0x0814f0f0, 0x0814fd9c), enable last */
static void clcd_enable(void)
{
    CLCD(0x200) &= ~1u;
    CLCD(0x004) = 1;
    CLCD(0x020) = 1;
    for (unsigned i = 0; i < 256; i++)
        CLCD(0x400 + i * 4) = CLCD(0x800 + i * 4) = CLCD(0xc00 + i * 4) =
            i * 4;
    for (unsigned i = 0; i < 3; i++)
    {
        CLCD(0x0d8 + i * 8) = 0x00001000;
        CLCD(0x0dc + i * 8) = 0;
    }
    CLCD(0x008) = (CLCD(0x008) & ~0x33330000u) | 0x01110001u;
    CLCD(0x00c) = 0x000f0f0f;
    CLCD(0x008) |= 0x8000;
    CLCD(0x008) &= ~(WIN_ENABLE_MASK | 2u);
    CLCD(0x008) |= 0x100;
    CLCD(0x200) |= 0x00010080;
    CLCD(0x204) = 2;
    CLCD(0x20c) = 2;
    CLCD(0x210) = 0x00010110;
    CLCD(0x214) = (SCREEN_W - 1) << 16 | (SCREEN_H - 1);
    CLCD(0x208) = 0;
    CLCD(0x008) |= 0x40000000;
    CLCD(0x024) = 0;                        /* Apple's is white */
    CLCD(0x000) = 1;
    CLCD(0x3ac) = 0x04004000;
    clcd.enabled = true;
}

/* Hand the LCD interface back to the CPU; a transfer that did not finish
 * also stops and re-gates the compositor, which the next frame enables */
static void clcd_restore(bool stuck)
{
    LCDIF(0x70) = 0;
    if (stuck)
    {
        CLCD(0x004) = 0;
        CLCD(0x000) = 0x80;
        clockgate_enable(CLCD_CLOCK_GATE, false);
        lcd_video_delay();
        clockgate_enable(CLCD_CLOCK_GATE, true);
        clcd.enabled = false;
    }
    lcd_video_delay();
    LCDIF(0x80) = clcd.kick;
    LCDIF(0x74) = clcd.size;
    LCDIF(0x78) = clcd.timing;
    LCDIF(0x7c) = clcd.fmt;
    LCDIF(0x88) = clcd.ctl;
    LCDIF(0x70) = clcd.mux;
}

/* Runs under lcd_mutex: wait for the panel transfer, then restore */
static void clcd_complete(void)
{
    long until = current_tick + HZ / 4 + 1;
    clcd.result = HW_VIDEO_DISPLAY_TIMEOUT;
    do
    {
        if (!(LCDIF(0x8c) & 3))
        {
            clcd.result = HW_VIDEO_DISPLAY_OK;
            break;
        }
        yield();
    } while ((uint32_t)(USEC_TIMER - clcd.submitted) < FRAME_TIMEOUT_US &&
             !TIME_AFTER(current_tick, until));
    clcd_restore(clcd.result != HW_VIDEO_DISPLAY_OK);
    if (lcd_video_restore(clcd.saved_mode) < 0)
        clcd.result = HW_VIDEO_DISPLAY_LCD_ERROR;
    clcd.pending = false;
    clcd.done = true;
}

static int clcd_finish(void)
{
    lcd_video_finish();
    if (!clcd.done)
        return HW_VIDEO_DISPLAY_OK;
    clcd.done = false;
    return clcd.result;
}

static int clcd_present(const struct hw_video_frame *f,
                        int x, int y, int w, int h)
{
    uint32_t start = USEC_TIMER, addr_y, addr_c, status;

    if (clcd.pending && (LCDIF(0x8c) & 3) &&
        (uint32_t)(start - clcd.submitted) < FRAME_TIMEOUT_US)
        return HW_VIDEO_DISPLAY_BUSY;
    bool planar = f && f->format == HW_VIDEO_I420;
    uint32_t addr_cr = 0, addr_osd = 0;
    if (!f || (f->format != HW_VIDEO_NV12 && !planar) ||
        f->width < 16 || f->height < 16 ||
        f->width > 1024 || f->height > 1024 ||
        x < 0 || y < 0 || w < 2 || h < 2 || w > SCREEN_W || h > SCREEN_H ||
        x > SCREEN_W - w || y > SCREEN_H - h ||
        ((x | y | w | h | f->width | f->height) & 1) ||
        f->stride[0] < f->width || f->stride[0] > 4095 ||
        (f->stride[0] & 15) ||
        f->stride[1] != (planar ? f->stride[0] / 2 : f->stride[0]) ||
        (planar && f->stride[2] != f->stride[1]) ||
        f->width > w * 4 || f->height > h * 4 ||
        !physical_plane(f->plane[0], f->stride[0], f->height, f->width,
                        &addr_y) ||
        !physical_plane(f->plane[1], f->stride[1], f->height / 2,
                        planar ? f->width / 2 : f->width, &addr_c) ||
        (planar && !physical_plane(f->plane[2], f->stride[2], f->height / 2,
                                   f->width / 2, &addr_cr)) ||
        (clcd.overlay &&
         !physical_plane((const uint8_t *)clcd.overlay, SCREEN_W * 2,
                         clcd.overlay_h, SCREEN_W * 2, &addr_osd)))
    {
        clcd_finish();
        return HW_VIDEO_DISPLAY_UNSUPPORTED;
    }

    uint32_t saved_mode;
    if (lcd_video_begin(&saved_mode) < 0)
        return HW_VIDEO_DISPLAY_LCD_ERROR;
    if (clcd.done)
    {
        clcd.done = false;
        if (clcd.result < 0)
        {
            lcd_video_end(saved_mode);
            return clcd.result;
        }
    }
    int result = HW_VIDEO_DISPLAY_BUSY;
    clcd.saved_mode = saved_mode;
    clcd.mux = LCDIF(0x70), clcd.size = LCDIF(0x74);
    clcd.timing = LCDIF(0x78), clcd.kick = LCDIF(0x80);
    clcd.fmt = LCDIF(0x7c), clcd.ctl = LCDIF(0x88);
    if (clcd.mux || clcd.kick || (LCDIF(0x8c) & 3))
        goto unlock;

    if (PWRCON(0) & (1u << CLCD_CLOCK_GATE))
    {
        clockgate_enable(CLCD_CLOCK_GATE, true);
        lcd_video_delay();
        clcd.enabled = false;
    }
    if (!clcd.enabled)
        clcd_enable();

    /* Window 5 as Apple's 0x0814ebc8 sets it. Format 9 (NV12): Y and CbCr
     * planes, each line pair from its own address, the stride doubled.
     * Format 8 (I420): Y, Cb and Cr, luma stride low, chroma stride high */
    CLCD(0x3ac) = 0;
    if (planar)
    {
        CLCD(0x028) = 0x100;
        CLCD(0x038) = addr_y;
        CLCD(0x03c) = addr_c;
        CLCD(0x040) = 0;
        CLCD(0x044) = addr_cr;
        CLCD(0x02c) = ((uint32_t)f->stride[0] & ~3u) |
                      ((uint32_t)f->stride[1] & ~3u) << 16;
    }
    else
    {
        uint32_t pair = (uint32_t)(f->stride[0] * 2) & ~3u;
        CLCD(0x028) = 0;
        CLCD(0x038) = addr_y;
        CLCD(0x03c) = addr_c;
        CLCD(0x040) = addr_y + f->stride[0];
        CLCD(0x044) = addr_c + f->stride[1];
        CLCD(0x02c) = pair | pair << 16;
    }
    CLCD(0x030) = 0;
    CLCD(0x034) = (uint32_t)f->width << 16 | f->height;
    CLCD(0x054) = (w & 0x3ff) << 16 | (h & 0x3ff);
    CLCD(0x050) = x << 16 | y;
    linear_filter(0x0f0, 8);
    linear_filter(0x180, 4);
    linear_filter(0x31c, 4);
    linear_filter(0x364, 4);
    CLCD(0x04c) = (((uint32_t)f->width << 12) / w) << 16 |
                  ((((uint32_t)f->height << 12) / h) & 0xffff);
    /* Window 0 (0x0814ee18, format 3, RGB565, 4 nibbles a pixel): bytes
     * per line, control, address, size, words per line, position */
    uint32_t win = WIN5_ENABLE;
    if (clcd.overlay)
    {
        CLCD(0x058) = SCREEN_W * 2;
        CLCD(0x05c) = 1u << 16 | 3u << 8;
        CLCD(0x060) = addr_osd;
        CLCD(0x064) = SCREEN_W << 16 | clcd.overlay_h;
        CLCD(0x068) = SCREEN_W / 2;
        CLCD(0x06c) = clcd.overlay_y;
        win |= WIN0_ENABLE;
    }
    CLCD(0x008) = (CLCD(0x008) & ~WIN_ENABLE_MASK) | win;

    commit_dcache();
    LCDIF(0x88) = 0x01000000;
    LCDIF(0x7c) = 0x00000804;
    LCDIF(0x78) = 0x0005000a;
    LCDIF(0x74) = SCREEN_W << 16 | SCREEN_H;
    LCDIF(0x70) = 1;
    LCDIF(0x80) = 1;
    if (lcd_video_window(0, 0, SCREEN_W, SCREEN_H) < 0)
    {
        result = HW_VIDEO_DISPLAY_LCD_ERROR;
        clcd_restore(false);
        goto unlock;
    }
    clcd.submitted = USEC_TIMER;
    LCDIF(0x80) = 0;
    status = LCDIF(0x8c);
    for (unsigned spins = 0; !(status & 3) && spins < 65536 &&
         (uint32_t)(USEC_TIMER - clcd.submitted) < 2000; spins++)
        status |= LCDIF(0x8c);
    if (!(status & 3))
    {
        result = HW_VIDEO_DISPLAY_NO_START;
        clcd_restore(true);
        goto unlock;
    }
    clcd.result = HW_VIDEO_DISPLAY_OK;
    clcd.pending = true;
    lcd_video_release(clcd_complete);
    return HW_VIDEO_DISPLAY_OK;

unlock:
    if (lcd_video_end(saved_mode) < 0)
        result = HW_VIDEO_DISPLAY_LCD_ERROR;
    return result;
}

static int clcd_set_overlay(const uint16_t *strip, int y, int h)
{
    if (strip && (y < 0 || h < 2 || y > SCREEN_H - h || ((y | h) & 1)))
        return HW_VIDEO_DISPLAY_UNSUPPORTED;
    /* Read by the compositor in each following present() */
    clcd.overlay = strip;
    clcd.overlay_y = y;
    clcd.overlay_h = h;
    return HW_VIDEO_DISPLAY_OK;
}

void clcd_video_off(void)
{
    if (PWRCON(0) & (1u << CLCD_CLOCK_GATE))
        return;
    CLCD(0x008) &= ~WIN_ENABLE_MASK;
    CLCD(0x000) = 0;
    clockgate_enable(CLCD_CLOCK_GATE, false);
    clcd.enabled = false;
}

const struct hw_video_display_api target_hw_video_display_api =
{
    .present = clcd_present,
    .finish = clcd_finish,
    .set_overlay = clcd_set_overlay,
};
