/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2009 by Dave Chapman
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
#ifndef __LCD_TARGET_H__
#define __LCD_TARGET_H__

// #include "config.h"

/* define this to add support for LCDs with 16-bit command set */
#define S5L_LCD_WITH_CMDSET16

/* define this to include support for LCD read ID command */
// #define S5L_LCD_WITH_READID

// struct lcd_info_rec* lcd_target_get_info(void);

#ifndef BOOTLOADER
/* Boosted, an update's DMA starts behind the panel's scan, timed from the
 * rise of its TE line (lcd-s5l8702.c). The line is on GPIO 6.7, high while
 * the scan is between frames, then low while it reads the 240 rows top
 * down. Times in us, of a type 1 panel; the push is a whole screen's DMA at
 * the boosted clock. A whole screen starts LCD_TE_START_US after the rise:
 * the blanking, the first row's read and 7 rows to spare.
 * Trap: HAVE_LCD_TE_SYNC is off because each rectangle waits for a rise of
 * its own, so a screen sending several a frame, as Cover Flow does, loses a
 * panel period for each of them. */
#define LCD_TE_GPIO       0x37
#define LCD_TE_PERIOD_US  15040
#define LCD_TE_HIGH_US    1099
#define LCD_TE_PUSH_US    23470
#define LCD_TE_START_US   1600
#endif


#endif /* __LCD_TARGET_H__ */
