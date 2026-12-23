/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * room_frames() in ARM assembly, with room_frames.c's output: one frame
 * loop per width and one at half rate, chosen once a call. Each tap is
 * loaded once and read from both lines: a from the left, b from the right,
 * which is the left ear's own speaker and the right ear's other one.
 *
 * room_tail() in ARM assembly, with room_frames.c's output.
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
#include "room_frames.h"

    .syntax unified

#ifndef CPU_ARM_MICRO
    .section    .text, "ax",%progbits

/* Tap classes: own speaker ipsi, own contra, other ipsi, other contra */
#define OI 0
#define OC 1
#define XI 2
#define XC 3

/* The stack frame: the run's coefficients, y, phase, prev and shifts,
   copied in for the call */
#define F_COEFS 0
#define F_Y     12
#define F_LK    28                          /* l less twice p, and r's */
#define F_RK    32
#define F_TAPS  36
#define F_END   40                          /* p's end */
#define F_S     44
#define F_PHASE 48
#define F_PREV  52
#define F_LSH   60                          /* shift, to the lines */
#define F_WSH   64                          /* wet_shift */
#define F_SIZE  72

/* One tap's pair of products: a and b read through its delays, into the
   left and right ears' accumulators by its class. The first tap of OI and
   OC starts their sums. */
.macro  tap dl, dr, g, class, first
    ldrsh   r9, [r0, -\dl]
    ldrsh   r10, [r0, -\dr]
.if \class == OI
.if \first
    mul     r2, r9, \g
    mul     r4, r10, \g
.else
    mla     r2, r9, \g, r2
    mla     r4, r10, \g, r4
.endif
.elseif \class == OC
    mul     r3, r9, \g
    mul     r5, r10, \g
.elseif \class == XI
    mla     r2, r10, \g, r2
    mla     r4, r9, \g, r4
.else
    mla     r3, r10, \g, r3
    mla     r5, r9, \g, r5
.endif
.endm

/* Two taps from the table */
.macro  pair c1, f1, c2, f2
    ldmia   r1!, { r6-r8, r11, r12, lr }
    tap     r6, r7, r8, \c1, \f1
    tap     r11, r12, lr, \c2, \f2
.endm

/* All a width's taps: r2/r3 left ipsi/contra, r4/r5 right */
.macro  taps width
.if \width == 8
    pair    OI, 1, OI, 0
    pair    OI, 0, OC, 1
    pair    XI, 0, XC, 0
    pair    XC, 0, XC, 0
.elseif \width == 6
    pair    OI, 1, OI, 0
    pair    OC, 1, XI, 0
    pair    XC, 0, XC, 0
.else
    pair    OI, 1, OC, 1
    pair    XI, 0, XC, 0
.endif
.endm

/* The sums to the buffer's depth and through the filters, r6 a_head, r7
   a_wall, r8 dry, r9-r12 y from the frame, r1 and lr the products; y is
   stored back. HALF leaves the old and new wall outputs' sums in r2 and
   r4. */
