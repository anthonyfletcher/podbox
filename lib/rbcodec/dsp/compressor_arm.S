/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * compressor_frames() in ARM assembly, with compressor_frames.c's output.
 * The frames go in runs that end where either look-ahead position wraps,
 * so the frame loop tests neither; one frame loop for one channel and one
 * for two, chosen once a call. The second channel's line is the first's
 * plus COMPRESSOR_DLY words, reached by offset. A frame that starts the
 * limiter's ramp calls compressor_limit_step() for it, out of line.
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

#define UNITY       0x1000000
#define LINE        3840                    /* COMPRESSOR_DLY words */

/* The stack frame: the first twelve words of struct compressor_run, as
   they are there, then the run's own */
#define F_HP1CA     0
#define F_HP2CA     4
#define F_CURVE     8
#define F_SHIFT     12
#define F_ATTCA     16
#define F_ATTCB     20
#define F_RLSCA     24
#define F_RLSCB     28
#define F_MAKEUP    32
#define F_LSTEP     36                      /* the limiter's ramp step */
#define F_DTIME     40
#define F_HOLD      44
#define F_END       48                      /* the run's end in l */
#define F_LEFT      52                      /* frames after the run */
#define F_S         56
#define F_START     60                      /* the first line */
#define F_LOOP      64
#define F_LLEFT     68                      /* the ramp's frames to run */
#define F_FULL      72          /* full scale, as mulshl's 3 gives it */
#define F_SIZE      76          /* with the nine pushed, 8-byte aligned */

/* struct compressor_run, past those twelve */
#define S_STATE     48                      /* hpfx1, hp1y1, hp2y1, gain */
#define S_WRITE     68
#define S_READ      72
#define S_LLEFT     80

/* d = FRACMUL_SHL(n, c, z) for z of 3 or 7, t scratch */
.macro  mulshl d, n, c, t, z
    smull   \t, \d, \n, \c
    mov     \d, \d, lsl #(\z + 1)
    orr     \d, \d, \t, lsr #(31 - \z)
.endm

/* One frame loop. In it: r0 l, r1 r, r2 the write and r3 the read
   position in the first line, r4 hpfx1, r5 hp1y1, r6 hp2y1, r7 the release
   gain, lr the frame's peak, r8-r12 scratch. */
.macro  frames chans
compressor_loop_\chans:
1:
    ldr     r8, [r0]
