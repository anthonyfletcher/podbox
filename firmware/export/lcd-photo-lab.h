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
#ifndef LCD_PHOTO_LAB_H
#define LCD_PHOTO_LAB_H

#include <stdbool.h>

/* The iPod photo's LCD lab: the driver's byte swap switched off, and single
 * bits of the bridge's and the panel's registers flipped, to look for a
 * setting that swaps the bytes in hardware. Everything set here lasts until
 * lcd_lab_reset() or a reboot. */

enum lcd_lab_target
{
    LCD_LAB_CTRL1,      /* LCD2_BLOCK_CTRL's first write of each block */
    LCD_LAB_CTRL2,      /* LCD2_BLOCK_CTRL's second, which starts it */
    LCD_LAB_CONFIG,     /* LCD2_BLOCK_CONFIG's top half (the low is the length) */
    LCD_LAB_BASE,       /* LCD2_BASE, the bridge's control word */
    LCD_LAB_ENTRY,      /* the panel's entry mode: reg 0x18 on types 0 and 2,
                           0x03 on 1 and 3 */
    LCD_LAB_TARGETS
};

/* 0 to 3, read from the hardware at boot */
int lcd_lab_type(void);
/* LCD2_BASE as it was before the lab touched it */
unsigned long lcd_lab_base(void);
/* The entry mode's value with no bits flipped. Types 1 and 3: the
   HD66789R's reset value, as nothing here ever writes that register. */
unsigned long lcd_lab_entry(void);
/* raw: the framebuffer's words go to the panel unswapped */
void lcd_lab_set_raw(bool raw);
/* Flips the bits of `xor` in the target's value, from the next update for
   the block registers and at once for the others */
void lcd_lab_set_xor(enum lcd_lab_target target, unsigned long xor);
/* Everything back as the driver sets it */
void lcd_lab_reset(void);

#endif /* LCD_PHOTO_LAB_H */
