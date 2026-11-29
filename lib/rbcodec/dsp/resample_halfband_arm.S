/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * halfband_fir() in ARM assembly, with resample_halfband.c's output. Four
 * tap pairs a pass: the samples above the centre and those below it each
 * come in with one ldm, and the coefficients with a third. The coefficient
 * is the multiplier's Rs, so the small outer ones finish early.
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
#include "rbcodecconfig.h"

    .syntax unified

#ifndef CPU_ARM_MICRO
    .section    .text, "ax",%progbits

/* (even, odd, out, count, coef, ncoef); ncoef is even. Between outputs the
   frame at [sp] holds even, odd, out and count; coef and ncoef are the
   caller's, at [sp, #52] and [sp, #56]. In the tap loop: r0/r1 the
   accumulator, r2 the samples above the centre going up, r3 those below
   going down, r12 the coefficients, lr the pairs left, r4-r11 data. */
    .global halfband_fir
    .type   halfband_fir, %function
halfband_fir:
    cmp     r3, #0
    bxle    lr
    stmfd   sp!, { r4-r11, lr }
    sub     sp, sp, #16
    stmia   sp, { r0-r3 }

.hb_output:
    ldmia   sp, { r3, r4 }          @ below: &even[i]; &odd[i]
    add     r2, r3, #4              @ above: &even[i + 1]
    ldr     r5, [r4], #4            @ the centre
    stmia   sp, { r2, r4 }          @ the next output's even and odd
    mov     r0, r5, lsl #30
    mov     r1, r5, asr #2          @ centre / 2, in s.31 ...
    adds    r0, r0, #0x40000000
    adc     r1, r1, #0              @ ... plus a half for the rounding
    ldr     r12, [sp, #52]
    ldr     lr, [sp, #56]
    subs    lr, lr, #4
    blt     .hb_tail

.hb_taps:
    ldmia   r2!, { r4-r7 }          @ even[i+1+k .. i+4+k]
    ldmda   r3!, { r8-r11 }         @ even[i-3-k .. i-k]
    add     r4, r4, r11
    add     r5, r5, r10
    add     r6, r6, r9
    add     r7, r7, r8              @ the four pair sums
    ldmia   r12!, { r8-r11 }
    smlal   r0, r1, r4, r8
    smlal   r0, r1, r5, r9
    smlal   r0, r1, r6, r10
    smlal   r0, r1, r7, r11
    subs    lr, lr, #4
    bge     .hb_taps

.hb_tail:
    adds    lr, lr, #4              @ 0 or 2 pairs left
    beq     .hb_store
    ldmia   r2!, { r4, r5 }
    ldmda   r3!, { r10, r11 }
    add     r4, r4, r11
    add     r5, r5, r10
    ldmia   r12!, { r8, r9 }
    smlal   r0, r1, r4, r8
    smlal   r0, r1, r5, r9

.hb_store:
    mov     r0, r0, lsr #31
    orr     r0, r0, r1, lsl #1      @ >> 31
    add     r12, sp, #8
    ldmia   r12, { r2, r3 }         @ out, count
    str     r0, [r2], #4
    subs    r3, r3, #1
    stmia   r12, { r2, r3 }
    bgt     .hb_output

    add     sp, sp, #16
    ldmpc   regs=r4-r11
    .size   halfband_fir, .-halfband_fir

#endif /* CPU_ARM_MICRO */
