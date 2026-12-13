/***************************************************************************
 * GNU General Public License (version 2+)
 * Interface to hearing_tone.c.
 ****************************************************************************/
#ifndef _HEARING_TONE_H_
#define _HEARING_TONE_H_

#include <stdbool.h>

/* Beeps of a pure tone in one ear (0 left, 1 right), the other silent,
 * amplitude out of 32767, until stopped: three of 250 ms a quarter second
 * apart, a second's gap, and again. */
void hearing_tone_start(int hz, int ear, int amplitude);
/* Fades the beep under way out, 30 ms; hearing_tone_silent() once done. */
void hearing_tone_stop(void);
bool hearing_tone_silent(void);

#endif
