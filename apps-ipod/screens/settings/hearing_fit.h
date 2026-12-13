/***************************************************************************
 * GNU General Public License (version 2+)
 * Interface to hearing_fit.c.
 ****************************************************************************/
#ifndef _HEARING_FIT_H
#define _HEARING_FIT_H

#include <stdbool.h>
#include "eq.h"

/* The test's tones, 250 Hz to 8 kHz an octave apart */
#define HEARING_TONES        6
/* Filters a single ear's correction may use */
#define HEARING_MAX_FILTERS  6

enum { HEARING_LEFT = 0, HEARING_RIGHT, HEARING_EARS };

/* global_settings.hearing_correction */
enum {
    HEARING_OFF = 0,
    HEARING_LIGHT,
    HEARING_MEDIUM,
    HEARING_STRONG,
};

extern const int hearing_tone_hz[HEARING_TONES];

/* How far each ear and tone sits above the best point of either ear, once
 * normal hearing's own shape is taken off, in tenths of a dB */
void hearing_shortfall(const int thr[HEARING_EARS][HEARING_TONES],
                       int out[HEARING_EARS][HEARING_TONES]);

/* Each ear's boost at each tone, in tenths of a dB, from the thresholds the
 * test found (tenths of a dB, lower being a quieter tone heard). */
void hearing_boost(const int thr[HEARING_EARS][HEARING_TONES], int strength,
                   int boost[HEARING_EARS][HEARING_TONES]);

/* One ear's boosts as filters, as few as stay within half a dB of the
 * octave-band design: how many went into out, or -1 once abort() says so.
 * Uses eq_fit(), so one at a time, beside any other fit. */
int hearing_filters(const int boost[HEARING_TONES],
                    struct eq_band_setting out[HEARING_MAX_FILTERS],
                    bool (*abort)(void));

#endif
