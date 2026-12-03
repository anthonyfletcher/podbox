/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Virtual Speakers: the two channels as a pair of speakers at 30 or 45
 * degrees either side of straight ahead. Each ear hears its own speaker
 * and, later and duller, the other one; then both ears take the colouring
 * an ear gives sound from in front. The first part is Custom crossfeed's
 * loop with fitted values, the second two EQ peaks, so nothing here runs
 * per sample of its own. The equalizer can take the peaks into its own fit
 * (apps' eq_correction.c), saving their pass.
 *
 * Parts, in order:
 *   - the fitted values, one row per angle
 *   - the setting, and the peaks in the EQ
 *   - what crossfeed.c calls: coefficients, flush, process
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
#include "rbcodecconfig.h"
#include "fixedpoint.h"
#include "fracmul.h"
#include "replaygain.h"
#include "dsp_misc.h"
#include "dsp_proc_entry.h"
#include "dsp_filter.h"
#include "eq_filter.h"
#include "eq.h"
#include "vspeakers.h"
#include <string.h>

/* crossfeed.c's, or dsp_arm.S's on ARM */
void crossfeed_process(struct dsp_proc_entry *this,
                       struct dsp_buffer **buf_p);

/** The fitted values **/

/* Fitted by .build/vspk-rig/fit.py to the CIPIC HRTF database (Copyright
 * (c) 2001 The Regents of the University of California), its 45 subjects,
 * each speaker on both sides:
 *   - delay: the far ear's lag, the median of the cross-correlations below
 *     1.5 kHz;
 *   - cross_lf, cross_hf, cutoff: far ear over near ear as one first-order
 *     high shelf, 150 Hz to 10 kHz (1.4 and 1.8 dB RMS off);
 *   - peaks: near ear over the diffuse field, a lift at 3-5 kHz and the
 *     notch at 7.5 kHz, 200 Hz to 12 kHz (0.8 dB RMS off).
 * direct and both cross gains already carry the cut that keeps a mono input
 * at or under 0 dB at every frequency, peaks included, at 44.1 and 48 kHz.
 * Gains are dB x 10, Q x 10. */
static const struct vspeakers_fit
{
    int16_t delay_us;
    int16_t direct;
    int16_t cross_lf;
    int16_t cross_hf;
    int16_t cutoff;                     /* Hz, the shelf's midpoint */
    struct { int16_t hz, q, db; } peaks[2];
} fits[] =
{
    [VSPEAKERS_30] = { 305, -59, -64, -169, 1229,
                       { { 5718, 7, 95 }, { 7458, 13, -129 } } },
    [VSPEAKERS_45] = { 463, -59, -62, -224, 1423,
                       { { 5677, 7, 132 }, { 7347, 8, -133 } } },
};

#define NUM_PEAKS VSPEAKERS_PEAKS

static int vspeakers_angle = VSPEAKERS_30;
static struct dsp_filter peaks[NUM_PEAKS];
static struct dsp_filter unpeaks[NUM_PEAKS];   /* their inverse, for mono */
static bool peaks_in_eq;

/** The setting **/

void dsp_set_crossfeed_angle(int angle)
{
    if (angle == vspeakers_angle)
        return;

    vspeakers_angle = angle;

    /* Crossfeed's init works the values out again for whichever type */
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    if (dsp_proc_enabled(dsp, DSP_PROC_CROSSFEED))
        dsp_proc_enable(dsp, DSP_PROC_CROSSFEED, true);
}

int vspeakers_peaks(struct eq_band_setting *out)
{
    const struct vspeakers_fit *fit = &fits[vspeakers_angle];

    for (int i = 0; i < NUM_PEAKS; i++)
        out[i] = (struct eq_band_setting){ EQ_FILTER_PEAK, fit->peaks[i].hz,
                                           fit->peaks[i].q,
                                           fit->peaks[i].db };
    return NUM_PEAKS;
}

void dsp_vspeakers_peaks_in_eq(bool in_eq)
{
    if (in_eq == peaks_in_eq)
        return;
    peaks_in_eq = in_eq;
    crossfeed_reactivate();
}

bool vspeakers_peaks_in_eq(void)
{
    return peaks_in_eq;
}

/** For crossfeed.c **/

int vspeakers_update(int32_t *gain, int32_t coefs[3], unsigned int fout)
{
    const struct vspeakers_fit *fit = &fits[vspeakers_angle];

    /* As crossfeed_custom_update_filter(), less its cutoff adjustment: the
       fit's cutoff is the shelf's midpoint already */
    long scaler = get_replaygain_int(fit->cross_lf * 10) << 7;
    filter_shelf_coefs(fp_div(fit->cutoff, fout, 32),
                       fit->cross_hf - fit->cross_lf, false, coefs);
    coefs[0] = FRACMUL_SHL(coefs[0], scaler, 4);
    coefs[1] = FRACMUL_SHL(coefs[1], scaler, 4);
    coefs[2] <<= 4;

    *gain = get_replaygain_int(fit->direct * 10) << 7;

    for (int i = 0; i < NUM_PEAKS; i++)
    {
        unsigned long fc = fp_div(fit->peaks[i].hz, fout, 32);
        eq_filter_coefs(EQ_FILTER_PEAK, fc, fit->peaks[i].q,
                        fit->peaks[i].db, &peaks[i]);
        eq_filter_coefs(EQ_FILTER_PEAK, fc, fit->peaks[i].q,
                        -fit->peaks[i].db, &unpeaks[i]);
    }

    int frames = (fit->delay_us * fout + 500000) / 1000000;
    if (frames < 1)
        frames = 1;
    if (frames > VSPEAKERS_DELAY_LEN(DSP_OUT_MAX_HZ) / 2)
        frames = VSPEAKERS_DELAY_LEN(DSP_OUT_MAX_HZ) / 2;
    return frames;
}

void vspeakers_flush(void)
{
    for (int i = 0; i < NUM_PEAKS; i++)
    {
        memset(peaks[i].history, 0, sizeof (peaks[i].history));
        memset(peaks[i].frac, 0, sizeof (peaks[i].frac));
        memset(unpeaks[i].history, 0, sizeof (unpeaks[i].history));
        memset(unpeaks[i].frac, 0, sizeof (unpeaks[i].frac));
    }
}

/* A peak with its gain negated is its exact inverse, so on a mono track the
 * EQ's copy of the peaks is undone */
void vspeakers_process(struct dsp_proc_entry *this,
                       struct dsp_buffer **buf_p)
{
    struct dsp_buffer *buf = *buf_p;

    if (buf->format.num_channels < 2)
    {
        if (peaks_in_eq)
            for (int i = 0; i < NUM_PEAKS; i++)
                eq_peak_process(&unpeaks[i], buf->p32, buf->remcount, 1);
        return;
    }

    crossfeed_process(this, buf_p);
    buf = *buf_p;
    if (!peaks_in_eq)
        for (int i = 0; i < NUM_PEAKS; i++)
            eq_peak_process(&peaks[i], buf->p32, buf->remcount, 2);
}
