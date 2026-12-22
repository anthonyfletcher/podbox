/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The carousel's pixel loops, ARMv4 so one copy serves every player. Each
 * draws exactly what the C beside it in carousel.c does (under !CPU_ARM),
 * which stays for the simulator and is the reference these are checked
 * against; the state of a run lives in registers and the fade is inline.
 *
 *   pf_tile_half    - one half of a tile, a band of rows at a time
 *   pf_tile_reflect - a tile's reflections
 *
 * A column marked wide also writes each pixel to the column on its right,
 * with one word store: its x is even, so the word is aligned.
 ****************************************************************************/
#include "config.h"

    .syntax unified
    .section .text
    .align  2

/* struct pf_col and struct pf_fade, in carousel.c */
#define K_SRC   0
#define K_PX    4
#define K_P     8
#define K_N     16
#define K_WIDE  20
#define K_SIZE  24

#define TILE_ROWS 32        /* PF_TILE_ROWS */
/* PFREAL_SHIFT is 10: a source row's byte offset is (p >> 9) & ~1 */

/* Registers through a run:
 * r0 source column, r1 next pixel, r2 p, r3 dp, r4 rows left,
 * r5 stride in bytes, r6 ~1 (a reflection: its fade table, less base rows),
 * r7 alpha, r8 red/blue term, r9 green term, r10 0xf81f,
 * r11, r12, lr scratch */

/* r12 = the source pixel at p, and p steps */
.macro GET
    and     r12, r6, r2, lsr #9
    ldrh    r12, [r0, r12]
    add     r2, r2, r3
.endm

/* r12 faded toward the background: fade_color(). Alpha is the multiplier's
 * Rs, which finishes early for one under 256. */
.macro FADE
    and     lr, r12, #0x7e0
    bic     r11, r12, #0x7e0
    mla     r12, r11, r7, r8
    mla     r11, lr, r7, r9
    and     r12, r10, r12, lsr #8
    and     r11, r11, #0x7e000
    orr     r12, r12, r11, lsr #8
.endm

.macro PUT
    strh    r12, [r1], r5
.endm

.macro PUT_WIDE
    orr     r12, r12, r12, lsl #16
    str     r12, [r1], r5
.endm

/* A reflection's pixel: the fade is its source row's entry */
.macro GET_REFLECT
    mov     r12, r2, lsr #10
    add     lr, r6, r12, lsl #4
    ldmia   lr, {r7, r8, r9}
    add     r12, r0, r12, lsl #1
    ldrh    r12, [r12]
    add     r2, r2, r3
.endm

.macro PX_OPAQUE
    GET
    PUT
.endm
.macro PX_OPAQUE_WIDE
    GET
    PUT_WIDE
.endm
.macro PX_FADED
    GET
    FADE
    PUT
.endm
.macro PX_FADED_WIDE
    GET
    FADE
    PUT_WIDE
.endm
.macro PX_REFLECT
    GET_REFLECT
    FADE
    PUT
.endm
.macro PX_REFLECT_WIDE
    GET_REFLECT
    FADE
    PUT_WIDE
.endm

/* r4 (at least 1) pixels, `unroll` a turn */
.macro RUN px, unroll
    subs    r4, r4, #\unroll
    blt     2f
1:
    .rept   \unroll
    \px
    .endr
    subs    r4, r4, #\unroll
    bge     1b
2:  adds    r4, r4, #\unroll
    beq     4f
3:  \px
    subs    r4, r4, #1
    bne     3b
4:
.endm

/* The body of pf_tile_half() for an opaque or a faded slide (r3 = f).
 * Stack: [sp] the end of cols, [sp, #4] k, [sp, #8] pixels written,
 * [sp, #12] whether a column has rows past this band, [sp, #16] cols. */
