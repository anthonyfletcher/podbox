/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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
#ifndef LCD_SHADOW_GREY_H
#define LCD_SHADOW_GREY_H

#include <stdint.h>
#include "lcd.h"

/* lcd-shadow-grey-tables.c, written by tools/lcd-shadow-grey/gen_tables.py:
 * luma on a 0..765 scale is (hi[px >> 8] + lo[px & 0xff]) >> 8; the 8x8
 * Bayer thresholds; and luma plus threshold to panel value. */
extern const uint32_t lcd_shadow_luma_hi[256];
extern const uint32_t lcd_shadow_luma_lo[256];
extern const uint8_t lcd_shadow_threshold[8 * 8];
extern const uint8_t lcd_shadow_level[1024];
/* Luma 0..765 to linear light 0..4095, for the art's diffusion. */
extern const uint16_t lcd_shadow_linear[766];
/* 32x32 blue noise, 0..255, for the small art's diffusion. */
extern const uint8_t lcd_shadow_noise[32 * 32];

/* The panel's value for one RGB565 pixel at (x, y): 0 is white, 3 black. */
unsigned lcd_shadow_grey_pixel(fb_data px, int x, int y);

/* Packs `units` groups of 8 pixels from row y, starting at pixel x (a
 * multiple of 8), as the panel takes them: two bytes a group, four pixels a
 * byte, the leftmost in the top two bits. The panel's own build runs the
 * assembly (lcd-shadow-grey-arm.S), which must match the C bit for bit. */
void lcd_shadow_grey_row_c(unsigned char *dst, const fb_data *src,
                           int x, int y, int units);
#if defined(CPU_ARM) && !defined(SIMULATOR)
void lcd_shadow_grey_row(unsigned char *dst, const fb_data *src,
                         int x, int y, int units);
#else
#define lcd_shadow_grey_row lcd_shadow_grey_row_c
#endif

/* The LCD lab's drive controls (lcd-gray.c): contrast over the register's
 * whole 0..127 (the Contrast setting's 0..63 is 64..127 of it); the C or B
 * waveform, its EOR bit and inversion every `lines` lines, 1..32; and the
 * op-amp current, 1..3. Each holds until the next call or a reboot. The
 * simulator has no panel to drive and does nothing. */
void lcd_lab_set_contrast(int ct);
void lcd_lab_set_waveform(bool c_waveform, bool eor, int lines);
void lcd_lab_set_opamp(int level);
/* Ticks a pixel bound for a middle grey is held at the end it moves toward
 * before its own level is sent; 0 is off. Returns what it was. */
int lcd_lab_set_overdrive(int ticks);

#ifdef SIMULATOR
/* The RGB565 colour the lit panel shows for that pixel. */
unsigned lcd_shadow_grey_sim_pixel(fb_data px, int x, int y);
#endif

#endif /* LCD_SHADOW_GREY_H */
