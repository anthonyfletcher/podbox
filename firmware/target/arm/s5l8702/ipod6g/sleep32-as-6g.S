/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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

/* The S5L8702's sleep at 32 kHz, after Apple's own light sleep (the iPod
 * classic's firmware 2.0.5, its IRAM routines at 0x2200279c, 0x2200244c and
 * 0x22002dcc): the data cache written back and the caches off, SDRAM in
 * self-refresh, the device clocks gated to Apple's set, the PLLs off and
 * every clock on the PMU's 32 kHz one (OSC1), the 12 MHz crystal's taken
 * away from the alive block, the CPU waiting for an interrupt; then all of
 * it back in the reverse order.
 *
 * Two things differ from Apple's. The MMU is off from the cache's write-back
 * to the end, as it maps all this flat: a table walk would read SDRAM, the
 * table being there (TTB_BASE_ADDR). And the code runs at IRAM's own
 * address, 0x22000000 up, as Apple's does, not at 0 where this firmware
 * links it, which the SDRAM controller maps there (MIUCON's remap). On the
 * way out the PLLs are started in slow mode and given their outputs once
 * locked, as pll_onoff() starts them; Apple's gives them at once. MIUCON's
 * bits 24-27 and the controller's 0x14, which Apple's leaves as its sleep
 * set them, are put back as they were.
 *
 * Between the self-refresh's request and its end nothing here touches
 * SDRAM: the code and its literals are in IRAM, the stack isn't used, and
 * interrupts stay off throughout (their vectors and stacks are at IRAM's
 * alias at 0, which the SDRAM controller maps, their handlers in SDRAM).
 * IRAM keeps its clock (PWRCON0's SMx and SM1, as Apple's). Every wait is
 * bounded: the alive block's switch to the 32 kHz clock not seen gives up
 * the wait for an interrupt (2); the 12 MHz crystal's or a PLL's not seen on
 * the way out goes on, as Apple's would wait for ever, and says so (3).
 *
 * int sleep32_iram(struct sleep32_io *io): 0 slept and woke, 1 not entered
 * (PLL2 off or not FClk's source, the caller having checked the boost, or
 * IRAM not at 0x22000000 as at 0), 2 the 32 kHz clock not taken, nothing
 * waited for, 3 slept and woke with a wait on the way out run out.
 * sleep32-6g.c has the struct; the offsets below are checked there.
 * From RockWheel (ssarkisy/RockWheel), commit 9f7f74d13, unchanged. */

#include "config.h"

    .syntax unified

#define IO_CPSR       0   /* the caller's */
#define IO_CP15       4   /* the MMU's and the caches' control */
#define IO_MIUCON     8
#define IO_MIU14      12
#define IO_CLKCON0    16
#define IO_CLKCON2    20
#define IO_CLKCON3    24
#define IO_CLKCON4    28
#define IO_CLKCON5    32
#define IO_PLLMODE    36
#define IO_PLLMOD2    40
#define IO_PWRCON0    44
#define IO_PWRCON1    48
#define IO_ALVCON     52
#define IO_POLLS_OSC1 56  /* the waits' polls, the bound's if run out */
#define IO_POLLS_OSC0 60
#define IO_POLLS_PLL  64

#define CLK_BASE      0x3c500000 /* CLKCON0 +0, 2-5 +0x8-0x14, PLLLOCK +0x40,
                                    PLLMODE +0x44, PWRCON0/1 +0x48/0x4c,
                                    PLLMOD2 +0x60 */
#define ALV_BASE      0x39a00000 /* ALVCON +0 */
#define MIU_BASE      0x38100000 /* MIUCON +0, its 0x14 */
#define IRAM_ADDR     0x22000000 /* IRAM's own address; 0 is its alias */

#define CP15_MMU      0x0001
#define CP15_DCACHE   0x0004
#define CP15_ICACHE   0x1000