.macro TILE_HALF name, faded, px, pxw, unroll
\name:
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #20
    mov     r12, #K_SIZE
    mla     lr, r1, r12, r0
    str     lr, [sp]
    str     r0, [sp, #16]
    mov     r12, #0
    str     r12, [sp, #8]
    mov     r5, r2, lsl #1
    mvn     r6, #1
    .if \faded
    ldmia   r3, {r7, r8, r9}
    mov     r10, #0xf800
    orr     r10, r10, #0x1f
    .endif
.L\name\()_band:
    mov     r12, #0
    str     r12, [sp, #12]
    ldr     lr, [sp, #16]
.L\name\()_col:
    ldr     r4, [lr, #K_N]
    cmp     r4, #0
    ble     .L\name\()_next
    subs    r12, r4, #TILE_ROWS
    movgt   r4, #TILE_ROWS
    movle   r12, #0
    str     r12, [lr, #K_N]
    movgt   r12, #1
    strgt   r12, [sp, #12]
    ldr     r12, [lr, #K_WIDE]
    ldr     r11, [sp, #8]
    add     r11, r11, r4, lsl r12
    str     r11, [sp, #8]
    str     lr, [sp, #4]
    ldmia   lr, {r0-r3}
    cmp     r12, #0
    bne     .L\name\()_wide
    RUN     \px, \unroll
    b       .L\name\()_done
.L\name\()_wide:
    RUN     \pxw, \unroll
.L\name\()_done:
    ldr     lr, [sp, #4]
    str     r1, [lr, #K_PX]
    str     r2, [lr, #K_P]
.L\name\()_next:
    ldr     r12, [sp]
    add     lr, lr, #K_SIZE
    cmp     lr, r12
    blo     .L\name\()_col
    ldr     r12, [sp, #12]
    cmp     r12, #0
    bne     .L\name\()_band
    ldr     r0, [sp, #8]
    add     sp, sp, #20
    ldmfd   sp!, {r4-r11, lr}
    bx      lr
.endm

/* int pf_tile_half(struct pf_col *cols, int ncols, int step,
 *                  const struct pf_fade *f)
 *
 * Each column's next band of up to TILE_ROWS rows, column by column, until
 * none has rows left; `step` is in pixels, f NULL for an opaque slide.
 * Returns the pixels written. */
    .global pf_tile_half
    .type   pf_tile_half, %function
pf_tile_half:
    cmp     r1, #0
    movle   r0, #0
    bxle    lr
    cmp     r3, #0
    bne     tile_half_faded
    TILE_HALF tile_half_opaque, 0, PX_OPAQUE, PX_OPAQUE_WIDE, 4
    TILE_HALF tile_half_faded, 1, PX_FADED, PX_FADED_WIDE, 2
    .size   pf_tile_half, .-pf_tile_half

/* int pf_tile_reflect(struct pf_col *rf, int ncols,
 *                     const struct pf_fade *t, int base)
 *
 * Every column's whole reflection, downward; t[0] is source row `base`.
 * Leaves rf as it was. Returns the pixels written.
 * Stack: [sp] the end of rf, [sp, #4] k, [sp, #8] pixels written. */
    .global pf_tile_reflect
    .type   pf_tile_reflect, %function
pf_tile_reflect:
    cmp     r1, #0
    movle   r0, #0
    bxle    lr
    stmfd   sp!, {r4-r11, lr}
    sub     sp, sp, #12
    mov     r12, #K_SIZE
    mla     lr, r1, r12, r0
    str     lr, [sp]
    mov     r12, #0
    str     r12, [sp, #8]
    sub     r6, r2, r3, lsl #4
    mov     r5, #(LCD_WIDTH * 2)
    mov     r10, #0xf800
    orr     r10, r10, #0x1f
    mov     lr, r0
.Lreflect_col:
    ldr     r4, [lr, #K_N]
    cmp     r4, #0
    ble     .Lreflect_next
    ldr     r12, [lr, #K_WIDE]
    ldr     r11, [sp, #8]
    add     r11, r11, r4, lsl r12
    str     r11, [sp, #8]
    str     lr, [sp, #4]
    ldmia   lr, {r0-r3}
    cmp     r12, #0
    bne     .Lreflect_wide
    RUN     PX_REFLECT, 2
    b       .Lreflect_done
.Lreflect_wide:
    RUN     PX_REFLECT_WIDE, 2
.Lreflect_done:
    ldr     lr, [sp, #4]
.Lreflect_next:
    ldr     r12, [sp]
    add     lr, lr, #K_SIZE
    cmp     lr, r12
    blo     .Lreflect_col
    ldr     r0, [sp, #8]
    add     sp, sp, #12
    ldmfd   sp!, {r4-r11, lr}
    bx      lr
    .size   pf_tile_reflect, .-pf_tile_reflect
