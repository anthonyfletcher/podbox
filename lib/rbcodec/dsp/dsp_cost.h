/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The time each stage of the audio DSP takes, for Signal Path's cost per
 * stage. Counted only while something asks: off, each stage pays one
 * test of a flag. Slots are DSP_PROC_* ids; slot 0, the reserved id, is the
 * output stage's conversion and dither.
 ****************************************************************************/
#ifndef DSP_COST_H
#define DSP_COST_H

#include <stdbool.h>

#define DSP_COST_OUTPUT 0
#define DSP_COST_SLOTS  32

extern bool dsp_cost_counting;
void dsp_cost_add(unsigned int slot, unsigned long since);

/* Start or stop counting */
void dsp_cost_count(bool on);

/* A slot's total in microseconds, and the clock it is counted by; both
 * wrap, so a reader differences two samples */
unsigned long dsp_cost_usec(unsigned int slot);
unsigned long dsp_cost_now(void);

/* Runs `call`, a stage's work, timed into `slot` when counting and the DSP
 * is the audio one */
#define DSP_COST_RUN(audio, slot, call)                         \
    do {                                                        \
        if (UNLIKELY(dsp_cost_counting) && (audio))             \
        {                                                       \
            unsigned long since_ = USEC_TIMER;                  \
            call;                                               \
            dsp_cost_add((slot), since_);                       \
        }                                                       \
        else                                                    \
            call;                                               \
    } while (0)

#endif /* DSP_COST_H */
