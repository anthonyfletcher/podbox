/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * How busy each core is: the time it spends asleep in the scheduler's idle
 * loop, counted there, and everything else in a window is the core at work.
 * core_sleep() returns with the waking interrupt, and any FIQ such as the
 * PCM refill, already handled, so their time counts as asleep: the load
 * reads somewhat low while interrupts are busy, as during playback. The
 * counting is two timer reads a sleep, so it always runs; a reader
 * differences two samples.
 ****************************************************************************/
#ifndef CPU_LOAD_H
#define CPU_LOAD_H

#include "config.h"
#include "system.h"

/* Microseconds asleep, each core's own, wrapping */
extern unsigned long cpu_load_slept_usec[NUM_CORES];

/* Around the idle loop's core_sleep(): the time going to sleep, then the
 * time asleep added on waking */
static inline unsigned long cpu_load_stamp(void)
{
    return USEC_TIMER;
}

static inline void cpu_load_woke(unsigned int core, unsigned long since)
{
    cpu_load_slept_usec[core] += USEC_TIMER - since;
}

/* A core's time asleep and the clock, read together */
void cpu_load_read(unsigned int core, unsigned long *slept,
                   unsigned long *now);

#endif /* CPU_LOAD_H */
