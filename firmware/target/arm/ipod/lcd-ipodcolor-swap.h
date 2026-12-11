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
#ifndef LCD_IPODCOLOR_SWAP_H
#define LCD_IPODCOLOR_SWAP_H

#include "config.h"

/* Two framebuffer pixels as the panel takes them. The iPod photo's panel
 * wants each pixel's bytes swapped; its application draws plain RGB565
 * (config/ipodcolor.h), so they are swapped here, in the FIFO loop. The
 * bootloader and the nano draw in the panel's own order. */
static inline unsigned long lcd_panel_pair(unsigned long pair)
{
#if CONFIG_LCD == LCD_IPODCOLOR && LCD_PIXELFORMAT == RGB565
    return ((pair & 0x00ff00ff) << 8) | ((pair >> 8) & 0x00ff00ff);
#else
    return pair;
#endif
}

/* The block transfer's register values, each with the LCD lab's flipped
 * bits (lcd-photo-lab.h) where the lab is built */
#ifdef HAVE_LCD_PHOTO_LAB
#include "lcd-photo-lab.h"
extern bool lcd_lab_raw;
extern unsigned long lcd_lab_xor[LCD_LAB_TARGETS];
#define LCD_BLOCK_CTRL1   (0x10000080 ^ lcd_lab_xor[LCD_LAB_CTRL1])
#define LCD_BLOCK_CTRL2   (0x34000000 ^ lcd_lab_xor[LCD_LAB_CTRL2])
#define LCD_BLOCK_CONFIG  (0xc0010000 ^ lcd_lab_xor[LCD_LAB_CONFIG])
#else
#define LCD_BLOCK_CTRL1   0x10000080
#define LCD_BLOCK_CTRL2   0x34000000
#define LCD_BLOCK_CONFIG  0xc0010000
#endif

#endif /* LCD_IPODCOLOR_SWAP_H */
