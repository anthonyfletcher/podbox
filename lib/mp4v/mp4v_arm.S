/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 PodBox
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

/* lib/mp4v's hot kernels in ARMv5TE, bit-exact with the C they replace
 * (MP4V_ARM in mp4v_int.h):
 *
 *   mp4v_idct_put/add  the 8x8 IDCT of mp4v_idct.c: rows in place with
 *                      SMULxy on the coefficient pairs, columns in place,
 *                      then a pass that clips each row into the picture
 *   mp4v_mc_arm        mc()'s copy and half-pel averages, four pixels to a
 *                      word, from a source of any alignment
 *   mp4v_mc8_arm       mc_eighth()'s bilinear filter, two pixels to a word
 *                      in 16-bit lanes
 *   mp4v_avg_arm       a B-VOP's average of its two predictions
 *
 * A source row is read as aligned words, each four pixels taken from two
 * of them by register shifts (a shift by 32 gives 0, so an aligned source
 * needs no case of its own). The vertical filters keep the previous row's
 * words in 32 bytes of stack. */

#if defined(__arm__) && defined(__ARM_FEATURE_DSP) && !defined(__thumb__)

#define W1  22725
#define W2  21407
#define W3  19266
#define W4  16383
#define W5  12873
#define W6  8867
#define W7  4520

#define PAIR(lo, hi) (((lo) & 0xffff) | (((hi) & 0xffff) << 16))

    .text
    .align  2

/* ------------------------------------------------------------------ *
 * IDCT                                                               *
 * ------------------------------------------------------------------ */

/* a0..a3 (r10, r11, r12, r3) from the even coefficients in the bottom
 * halves of r4..r7; col adds the column pass's rounding, W4 * 32 */
.macro IDCT_A col
    ldr     r8, =PAIR(W4, W2)
    ldr     r9, =W6
    smulbb  r10, r8, r4
    .if \col
    add     r10, r10, #0x80000
    sub     r10, r10, #0x20
    .else
    add     r10, r10, #1024
    .endif
    smultb  r0, r8, r5
    smulbb  r1, r9, r5
    add     r11, r10, r1
    sub     r12, r10, r1
    sub     r3, r10, r0
    add     r10, r10, r0
    smulbb  r0, r8, r6
    add     r10, r10, r0
    sub     r11, r11, r0
    sub     r12, r12, r0
    add     r3, r3, r0
    smulbb  r0, r9, r7
    smultb  r1, r8, r7
    add     r10, r10, r0
    sub     r11, r11, r1
    add     r12, r12, r1
    sub     r3, r3, r0
.endm

/* r0 = c1 * x1 + c3 * x3 + c5 * x5 + c7 * x7, the odd coefficients in
 * half h (t or b) of r4..r7 */
.macro IDCT_B c1, c3, c5, c7, h
    ldr     r8, =PAIR(\c1, \c3)
    ldr     r9, =PAIR(\c5, \c7)
    smulb\h r0, r8, r4
    smlat\h r0, r8, r5, r0
    smlab\h r0, r9, r6, r0
    smlat\h r0, r9, r7, r0
.endm

