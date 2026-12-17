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

/* dsd.c's DSD-to-PCM filter for one channel, for ARMv4 and later, giving
 * exactly what its C does. The three integrators stay in registers for the
 * whole call; the combs' delays are read and written once a sample.
 *
 * void dsd_decimate(struct cic_state *state, const unsigned char *src,
 *                   int stride, int32_t *out, int count,
 *                   const int32_t (*table)[4]);
 *
 * r0 &state->delay  r1 src  r2 stride  r3 out  r4 count  r5 table
 * r6-r8 integrators 0-2  r9-r12, lr scratch */

#include "config.h"

    .syntax unified
    .section .icode,"ax",%progbits
    .align  2
    .global dsd_decimate
    .type   dsd_decimate, %function

/* One byte: i2 += 8*i1 + 36*i0 + e2; i1 += 8*i0 + e1; i0 += e0 */
.macro dsd_byte
    ldrb    r12, [r1], r2
    add     r8, r8, r7, lsl #3
    add     lr, r6, r6, lsl #3
    add     r12, r5, r12, lsl #4
    add     r8, r8, lr, lsl #2
    add     r7, r7, r6, lsl #3
    ldmia   r12, {r9-r11}
    add     r6, r6, r9
    add     r7, r7, r10
    add     r8, r8, r11
.endm

dsd_decimate:
    stmfd   sp!, {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r5, [sp, #40]
    ldmia   r0!, {r6-r8}
    cmp     r4, #0
    ble     2f
1:
    dsd_byte
    dsd_byte
    dsd_byte
    dsd_byte
    dsd_byte
    dsd_byte
    dsd_byte
    dsd_byte
    ldmia   r0, {r9-r11}            /* the combs' delays */
    sub     r12, r8, r9
    sub     lr, r12, r10
    sub     r11, lr, r11
    stmia   r0, {r8, r12, lr}
    mov     r11, r11, lsl #10
    str     r11, [r3], #8
    subs    r4, r4, #1
    bne     1b
2:
    stmdb   r0, {r6-r8}
    ldmfd   sp!, {r4-r11, pc}
    .size   dsd_decimate, .-dsd_decimate