#define PLLMODE_EN    0x00007    /* PLL0-2 on */
#define PLLMODE_OUT   0x70000    /* their outputs, not slow mode */
#define PLLMODE_OSC1  0x00100    /* the oscillator's clock is OSC1 */
#define PLLMODE_EN2   0x00004
#define PLLMODE_OUT2  0x40000
#define CG16_SYS_MASK 0xb000     /* off, and its source... */
#define CG16_SYS_PLL2 0x3000     /* ...PLL2, on */

/* Apple's values asleep: the gates (set: gated) leave USB OTG, IRAM (SMx,
   SM1), USB's PHY and GPIO clocked; every 16-bit clock off on the
   oscillator, SDRAM's clock off; the PLLs off, slow mode, OSC1 */
#define PWRCON0_ASLEEP 0xffffffe3
#define PWRCON1_ASLEEP 0xffffeff7
#define CLKCON_ASLEEP  0x80008000
#define CLKCON5_ASLEEP 0x00008000
#define PLLMODE_ASLEEP 0x00000100
#define ALVCON_CLEAR   0x00000600 /* Apple's clears these first */
#define ALVCON_CKDIV   0x03f00000 /* its clock's selection and divider */
#define ALVCON_OSC1    0x00000001 /* its oscillator: OSC1 */
#define ALVCON_OSC0_ON 0x00001002 /* the 12 MHz crystal back... */
#define ALVCON_OSC0_OK 0x00001000 /* ...and ready */
#define MIUCON_SR      0x00100000 /* self-refresh */
#define MIUCON_SR_MODE 0x0a000000 /* bits 24-27 as Apple's sleep sets them */
#define MIUCON_SR_MASK 0x0f000000

/* The bounds. At most 32 kHz on OSC1, so 0x400 polls of the alive block
   are a quarter of a second at least, and 0x1000 a second, longer than a
   crystal takes to start; the PLLs lock in 32400 PClk ticks (the
   bootloader's pll_config()), 22 ms at the 1.5 MHz they run at here, on
   the crystal's 12 MHz, where 0x40000 polls are a quarter of a second or
   more. The settling loops are some microseconds */
#define OSC1_POLLS    0x400
#define OSC0_POLLS    0x1000
#define PLL_POLLS     0x40000
#define SETTLE_LOOPS  0x100

    .section .icode, "ax", %progbits
    .align  2
    .global sleep32_iram
    .type   sleep32_iram, %function
