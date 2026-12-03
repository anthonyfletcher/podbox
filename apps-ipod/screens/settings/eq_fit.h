/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to eq_fit.c.
 ****************************************************************************/
#ifndef _EQ_FIT_H
#define _EQ_FIT_H

#include <stdbool.h>
#include "eq.h"

/* A band to be fitted: as struct eq_band_setting, with Q in hundredths. */
struct eq_fit_band
{
    int type;       /* enum eq_filter_type */
    int cutoff;     /* Hz */
    int q100;
    int gain;       /* tenths of a dB */
};

#define EQ_FIT_ABORTED  (-1)
#define EQ_FIT_NONE     0

/* Fits the n bands in (n <= EQ_DSP_SLOTS) as heard at output rate fs with
 * as few as pass, at most `most` (up to EQ_NUM_BANDS), each within the
 * DSP's bounds at both output rates. Under EQ_NUM_BANDS only the quick
 * start is tried.
 * Returns how many went into out; EQ_FIT_NONE if no fit comes within
 * 0.5 dB of the bands from 20 Hz to 20 kHz, or a band is too wide for its
 * gain to model (a peak under Q 0.25 at 24 dB, a shelf under Q 0.13);
 * EQ_FIT_ABORTED once abort() says so before any fit passes, which it asks
 * as it yields; after one passes, abort() ends the search for fewer bands
 * and that fit is returned. With the whole CPU, about three seconds on the
 * iPod Video boosted for a correction and six bands of the owner's, and up
 * to about twenty when the quick start misses. One fit at a time. */
int eq_fit(const struct eq_fit_band *in, int n, int most, unsigned int fs,
           struct eq_band_setting *out, bool (*abort)(void));

#endif
