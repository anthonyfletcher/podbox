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

/* RGB565 to the 4G greyscale panel's four levels. The application draws into
 * an ordinary RGB565 framebuffer; the panel driver (and the simulator's) pass
 * each updated row through here on its way out, so the simulator shows
 * exactly what the panel is sent.
 *
 * Each pixel's luma, 0..765, plus a threshold from the 8x8 Bayer matrix
 * anchored to the screen, picks the level: ordered dithering, so a moving
 * picture does not crawl and a flat grey between two levels is an even
 * texture. The tables are generated; see lcd-shadow-grey.h. This C is the
 * reference the assembly is checked against, and the whole conversion in
 * the simulator. */

#include "config.h"
#include "lcd-shadow-grey.h"

unsigned lcd_shadow_grey_pixel(fb_data px, int x, int y)
{
    unsigned luma = (lcd_shadow_luma_hi[px >> 8]
                     + lcd_shadow_luma_lo[px & 0xff]) >> 8;
    return lcd_shadow_level[luma + lcd_shadow_threshold[(y & 7) * 8 + (x & 7)]];
}

void lcd_shadow_grey_row_c(unsigned char *dst, const fb_data *src,
                           int x, int y, int units)
{
    for (int n = units * 2; n > 0; n--)
    {
        unsigned b = 0;
        for (int i = 0; i < 4; i++, x++)
            b = (b << 2) | lcd_shadow_grey_pixel(*src++, x, y);
        *dst++ = b;
    }
}

#ifdef SIMULATOR
/* The panel as it looks: black on white, its four levels exactly the greys a
 * theme names (ffffff, aaaaaa, 555555, 000000). */
#define SHADE(c, s) ((((c) >> 16 & 0xff) * (3 - (s)) / 3) >> 3 << 11 | \
                     (((c) >> 8 & 0xff) * (3 - (s)) / 3) >> 2 << 5 | \
                     (((c) & 0xff) * (3 - (s)) / 3) >> 3)

unsigned lcd_shadow_grey_sim_pixel(fb_data px, int x, int y)
{
    static const unsigned short shades[4] =
    {
        SHADE(0xffffff, 0), SHADE(0xffffff, 1),
        SHADE(0xffffff, 2), SHADE(0xffffff, 3),
    };
    return shades[lcd_shadow_grey_pixel(px, x, y)];
}

/* No panel to drive: the LCD lab runs, and its controls change nothing. */
void lcd_lab_set_contrast(int ct)
{
    (void)ct;
}

void lcd_lab_set_waveform(bool c_waveform, bool eor, int lines)
{
    (void)c_waveform; (void)eor; (void)lines;
}

void lcd_lab_set_opamp(int level)
{
    (void)level;
}

int lcd_lab_set_overdrive(int ticks)
{
    (void)ticks;
    return 0;
}
#endif
