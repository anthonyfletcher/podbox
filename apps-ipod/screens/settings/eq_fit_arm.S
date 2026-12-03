/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * eq_fit.c's per-point loops in ARMv4 assembly, each bit for bit the C it
 * stands for there. ARMv4 has no CLZ and no 16-bit multiplies, so the same
 * code serves the ARM7TDMI and the ARM926.
 *
 * void eq_fit_curve_asm(const struct bcoef *c, const int32_t *l, int n,
 *                       int32_t *out);
 *     coef_curve(): one band's response at n points.
 *     struct bcoef: type 0, l0 4, off 8, A 12, am 16, dm 20, ash 24, dsh 28.
 *     eq_fit_tab: exp2_tab[256], log2_tab[256], rcp_tab[256], one array.
 * int32_t eq_fit_dot128_asm(const int16_t *a, const int16_t *b);
 *     the sum of a[i] * b[i] over 128 points, wrapping as an int32 sum
 *     does; both word-aligned.
 * uint64_t eq_fit_sumsq128_asm(const int32_t *col);
 *     the sum of col[i]^2 over 128 points.
 * void eq_fit_normcol128_asm(int32_t *col, const int32_t *resid,
 *                            int16_t *jh, uint32_t inv, int sh, int64_t *g);
 *     each point: col = col * inv >> (32 - sh), low 32 bits;
 *     g += col * (resid >> 4); jh = col >> 16, low 16 bits. inv is in
 *     (2^30, 2^31] and sh in [0, 31], as recip() makes them; at exactly
 *     2^31 inv is no signed multiplier, so that case has a loop of its own.
 *
 * Parts, in order:
 *   - one band's curve
 *   - the column product
 *   - the column normalising
 ****************************************************************************/

    .syntax unified
    .arm
    .text

/** one band's curve **/

    .equ LN2_Q31,     1488522236
    .equ INV_LN2_Q30, 1549082005
    .equ K_DB_Q28,    808071242

/* 64-bit (lo, hi) >>= s for s in [0, 63], or <<= 1 for s < 0, as
 * mv_q56(). t is a scratch register. */
    .macro SHR64 lo, hi, s, t
    cmp     \s, #0
    blt     1f
    mov     \lo, \lo, lsr \s
    rsb     \t, \s, #32
    orr     \lo, \lo, \hi, lsl \t       /* nothing when s > 32 */
    sub     \t, \s, #32
    orr     \lo, \lo, \hi, lsr \t       /* nothing when s < 32 */
    mov     \hi, \hi, lsr \s
    b       2f
1:  mov     \hi, \hi, lsl #1
    orr     \hi, \hi, \lo, lsr #31
    mov     \lo, \lo, lsl #1
2:
    .endm

