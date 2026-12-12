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

/* void lcd_colour_copy(uint32_t *dst, const uint32_t *src, int words,
 *                      unsigned int colour);
 * void lcd_colour_write(volatile void *port, const uint32_t *src, int words,
 *                       unsigned int colour);
 *
 * lcd_colour_pixel() in drivers/lcd-colour.c, bit for bit, on the two
 * RGB565 pixels of a word at once: each field is masked into its own
 * halfword, and no sum or product there reaches 65536, so the halves never
 * carry into each other. ARMv4, for the PP502x and the S5L8702 alike.
 *
 * Parts: the two conversions; the loop; the entries. */

#include "config.h"

    .text
    .align  2

/*** the two conversions ***
 * Both take r8 0x001f001f and r9 0x003f003f, and use r6, r7 and r12. */

/* Night: green times r11/256, blue times r3/256, red as it is; r10
 * 0xf800f800. A multiplier under 256 is the ARM7's 2-cycle multiply:
 * 11 cycles a word. */
.macro TINT w
    and     r6, \w, r8              /* the blues */
    mul     r7, r6, r3
    and     r6, r9, \w, lsr #5      /* the greens */
    and     \w, \w, r10             /* the reds */
    and     r7, r8, r7, lsr #8
    orr     \w, \w, r7
    mul     r7, r6, r11
    and     r7, r9, r7, lsr #8
    orr     \w, \w, r7, lsl #5
.endm

/* Black and White: (10 R + 9 G + 4 B + 8) >> 4 into all three fields, by
 * shifts and adds; r10 0x00080008. 12 cycles a word. */
.macro GREY w
    and     r6, r8, \w              /* B */
    and     r7, r9, \w, lsr #5      /* G */
    and     r12, r8, \w, lsr #11    /* R */
    add     r12, r12, r12, lsl #2   /* 5 R */
    add     r7, r7, r7, lsl #3      /* 9 G */
    add     r7, r7, r12, lsl #1     /* + 10 R */
    add     r7, r7, r6, lsl #2      /* + 4 B */
    add     r7, r7, r10
    and     r7, r9, r7, lsr #4      /* the grey, 0..63 */
    and     r6, r8, r7, lsr #1      /* in 5 bits */
    orr     \w, r6, r6, lsl #11
    orr     \w, \w, r7, lsl #5
.endm

/*** the loop ***
 * r2 words from r1 to r0, two at a time, r0 moving on if inc; returns. */
.macro RUN conv, inc
    subs    r2, r2, #2
    blt     2f
1:
    ldmia   r1!, {r4, r5}
    \conv   r4
    \conv   r5
    .if \inc
    stmia   r0!, {r4, r5}
    .else
    stmia   r0, {r4, r5}
    .endif
    subs    r2, r2, #2
    bge     1b
2:
    tst     r2, #1                  /* -1 for one word left, -2 for none */
    beq     3f
    ldr     r4, [r1]
    \conv   r4
    str     r4, [r0]
3:
    ldmpc   regs=r4-r11
.endm

/* The masks, and the tint's gains or the grey's rounding */
.macro SETUP grey_label
    stmfd   sp!, {r4-r11, lr}
    ldr     r8, =0x001f001f
    ldr     r9, =0x003f003f
    tst     r3, #0x40000000         /* LCD_COLOUR_MONO */
    bne     \grey_label
    ldr     r10, =0xf800f800
    mov     r11, r3, lsr #8
    and     r11, r11, #0xff         /* green's gain */
    and     r3, r3, #0xff           /* blue's */
.endm

/*** the entries ***/
    .global lcd_colour_copy
    .type   lcd_colour_copy, %function
lcd_colour_copy:
    SETUP   .copy_grey
    RUN     TINT, 1
.copy_grey:
    ldr     r10, =0x00080008
    RUN     GREY, 1
    .ltorg
    .size   lcd_colour_copy, .-lcd_colour_copy

    .global lcd_colour_write
    .type   lcd_colour_write, %function
lcd_colour_write:
    SETUP   .write_grey
    RUN     TINT, 0
.write_grey:
    ldr     r10, =0x00080008
    RUN     GREY, 0
    .ltorg
    .size   lcd_colour_write, .-lcd_colour_write
