/***************************************************************************
 * GNU General Public License (version 2+)
 * Hearing Correction's maths: from the thresholds a hearing test found to
 * each ear's boost, and from a boost to the filters the hearing stage plays.
 * Platform-free apart from eq_fit()'s yield, so it builds and runs on a
 * host.
 * A threshold is how loud a tone had to be before the listener heard it.
 * Normal hearing needs some frequencies louder than others, so the
 * reference threshold of hearing comes off first: ISO 226:2003's T_f (free
 * field, the same values as ISO 389-7), relative to 1 kHz. What is left is
 * measured from the best point of either ear; the first 5 dB of any
 * shortfall is the spread between ears and between runs and gets nothing,
 * and a share of the rest, at most 8 dB, is the boost.
 * Parts, in order:
 *   - thresholds to boosts
 *   - boosts to filters: an octave-band design, then eq_fit() to fewer
 ****************************************************************************/

#include <stdbool.h>
#include <limits.h>
#include "eq_curve.h"
#include "eq_fit.h"
#include "hearing_fit.h"

const int hearing_tone_hz[HEARING_TONES] = {
    250, 500, 1000, 2000, 4000, 8000
};

/** thresholds to boosts **/

/* ISO 226:2003 T_f at the six tones, less T_f at 1 kHz, in tenths of a dB */
static const int reference[HEARING_TONES] = { 90, 20, 0, -37, -78, 102 };

#define DEAD_ZONE   50      /* tenths of a dB */
#define MOST_BOOST  80

/* The share of a shortfall each strength makes up */
static const unsigned char share[][2] = {
    [HEARING_OFF]    = { 0, 1 },
    [HEARING_LIGHT]  = { 1, 4 },
    [HEARING_MEDIUM] = { 1, 3 },
    [HEARING_STRONG] = { 1, 2 },
};

void hearing_shortfall(const int thr[HEARING_EARS][HEARING_TONES],
                       int out[HEARING_EARS][HEARING_TONES])
{
    int best = INT_MAX;

    for (int e = 0; e < HEARING_EARS; e++)
        for (int k = 0; k < HEARING_TONES; k++)
            if (thr[e][k] - reference[k] < best)
                best = thr[e][k] - reference[k];
    for (int e = 0; e < HEARING_EARS; e++)
        for (int k = 0; k < HEARING_TONES; k++)
            out[e][k] = thr[e][k] - reference[k] - best;
}

void hearing_boost(const int thr[HEARING_EARS][HEARING_TONES], int strength,
                   int boost[HEARING_EARS][HEARING_TONES])
{
    if (strength < HEARING_OFF || strength > HEARING_STRONG)
        strength = HEARING_OFF;
    hearing_shortfall(thr, boost);
    for (int e = 0; e < HEARING_EARS; e++)
        for (int k = 0; k < HEARING_TONES; k++)
        {
            int over = boost[e][k] - DEAD_ZONE;
            int b = over > 0 ? over * share[strength][0]
                               / share[strength][1] : 0;
            boost[e][k] = b < MOST_BOOST ? b : MOST_BOOST;
        }
}

/** boosts to filters **/

/* Designed at the usual output rate; the fit keeps each filter within the
 * DSP's limits at both. */
#define DESIGN_FS   44100
#define PASSES      24

/* A shelf at each end holds the boost flat past the tones. Its corner sits
 * an octave in, so that it has its whole gain by the end tone: at its
 * corner a shelf gives only about half. An octave-wide peak sits at each
 * tone between. */
static const struct { enum eq_filter_type type; int hz, q; } shape[] = {
    { EQ_FILTER_LOW_SHELF,   500,  7 },
    { EQ_FILTER_PEAK,        500, 14 },
    { EQ_FILTER_PEAK,       1000, 14 },
    { EQ_FILTER_PEAK,       2000, 14 },
    { EQ_FILTER_PEAK,       4000, 14 },
    { EQ_FILTER_HIGH_SHELF, 4000,  7 },
};

static struct eq_curve curve;

static int point_of(int hz)
{
    return (eq_curve_position(hz) * (EQ_CURVE_POINTS - 1) + 32768) >> 16;
}

int hearing_filters(const int boost[HEARING_TONES],
                    struct eq_band_setting out[HEARING_MAX_FILTERS],
                    bool (*abort)(void))
{
    struct eq_band_setting s[HEARING_TONES];
    struct eq_fit_band in[HEARING_TONES];
    int pt[HEARING_TONES], own[HEARING_TONES];
    int n = 0;
    bool any = false;

    for (int k = 0; k < HEARING_TONES; k++)
        any |= boost[k] != 0;
    if (!any)
        return 0;

    /* What each band gives at its own tone for 6 dB of gain */
    eq_curve_init(&curve, DESIGN_FS);
    for (int k = 0; k < HEARING_TONES; k++)
    {
        s[k].type = shape[k].type;
        s[k].cutoff = shape[k].hz;
        s[k].q = shape[k].q;
        s[k].gain = 60;
        pt[k] = point_of(hearing_tone_hz[k]);
        eq_curve_set_band(&curve, k, &s[k]);
        own[k] = curve.band_cdb[k][pt[k]];
        s[k].gain = boost[k];
        eq_curve_set_band(&curve, k, &s[k]);
    }

    /* Gauss-Seidel on the gains: each band in turn takes up what the sum
     * still misses at its tone. The neighbours overlap by well under half,
     * so it settles to the tenth of a dB in a few passes. */
    for (int pass = 0; pass < PASSES; pass++)
        for (int k = 0; k < HEARING_TONES; k++)
        {
            int miss = boost[k] * 10 - eq_curve_total(&curve, pt[k]);
            int g = s[k].gain + (miss * 60 + (miss < 0 ? -own[k] : own[k]) / 2)
                                / own[k];
            g = g < -120 ? -120 : g > 120 ? 120 : g;
            if (g != s[k].gain)
            {
                s[k].gain = g;
                eq_curve_set_band(&curve, k, &s[k]);
            }
        }

    for (int k = 0; k < HEARING_TONES; k++)
    {
        in[k].type = s[k].type;
        in[k].cutoff = s[k].cutoff;
        in[k].q100 = s[k].q * 10;
        in[k].gain = s[k].gain;
    }
    n = eq_fit(in, HEARING_TONES, HEARING_MAX_FILTERS, DESIGN_FS, out, abort);
    if (n == EQ_FIT_ABORTED)
        return -1;
    if (n > 0)
        return n;

    /* No fewer: the design itself, its silent bands left out */
    for (int k = 0; k < HEARING_TONES; k++)
        if (s[k].gain != 0)
            out[n++] = s[k];
    return n;
}
