/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * ARM inner loop for the blur's upscale, ARMv4 so one copy serves both
 * players: upscale_row_fast() in img_filter.c with its state in registers.
 * The C stays for the simulator and is the reference this is checked
 * against.
 *
 *   blur_row_div4_arm - one finished row at a divisor of 4
 ****************************************************************************/
#include "config.h"

    .syntax unified
    .section .text
    .align  2

/* struct blur_row, in img_filter.c */
#define BR_END    4
#define BR_LINE   8
#define BR_LUM    12
#define BR_LUT    16
#define BR_SCALE  20
#define BR_KNEE   24
#define BR_DUN    28
#define BR_RND    60

/* Each channel's place in the luminance table (words) and the levels table
 * (halfwords): red, then green, then blue, as channels[] lays them out */
#define LUM_G     (32 * 4)
#define LUM_B     (96 * 4)
#define LUT_G     (32 * 2)
#define LUT_B     (96 * 2)

/* One output pixel: x & 7 is \j. r4 the blend for it, advanced by r5.
 *
 * The spread word holds blue at bits 5-9, red at 16-20 and green at 26-31
 * before LERP()'s shift, so the channels come straight out of it with no
 * collapse. A pixel over the knee is scaled, then every pixel goes through
 * the levels table and rounds on the dither cell; packing takes each field
 * from the fixed-point value by mask rather than shifting it twice.
 *
 * r10 red, r11 green, r12 blue, r3 luminance then the cap's scale, lr the
 * spread word, then a table entry, then the cell's rounding. */
.macro pixel j
    ldr     lr, [r0, #(BR_DUN + 4 * \j)]
    add     lr, r4, lr
    mov     r11, lr, lsr #26
    mov     r10, lr, lsr #16
    and     r10, r10, #31
    mov     r12, lr, lsr #5
    and     r12, r12, #31
    ldr     r3, [r6, r10, lsl #2]
    add     lr, r6, r11, lsl #2
    ldr     lr, [lr, #LUM_G]
    add     r3, r3, lr
    add     lr, r6, r12, lsl #2
    ldr     lr, [lr, #LUM_B]
    add     r3, r3, lr
    ldr     lr, [r0, #(BR_RND + 4 * \j)]
    cmp     r9, r3, lsr #16
    bge     1f
    mov     r3, r3, lsr #24
    add     r3, r8, r3, lsl #1
    ldrh    r3, [r3]
    mla     r10, r3, r10, lr
    mla     r11, r3, r11, lr
    mla     r12, r3, r12, lr
    mov     r10, r10, lsr #8
    mov     r11, r11, lsr #8
    mov     r12, r12, lsr #8
1:
    add     r3, r7, r10, lsl #1
    ldrh    r10, [r3]
    add     r3, r7, r11, lsl #1
    ldrh    r11, [r3, #LUT_G]
    add     r3, r7, r12, lsl #1
    ldrh    r12, [r3, #LUT_B]
    add     r10, r10, lr
    add     r11, r11, lr
    add     r12, r12, lr
    mov     r10, r10, lsl #3
    and     r10, r10, #0xf800
    mov     r11, r11, lsr #3
    and     r11, r11, #0x7e0
    orr     r10, r10, r12, lsr #8
    orr     r10, r10, r11
    strh    r10, [r1], #2
    add     r4, r4, r5
.endm

/* The blend across one source pixel: r4 its left edge times 32, r5 the step
 * to the next output pixel, (right - left) * 32 / 4. r2 moves on by one. */
.macro source
    ldr     r4, [r2], #4
    ldr     r5, [r2]
    sub     r5, r5, r4
    mov     r5, r5, lsl #3
    mov     r4, r4, lsl #5
.endm

/* void blur_row_div4_arm(const struct blur_row *s)
 *
 * s->out to s->end, a whole number of groups of eight, from s->line.
 * r0 s, r1 out, r2 line, r6 lum, r7 lut, r8 scale, r9 knee */
    .global blur_row_div4_arm
    .type   blur_row_div4_arm, %function
blur_row_div4_arm:
    stmfd   sp!, {r4-r11, lr}
    ldr     r1, [r0]
    ldr     r2, [r0, #BR_LINE]
    ldr     r6, [r0, #BR_LUM]
    ldr     r7, [r0, #BR_LUT]
    ldr     r8, [r0, #BR_SCALE]
    ldr     r9, [r0, #BR_KNEE]
2:
    source
    pixel   0
    pixel   1
    pixel   2
    pixel   3
    source
    pixel   4
    pixel   5
    pixel   6
    pixel   7
    ldr     r3, [r0, #BR_END]
    cmp     r1, r3
    blo     2b
    ldmfd   sp!, {r4-r11, pc}
    .size   blur_row_div4_arm, .-blur_row_div4_arm
