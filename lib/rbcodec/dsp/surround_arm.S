/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * surround_frames() in ARM assembly, with surround_frames.c's output. The
 * frames go in runs that end where the nearest ring wraps, so the frame
 * loop tests no head; there is one frame loop for each combination of side
 * only, balance and mix, chosen once a call. A division by 100 or 200 is a
 * multiply by 0x51eb851f and a shift, plus one for a negative dividend,
 * which is C's truncation.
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

/* struct surround_run */
#define S_BAL       16
#define S_MIX       20
#define S_SIDE      24
#define S_RING      28
#define S_LEN       44
#define S_HEAD      60

/* The stack frame */
#define F_T1        0                       /* the four coefficients */
#define F_T2        4
#define F_B         8
#define F_H         12
#define F_M         16                      /* the division's multiplier */
#define F_BAL       20                      /* negated for side only */
#define F_MIX       24
#define F_DRY       28                      /* 100 less the mix */
#define F_MID       32
#define F_END       36                      /* the run's end in l */
#define F_LEFT      40                      /* frames after the run */
#define F_S         44
#define F_LOOP      48
#define F_STARTS    52
#define F_ENDS      68
#define F_SIZE      84

/* d = n / 100 (shift 5) or n / 200 (shift 6), with m the multiplier and
   t scratch */
.macro  div d, n, m, t, shift
    smull   \t, \d, \n, \m
    mov     \d, \d, asr #\shift
    sub     \d, \d, \n, asr #31
.endm

/* d = FRACMUL(n, c), with t scratch */
.macro  fracmul d, n, c, t
    smull   \t, \d, \n, \c
    mov     \d, \d, lsl #1
    orr     \d, \d, \t, lsr #31
.endm

/* One frame loop. In it: r0 l, r1 r, r2 the pairs, r3-r5 the other rings,
   r6 t0, r7 the right sample, r10 t1, r11 the high band in, r12 the low
   band in, r8, r9 and r14 scratch. */
