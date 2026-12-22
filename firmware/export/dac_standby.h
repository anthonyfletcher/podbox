/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The codec powered down while the player sleeps and no PCM plays. The
 * 5G's WM8758 (wm8758-standby.c) turns off its PLL, DAC, mixers and outputs;
 * it is the I2S clock master, so every start of PCM wakes it first, and only
 * the mixer starts PCM. The 6G's CS42L55 (cs42l55-standby.c) goes to
 * PDN_CODEC, and wakes with the I2S running, from its unmute.
 ****************************************************************************/
#ifndef _DAC_STANDBY_H_
#define _DAC_STANDBY_H_

#include <stdbool.h>
#include "config.h"

#ifdef HAVE_DAC_STANDBY
/* From the power thread at each step: into standby if it is due */
void dac_idle_poll(bool sleeping);
/* Before any start of PCM, never under pcm_play_lock(): marks the start on
   its way, and on the 5G wakes the codec from standby, waiting on I2C in a
   thread; awake it returns at once, from an interrupt too */
void dac_wake(void);
/* In standby now: the sleep at 32 kHz waits for it (sleep32.h) */
bool dac_in_standby(void);
#else
static inline void dac_idle_poll(bool sleeping)
{
    (void)sleeping;
}
static inline void dac_wake(void)
{
}
#endif

#endif /* _DAC_STANDBY_H_ */
