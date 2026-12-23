/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Hearing Correction: a precut that keeps the larger boost from clipping,
 * then each ear's own filters, from a hearing test, run on that ear's
 * channel alone with the equaliser's filter code. It sits after everything that
 * mixes or swaps the channels (Channels, Haas Surround), so each channel
 * is what reaches that ear; a mono source is widened to two channels at the
 * DSP's input while it is on (dsp_sample_io.c asks).
 * The settings post a filter set from the UI thread into the bank the
 * codec thread is not reading, then bump a count; the codec thread takes
 * the set up, works out its coefficients at the output rate and flushes
 * the histories. A set changes when a test is kept or the strength moves,
 * so the step is not faded.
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
#include "dsp_core.h"
#include "dsp_misc.h"
#include "dsp_proc_entry.h"
#include "dsp_filter.h"
#include "eq_filter.h"
#include "hearing.h"
#include <string.h>

struct hearing_set
{
    struct eq_band_setting band[2][HEARING_DSP_FILTERS];
    int n[2];
    int precut;     /* tenths of a dB */
};

/* Written by the settings */
static struct hearing_set bank[2];
static volatile int posted;         /* the bank last written */
static volatile unsigned int posted_count;
static volatile bool widen;

/* The codec thread's */
static struct hearing_set set;
static struct dsp_filter filter[2][HEARING_DSP_FILTERS];
static int32_t gain;                /* the precut, s0.31 */
static unsigned int taken_count;
static unsigned int fout;
static bool reload = true;

static void load(void)
{
    if (taken_count != posted_count)
    {
        taken_count = posted_count;
        set = bank[posted];
        reload = true;
    }
    if (!reload)
        return;
    reload = false;

    for (int ch = 0; ch < 2; ch++)
        for (int i = 0; i < set.n[ch]; i++)
        {
            const struct eq_band_setting *b = &set.band[ch][i];
            eq_filter_coefs(b->type, fp_div(b->cutoff, fout, 32),
                            b->q ?: 1, b->gain, &filter[ch][i]);
            filter_flush(&filter[ch][i]);
        }
    /* fp_factor gives s15.16; 0 dB and below fits s0.31 */
    gain = set.precut > 0 ?
        (int32_t)fp_factor(-((long)set.precut << 16) / 10, 16) << 15 : 0;
}

static void hearing_process(struct dsp_proc_entry *this,
                            struct dsp_buffer **buf_p)
{
    struct dsp_buffer *buf = *buf_p;
    int count = buf->remcount;

    load();
    if (buf->format.num_channels < 2)
        return;     /* mono still being widened, for a buffer or so */

    /* The precut first: the filters' sums do not saturate */
    for (int ch = 0; ch < 2; ch++)
    {
        if (gain)
        {
            int32_t *x = buf->p32[ch];
            for (int s = 0; s < count; s++)
                x[s] = FRACMUL(x[s], gain);
        }
        for (int i = 0; i < set.n[ch]; i++)
            eq_filter_process(&filter[ch][i], set.band[ch][i].type, false,
                              &buf->p32[ch], count, 1);
    }

    (void)this;
}

/** Settings **/

void dsp_hearing_set(const struct eq_band_setting *left, int nleft,
                     const struct eq_band_setting *right, int nright,
                     int precut)
{
    int b = posted ^ 1;
    struct hearing_set *s = &bank[b];
    const struct hearing_set *was = &bank[posted];

    nleft = MAX(0, MIN(nleft, HEARING_DSP_FILTERS));
    nright = MAX(0, MIN(nright, HEARING_DSP_FILTERS));
    precut = MAX(0, precut);
    /* The same set again (every settings apply comes here) posts nothing:
     * a post clears the filters' histories, which can click */
    if (was->n[0] != nleft || was->n[1] != nright || was->precut != precut
        || memcmp(was->band[0], left, nleft * sizeof *left)
        || memcmp(was->band[1], right, nright * sizeof *right))
    {
        memcpy(s->band[0], left, nleft * sizeof *left);
        memcpy(s->band[1], right, nright * sizeof *right);
        s->n[0] = nleft;
        s->n[1] = nright;
        s->precut = precut;
        posted = b;
        posted_count++;
    }

    widen = nleft + nright > 0;
    dsp_proc_enable(dsp_get_config(CODEC_IDX_AUDIO), DSP_PROC_HEARING,
                    widen);
}

bool dsp_hearing_widens_mono(void)
{
    return widen;
}

/** DSP interface **/

static intptr_t hearing_configure(struct dsp_proc_entry *this,
                                  struct dsp_config *dsp,
                                  unsigned int setting,
                                  intptr_t value)
{
    switch (setting)
    {
    case DSP_PROC_INIT:
        if (value == 0)
        {
            this->process = hearing_process;
            fout = dsp_get_output_frequency(dsp);
            reload = true;
        }
        dsp_proc_activate(dsp, DSP_PROC_HEARING, true);
        break;

    case DSP_FLUSH:
        for (int ch = 0; ch < 2; ch++)
            for (int i = 0; i < HEARING_DSP_FILTERS; i++)
                filter_flush(&filter[ch][i]);
        break;

    case DSP_SET_OUT_FREQUENCY:
        fout = value;
        reload = true;
        break;

    case DSP_PROC_NEW_FORMAT:
        DSP_PRINT_FORMAT(DSP_PROC_HEARING, *(struct sample_format *)value);
        return PROC_NEW_FORMAT_OK;
    }

    return 0;
}

/* Database entry */
DSP_PROC_DB_ENTRY(
    HEARING,
    hearing_configure);