.macro  frames side, bal, mix
surround_loop_\side\()\bal\()\mix:
1:
.if \side
    ldr     r6, [r0]
    ldr     r7, [r1]
    sub     r8, r6, r7              @ side
    add     r9, r6, r6, lsr #31
    mov     r9, r9, asr #1
    add     r10, r7, r7, lsr #31
    add     r9, r9, r10, asr #1     @ mid
    str     r9, [sp, #F_MID]
    add     r6, r8, r8, lsr #31
    mov     r6, r6, asr #1          @ t0 = side / 2
    rsb     r8, r8, #0
    ldr     r12, [sp, #F_T1]
    fracmul r10, r8, r12, r9
    add     r10, r10, r10, lsr #31
    mov     r10, r10, asr #1
    fracmul r11, r7, r12, r9        @ f1
    sub     r12, r7, r11            @ the low band in
    ldr     r14, [sp, #F_T2]
    fracmul r11, r8, r14, r9
    add     r11, r11, r11, lsr #31
    sub     r10, r10, r11, asr #1   @ t1
    fracmul r11, r7, r14, r9        @ f2, the high band in
.else
    ldr     r6, [r0]                @ t0
    ldr     r7, [r1]
    ldr     r8, [sp, #F_T1]
    fracmul r10, r7, r8, r9         @ f1
    ldr     r8, [sp, #F_T2]
    fracmul r11, r7, r8, r9         @ f2, the high band in
    sub     r12, r7, r10            @ the low band in
    sub     r10, r10, r11           @ t1
.endif
    ldr     r8, [sp, #F_M]
    div     r14, r10, r8, r9, 5
    add     r9, r14, r14, lsl #5
    add     r9, r9, r14, lsl #1
    rsb     r9, r9, #0              @ the crossfeed in, t1 / 100 * -35
    ldmia   r2, { r8, r14 }         @ the crossfeed and the high band out
    stmia   r2!, { r9, r11 }
    add     r6, r6, r8
    ldr     r8, [r3]
    str     r12, [r3], #4
    add     r10, r10, r8
    ldr     r8, [sp, #F_B]
    fracmul r11, r10, r8, r9
    mov     r10, r11
    fracmul r11, r7, r8, r9
    sub     r11, r7, r11            @ the band under half the low cutoff in
    ldr     r8, [r4]
    str     r11, [r4], #4
    add     r10, r10, r8
    add     r10, r10, r14
    ldr     r8, [sp, #F_H]
    fracmul r11, r10, r8, r9
    sub     r10, r10, r11
    fracmul r11, r7, r8, r9         @ the doubled high band in
    ldr     r8, [r5]
    str     r11, [r5], #4
    add     r10, r10, r8
.if \bal
    ldr     r12, [sp, #F_BAL]
    ldr     r8, [sp, #F_M]
    div     r11, r6, r8, r9, 6
    mul     r9, r11, r12
    sub     r6, r6, r9
    div     r11, r10, r8, r9, 6
    mul     r9, r11, r12
    add     r10, r10, r9
.endif
.if \side
    ldr     r8, [sp, #F_MID]
    add     r6, r6, r8
    add     r10, r10, r8
.endif
.if \mix
    ldr     r8, [sp, #F_M]
    ldr     r12, [sp, #F_MIX]
    div     r11, r6, r8, r9, 5
    mul     r6, r11, r12
    div     r11, r10, r8, r9, 5
    mul     r10, r11, r12
    ldr     r12, [sp, #F_DRY]
    ldr     r14, [r0]
    div     r11, r14, r8, r9, 5
    mla     r6, r11, r12, r6
    div     r11, r7, r8, r9, 5
    mla     r10, r11, r12, r10
.endif
    str     r6, [r0], #4
    str     r10, [r1], #4
    ldr     r8, [sp, #F_END]
    cmp     r0, r8
    blo     1b
    b       .sur_wrap
.endm

/* (s, l, r, count) */
    .global surround_frames
    .type   surround_frames, %function
surround_frames:
    stmfd   sp!, { r4-r11, lr }
    sub     sp, sp, #F_SIZE
    str     r0, [sp, #F_S]
    str     r3, [sp, #F_LEFT]
    mov     r12, r0
    mov     r0, r1
    mov     r1, r2
    ldmia   r12, { r4-r7 }
    stmia   sp, { r4-r7 }           @ the coefficients
    ldr     r4, =0x51eb851f
    str     r4, [sp, #F_M]
    ldr     r4, [r12, #S_BAL]
    ldr     r5, [r12, #S_MIX]
    ldr     r6, [r12, #S_SIDE]
    str     r5, [sp, #F_MIX]
    rsb     r7, r5, #100
    str     r7, [sp, #F_DRY]
    cmp     r6, #0
    movne   r6, #1
    rsbne   r7, r4, #0
    moveq   r7, r4
    str     r7, [sp, #F_BAL]
    cmp     r4, #0
    orrgt   r6, r6, #2
    cmp     r5, #100
    orrne   r6, r6, #4
    adr     r7, .sur_loops
    ldr     r7, [r7, r6, lsl #2]
    str     r7, [sp, #F_LOOP]
    add     r8, r12, #S_RING
    ldmia   r8, { r4-r7 }           @ starts
    add     r8, sp, #F_STARTS
    stmia   r8, { r4-r7 }
    add     r8, r12, #S_LEN
    ldmia   r8, { r8-r11 }
    add     r8, r4, r8, lsl #3
    add     r9, r5, r9, lsl #2
    add     r10, r6, r10, lsl #2
    add     r11, r7, r11, lsl #2
    add     r2, sp, #F_ENDS
    stmia   r2, { r8-r11 }          @ ends
    add     r12, r12, #S_HEAD
    ldmia   r12, { r8-r11 }         @ heads
    add     r2, r4, r8, lsl #3
    add     r3, r5, r9, lsl #2
    add     r4, r6, r10, lsl #2
    add     r5, r7, r11, lsl #2

    @ A run is as long as the frames left, and no longer than any ring has
    @ before its end; at least one, for a ring whose length dropped under
    @ its head.
.sur_run:
    ldr     r6, [sp, #F_LEFT]
    cmp     r6, #0
    ble     .sur_done
    add     r7, sp, #F_ENDS
    ldmia   r7, { r7-r10 }
    sub     r7, r7, r2
    mov     r7, r7, asr #3
    cmp     r7, #1
    movlt   r7, #1
    cmp     r6, r7
    movgt   r6, r7
    sub     r8, r8, r3
    mov     r8, r8, asr #2
    cmp     r8, #1
    movlt   r8, #1
    cmp     r6, r8
    movgt   r6, r8
    sub     r9, r9, r4
    mov     r9, r9, asr #2
    cmp     r9, #1
    movlt   r9, #1
    cmp     r6, r9
    movgt   r6, r9
    sub     r10, r10, r5
    mov     r10, r10, asr #2
    cmp     r10, #1
    movlt   r10, #1
    cmp     r6, r10
    movgt   r6, r10
    ldr     r7, [sp, #F_LEFT]
    sub     r7, r7, r6
    str     r7, [sp, #F_LEFT]
    add     r7, r0, r6, lsl #2
    str     r7, [sp, #F_END]
    ldr     pc, [sp, #F_LOOP]

.sur_wrap:
    add     r7, sp, #F_ENDS
    ldmia   r7, { r7-r10 }
    cmp     r2, r7
    ldrhs   r2, [sp, #F_STARTS]
    cmp     r3, r8
    ldrhs   r3, [sp, #F_STARTS + 4]
    cmp     r4, r9
    ldrhs   r4, [sp, #F_STARTS + 8]
    cmp     r5, r10
    ldrhs   r5, [sp, #F_STARTS + 12]
    b       .sur_run

.sur_done:
    add     r7, sp, #F_STARTS
    ldmia   r7, { r7-r10 }
    sub     r2, r2, r7
    sub     r3, r3, r8
    sub     r4, r4, r9
    sub     r5, r5, r10
    mov     r2, r2, asr #3
    mov     r3, r3, asr #2
    mov     r4, r4, asr #2
    mov     r5, r5, asr #2
    ldr     r12, [sp, #F_S]
    add     r12, r12, #S_HEAD
    stmia   r12, { r2-r5 }
    add     sp, sp, #F_SIZE
    ldmpc   regs=r4-r11

    @ by side only | balance << 1 | mix << 2
.sur_loops:
    .word   surround_loop_000
    .word   surround_loop_100
    .word   surround_loop_010
    .word   surround_loop_110
    .word   surround_loop_001
    .word   surround_loop_101
    .word   surround_loop_011
    .word   surround_loop_111
    .ltorg

    frames  0, 0, 0
    frames  1, 0, 0
    frames  0, 1, 0
    frames  1, 1, 0
    frames  0, 0, 1
    frames  1, 0, 1
    frames  0, 1, 1
    frames  1, 1, 1
    .size   surround_frames, .-surround_frames

#endif /* CPU_ARM_MICRO */