.if \chans == 2
    ldr     r9, [r1]
    str     r9, [r2, #LINE]
    str     r8, [r2], #4
    eor     lr, r8, r8, asr #31
    eor     r12, r9, r9, asr #31
    cmp     r12, lr
    movgt   lr, r12                 @ the peak
    add     r10, r8, r9
    mov     r10, r10, asr #1        @ x, the average
.else
    str     r8, [r2], #4
    eor     lr, r8, r8, asr #31
    mov     r10, r8
.endif
    sub     r12, r10, r4
    add     r8, r12, r5
    ldr     r9, [sp, #F_HP1CA]
    mulshl  r5, r9, r8, r11, 7
    add     r8, r12, r6
    ldr     r9, [sp, #F_HP2CA]
    mulshl  r6, r9, r8, r11, 7
    mov     r4, r10
    mov     r8, r10, asr #1
    add     r8, r8, r5
    add     r8, r8, r6, lsl #1
    mov     r8, r8, asr #1
    add     r8, r8, r8, asr #1      @ the sidechain level
    eor     r8, r8, r8, asr #31
    ldr     r9, [sp, #F_SHIFT]
    mov     r8, r8, asr r9
    ldr     r12, [sp, #F_CURVE]
    cmp     r8, #0x8000
    bge     2f
    mov     r9, r8, lsr #9
    add     r12, r12, r9, lsl #2
    ldmia   r12, { r9, r10 }        @ the curve on either side
    mov     r8, r8, lsl #23
    mov     r8, r8, lsr #1          @ the remainder, (level & 0x1ff) << 22
    sub     r10, r9, r10
    smull   r11, r12, r8, r10
    mov     r12, r12, lsl #1
    orr     r12, r12, r11, lsr #31
    sub     r8, r9, r12             @ the gain
    b       3f
2:  @ past full scale: up to 2 bits along the curve's last span, then -1
    cmp     r8, #0x20000
    mvnge   r8, #0
    bge     3f
    sub     r8, r8, #0x8000
    ldr     r9, =0xaaaaaaab
    umull   r10, r11, r8, r9
    mov     r8, r11, lsr #1         @ / 3
    mov     r8, r8, lsl #16
    add     r12, r12, #256
    ldmia   r12, { r9, r10 }
    sub     r10, r9, r10
    smull   r11, r12, r8, r10
    mov     r12, r12, lsl #1
    orr     r12, r12, r11, lsr #31
    sub     r8, r9, r12
3:
    cmp     r8, r7
    bgt     4f
    cmp     r8, #0
    ble     4f
    ldr     r9, [sp, #F_ATTCA]      @ attack
    cmp     r9, #UNITY
    moveq   r7, r8
    beq     5f
    ldr     r10, [sp, #F_ATTCB]
    mulshl  r12, r7, r10, r11, 7
    mulshl  r10, r8, r9, r11, 7
    add     r7, r12, r10
5:
    ldr     r9, [sp, #F_DTIME]
    str     r9, [sp, #F_HOLD]
    b       6f
4:
    ldr     r9, [sp, #F_HOLD]
    cmp     r9, #0
    subgt   r9, r9, #1
    strgt   r9, [sp, #F_HOLD]
    bgt     6f
    ldr     r9, [sp, #F_RLSCB]      @ release
    mulshl  r12, r7, r9, r11, 7
    ldr     r9, [sp, #F_RLSCA]
    mulshl  r10, r8, r9, r11, 7
    add     r7, r12, r10
6:
    ldr     r9, [sp, #F_MAKEUP]
    mulshl  r12, r7, r9, r11, 7     @ the total gain
    mulshl  r10, r12, lr, r11, 3
    ldr     r11, [sp, #F_FULL]
    cmp     r10, r11
    bgt     8f                      @ the peak would pass full scale
9:
    ldr     r10, [sp, #F_LLEFT]
    cmp     r10, #0
    ble     10f
    ldr     r11, [sp, #F_LSTEP]     @ the ramp
    subs    r7, r7, r11
    movlt   r7, #0
    sub     r10, r10, #1
    str     r10, [sp, #F_LLEFT]
    ldr     r9, [sp, #F_MAKEUP]
    mulshl  r12, r7, r9, r11, 7
10:
    ldr     r8, [r3]                @ the frame going out
.if \chans == 2
    ldr     r9, [r3, #LINE]
    eor     r10, r8, r8, asr #31
    eor     r11, r9, r9, asr #31
    cmp     r11, r10
    movgt   r10, r11                @ its peak
.else
    eor     r10, r8, r8, asr #31
.endif
    mulshl  lr, r12, r10, r11, 3
    ldr     r11, [sp, #F_FULL]
    cmp     lr, r11
    bgt     11f                     @ it would pass full scale
12:
    mulshl  r11, r12, r8, r10, 7
    str     r11, [r0]
.if \chans == 2
    mulshl  r11, r12, r9, r10, 7
    str     r11, [r1]
.endif
    add     r0, r0, #4
.if \chans == 2
    add     r1, r1, #4
.endif
    add     r3, r3, #4
    ldr     r8, [sp, #F_END]
    cmp     r0, r8
    blo     1b
    b       .cmp_wrap
8:  @ start or steepen the ramp, and hold the release until the peak is out
    stmfd   sp!, { r0-r3 }
    ldr     r0, [sp, #F_S + 16]
    mov     r1, r7
    mov     r2, lr
    bl      compressor_limit_step
    mov     r8, r0
    ldmfd   sp!, { r0-r3 }
    ldr     r10, [sp, #F_LLEFT]
    ldr     r11, [sp, #F_LSTEP]
    cmp     r10, #0
    movle   r11, r8
    cmp     r8, r11
    movgt   r11, r8
    str     r11, [sp, #F_LSTEP]
    ldr     r10, [sp, #F_DTIME]
    str     r10, [sp, #F_LLEFT]
    str     r10, [sp, #F_HOLD]
    b       9b
11: @ the gain down to what holds the frame going out, and the release waits
    stmfd   sp!, { r0-r3 }
    ldr     r0, [sp, #F_S + 16]
    mov     r1, r10
    bl      compressor_limit_most
    mov     r7, r0
    ldmfd   sp!, { r0-r3 }
    ldr     r10, [sp, #F_DTIME]
    str     r10, [sp, #F_HOLD]
    ldr     r10, [sp, #F_MAKEUP]
    mulshl  r12, r7, r10, r11, 7
    b       12b
.endm

/* (c, l, r, count) */
    .global compressor_frames
    .type   compressor_frames, %function
compressor_frames:
    stmfd   sp!, { r4-r11, lr }
    sub     sp, sp, #F_SIZE
    str     r0, [sp, #F_S]
    str     r3, [sp, #F_LEFT]
    mov     r12, r0
    mov     r0, r1
    mov     r1, r2
    ldmia   r12!, { r2-r9 }
    stmia   sp, { r2-r9 }
    add     r5, r5, #11
    mov     r6, #1
    mov     r6, r6, lsl r5
    str     r6, [sp, #F_FULL]       @ 1 << (shift + 11)
    ldmia   r12!, { r2-r5 }
    add     r6, sp, #F_MAKEUP
    stmia   r6, { r2-r5 }
    ldmia   r12, { r4-r11 }         @ hpfx1 .. gain, lines, write, read, chans
    ldr     r12, [r12, #S_LLEFT - S_STATE]
    str     r12, [sp, #F_LLEFT]
    str     r8, [sp, #F_START]
    add     r2, r8, r9, lsl #2
    add     r3, r8, r10, lsl #2
    ldr     r12, =compressor_loop_1
    cmp     r11, #2
    ldreq   r12, =compressor_loop_2
    str     r12, [sp, #F_LOOP]

    @ A run is as long as the frames left, and no longer than either
    @ position has before the line's end
.cmp_run:
    ldr     r8, [sp, #F_LEFT]
    cmp     r8, #0
    ble     .cmp_done
    ldr     r9, [sp, #F_START]
    add     r9, r9, #LINE
    sub     r10, r9, r2
    cmp     r8, r10, asr #2
    movgt   r8, r10, asr #2
    sub     r10, r9, r3
    cmp     r8, r10, asr #2
    movgt   r8, r10, asr #2
    ldr     r9, [sp, #F_LEFT]
    sub     r9, r9, r8
    str     r9, [sp, #F_LEFT]
    add     r9, r0, r8, lsl #2
    str     r9, [sp, #F_END]
    ldr     pc, [sp, #F_LOOP]

.cmp_wrap:
    ldr     r9, [sp, #F_START]
    add     r9, r9, #LINE
    cmp     r2, r9
    subhs   r2, r2, #LINE
    cmp     r3, r9
    subhs   r3, r3, #LINE
    b       .cmp_run

.cmp_done:
    ldr     r12, [sp, #F_S]
    ldr     r8, [sp, #F_START]
    sub     r9, r2, r8
    sub     r10, r3, r8
    mov     r9, r9, asr #2
    mov     r10, r10, asr #2
    add     r11, r12, #S_STATE
    stmia   r11, { r4-r7 }
    str     r9, [r12, #S_WRITE]
    str     r10, [r12, #S_READ]
    ldr     r8, [sp, #F_HOLD]
    str     r8, [r12, #F_HOLD]      @ the frame's first twelve are the run's
    ldr     r8, [sp, #F_LSTEP]
    str     r8, [r12, #F_LSTEP]
    ldr     r8, [sp, #F_LLEFT]
    str     r8, [r12, #S_LLEFT]
    add     sp, sp, #F_SIZE
    ldmpc   regs=r4-r11
    .ltorg

    frames  1
    frames  2
    .size   compressor_frames, .-compressor_frames

#endif /* CPU_ARM_MICRO */
