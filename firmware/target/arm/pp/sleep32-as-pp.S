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

/* The PP502x's sleep at 32 kHz, after Apple's own (the iPod Video 5.5G's
 * firmware 1.3, its IRAM routine at 0x4000045c; the 4G's 3.1.1 and the
 * photo's 1.2.1 have the same writes, values and order): the data cache written
 * back, the COP parked, SDRAM in self-refresh, the device clocks gated to
 * Apple's set, the CPU on the 32 kHz clock with the 24 MHz oscillator off
 * (Apple's PLL_CONTROL) until an interrupt, then all of it back in the
 * reverse order. From 24 MHz with the PLL off only (the sleep's clock).
 *
 * Between the self-refresh's request and its end nothing here touches SDRAM:
 * the code and its literals are in IRAM, the stack isn't used, and
 * interrupts stay off throughout (their stack and vectors are in SDRAM). The
 * struct is in IRAM, and is written only while the clocks run. Every
 * wait on the SDRAM controller is bounded: an acknowledge that never comes
 * on the way in gives up (2); one that never clears on the way out leaves
 * SDRAM unusable, and the iPod restarts, as system_reboot() does.
 *
 * int sleep32_iram(struct sleep32_io *io): 0 slept and woke, 1 not at 24 MHz
 * without the PLL, 2 self-refresh not acknowledged. sleep32-ipod.c has the
 * struct; the offsets below are checked there.
 *
 * From RockWheel (ssarkisy/RockWheel), commit c76574400, the code
 * unchanged. */

#include "config.h"

    .syntax unified

#define IO_CPSR          0   /* the caller's, kept */

