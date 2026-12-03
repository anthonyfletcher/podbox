/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to eq_correction.c.
 ****************************************************************************/
#ifndef _EQ_CORRECTION_H
#define _EQ_CORRECTION_H

#include <stdbool.h>
#include <stddef.h>
#include "eq.h"
#include "rbpaths.h"

#define EQ_CORRECTION_DIR EQS_DIR "/headphones"

/* At most this many filters in a correction: the DSP slots past the
 * settings' bands. */
#define EQ_CORRECTION_MAX (EQ_DSP_SLOTS - EQ_NUM_BANDS)

/* The chosen correction's filters as the DSP plays them, into out: Q in
 * tenths, raised where it must be to fit the DSP at both output rates.
 * Returns how many; 0 when Headphone Correction is Off or its file is
 * missing or unusable. A file read whole is kept until the setting names
 * a different one or eq_correction_forget(); an unusable one is read again
 * each time. */
int eq_correction_bands(struct eq_band_setting *out);
/* The file may have changed on disk: the next eq_correction_bands() reads
 * it again. */
void eq_correction_forget(void);

/* The chosen correction's name, its file's without the extension, into
 * buf; NULL when Off or unusable. */
const char *eq_correction_name(char *buf, size_t len);
/* How many filters the equalizer runs now: a fit's, or the owner's and the
 * correction's as they are. */
int eq_correction_running(void);

/* After eq_apply() has played the exact set -- the owner's bands, then
 * the correction's nc filters -- asks for the two, and Virtual Speakers'
 * peaks when it is on, to be fitted with as few bands as pass, at most
 * ten, played in its place once made. UI thread. */
void eq_correction_fit(const struct eq_band_setting *owner, int nc);
/* Stops playing or making a fit; true if one was playing, so the caller
 * must play the exact set again. */
bool eq_correction_unfit(void);
/* The background thread is up: a fit asked for before it was can start. */
void eq_correction_start(void);

/* If Too Many Bands */
#define EQ_OVERFLOW_KEEP_BOTH   0
#define EQ_OVERFLOW_CORRECTION  1

/* The Headphone Correction list. MENU_ATTACHED_USB if USB took it. */
int eq_correction_screen(void);

#endif