sleep32_iram:
    stmfd   sp!, {r4-r11, lr}

    mrs     r12, cpsr               @ IRQ and FIQ off, the caller's kept
    str     r12, [r0, #IO_CPSR]
    orr     r12, r12, #0xc0
    msr     cpsr_c, r12
    mov     r4, r0                  @ r4: io, at 0 for now

    ldr     r5, =CLK_BASE
    ldr     r12, [r5, #0x44]        @ PLLMODE: PLL2 on, its output, OSC0
    ldr     r11, =(PLLMODE_EN2 | PLLMODE_OUT2 | PLLMODE_OSC1)
    and     r12, r12, r11
    ldr     r11, =(PLLMODE_EN2 | PLLMODE_OUT2)
    cmp     r12, r11
    bne     .Lnot_entered
    ldr     r12, [r5]               @ CLKCON0: FClk from PLL2
    and     r12, r12, #CG16_SYS_MASK
    cmp     r12, #CG16_SYS_PLL2
    bne     .Lnot_entered
    adr     r12, sleep32_iram       @ IRAM at 0x22000000 as at 0: this
    ldr     r11, =IRAM_ADDR         @ routine's first two words both ways
    add     r11, r11, r12
    ldr     r10, [r12]
    ldr     r9, [r11]
    cmp     r10, r9
    ldreq   r10, [r12, #4]
    ldreq   r9, [r11, #4]
    cmpeq   r10, r9
    bne     .Lnot_entered

    bl      commit_discard_dcache   @ SDRAM's lines written back, the pushed
                                    @ registers with them; uses r0, r1
    mrc     p15, 0, r6, c1, c0, 0   @ r6: the control register as it was;
    bic     r12, r6, #(CP15_MMU | CP15_DCACHE) @ no load or store before
    bic     r12, r12, #CP15_ICACHE  @ the caches are off, which could fill
    mcr     p15, 0, r12, c1, c0, 0  @ a line again
    nop                             @ the MMU off: the map is flat for all
    nop                             @ of this

    ldr     r12, =IRAM_ADDR         @ on at IRAM's own address
    add     pc, pc, r12             @ (pc reads two instructions on)
    nop
    add     r4, r4, r12             @ io there too, written past the caches
    str     r6, [r4, #IO_CP15]

    ldr     r7, =MIU_BASE           @ SDRAM into self-refresh, as Apple's
    ldr     r8, [r7]                @ r8: MIUCON as it was
    str     r8, [r4, #IO_MIUCON]
    ldr     r9, [r7, #0x14]         @ r9: its 0x14 as it was
    str     r9, [r4, #IO_MIU14]
    bic     r12, r8, #MIUCON_SR_MASK
    orr     r12, r12, #MIUCON_SR_MODE
    orr     r12, r12, #MIUCON_SR
    str     r12, [r7]
    mov     r12, #1
    str     r12, [r7, #0x14]
    mov     r12, #SETTLE_LOOPS      @ a moment for it to take it, as
1:                                  @ Apple's own instructions give it
    subs    r12, r12, #1            @ before its clock goes
    bne     1b

    ldr     r6, =ALV_BASE           @ the clocks, as Apple's 0x22002dcc
    ldr     r12, [r5]
    str     r12, [r4, #IO_CLKCON0]
    ldr     r12, [r5, #0x08]
    str     r12, [r4, #IO_CLKCON2]
    ldr     r12, [r5, #0x0c]
    str     r12, [r4, #IO_CLKCON3]
    ldr     r12, [r5, #0x10]
    str     r12, [r4, #IO_CLKCON4]
    ldr     r12, [r5, #0x14]
    str     r12, [r4, #IO_CLKCON5]
    ldr     r12, [r5, #0x44]
    str     r12, [r4, #IO_PLLMODE]
    ldr     r12, [r5, #0x60]
    str     r12, [r4, #IO_PLLMOD2]
    ldr     r12, [r5, #0x48]
    str     r12, [r4, #IO_PWRCON0]
    ldr     r12, [r5, #0x4c]
    str     r12, [r4, #IO_PWRCON1]
    ldr     r12, [r6]
    str     r12, [r4, #IO_ALVCON]

    bic     r12, r12, #ALVCON_CLEAR
    str     r12, [r6]
    ldr     r12, =PWRCON0_ASLEEP
    str     r12, [r5, #0x48]
    ldr     r12, =PWRCON1_ASLEEP
    str     r12, [r5, #0x4c]
    ldr     r12, =CLKCON5_ASLEEP
    str     r12, [r5, #0x14]
    ldr     r12, =CLKCON_ASLEEP
    str     r12, [r5, #0x10]
    str     r12, [r5, #0x0c]
    str     r12, [r5, #0x08]
    str     r12, [r5]
    ldr     r12, =PLLMODE_ASLEEP
    str     r12, [r5, #0x44]
    ldr     r12, [r6]
    orr     r12, r12, #ALVCON_CKDIV
    str     r12, [r6]
    ldr     r12, [r6]
    orr     r12, r12, #ALVCON_OSC1
    str     r12, [r6]

    mov     r11, #0                 @ r11: what it returns
    ldr     r10, =OSC1_POLLS        @ the alive block on OSC1...
1:
    ldr     r12, [r6]
    tst     r12, #ALVCON_OSC1
    bne     2f
    subs    r10, r10, #1
    bne     1b
    mov     r11, #2                 @ ...not seen: no wait
2:
    ldr     r12, =OSC1_POLLS
    sub     r12, r12, r10
    str     r12, [r4, #IO_POLLS_OSC1]
    cmp     r11, #0
    moveq   r12, #0
    mcreq   p15, 0, r12, c7, c0, 4  @ asleep until an interrupt

    ldr     r12, [r6]               @ the crystal back
    orr     r12, r12, #(ALVCON_OSC0_ON & 0xff00)
    orr     r12, r12, #(ALVCON_OSC0_ON & 0x00ff)
    str     r12, [r6]
    ldr     r10, =OSC0_POLLS
1:
    ldr     r12, [r6]
    tst     r12, #ALVCON_OSC0_OK
    bne     2f
    subs    r10, r10, #1
    bne     1b
    cmp     r11, #0
    moveq   r11, #3
2:
    ldr     r12, =OSC0_POLLS
    sub     r12, r12, r10
    str     r12, [r4, #IO_POLLS_OSC0]
    ldr     r12, [r6]
    bic     r12, r12, #ALVCON_OSC1
    str     r12, [r6]
    ldr     r12, [r6]
    bic     r12, r12, #ALVCON_CKDIV
    str     r12, [r6]

    ldr     r12, [r4, #IO_PLLMODE]  @ the PLLs on in slow mode...
    bic     r12, r12, #PLLMODE_OUT
    str     r12, [r5, #0x44]
    and     r3, r12, #PLLMODE_EN    @ ...locked, as PLLLOCK's bits 0-2
    ldr     r10, =PLL_POLLS
1:
    ldr     r12, [r5, #0x40]
    and     r12, r12, r3
    cmp     r12, r3
    beq     2f
    subs    r10, r10, #1
    bne     1b
    cmp     r11, #0
    moveq   r11, #3
2:
    ldr     r12, =PLL_POLLS
    sub     r12, r12, r10
    str     r12, [r4, #IO_POLLS_PLL]
    ldr     r12, [r4, #IO_PLLMODE]  @ ...and their outputs, as Apple's
    str     r12, [r5, #0x44]        @ order from here
    ldr     r12, [r4, #IO_PLLMOD2]
    str     r12, [r5, #0x60]
    ldr     r12, [r4, #IO_PWRCON0]
    str     r12, [r5, #0x48]
    ldr     r12, [r4, #IO_PWRCON1]
    str     r12, [r5, #0x4c]
    ldr     r12, [r4, #IO_CLKCON0]
    str     r12, [r5]
    ldr     r12, [r4, #IO_CLKCON2]
    str     r12, [r5, #0x08]
    ldr     r12, [r4, #IO_CLKCON3]
    str     r12, [r5, #0x0c]
    ldr     r12, [r4, #IO_CLKCON4]
    str     r12, [r5, #0x10]
    ldr     r12, [r4, #IO_CLKCON5]
    str     r12, [r5, #0x14]
    ldr     r12, [r4, #IO_ALVCON]
    str     r12, [r6]

    ldr     r12, [r7]               @ SDRAM out of self-refresh, as Apple's
    bic     r12, r12, #MIUCON_SR
    str     r12, [r7]
    mov     r12, #SETTLE_LOOPS
1:
    subs    r12, r12, #1
    bne     1b
    str     r9, [r7, #0x14]         @ the rest as it was
    str     r8, [r7]
    mov     r12, #SETTLE_LOOPS      @ and a moment before SDRAM is read
1:
    subs    r12, r12, #1
    bne     1b

    mov     r12, #0                 @ the caches emptied (nothing in them
    mcr     p15, 0, r12, c7, c7, 0  @ was dirty) and on again, and the MMU
    ldr     r12, [r4, #IO_CP15]
    mcr     p15, 0, r12, c1, c0, 0
    nop
    nop
    b       .Lreturn

.Lnot_entered:                      @ nothing changed
    mov     r11, #1

.Lreturn:
    ldr     r12, [r4, #IO_CPSR]
    msr     cpsr_c, r12
    mov     r0, r11
    ldmfd   sp!, {r4-r11, lr}
    bx      lr

    .ltorg
    .size   sleep32_iram, .-sleep32_iram
