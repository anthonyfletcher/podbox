/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Arcade: fit.c's two loops at the iPod photo's 220 wide, ARMv4. Eight game
 * pixels become eleven panel pixels, each mixing its two in eighths:
 *
 *     panel   0  1  2  3  4  5  6  7  8  9  10
 *     game    0  0  1  2  2  3  4  5  5  6  7
 *     next    0  5  2  0  7  4  1  0  6  3  0
 *
 * and rows follow the same table. A pixel is spread as fit.c spreads it,
 * 0x07e0f81f, so a mix is one sum of the whole word, and with each weight
 * fixed in its own code the sum is shifts and adds. fit.c's C is the
 * reference this is checked against, and stays for the simulator.
 ****************************************************************************/
    .syntax unified
    .section .text
    .align  2

/* void fit_row_arm(const uint8_t *src, uint32_t *out,
 *                  const uint32_t palette[256])
 *
 * 160 game pixels from src, word-aligned, looked up in palette (spread) and
 * stretched to 220 spread pixels at out.
 *
 * r0 src, r1 out, r2 palette, r3 the mask, ip groups left, lr four source
 * pixels; the eleven outputs are stored as r4-r8 then r4-r9 */
    .global fit_row_arm
    .type   fit_row_arm, %function
fit_row_arm:
    stmfd   sp!, {r4-r11, lr}
    ldr     r3, =0x07e0f81f
    mov     ip, #20
1:
    ldr     lr, [r0], #4
    and     r4, lr, #0xff                   /* p0 */
    and     r9, lr, #0xff00                 /* p1 */
    and     r7, lr, #0xff0000               /* p2 */
    mov     r10, lr, lsr #24                /* p3 */
    ldr     r4, [r2, r4, lsl #2]
    ldr     r9, [r2, r9, lsr #6]
    ldr     r7, [r2, r7, lsr #14]
    ldr     r10, [r2, r10, lsl #2]
    add     r5, r4, r4, lsl #1              /* 1: 3 p0 + 5 p1 */
    add     r5, r5, r9
    add     r5, r5, r9, lsl #2
    and     r5, r3, r5, lsr #3
    add     r6, r9, r9, lsl #1              /* 2: 6 p1 + 2 p2, halved */
    add     r6, r6, r7
    and     r6, r3, r6, lsr #2
    add     r8, r7, r10, lsl #3             /* 4: p2 + 7 p3 */
    sub     r8, r8, r10
    and     r8, r3, r8, lsr #3
    stmia   r1!, {r4-r8}                    /* 0-4; 3 is p2 */

    ldr     lr, [r0], #4
    and     r11, lr, #0xff                  /* p4 */
    and     r6, lr, #0xff00                 /* p5 */
    mov     r9, lr, lsr #24                 /* p7 */
    and     lr, lr, #0xff0000               /* p6 */
    ldr     r11, [r2, r11, lsl #2]
    ldr     r6, [r2, r6, lsr #6]
    ldr     r9, [r2, r9, lsl #2]
    add     r4, r10, r11                    /* 5: 4 p3 + 4 p4 */
    and     r4, r3, r4, lsr #1
    ldr     r10, [r2, lr, lsr #14]
    rsb     r5, r11, r11, lsl #3            /* 6: 7 p4 + p5 */
    add     r5, r5, r6
    and     r5, r3, r5, lsr #3
    add     r7, r10, r10, lsl #1            /* 8: 2 p5 + 6 p6, halved */
    add     r7, r7, r6
    and     r7, r3, r7, lsr #2
    add     r8, r10, r10, lsl #2            /* 9: 5 p6 + 3 p7 */
    add     r8, r8, r9
    add     r8, r8, r9, lsl #1
    and     r8, r3, r8, lsr #3
    stmia   r1!, {r4-r9}                    /* 5-10; 7 is p5, 10 is p7 */
    subs    ip, ip, #1
    bne     1b
    ldmfd   sp!, {r4-r11, pc}
    .ltorg
    .size   fit_row_arm, . - fit_row_arm

/* void fit_mix_arm(const uint32_t *a, const uint32_t *b, uint16_t *d, int k)
 *
 * 220 spread pixels, (a (8 - k) + b k) / 8, collapsed to RGB565 at d,
 * word-aligned; k 0 copies a. Each k has its own loop, its sum in shifts
 * and adds, four pixels a pass.
 *
 * r0 a, r1 b, r2 d, ip passes left, r5 the mask, r3 r4 r6 r7 four of a
 * mixed in place, r8-r11 four of b, then r8 r9 the two words stored */

/* two of a, \lo and \hi, collapsed into \out; \lo is lost */
.macro collapse out, lo, hi
    bic     \out, \lo, #0x07e00000          /* first's red and blue */
    orr     \out, \out, \lo, lsr #16        /* and its green */
    and     \lo, \hi, #0x07e00000           /* second's green, in place */
    orr     \out, \out, \lo
    orr     \out, \out, \hi, lsl #16        /* and its red and blue */
.endm

/* \a = (\a (8 - k) + \b k) / 8, masked */
.macro mix k, a, b
.if \k == 1
    rsb     \a, \a, \a, lsl #3              /* 7a + b */
    add     \a, \a, \b
    and     \a, r5, \a, lsr #3
.elseif \k == 2
    add     \a, \a, \a, lsl #1              /* 6a + 2b, halved */
    add     \a, \a, \b
    and     \a, r5, \a, lsr #2
.elseif \k == 3
    add     \a, \a, \a, lsl #2              /* 5a + 3b */
    add     \a, \a, \b
    add     \a, \a, \b, lsl #1
    and     \a, r5, \a, lsr #3
.elseif \k == 4
    add     \a, \a, \b                      /* 4a + 4b, quartered */
    and     \a, r5, \a, lsr #1
.elseif \k == 5
    add     \a, \a, \a, lsl #1              /* 3a + 5b */
    add     \a, \a, \b
    add     \a, \a, \b, lsl #2
    and     \a, r5, \a, lsr #3
.elseif \k == 6
    add     \a, \a, \b, lsl #1              /* 2a + 6b, halved */
    add     \a, \a, \b
    and     \a, r5, \a, lsr #2
.else
    add     \a, \a, \b, lsl #3              /* a + 7b */
    sub     \a, \a, \b
    and     \a, r5, \a, lsr #3
.endif
.endm

/* the loop for weight k: four pixels a pass, then return */
.macro mixloop k
1:
    ldmia   r0!, {r3, r4, r6, r7}
.if \k
    ldmia   r1!, {r8-r11}
    mix     \k, r3, r8
    mix     \k, r4, r9
    mix     \k, r6, r10
    mix     \k, r7, r11
.endif
    collapse r8, r3, r4
    collapse r9, r6, r7
    stmia   r2!, {r8, r9}
    subs    ip, ip, #1
    bne     1b
    ldmfd   sp!, {r4-r11, pc}
.endm

    .global fit_mix_arm
    .type   fit_mix_arm, %function
fit_mix_arm:
    stmfd   sp!, {r4-r11, lr}
    ldr     r5, =0x07e0f81f
    mov     ip, #55
    add     pc, pc, r3, lsl #2              /* to k's branch below */
    nop
    b       10f
    b       11f
    b       12f
    b       13f
    b       14f
    b       15f
    b       16f
    b       17f
10: mixloop 0
11: mixloop 1
12: mixloop 2
13: mixloop 3
14: mixloop 4
15: mixloop 5
16: mixloop 6
17: mixloop 7
    .ltorg
    .size   fit_mix_arm, . - fit_mix_arm