.macro  filters half
    ldmia   sp, { r6-r12 }
    ldr     r1, [sp, #F_WSH]
    mov     r2, r2, asr r1
    mov     r3, r3, asr r1
    mov     r4, r4, asr r1
    mov     r5, r5, asr r1
    sub     r3, r3, r9                      @ left: contra through the head
    smull   r1, lr, r3, r6
    add     r9, r9, lr, lsl #1
    add     r2, r9, r2                      @ and all through the walls
    sub     r2, r2, r10
    smull   r1, lr, r2, r7
.if \half
    add     r3, r10, lr, lsl #1
    add     r2, r10, r3
    mov     r10, r3
.else
    add     r10, r10, lr, lsl #1
.endif
    sub     r5, r5, r11                     @ right, the same
    smull   r1, lr, r5, r6
    add     r11, r11, lr, lsl #1
    add     r4, r11, r4
    sub     r4, r4, r12
    smull   r1, lr, r4, r7
.if \half
    add     r5, r12, lr, lsl #1
    add     r4, r12, r5
    mov     r12, r5
.else
    add     r12, r12, lr, lsl #1
.endif
    add     r1, sp, #F_Y
    stmia   r1, { r9-r12 }
.endm

/* x in \x shifted down by \s and saturated to 16 bits into \t, with \u
   spare */
.macro  sat16 t, u, x, s
    mov     \t, \x, asr \s
    mov     \u, \t, asr #15
    teq     \u, \t, asr #31
    movne   \t, \t, asr #31
    eorne   \t, \t, #0x7f00
    eorne   \t, \t, #0x00ff
.endm

/* One channel out: dry * x plus the wet sound in \wet, through \k (lK or
   rK), and x into its line at \line, shifted down by r1. HALF writes the
   mean of x and the channel's last input, at \prev in the frame. */
.macro  out wet, k, line, half, prev
    ldr     r2, [\k, r0, lsl #1]
    smull   r3, lr, r2, r8
    add     r3, \wet, lr, lsl #1
    str     r3, [\k, r0, lsl #1]
.if \half
    ldr     r3, [sp, #\prev]
    str     r2, [sp, #\prev]
    mov     r3, r3, asr #1
    add     r2, r3, r2, asr #1
.endif
    sat16   r3, r4, r2, r1
    strh    r3, [\line]
.endm

/* Both channels out: r10 and r12 wet, r8 dry */
.macro  outs half
    add     r1, sp, #F_LK
    ldmia   r1, { r6, r7 }
    ldr     r1, [sp, #F_LSH]
    out     r10, r6, r0, \half, F_PREV
    add     r5, r0, #ROOM_GAP
    out     r12, r7, r5, \half, (F_PREV+4)
.endm

/* The next frame, while there is one */
.macro  next
    add     r0, r0, #2
    ldr     r1, [sp, #F_END]
    cmp     r0, r1
    ldrlo   r1, [sp, #F_TAPS]
.endm

/* The frame loop for a width, to .room_exit. The buffers are reached from
   p: l + 4i is lK + 2p. */
.macro  frames width
1:
    taps    \width
    filters 0
    outs    0
    next
    blo     1b
    b       .room_exit
.endm

/* (s, l, r, n) */
    .global room_frames
    .type   room_frames, %function
room_frames:
    stmfd   sp!, { r4-r11, lr }
    sub     sp, sp, #F_SIZE
    ldr     r12, [r0, #RR_P]
    add     r4, r0, #RR_COEFS
    ldmia   r4, { r4-r10 }                  @ coefficients and y
    stmia   sp, { r4-r10 }
    add     r4, r0, #RR_PHASE
    ldmia   r4, { r4-r8 }                   @ phase, prev, shifts
    add     r9, sp, #F_PHASE
    stmia   r9, { r4-r8 }
    sub     r4, r1, r12, lsl #1
    sub     r5, r2, r12, lsl #1
    add     r6, r0, #RR_TAPS
    add     r7, r12, r3, lsl #1
    mov     r8, r0
    add     r9, sp, #F_LK
    stmia   r9, { r4-r8 }
    ldr     r10, [r0, #RR_HALF]
    ldr     r11, [r0, #RR_WIDTH]
    mov     r1, r6
    mov     r0, r12
    cmp     r10, #0
    bne     .room_half
    cmp     r11, #6
    blo     .room_w4
    beq     .room_w6
    frames  8
.room_w6:
    frames  6
.room_w4:
    frames  4

    @ Half rate, in pairs: the reflections and the midpoint on the first
    @ frame, the new wet sound on the second, held in r9 and r11. A call
    @ that starts between two does that frame first; one that ends after
    @ the first of a pair leaves phase 1.
.room_half:
    ldr     r2, [sp, #F_PHASE]
    cmp     r2, #0
    beq     .room_pair
    ldr     r8, [sp, #F_COEFS + 8]          @ dry
    ldr     r10, [sp, #F_Y + 4]
    ldr     r12, [sp, #F_Y + 12]
    mov     r2, #0
    str     r2, [sp, #F_PHASE]
    outs    1
    next
    bhs     .room_exit
.room_pair:
    taps    8
    filters 1
    mov     r9, r10
    mov     r11, r12
    mov     r10, r2, asr #1
    mov     r12, r4, asr #1
    outs    1
    add     r0, r0, #2
    ldr     r1, [sp, #F_END]
    cmp     r0, r1
    movhs   r2, #1
    strhs   r2, [sp, #F_PHASE]
    bhs     .room_exit
    mov     r10, r9
    mov     r12, r11
    outs    1
    next
    blo     .room_pair

.room_exit:
    ldr     r1, [sp, #F_S]
    str     r0, [r1, #RR_P]
    add     r2, sp, #F_Y
    ldmia   r2, { r3-r6 }
    add     r7, r1, #RR_Y
    stmia   r7, { r3-r6 }
    add     r2, sp, #F_PHASE
    ldmia   r2, { r3-r5 }
    add     r7, r1, #RR_PHASE
    stmia   r7, { r3-r5 }
    add     sp, sp, #F_SIZE
    ldmpc   regs=r4-r11
    .size   room_frames, .-room_frames

/* room_tail()'s stack frame: the lengths, the damping and the gains. A
   frame index and a length are both kept shifted up by 21, so a read
   position wraps on its own and shifts down to a byte offset in a line. */
#define T_LINE  (TAIL_STRIDE * 2)                   /* line to line, bytes */
#define T_L     0                           /* L0, L1, L2, then a */
#define T_L3    16
#define T_FB    20
#define T_OUT   36
#define T_END   40                          /* l's end */
#define T_T     44
#define T_SH    48                          /* shift */
#define T_SIZE  56

/* Line k's sample through its delay \L, through the damping in r11, into
   its state \d */
.macro  damp L, k, d
    sub     \L, r0, \L
    add     \L, r7, \L, lsr #20
.if \k
    add     \L, \L, #\k*T_LINE
.endif
    ldrsh   \L, [\L]
    rsb     \L, \d, \L, lsl #12
    smull   r12, lr, \L, r11
    add     \d, \d, lr, lsl #1
.endm

/* x in \x saturated to 16 bits into \t */
.macro  clip16 t, x
    mov     \t, \x, asr #27
    teq     \t, \x, asr #31
    mov     \t, \x, asr #12
    mvnne   \t, \x, asr #31
    eorne   \t, \t, #0x8000
.endm

/* (t, l, r, n): r0 the frame, r1 and r2 l and r, r3-r6 d, r7 the lines */
    .global room_tail
    .type   room_tail, %function
room_tail:
    stmfd   sp!, { r4-r11, lr }
    sub     sp, sp, #T_SIZE
    mov     r12, r0
    str     r12, [sp, #T_T]
    add     r3, r1, r3, lsl #2
    str     r3, [sp, #T_END]
    add     r0, r12, #RT_LEN
    ldmia   r0, { r3-r6 }
    mov     r3, r3, lsl #21
    mov     r4, r4, lsl #21
    mov     r5, r5, lsl #21
    mov     r6, r6, lsl #21
    str     r6, [sp, #T_L3]
    ldr     r6, [r12, #RT_DAMP]
    stmia   sp, { r3-r6 }
    add     r0, r12, #RT_FB
    ldmia   r0, { r3-r6 }
    add     r0, sp, #T_FB
    stmia   r0, { r3-r6 }
    ldr     r3, [r12, #RT_OUT]
    str     r3, [sp, #T_OUT]
    ldr     r3, [r12, #RT_SHIFT]
    str     r3, [sp, #T_SH]
    ldr     r7, [r12, #RT_LINES]
    ldr     r0, [r12, #RT_W]
    mov     r0, r0, lsl #21
    add     r3, r12, #RT_D
    ldmia   r3, { r3-r6 }
    ldr     r12, [sp, #T_END]
    cmp     r1, r12
    bhs     .tail_exit

1:
    add     lr, sp, #T_L
    ldmia   lr, { r8-r11 }                  @ L0, L1, L2, a
    damp    r8, 0, r3
    damp    r9, 1, r4
    damp    r10, 2, r5
    ldr     r8, [sp, #T_L3]
    damp    r8, 3, r6

    ldr     r8, [r1]                        @ the tail out, lines 0 and 2
    ldr     r9, [r2]                        @ left and 1 and 3 right
    ldr     r10, [sp, #T_OUT]
    add     r11, r3, r5
    smull   r12, lr, r11, r10
    add     r11, r4, r6
    smull   r12, r10, r11, r10
    ldr     r12, [sp, #T_SH]                @ out up by the shift, and
    add     r11, r12, #1                    @ the sound in down
    add     lr, r8, lr, lsl r11
    str     lr, [r1], #4
    add     lr, r9, r10, lsl r11
    str     lr, [r2], #4
    mov     r8, r8, asr r12
    mov     r9, r9, asr r12

    @ Back into the lines through the mix, r10 stepping between them: 0
    @ and 2 from the sums, with the left in r8; 1 and 3 from the
    @ differences, the right in r9. Each butterfly's second output is its
    @ first less twice b.
    add     r10, r3, r4
    add     r11, r5, r6
    add     r10, r10, r11
    sub     r11, r10, r11, lsl #1
    ldr     r12, [sp, #T_FB]
    smull   lr, r12, r10, r12
    add     r12, r8, r12, lsl #1
    clip16  lr, r12
    add     r10, r7, r0, lsr #20
    strh    lr, [r10]
    ldr     r12, [sp, #T_FB + 8]
    smull   lr, r12, r11, r12
    add     r12, r8, r12, lsl #1
    clip16  lr, r12
    add     r10, r10, #2*T_LINE
    strh    lr, [r10]
    sub     r11, r3, r4
    sub     r12, r5, r6
    add     r11, r11, r12
    sub     r12, r11, r12, lsl #1
    ldr     r8, [sp, #T_FB + 4]
    smull   lr, r8, r11, r8
    add     r8, r9, r8, lsl #1
    clip16  lr, r8
    sub     r10, r10, #T_LINE
    strh    lr, [r10]
    ldr     r8, [sp, #T_FB + 12]
    smull   lr, r8, r12, r8
    add     r8, r9, r8, lsl #1
    clip16  lr, r8
    add     r10, r10, #2*T_LINE
    strh    lr, [r10]

    add     r0, r0, #(1 << 21)
    ldr     r12, [sp, #T_END]
    cmp     r1, r12
    blo     1b

.tail_exit:
    ldr     r12, [sp, #T_T]
    mov     r0, r0, lsr #21
    str     r0, [r12, #RT_W]
    add     r12, r12, #RT_D
    stmia   r12, { r3-r6 }
    add     sp, sp, #T_SIZE
    ldmpc   regs=r4-r11
    .size   room_tail, .-room_tail

#endif /* CPU_ARM_MICRO */
