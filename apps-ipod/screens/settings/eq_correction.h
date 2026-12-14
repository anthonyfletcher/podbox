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
/* The file may have changed on disk: reads it again now, on the calling
 * thread, so the background thread never reads it. */
void eq_correction_forget(void);

/* The chosen correction's name, its file's without the extension, into
 * buf; NULL when Off or unusable. */
const char *eq_correction_name(char *buf, size_t len);
/* How many filters the equalizer runs now: a fit's (folded, the more of
 * either ear's), or the owner's and the correction's as they are. */
int eq_correction_running(void);

/* For the owner's bands and the correction's nc filters, with Virtual
 * Speakers' peaks when it is on: plays their fit if one is kept, else asks
 * for one, with as few bands as pass, at most ten, played once made. With
 * keep, a fit playing now plays on until then. True when a fit (or
 * Correction Only) plays; false leaves the exact set to the caller. UI
 * thread. */
bool eq_correction_fit(const struct eq_band_setting *owner, int nc,
                       bool keep);
/* Stops playing or making a fit; true if one was playing, so the caller
 * must play the exact set again. */
bool eq_correction_unfit(void);
/* The background thread is up: a fit asked for before it was can start. */
void eq_correction_start(void);

/* Whether the EQ plays a fit per ear with Hearing Correction in it */
bool eq_correction_folded(void);
/* One set for both ears again, and Hearing its own stage: before the exact
 * set plays. Never yields. */
void eq_correction_unfold(void);
/* Hearing Correction, or a stage hearing_fold_blocked() reads, changed: the
 * EQ is applied again where that may fold or unfold it. UI thread. */
void eq_correction_refold(void);
/* Hearing's filters for the strength set landed: the fit is asked again
 * where it waits for them. Hearing's background thread. */
void eq_correction_hearing_landed(void);

/* What the fit is doing, for the Background Tasks screen */
#define EQ_FIT_IDLE     0
#define EQ_FIT_SETTLING 1       /* waiting a second for changes to stop */
#define EQ_FIT_FITTING  2
struct eq_fit_status
{
    int phase;
    int bands;                  /* fitting: how many */
    long since;                 /* fitting: the tick it started */
    int last_in, last_out;      /* the last fit; last_in 0 for none yet */
    bool last_vs;               /* with Virtual Speakers' peaks */
    bool last_folds;            /* and a fit per ear with Hearing's */
    int last_fk[2];             /* its bands, left and right */
    bool last_overtime;         /* given up at the time limit */
    long last_ms;
    int kept;                   /* fits kept */
};
void eq_correction_status(struct eq_fit_status *s);

/* If Too Many Bands */
#define EQ_OVERFLOW_KEEP_BOTH   0
#define EQ_OVERFLOW_CORRECTION  1

/* The Headphone Correction list. MENU_ATTACHED_USB if USB took it. */
int eq_correction_screen(void);

#endif