/* Rows in place, r2 the block; uses r0, r1, r3-r12, lr and [sp, #12] */
.macro IDCT_ROWS
    add     r0, r2, #128
    str     r0, [sp, #12]
1:
    ldmia   r2, {r4-r7}
    orr     r0, r5, r6
    orr     r0, r0, r7
    orrs    r0, r0, r4, lsr #16
    bne     2f
    teq     r4, #0
    beq     3f
    /* the DC alone: every coefficient (int16_t)(x0 * 8) */
    mov     r0, r4, lsl #19
    orr     r4, r0, r0, lsr #16
    mov     r5, r4
    mov     r6, r4
    mov     r7, r4
    stmia   r2, {r4-r7}
    b       3f
2:
    IDCT_A  0
    IDCT_B  W1, W3, W5, W7, t
    add     r1, r10, r0
    sub     r10, r10, r0
    IDCT_B  W3, -W7, -W1, -W5, t
    mov     r1, r1, lsl #5
    mov     r1, r1, lsr #16
    add     lr, r11, r0
    mov     lr, lr, asr #11
    orr     r1, r1, lr, lsl #16
    sub     r11, r11, r0
    mov     r11, r11, lsl #5
    mov     r11, r11, lsr #16
    mov     r10, r10, asr #11
    orr     r10, r11, r10, lsl #16
    IDCT_B  W5, -W1, W7, W3, t
    add     r11, r12, r0
    sub     r12, r12, r0
    IDCT_B  W7, -W5, W3, -W1, t
    add     lr, r3, r0
    sub     r3, r3, r0
    mov     r11, r11, lsl #5
    mov     r11, r11, lsr #16
    mov     lr, lr, asr #11
    orr     r11, r11, lr, lsl #16
    mov     r3, r3, lsl #5
    mov     r3, r3, lsr #16
    mov     r12, r12, asr #11
    orr     r3, r3, r12, lsl #16
    str     r1, [r2]
    str     r11, [r2, #4]
    str     r3, [r2, #8]
    str     r10, [r2, #12]
3:
    ldr     r0, [sp, #12]
    add     r2, r2, #16
    cmp     r2, r0
    bne     1b
.endm

/* Columns in place, each value (a + b) >> 20 as int16_t; r2 the block */
.macro IDCT_COLS
    add     lr, r2, #16
1:
    ldrsh   r4, [r2, #0]
    ldrsh   r5, [r2, #32]
    ldrsh   r6, [r2, #64]
    ldrsh   r7, [r2, #96]
    IDCT_A  1
    ldrsh   r4, [r2, #16]
    ldrsh   r5, [r2, #48]
    ldrsh   r6, [r2, #80]
    ldrsh   r7, [r2, #112]
    IDCT_B  W1, W3, W5, W7, b
    add     r1, r10, r0
    sub     r10, r10, r0
    mov     r1, r1, asr #20
    mov     r10, r10, asr #20
    strh    r1, [r2, #0]
    strh    r10, [r2, #112]
    IDCT_B  W3, -W7, -W1, -W5, b
    add     r1, r11, r0
    sub     r11, r11, r0
    mov     r1, r1, asr #20
    mov     r11, r11, asr #20
    strh    r1, [r2, #16]
    strh    r11, [r2, #96]
    IDCT_B  W5, -W1, W7, W3, b
    add     r1, r12, r0
    sub     r12, r12, r0
    mov     r1, r1, asr #20
    mov     r12, r12, asr #20
    strh    r1, [r2, #32]
    strh    r12, [r2, #80]
    IDCT_B  W7, -W5, W3, -W1, b
    add     r1, r3, r0
    sub     r3, r3, r0
    mov     r1, r1, asr #20
    mov     r3, r3, asr #20
    strh    r1, [r2, #48]
    strh    r3, [r2, #64]
    add     r2, r2, #2
    cmp     r2, lr
    bne     1b
.endm

/* reg clipped to 0..255 */
.macro CLIP reg
    cmp     \reg, #256
    mvnhs   \reg, \reg, asr #31
    and     \reg, \reg, #255
.endm

/* out = four pixels, the int16_t values in wa (two) and wb (two) clipped */
.macro PUT4 out, wa, wb
    mov     r10, \wa, lsl #16
    mov     r10, r10, asr #16
    CLIP    r10
    mov     r11, \wa, asr #16
    CLIP    r11
    orr     \out, r10, r11, lsl #8
    mov     r10, \wb, lsl #16
    mov     r10, r10, asr #16
    CLIP    r10
    mov     r11, \wb, asr #16
    CLIP    r11
    orr     \out, \out, r10, lsl #16
    orr     \out, \out, r11, lsl #24
.endm

/* dw += the int16_t values in wa and wb, pixel by pixel, clipped */
.macro ADD4 dw, wa, wb
    and     r10, \dw, #255
    mov     r11, \wa, lsl #16
    add     r10, r10, r11, asr #16
    CLIP    r10
    mov     r12, r10
    mov     r10, \dw, lsr #8
    and     r10, r10, #255
    add     r10, r10, \wa, asr #16
    CLIP    r10
    orr     r12, r12, r10, lsl #8
    mov     r10, \dw, lsr #16
    and     r10, r10, #255
    mov     r11, \wb, lsl #16
    add     r10, r10, r11, asr #16
    CLIP    r10
    orr     r12, r12, r10, lsl #16
    mov     r10, \dw, lsr #24
    add     r10, r10, \wb, asr #16
    CLIP    r10
    orr     \dw, r12, r10, lsl #24
.endm

/* void mp4v_idct_put(uint8_t *dst, int stride, int16_t *block) */
    .global mp4v_idct_put
    .type   mp4v_idct_put, %function
mp4v_idct_put:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #16
    stmia   sp, {r0-r2}
    IDCT_ROWS
    ldr     r2, [sp, #8]
    IDCT_COLS
    ldmia   sp, {r0-r2}
    mov     lr, #8
1:
    ldmia   r2!, {r4-r7}
    PUT4    r8, r4, r5
    PUT4    r9, r6, r7
    stmia   r0, {r8, r9}
    add     r0, r0, r1
    subs    lr, lr, #1
    bgt     1b
    add     sp, sp, #16
    ldmfd   sp!, {r4-r11, pc}
    .size   mp4v_idct_put, .-mp4v_idct_put

/* void mp4v_idct_add(uint8_t *dst, int stride, int16_t *block) */
    .global mp4v_idct_add
    .type   mp4v_idct_add, %function
mp4v_idct_add:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #16
    stmia   sp, {r0-r2}
    IDCT_ROWS
    ldr     r2, [sp, #8]
    IDCT_COLS
    ldmia   sp, {r0-r2}
    mov     lr, #8
1:
    ldmia   r2!, {r4-r7}
    ldmia   r0, {r8, r9}
    ADD4    r8, r4, r5
    ADD4    r9, r6, r7
    stmia   r0, {r8, r9}
    add     r0, r0, r1
    subs    lr, lr, #1
    bgt     1b
    add     sp, sp, #16
    ldmfd   sp!, {r4-r11, pc}
    .size   mp4v_idct_add, .-mp4v_idct_add

    .ltorg

/* ------------------------------------------------------------------ *
 * motion compensation                                                *
 * ------------------------------------------------------------------ */

/* Registers of the three kernels below: r0 dst, r1 its stride, r2 the
 * source row's aligned word, r3 its stride, r4 rows left, r7 the source's
 * misalignment in bits and lr 32 less it; r8 carries the last word shifted
 * down, r9-r12 are scratch. */

/* r8 = the row's first word, shifted down */
.macro ROW_START
    ldr     r8, [r2]
    mov     r8, r8, lsr r7
.endm

/* r10 = pixels 4k..4k+3 of the row; r8 moves on */
.macro GET_S k
    ldr     r9, [r2, #4*(\k+1)]
    orr     r10, r8, r9, lsl lr
    mov     r8, r9, lsr r7
.endm

/* r9 = pixels 4k+1..4k+4, after GET_S */
.macro GET_S1
    mov     r9, r10, lsr #8
    orr     r9, r9, r8, lsl #24
.endm

/* One group of four pixels of mc(): mode 0 copy, 1 horizontal, 2 vertical,
 * 3 both; r5 and r6 hold the mode's constants. out 0 is the row that only
 * fills the stack with what the next row averages with. */
.macro MC_GROUP mode, k, out
    GET_S   \k
    .if \mode == 0
    str     r10, [r0, #4*\k]
    .elseif \mode == 1
    GET_S1
    eor     r11, r10, r9
    orr     r10, r10, r9
    and     r12, r6, r11, lsr #1
    sub     r10, r10, r12
    and     r11, r11, r5
    sub     r10, r10, r11
    str     r10, [r0, #4*\k]
    .elseif \mode == 2
    ldr     r11, [sp, #8*\k]
    str     r10, [sp, #8*\k]
    .if \out
    eor     r12, r10, r11
    orr     r10, r10, r11
    and     r9, r6, r12, lsr #1
    sub     r10, r10, r9
    and     r12, r12, r5
    sub     r10, r10, r12
    str     r10, [r0, #4*\k]
    .endif
    .else
    GET_S1
    and     r11, r10, r6
    and     r12, r9, r6
    add     r11, r11, r12
    bic     r10, r10, r6
    bic     r9, r9, r6
    mov     r10, r10, lsr #2
    add     r10, r10, r9, lsr #2
    ldr     r12, [sp, #8*\k]
    str     r10, [sp, #8*\k]
    add     r10, r10, r12
    ldr     r12, [sp, #8*\k+4]
    str     r11, [sp, #8*\k+4]
    .if \out
    add     r11, r11, r12
    add     r11, r11, r5
    orr     r12, r6, r6, lsl #2
    and     r11, r12, r11, lsr #2
    add     r10, r10, r11
    str     r10, [r0, #4*\k]
    .endif
    .endif
.endm

.macro MC_ROW mode, ng, out
    ROW_START
    MC_GROUP \mode, 0, \out
    .if \ng > 1
    MC_GROUP \mode, 1, \out
    .endif
    .if \ng > 2
    MC_GROUP \mode, 2, \out
    MC_GROUP \mode, 3, \out
    .endif
.endm

.macro MC_BODY mode, ng
    .if \mode >= 2
    MC_ROW  \mode, \ng, 0
    add     r2, r2, r3
    .endif
1:
    MC_ROW  \mode, \ng, 1
    add     r0, r0, r1
    add     r2, r2, r3
    subs    r4, r4, #1
    bgt     1b
    b       .Lmc_done
.endm

/* void mp4v_mc_arm(uint8_t *dst, int dstride, const uint8_t *src,
 *                  int sstride, int groups, int h, int mode)
 * groups of four pixels a row (1, 2 or 4), mode dxy | rnd << 2 */
    .global mp4v_mc_arm
    .type   mp4v_mc_arm, %function
mp4v_mc_arm:
    stmfd   sp!, {r4-r11, lr}
    ldr     r11, [sp, #36]
    ldr     r4, [sp, #40]
    ldr     r12, [sp, #44]
    and     r7, r2, #3
    bic     r2, r2, #3
    mov     r7, r7, lsl #3
    rsb     lr, r7, #32
    mov     r5, #0
    tst     r12, #4
    ldrne   r5, =0x01010101
    and     r12, r12, #3
    cmp     r12, #3
    ldrne   r6, =0x7f7f7f7f
    ldreq   r6, =0x03030303
    bne     1f
    teq     r5, #0
    ldreq   r5, =0x02020202
1:
    add     r10, r12, r12, lsl #1
    add     r10, r10, r11, lsr #1
    sub     sp, sp, #32
    add     pc, pc, r10, lsl #2
    nop
    b       .Lmc0_1
    b       .Lmc0_2
    b       .Lmc0_4
    b       .Lmc1_1
    b       .Lmc1_2
    b       .Lmc1_4
    b       .Lmc2_1
    b       .Lmc2_2
    b       .Lmc2_4
    b       .Lmc3_1
    b       .Lmc3_2
    b       .Lmc3_4
.Lmc0_1: MC_BODY 0, 1
.Lmc0_2: MC_BODY 0, 2
.Lmc0_4: MC_BODY 0, 4
.Lmc1_1: MC_BODY 1, 1
.Lmc1_2: MC_BODY 1, 2
.Lmc1_4: MC_BODY 1, 4
.Lmc2_1: MC_BODY 2, 1
.Lmc2_2: MC_BODY 2, 2
.Lmc2_4: MC_BODY 2, 4
.Lmc3_1: MC_BODY 3, 1
.Lmc3_2: MC_BODY 3, 2
.Lmc3_4: MC_BODY 3, 4
.Lmc_done:
    add     sp, sp, #32
    ldmfd   sp!, {r4-r11, pc}
    .size   mp4v_mc_arm, .-mp4v_mc_arm

    .ltorg

/* One group of mc_eighth(): r5 fx, r6 fy. Each row's horizontal sums
 * 8 * s[i] + fx * (s[i + 1] - s[i]) go in 16-bit lanes, even pixels and
 * odd, to the stack; a row then gives 8 * above + fy * (row - above) + 32,
 * >> 6, which is the C's four products (no lane exceeds 16352). */
.macro M8_GROUP k, out
    GET_S   \k
    GET_S1
    bic     r11, r10, #0xff00
    bic     r11, r11, #0xff000000
    bic     r12, r9, #0xff00
    bic     r12, r12, #0xff000000
    sub     r12, r12, r11
    mov     r11, r11, lsl #3
    mla     r11, r12, r5, r11
    ldr     r12, [sp, #8*\k]
    str     r11, [sp, #8*\k]
    .if \out
    sub     r11, r11, r12
    mov     r12, r12, lsl #3
    mla     r12, r11, r6, r12
    add     r12, r12, #0x20
    add     r12, r12, #0x200000
    mov     r12, r12, lsr #6
    bic     r12, r12, #0xff00
    bic     r12, r12, #0xff000000
    .endif
    mov     r11, r10, lsr #8
    bic     r11, r11, #0xff00
    bic     r11, r11, #0xff000000
    mov     r10, r9, lsr #8
    bic     r10, r10, #0xff00
    bic     r10, r10, #0xff000000
    sub     r10, r10, r11
    mov     r11, r11, lsl #3
    mla     r11, r10, r5, r11
    ldr     r10, [sp, #8*\k+4]
    str     r11, [sp, #8*\k+4]
    .if \out
    sub     r11, r11, r10
    mov     r10, r10, lsl #3
    mla     r10, r11, r6, r10
    add     r10, r10, #0x20
    add     r10, r10, #0x200000
    mov     r10, r10, lsr #6
    bic     r10, r10, #0xff00
    bic     r10, r10, #0xff000000
    orr     r12, r12, r10, lsl #8
    str     r12, [r0, #4*\k]
    .endif
.endm

.macro M8_ROW ng, out
    ROW_START
    M8_GROUP 0, \out
    .if \ng > 1
    M8_GROUP 1, \out
    .endif
.endm

.macro M8_BODY ng
    M8_ROW  \ng, 0
    add     r2, r2, r3
1:
    M8_ROW  \ng, 1
    add     r0, r0, r1
    add     r2, r2, r3
    subs    r4, r4, #1
    bgt     1b
    b       .Lm8_done
.endm

/* void mp4v_mc8_arm(uint8_t *dst, int dstride, const uint8_t *src,
 *                   int sstride, int groups, int h, int fxfy)
 * groups 1 or 2, fxfy fx | fy << 8 in eighths */
    .global mp4v_mc8_arm
    .type   mp4v_mc8_arm, %function
mp4v_mc8_arm:
    stmfd   sp!, {r4-r11, lr}
    ldr     r11, [sp, #36]
    ldr     r4, [sp, #40]
    ldr     r12, [sp, #44]
    and     r7, r2, #3
    bic     r2, r2, #3
    mov     r7, r7, lsl #3
    rsb     lr, r7, #32
    and     r5, r12, #255
    mov     r6, r12, lsr #8
    sub     sp, sp, #32
    cmp     r11, #1
    bne     .Lm8_2
    M8_BODY 1
.Lm8_2:
    M8_BODY 2
.Lm8_done:
    add     sp, sp, #32
    ldmfd   sp!, {r4-r11, pc}
    .size   mp4v_mc8_arm, .-mp4v_mc8_arm

/* void mp4v_avg_arm(uint8_t *dst, int dstride, const uint8_t *src,
 *                   int sstride, int groups, int h)
 * dst = (dst + src + 1) >> 1, both word aligned */
    .global mp4v_avg_arm
    .type   mp4v_avg_arm, %function
mp4v_avg_arm:
    stmfd   sp!, {r4-r8, lr}
    ldr     r4, [sp, #24]
    ldr     r5, [sp, #28]
    ldr     r6, =0x7f7f7f7f
    mov     r4, r4, lsl #2
1:
    mov     r7, #0
2:
    ldr     r8, [r0, r7]
    ldr     r12, [r2, r7]
    eor     lr, r8, r12
    orr     r8, r8, r12
    and     lr, r6, lr, lsr #1
    sub     r8, r8, lr
    str     r8, [r0, r7]
    add     r7, r7, #4
    cmp     r7, r4
    blt     2b
    add     r0, r0, r1
    add     r2, r2, r3
    subs    r5, r5, #1
    bgt     1b
    ldmfd   sp!, {r4-r8, pc}
    .size   mp4v_avg_arm, .-mp4v_avg_arm

    .ltorg

#endif /* __ARM_FEATURE_DSP */
