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

/* void lcd_shadow_grey_row(unsigned char *dst, const fb_data *src,
 *                          int x, int y, int units)
 *
 * lcd_shadow_grey_row_c() in drivers/lcd-shadow-grey.c, for the panel: the
 * same tables, the same result bit for bit. A pixel is its two luma
 * entries, its threshold and its level: four loads and the halfword. A group
 * of 8 pixels starts at a multiple of 8, so it reads the threshold matrix's
 * row for y from its start. */

#include "config.h"

    .text
    .align  2
    .global lcd_shadow_grey_row
    .type   lcd_shadow_grey_row, %function

/* One pixel into r8: r1 the source, r11 the thresholds, r5/r6 the luma
 * halves, r7 the levels. */
.macro PIX
    ldrh    r9, [r1], #2
    mov     r10, r9, lsr #8
    ldr     r10, [r5, r10, lsl #2]
    and     r9, r9, #0xff
    ldr     r9, [r6, r9, lsl #2]
    add     r9, r9, r10
    ldrb    r10, [r11], #1
    add     r9, r10, r9, lsr #8
    ldrb    r9, [r7, r9]
    orr     r8, r9, r8, lsl #2
.endm

/* Four pixels, one byte out. */
.macro QUAD
    mov     r8, #0
    PIX
    PIX
    PIX
    PIX
    strb    r8, [r0], #1
.endm

lcd_shadow_grey_row:
    stmfd   sp!, {r4-r11, lr}
    ldr     r4, [sp, #36]               @ units
    ldr     r5, =lcd_shadow_luma_hi
    ldr     r6, =lcd_shadow_luma_lo
    ldr     r7, =lcd_shadow_level
    ldr     r12, =lcd_shadow_threshold
    and     r3, r3, #7
    add     r12, r12, r3, lsl #3        @ the matrix's row for this y
    cmp     r4, #0
    ble     2f
1:
    mov     r11, r12
    QUAD
    QUAD
    subs    r4, r4, #1
    bne     1b
2:
    ldmfd   sp!, {r4-r11, pc}
    .size   lcd_shadow_grey_row, .-lcd_shadow_grey_row