/* res = log2_u64(lo, hi), Q24. lo, hi, s1, s2 are clobbered. */
    .macro LOG2 lo, hi, res, s1, s2
    orrs    \s1, \lo, \hi
    moveq   \res, #0xC0000000           /* -(64 << 24) */
    beq     3f
    cmp     \hi, #0
    moveq   \hi, \lo
    moveq   \lo, #0
    moveq   \res, #32
    movne   \res, #0
    mov     \s1, \hi
    mov     \s2, #0
    cmp     \s1, #0x10000
    movlo   \s1, \s1, lsl #16
    addlo   \s2, \s2, #16
    cmp     \s1, #0x1000000
    movlo   \s1, \s1, lsl #8
    addlo   \s2, \s2, #8
    cmp     \s1, #0x10000000
    movlo   \s1, \s1, lsl #4
    addlo   \s2, \s2, #4
    cmp     \s1, #0x40000000
    movlo   \s1, \s1, lsl #2
    addlo   \s2, \s2, #2
    cmp     \s1, #0x80000000
    movlo   \s1, \s1, lsl #1
    addlo   \s2, \s2, #1
    rsb     \hi, \s2, #32
    orr     \s1, \s1, \lo, lsr \hi      /* m, Q31 in [1, 2) */
    add     \res, \res, \s2             /* lz */
    mov     \s2, \s1, lsl #1
    mov     \s2, \s2, lsr #24           /* idx */
    bic     \s1, \s1, #0xFF000000
    bic     \s1, \s1, #0x00800000       /* m & 0x7fffff */
    add     \hi, ip, \s2, lsl #2
    ldr     \lo, [\hi, #2048]           /* rcp_tab[idx] */
    umull   \s2, \lo, \s1, \lo          /* r */
    umull   \s1, \s2, \lo, \lo
    sub     \lo, \lo, \s2               /* u = r - r^2 */
    ldr     \s2, =INV_LN2_Q30
    umull   \s1, \s2, \lo, \s2
    ldr     \lo, [\hi, #1024]           /* log2_tab[idx] */
    rsb     \res, \res, #63
    add     \res, \lo, \res, lsl #24
    add     \res, \res, \s2, lsr #5
3:
    .endm

/* r5 = v = exp2_neg(r4), r4 = |dl| >= 0. Clobbers r6-r9, r11. */
    .macro EXP2NEG
    mov     r5, r4, lsr #24             /* n */
    bics    r6, r4, #0xFF000000         /* f */
    beq     4f
    cmp     r5, #31
    movhs   r5, #0
    bhs     5f
    rsb     r6, r6, #0x1000000          /* g = 1 - f */
    mov     r7, r6, lsl #16
    mov     r7, r7, lsr #16             /* rem */
    ldr     r8, =LN2_Q31
    umull   r9, r11, r7, r8
    mov     r7, r9, lsr #24
    orr     r7, r7, r11, lsl #8         /* t */
    umull   r9, r11, r7, r7
    add     r7, r7, r11
    add     r7, r7, #0x80000000         /* e */
    mov     r6, r6, lsr #16
    ldr     r8, [ip, r6, lsl #2]        /* exp2_tab[g >> 16] */
    umull   r9, r11, r8, r7
    mov     r7, r11, lsl #1
    orr     r7, r7, r9, lsr #31
    add     r5, r5, #1
    mov     r5, r7, lsr r5
    b       5f
4:  mov     r6, #0x80000000
    mov     r5, r6, lsr r5              /* 0 once n >= 32 */
5:
    .endm

/* d in r4: out = off + d * K >> 28, stored; then loop */
    .macro EMIT
    ldr     r5, =K_DB_Q28
    smull   r6, r7, r4, r5
    mov     r6, r6, lsr #28
    orr     r6, r6, r7, lsl #4
    ldr     r5, [r3, #8]
    add     r6, r6, r5
    str     r6, [r2], #4
    .endm

    .global eq_fit_curve_asm
    .type   eq_fit_curve_asm, %function
eq_fit_curve_asm:
    cmp     r2, #0
    bxle    lr
    push    {r4-r11, lr}
    mov     r4, r2
    mov     r2, r3                      /* out */
    mov     r3, r0                      /* c */
    mov     r0, r1                      /* l */
    add     r1, r0, r4, lsl #2          /* l's end */
    ldr     r10, [r3, #4]               /* l0 */
    ldr     ip, =eq_fit_tab
    ldr     r4, [r3]
    cmp     r4, #1                      /* EQ_FILTER_PEAK */
    bne     .Lshelf

.Lpeak:
    ldr     r4, [r0], #4
    subs    r4, r4, r10
    rsbmi   r4, r4, #0
    EXP2NEG
    rsb     r6, r5, #0x80000000         /* 1 - v */
    umull   r7, r8, r6, r6
    mov     r7, r7, lsr #6
    orr     r7, r7, r8, lsl #26
    mov     r8, r8, lsr #6              /* t, Q56 */
    ldr     r6, [r3, #16]
    umull   r9, r11, r6, r5
    ldr     r6, [r3, #24]
    SHR64   r9, r11, r6, lr
    adds    r9, r9, r7
    adc     r11, r11, r8                /* num */
    ldr     r6, [r3, #20]
    umull   r4, lr, r6, r5
    ldr     r6, [r3, #28]
    SHR64   r4, lr, r6, r5
    adds    r7, r7, r4
    adc     r8, r8, lr                  /* den */
    LOG2    r9, r11, r4, r5, r6
    LOG2    r7, r8, r9, r5, r6
    sub     r4, r4, r9
    EMIT
    cmp     r0, r1
    blo     .Lpeak
    pop     {r4-r11, pc}

.Lshelf:
    ldr     r4, [r0], #4
    subs    r4, r4, r10
    movmi   lr, #1
    movpl   lr, #0                      /* below: l < l0 */
    rsbmi   r4, r4, #0
    ldr     r6, [r3]
    cmp     r6, #2                      /* EQ_FILTER_HIGH_SHELF */
    eoreq   lr, lr, #1
    str     lr, [sp, #-4]!
    EXP2NEG
    ldr     r6, [r3, #12]               /* A, Q28 */
    sub     r7, r6, r5, lsr #3          /* A - v */
    umull   r8, r9, r6, r5
    mov     r8, r8, lsr #31
    orr     r8, r8, r9, lsl #1
    rsb     r8, r8, #0x10000000         /* 1 - A v */
    smull   r9, r11, r7, r7             /* x */
    smull   r6, lr, r8, r8              /* y */
    ldr     r4, [sp], #4
    tst     r4, #1
    /* below: num from x, den from y; above: swapped */
    eoreq   r9, r9, r6
    eoreq   r6, r9, r6
    eoreq   r9, r9, r6
    eoreq   r11, r11, lr
    eoreq   lr, r11, lr
    eoreq   r11, r11, lr
    ldr     r4, [r3, #16]
    umull   r7, r8, r4, r5
    ldr     r4, [r3, #24]
    SHR64   r7, r8, r4, r5              /* sv */
    adds    r9, r9, r7
    adc     r11, r11, r8                /* num */
    adds    r7, r6, r7
    adc     r8, lr, r8                  /* den */
    LOG2    r9, r11, r4, r5, r6
    LOG2    r7, r8, r9, r5, r6
    sub     r4, r4, r9
    EMIT
    cmp     r0, r1
    blo     .Lshelf
    pop     {r4-r11, pc}
    .ltorg
    .size   eq_fit_curve_asm, . - eq_fit_curve_asm

/** the column product **/

/* s (r2) += lo(a) * lo(b) + hi(a) * hi(b), a and b one word each */
    .macro PAIR a, b
    mov     ip, \a, lsl #16
    mov     ip, ip, asr #16
    mov     lr, \b, lsl #16
    mov     lr, lr, asr #16
    mla     r2, ip, lr, r2
    mov     ip, \a, asr #16
    mov     lr, \b, asr #16
    mla     r2, ip, lr, r2
    .endm

    .global eq_fit_dot128_asm
    .type   eq_fit_dot128_asm, %function
eq_fit_dot128_asm:
    push    {r4-r11, lr}
    mov     r2, #0
    .rept   16
    ldmia   r0!, {r4-r7}
    ldmia   r1!, {r8-r11}
    PAIR    r4, r8
    PAIR    r5, r9
    PAIR    r6, r10
    PAIR    r7, r11
    .endr
    mov     r0, r2
    pop     {r4-r11, pc}
    .size   eq_fit_dot128_asm, . - eq_fit_dot128_asm

/** the column normalising **/

    .global eq_fit_sumsq128_asm
    .type   eq_fit_sumsq128_asm, %function
eq_fit_sumsq128_asm:
    push    {r4-r7}
    mov     r2, #0
    mov     r3, #0
    .rept   32
    ldmia   r0!, {r4-r7}
    smlal   r2, r3, r4, r4
    smlal   r2, r3, r5, r5
    smlal   r2, r3, r6, r6
    smlal   r2, r3, r7, r7
    .endr
    mov     r0, r2
    mov     r1, r3
    pop     {r4-r7}
    bx      lr
    .size   eq_fit_sumsq128_asm, . - eq_fit_sumsq128_asm

/* One point. r10 the product's low word, r11 its high word, already made;
 * r4 = 32 - sh, r5 = sh. */
    .macro FINISH
    mov     r10, r10, lsr r4
    orr     r10, r10, r11, lsl r5       /* the whole result when sh is 0 */
    str     r10, [r0], #4
    ldr     r12, [r1], #4
    mov     r12, r12, asr #4
    smlal   r6, r7, r10, r12
    mov     lr, r10, lsr #16
    strh    lr, [r2], #2
    .endm

    .global eq_fit_normcol128_asm
    .type   eq_fit_normcol128_asm, %function
eq_fit_normcol128_asm:
    push    {r4-r11, lr}
    ldr     r5, [sp, #36]               /* sh */
    rsb     r4, r5, #32                 /* 32 - sh, in [1, 32] */
    add     r8, r0, #512                /* col's end */
    mov     r6, #0
    mov     r7, #0                      /* g */
    cmp     r3, #0x80000000
    beq     2f
1:  ldr     r9, [r0]
    smull   r10, r11, r9, r3
    FINISH
    ldr     r9, [r0]
    smull   r10, r11, r9, r3
    FINISH
    cmp     r0, r8
    blo     1b
    b       3f
2:  ldr     r9, [r0]                    /* inv = 2^31: col << 31 */
    mov     r10, r9, lsl #31
    mov     r11, r9, asr #1
    FINISH
    cmp     r0, r8
    blo     2b
3:  ldr     r12, [sp, #40]
    ldr     r0, [r12]
    ldr     r1, [r12, #4]
    adds    r0, r0, r6
    adc     r1, r1, r7
    str     r0, [r12]
    str     r1, [r12, #4]
    pop     {r4-r11, pc}
    .size   eq_fit_normcol128_asm, . - eq_fit_normcol128_asm