#define SR_POLLS        0x10000 /* tens of ms at 24 MHz */
#define DEV_EN_ASLEEP   0xc0010108 /* Apple's DEV_EN asleep (OSOS 1.3): the
                                      clocks kept, of those on */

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

    ldr     r1, =0x60006000         @ device and clock control
    ldr     r2, =0x60007000         @ CPU_CTL, COP_CTL
    mov     r3, #0x70000000         @ DEV_INIT2 +0x20, XMB_RAM_CFG +0x3c

    ldr     r7, [r1, #0x20]         @ CLOCK_SOURCE
    ldr     r8, [r1, #0x34]         @ PLL_CONTROL
    ldr     r12, =0x20002222        @ 24 MHz, the crystal's
    cmp     r7, r12
    bne     .Lnot_24
    tst     r8, #0x80000000         @ the PLL off
    bne     .Lnot_24

    ldr     r12, =0x6000c000        @ CACHE_CTL: the data cache written back,
    ldr     r11, [r12]              @ as commit_dcache() does, the pushed
    tst     r11, #0x1               @ registers with it
    beq     1f
    ldr     r11, =0xf000f044        @ CACHE_OPERATION
    ldr     lr, [r11]
    orr     lr, lr, #0x2            @ CACHE_OP_FLUSH
    str     lr, [r11]
2:
    ldr     r11, [r12]
    tst     r11, #0x8000            @ CACHE_CTL_BUSY
    bne     2b
    nop
    nop
    nop
    nop
1:
    ldr     r4, [r1, #0x0c]         @ DEV_EN
    ldr     r5, [r1, #0x10]         @ DEV_EN2
    ldr     r6, [r1, #0x44]         @ CACHE_PRIORITY
    ldr     r9, [r3, #0x20]         @ DEV_INIT2

    mov     r12, #0x0a000000        @ PLL_CONTROL as Apple's, the PLL off
    str     r12, [r1, #0x34]

    @ The COP parked: r10 how to leave it, PROC_WAIT_CNT kept and anything
    @ else woken (0). A COP idle in PROC_SLEEP so wakes on each exit, finds
    @ nothing to run and sleeps again.
    ldr     r10, [r2, #4]
    cmp     r10, #0x40000000
    movne   r10, #0
    mov     r12, #0x40000000
    str     r12, [r2, #4]
    ldr     r12, =0x42000000        @ 1 us
    str     r12, [r2]
    nop

    ldr     r12, [r3, #0x3c]        @ XMB_RAM_CFG: self-refresh asked for
    orr     r12, r12, #0x00400000
    str     r12, [r3, #0x3c]
    ldr     r11, =SR_POLLS
1:
    ldr     r12, [r3, #0x3c]
    tst     r12, #0x40000000        @ ...and acknowledged
    bne     2f
    subs    r11, r11, #1
    bne     1b
    b       .Lsr_refused
2:
    ldr     r12, =0x4100000a        @ 11 ms
    str     r12, [r2]
    nop

    ldr     r12, [r3, #0x20]        @ DEV_INIT2 |= 0x40, as Apple's
    orr     r12, r12, #0x40
    str     r12, [r3, #0x20]
    mov     r12, #0x3f              @ CACHE_PRIORITY
    str     r12, [r1, #0x44]
    ldr     r11, =DEV_EN_ASLEEP
    and     r11, r11, r4
    mov     r12, #0                 @ DEV_EN2 asleep: none, as Apple's
    mov     lr, #0x80000000         @ CPU_CTL's wait: PROC_SLEEP alone
    str     r11, [r1, #0x0c]        @ DEV_EN: the clocks gated
    str     r12, [r1, #0x10]        @ DEV_EN2
    bic     r12, r7, #0xf0000000    @ CLOCK_SOURCE: no source active, 32 kHz
    str     r12, [r1, #0x20]
    ldr     r12, =0x4800000f
    str     r12, [r2]
    nop
    mov     r12, #0x02000000        @ PLL_CONTROL at 32 kHz: Apple's, the
    str     r12, [r1, #0x34]        @ 24 MHz oscillator off
    str     lr, [r2]                @ CPU_CTL: asleep until an interrupt
    nop
    mov     r12, #0
    str     r12, [r2]               @ cleared, as core_sleep() does

    mov     r12, #0x0a000000        @ PLL_CONTROL as Apple's on the way out
    str     r12, [r1, #0x34]
    ldr     r12, =0x48000013
    str     r12, [r2]
    nop
    str     r7, [r1, #0x20]         @ CLOCK_SOURCE: 24 MHz
    ldr     r12, =0x4800000f
    str     r12, [r2]
    nop
    str     r4, [r1, #0x0c]         @ DEV_EN
    str     r5, [r1, #0x10]         @ DEV_EN2
    str     r6, [r1, #0x44]         @ CACHE_PRIORITY
    ldr     r12, [r3, #0x20]
    bic     r12, r12, #0x40
    str     r12, [r3, #0x20]        @ DEV_INIT2

    ldr     r12, [r3, #0x3c]        @ XMB_RAM_CFG: out of self-refresh
    bic     r12, r12, #0x00400000
    str     r12, [r3, #0x3c]
    str     r8, [r1, #0x34]         @ PLL_CONTROL as it was (off)
    ldr     r12, =0x420000fa        @ 251 us, twice, as Apple's
    str     r12, [r2]
    nop
    str     r12, [r2]
    nop
    ldr     r11, =SR_POLLS
1:
    ldr     r12, [r3, #0x3c]
    tst     r12, #0x40000000        @ the acknowledge cleared
    beq     2f
    subs    r11, r11, #1
    bne     1b
    b       .Lsr_stuck
2:
    ldr     r12, =0x4100000a        @ 11 ms
    str     r12, [r2]
    nop
    str     r7, [r1, #0x20]         @ CLOCK_SOURCE again, as Apple's
    ldr     r12, =0x4800000f
    str     r12, [r2]
    nop
    str     r10, [r2, #4]           @ COP_CTL: running, or parked as it was
    str     r9, [r3, #0x20]         @ DEV_INIT2 as it was
    mov     r11, #0
    b       .Lreturn

.Lnot_24:
    mov     r11, #1
    b       .Lreturn

.Lsr_refused:                       @ no acknowledge: the request taken back
    ldr     r12, [r3, #0x3c]
    bic     r12, r12, #0x00400000
    str     r12, [r3, #0x3c]
    ldr     r11, =SR_POLLS
1:
    ldr     r12, [r3, #0x3c]
    tst     r12, #0x40000000
    beq     2f
    subs    r11, r11, #1
    bne     1b
    b       .Lsr_stuck
2:
    ldr     r12, =0x4100000a        @ 11 ms, as after a self-refresh
    str     r12, [r2]
    nop
    str     r10, [r2, #4]           @ the COP as it was
    str     r8, [r1, #0x34]         @ PLL_CONTROL as it was
    mov     r11, #2

.Lreturn:
    ldr     r12, [r0, #IO_CPSR]
    msr     cpsr_c, r12
    mov     r0, r11
    ldmfd   sp!, {r4-r11, lr}
    bx      lr

.Lsr_stuck:                         @ SDRAM can't be trusted: a restart
    ldr     r12, =0x60006004        @ DEV_RS
    ldr     r11, [r12]
    orr     r11, r11, #0x4          @ DEV_SYSTEM
    str     r11, [r12]
3:
    b       3b

    .ltorg
    .size   sleep32_iram, .-sleep32_iram
