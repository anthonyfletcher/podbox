/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Björn Stenberg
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
#include "config.h"
#include "system.h"
#include "kernel.h"
#if NUM_CORES > 1
#include "../../../kernel/thread-internal.h"
#endif

#if !defined(BOOTLOADER) || defined(HAVE_BOOTLOADER_USB_MODE)
#if NUM_CORES > 1
/* Whether the tick has work for the COP: a runnable thread, or a timeout
 * that is due. A thread made runnable from this core wakes it there
 * (core_schedule_wakeup()), so only timeouts need the tick, and an idle COP
 * otherwise stays asleep. The core table is in IRAM, which neither core
 * caches, so its state is current here. */
static inline bool cop_tick_due(void)
{
    struct core_entry *corep = __core_id_entry(COP);

    return !RTR_EMPTY(&corep->rtr)
        || (TMO_THREAD_FIRST(&corep->tmo) != NULL
            && !TIME_BEFORE(current_tick, corep->next_tmo_check));
}
#endif

void TIMER1(void)
{
    /* Run through the list of tick tasks (using main core) */
    TIMER1_VAL; /* Read value to ack IRQ */

    /* Run through the list of tick tasks using main CPU core - 
       wake up the COP through its control interface to provide pulse */
    call_tick_tasks();

#if NUM_CORES > 1
    /* Pulse the COP */
    if (cop_tick_due())
        core_wake(COP);
#endif /* NUM_CORES */
}
#endif

/* Must be last function called init kernel/thread initialization */
void tick_start(unsigned int interval_in_ms)
{
#if !defined(BOOTLOADER) || defined(HAVE_BOOTLOADER_USB_MODE)
    TIMER1_CFG = 0x0;
    TIMER1_VAL;
    /* enable timer */
    TIMER1_CFG = 0xc0000000 | (interval_in_ms*1000 - 1);
    /* unmask interrupt source */
    CPU_INT_EN = TIMER1_MASK;
#else
    /* We don't enable interrupts in the bootloader */
    (void)interval_in_ms;
#endif
}

#ifdef HAVE_BOOTLOADER_USB_MODE
void tick_stop(void)
{
    CPU_INT_DIS = TIMER1_MASK;
    TIMER1_CFG = 0;
}
#endif
