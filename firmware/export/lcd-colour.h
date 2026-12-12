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

/* The screen's colour mode: each RGB565 pixel changed on its way to the
 * panel, the framebuffer left as drawn. Night keeps red and scales green
 * and blue down; Black and White sends each pixel's brightness. The drivers
 * read lcd_colour once per rectangle, 0 sending pixels as they are. Video
 * is sent as it is, and so is the iPod Video's TV out. drivers/lcd-colour.c
 * holds the state and the C reference, target/arm/lcd-colour-arm.S the
 * loops. */
#ifndef LCD_COLOUR_H
#define LCD_COLOUR_H

#include <stdint.h>
#include "config.h"
#include "lcd.h"

/* Screen Colour's values, kept in the settings, whose Auto Night is 2 */
enum
{
    LCD_COLOUR_NORMAL = 0,
    LCD_COLOUR_NIGHT = 1,
    LCD_COLOUR_GREY = 3,
};

/* lcd_colour: 0, or LCD_COLOUR_TINT | green gain << 8 | blue gain, each
 * gain out of 256, or LCD_COLOUR_MONO */
#define LCD_COLOUR_TINT 0x80000000u
#define LCD_COLOUR_MONO 0x40000000u

#ifdef HAVE_LCD_COLOUR_MODE
extern unsigned int lcd_colour;

/* Takes effect from the next update: send the whole screen after it.
 * `warmth` is Night's, 10 to 100 % in tens. */
void lcd_set_colour_mode(int mode, int warmth);
/* The colour temperature of Night's white at that warmth */
int lcd_colour_night_kelvin(int warmth);
/* One pixel as the panel shows it, for the simulator */
fb_data lcd_colour_pixel(fb_data pixel, unsigned int colour);
/* A rectangle of a framebuffer with `stride` pixels a row, copied into
 * `dst` packed row after row, each pixel as the panel shows it */
void lcd_colour_rect(fb_data *dst, const fb_data *src, int width, int height,
                     int stride, unsigned int colour);

/* The loops: `words` words of two pixels from `src`, word aligned, into
 * memory at `dst`, or to a port that answers at `port` and `port` + 4, as
 * the BCM's data port does: the words go out in pairs */
void lcd_colour_copy(uint32_t *dst, const uint32_t *src, int words,
                     unsigned int colour);
void lcd_colour_write(volatile void *port, const uint32_t *src, int words,
                      unsigned int colour);
/* Two pixels of a word, as the loops convert them, for a driver that
 * sends pairs from C */
static inline unsigned long lcd_colour_pair(unsigned long w,
                                            unsigned int colour)
{
    const unsigned long m5 = 0x001f001f, m6 = 0x003f003f;

    if (colour & LCD_COLOUR_MONO)
    {
        unsigned long b = w & m5, g = (w >> 5) & m6, r = (w >> 11) & m5;
        unsigned long y = ((10 * r + 9 * g + 4 * b + 0x00080008) >> 4) & m6;
        unsigned long y5 = (y >> 1) & m5;
        return y5 | y5 << 11 | y << 5;
    }
    return (w & 0xf800f800) |
           ((((w >> 5) & m6) * ((colour >> 8) & 0xff) >> 8) & m6) << 5 |
           (((w & m5) * (colour & 0xff) >> 8) & m5);
}
#ifdef SIMULATOR
/* A rectangle of the simulator's LCD surface put in the colour mode, in
 * place, once it has been filled from a framebuffer */
void sim_lcd_colour_rect(int x, int y, int width, int height);
#endif
#else
#define lcd_colour 0u
#endif

#endif /* LCD_COLOUR_H */
