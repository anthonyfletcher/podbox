/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * dither_channel() in ARM assembly, with dither.c's output. The history
 * stays in registers for the whole block.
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

/* One sample, shaped by 1 - z^-1 + 1/2 z^-2. e0 holds error[0] on the way
   in and the new random value on the way out; rnd holds the last random
   value in and the new error[0] out. So the loop runs two of these with the
   pair swapped, and moves nothing between samples. */
.macro dither_one e0, rnd
    ldr     r12, [r0], #4
    add     r12, r12, \e0
    sub     r12, r12, r5            @ sample, noise shaped
    add     r5, \e0, \e0, lsr #31
    mov     r5, r5, asr #1          @ error[1] = error[0] / 2, toward zero
    mla     \e0, \rnd, r10, r11     @ the next random value
    add     lr, r12, r9
    sub     lr, lr, \rnd, lsr r8
    add     lr, lr, \e0, lsr r8     @ biased, with high-pass triangle noise
    mov     lr, lr, asr r3
    sub     \rnd, r12, lr, lsl r3   @ error[0]: what the quantising lost
    mov     r12, lr, asr #15
    teq     r12, r12, asr #31
    mvnne   r12, #0x8000
    eorne   lr, r12, lr, asr #31    @ clip to -32768..32767
    strh    lr, [r1], #4
.endm

/* (st, src, dst, count, scale). In the loop: r0 src, r1 dst, r2 count,
   r3 scale, r4 and r7 the swapping pair, r5 error[1], r8 32 - scale, the
   shift that leaves a random value's top scale bits, r9 half the output's
   LSB, r10 and r11 the random generator's constants. The state pointer is
   kept at [sp]. */
    .global dither_channel
    .type   dither_channel, %function
dither_channel:
    cmp     r3, #0
    bxle    lr
    stmfd   sp!, { r0, r4-r11, lr }
    ldr     r12, [sp, #40]          @ scale
    ldr     r4, [r0]                @ error[0]
    ldr     r5, [r0, #4]            @ error[1]
    ldr     r7, [r0, #16]           @ random
    mov     r0, r1
    mov     r1, r2
    mov     r2, r3
    mov     r3, r12
    rsb     r8, r3, #32
    mov     r9, #1
    mov     r9, r9, lsl r3
    mov     r9, r9, lsr #1
    ldr     r10, =0x0019660d
    ldr     r11, =0x3c6ef35f

    @ An odd count starts at the second half, with the pair swapped to suit
    tst     r2, #1
    beq     .dither_loop
    add     r2, r2, #1
    mov     r12, r4
    mov     r4, r7
    mov     r7, r12
    b       .dither_odd

.dither_loop:
    dither_one r4, r7
.dither_odd:
    dither_one r7, r4
    subs    r2, r2, #2
    bgt     .dither_loop

    ldmfd   sp!, { r0 }
    str     r4, [r0]
    str     r5, [r0, #4]
    str     r7, [r0, #16]
    ldmpc   regs=r4-r11
    .ltorg
    .size   dither_channel, .-dither_channel

#endif /* CPU_ARM_MICRO */
