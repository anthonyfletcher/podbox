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

/* The screen's colour mode (lcd-colour.h). Parts: the mode; one pixel; a
 * rectangle. */
#include "config.h"
#include "system.h"
#include "lcd-colour.h"

/*** the mode ***/

/* Night's warmth, 10 to 100 % in tens: the white's colour temperature,
 * evenly in mired from 6500 K at 0 % to 2500 K at 100 %, and its green and
 * blue out of 256. RockWheel's, a blackbody's over 6500 K's, set by eye on
 * the iPod Video's panel. */
static const struct
{
    unsigned short kelvin;
    unsigned char green, blue;
} night_steps[] =
{
    { 5600, 247, 227 }, { 4900, 239, 201 }, { 4400, 231, 178 },
    { 4000, 224, 157 }, { 3600, 217, 138 }, { 3300, 210, 121 },
    { 3100, 203, 106 }, { 2900, 197,  92 }, { 2700, 191,  80 },
    { 2500, 185,  68 },
};

static int night_step(int warmth)
{
    return MIN(MAX(warmth / 10, 1), (int)ARRAYLEN(night_steps)) - 1;
}

int lcd_colour_night_kelvin(int warmth)
{
    return night_steps[night_step(warmth)].kelvin;
}

/* uncached: the COP sends updates too */
unsigned int lcd_colour SHAREDBSS_ATTR;

void lcd_set_colour_mode(int mode, int warmth)
{
    if (mode == LCD_COLOUR_NIGHT)
        lcd_colour = LCD_COLOUR_TINT |
                     night_steps[night_step(warmth)].green << 8 |
                     night_steps[night_step(warmth)].blue;
    else if (mode == LCD_COLOUR_GREY)
        lcd_colour = LCD_COLOUR_MONO;
    else
        lcd_colour = 0;
}

/*** one pixel ***
 * The loops' arithmetic, bit for bit. Grey is (10 R + 9 G + 4 B + 8) >> 4
 * on the 5- and 6-bit fields, near Rec. 601's weights, and white stays
 * white. */
fb_data lcd_colour_pixel(fb_data pixel, unsigned int colour)
{
    unsigned int r = pixel >> 11, g = (pixel >> 5) & 0x3f, b = pixel & 0x1f;

    if (colour & LCD_COLOUR_MONO)
    {
        unsigned int y = (10 * r + 9 * g + 4 * b + 8) >> 4;
        return (y >> 1) << 11 | y << 5 | y >> 1;
    }
    if (colour & LCD_COLOUR_TINT)
    {
        g = g * ((colour >> 8) & 0xff) >> 8;
        b = b * (colour & 0xff) >> 8;
        return r << 11 | g << 5 | b;
    }
    return pixel;
}

/*** a rectangle ***/
#if (CONFIG_PLATFORM & PLATFORM_NATIVE)
/* A run of pixels by the loop where source and destination are both word
 * aligned or can be made so by a pixel, else a pixel at a time */
static void colour_run(fb_data *dst, const fb_data *src, int count,
                       unsigned int colour)
{
    if (((uintptr_t)dst ^ (uintptr_t)src) & 2)
    {
        while (count-- > 0)
            *dst++ = lcd_colour_pixel(*src++, colour);
        return;
    }
    if (((uintptr_t)src & 2) && count > 0)
    {
        *dst++ = lcd_colour_pixel(*src++, colour);
        count--;
    }
    lcd_colour_copy((uint32_t *)dst, (const uint32_t *)src, count >> 1,
                    colour);
    if (count & 1)
        dst[count - 1] = lcd_colour_pixel(src[count - 1], colour);
}

void lcd_colour_rect(fb_data *dst, const fb_data *src, int width, int height,
                     int stride, unsigned int colour)
{
    if (width == stride)
    {
        colour_run(dst, src, width * height, colour);
        return;
    }
    while (height-- > 0)
    {
        colour_run(dst, src, width, colour);
        dst += width;
        src += stride;
    }
}
#endif
