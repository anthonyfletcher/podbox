/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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

/* 2:1 and 4:1 decimation for the resampler: 88.2 and 96 kHz to 44.1 and
 * 48, 176.4 and 192 kHz to the same through two stages. At those ratios
 * the Hermite lands on whole samples and simply drops the rest, so
 * everything above the new Nyquist folds back into the audible band.
 *
 * Each stage is a Kaiser-windowed half-band FIR: every other tap is zero
 * and the centre is 1/2, so an output costs one multiply per pair of
 * symmetric taps. The 71-tap final stage is flat to 18 kHz (+-0.0005 dB),
 * -0.35 dB at 20 kHz, and 90 dB down on everything that would fold below
 * 18 kHz; the 31-tap first stage of 4:1 is 90 dB down on what would fold
 * into the second stage's passband. The delay is half a stage's length,
 * about 0.4 ms. Only the audio DSP decimates: the voice is upsampled.
 *
 * A stage works on its history followed by the new input, split a channel
 * at a time into its even and odd samples: the taps all fall on the even
 * ones and the centre on the odd, so the filter reads both contiguously
 * (halfband_fir(), in resample_halfband_arm.S on ARM). The unused tail is
 * kept as the next history. */

#include "rbcodecconfig.h"
#include "platform.h"
#include "dsp_core.h"
#include "resample_halfband.h"
#include <string.h>

#define TAPS1       31      /* first stage of 4:1 */
#define TAPS2       71      /* the 2:1, and the last stage of 4:1 */
#define OUT_MAX     192     /* RESAMPLE_BUF_COUNT */

/* The most a stage is fed, for at most m outputs: see stage_limit() */
#define MID_MAX     (TAPS2 + 2 * OUT_MAX - 1)
#define WORK_MAX    (TAPS1 + 2 * MID_MAX - 1)

/* Odd taps from the centre outwards, s0.31; the centre is 1/2 */
static const int32_t coef1[(TAPS1 + 1) / 4] =
{
    670785010, -191982566, 84231900, -36774329,
    14093255, -4258471, 833156, -41671,
};

static const int32_t coef2[(TAPS2 + 1) / 4] =
{
    681201771, -220851284, 125322786, -82278243, 57117560, -40456583,
    28699040, -20151499, 13884004, -9315193, 6039966, -3752249,
    2209115, -1213894, 607929, -265923, 92357, -17859,
};

struct stage
{
    const int32_t *coef;
    int ncoef;
    int taps;
    int hlen;                   /* history held, per channel */
    int32_t hist[2][TAPS2];
};

static struct stage stage1 = { coef1, ARRAYLEN(coef1), TAPS1, 0, {{0}} };
static struct stage stage2 = { coef2, ARRAYLEN(coef2), TAPS2, 0, {{0}} };
static int stages;              /* 0 (Hermite), 1 or 2 */

static int32_t even[(WORK_MAX + 1) / 2], odd[(WORK_MAX + 1) / 2];
static int32_t mid[MID_MAX];

/* count outputs: out[i] is odd[i] / 2 plus coef[k] times
 * (even[i - k] + even[i + 1 + k]) for each k, rounded. Samples are s3.28,
 * so a pair sum fits while both stay below 4.0. */
void halfband_fir(const int32_t *even, const int32_t *odd, int32_t *out,
                  int count, const int32_t *coef, int ncoef);

#if !defined(CPU_ARM) || defined(CPU_ARM_MICRO)
void halfband_fir(const int32_t *even, const int32_t *odd, int32_t *out,
                  int count, const int32_t *coef, int ncoef)
{
    for (int i = 0; i < count; i++)
    {
        int64_t acc = (int64_t)odd[i] * (1 << 30) + (1 << 30);

        for (int k = 0; k < ncoef; k++)
            acc += (int64_t)(even[i - k] + even[i + 1 + k]) * coef[k];

        out[i] = acc >> 31;
    }
}
#endif

/* Half a stage of zeros, so the first output is centred on the first
 * input sample */
static void stage_reset(struct stage *st)
{
    st->hlen = (st->taps - 1) / 2;
    memset(st->hist, 0, sizeof (st->hist));
}

/* Input that leaves a stage at most m outputs, and at most taps - 1
 * samples of history: outputs are floor((hlen + n - taps) / 2) + 1. */
static int stage_limit(const struct stage *st, int m)
{
    return st->taps + 2 * m - 1 - st->hlen;
}

/* x[i] into even[i / 2] or odd[i / 2] */
static void split(const int32_t *x, int from, int to)
{
    for (int i = from; i < to; i++)
        (i & 1 ? odd : even)[i >> 1] = x[i - from];
}

/* One channel through one stage; returns the outputs and leaves the new
 * history length in *hlen. Output i is centred on sample 2i + half, which
 * is odd: odd[i + h], between even[i + h] and even[i + h + 1]. */
static int stage_run(struct stage *st, int ch, const int32_t *in, int n,
                     int32_t *out, int *hlen)
{
    int total = st->hlen + n;
    int count = total >= st->taps ? (total - st->taps) / 2 + 1 : 0;
    int h = (st->taps - 3) / 4;
    int32_t *hist = st->hist[ch];

    split(hist, 0, st->hlen);
    split(in, st->hlen, total);
    halfband_fir(even + h, odd + h, out, count, st->coef, st->ncoef);

    *hlen = total - 2 * count;
    for (int i = 0; i < *hlen; i++)
        hist[i] = (i & 1 ? odd : even)[count + (i >> 1)];
    return count;
}

bool halfband_select(unsigned int dsp_id, uint32_t delta)
{
    if (dsp_id != CODEC_IDX_AUDIO)
        return false;
    stages = delta == 2 << 16 ? 1 : delta == 4 << 16 ? 2 : 0;
    halfband_flush();
    return stages != 0;
}

bool halfband_active(unsigned int dsp_id)
{
    return dsp_id == CODEC_IDX_AUDIO && stages != 0;
}

void halfband_flush(void)
{
    stage_reset(&stage1);
    stage_reset(&stage2);
}

int halfband_process(struct dsp_buffer *src, struct dsp_buffer *dst)
{
    int room = MIN(dst->bufcount, OUT_MAX);
    int n = stage_limit(&stage2, room);
    int channels = src->format.num_channels;
    int hlen1 = stage1.hlen, hlen2 = stage2.hlen, count = 0;

    if (stages == 2)
        n = stage_limit(&stage1, n);
    n = MIN(n, src->remcount);

    for (int ch = 0; ch < channels; ch++)
    {
        const int32_t *in = src->p32[ch];
        int m = n;

        if (stages == 2)
        {
            m = stage_run(&stage1, ch, in, n, mid, &hlen1);
            in = mid;
        }
        count = stage_run(&stage2, ch, in, m, dst->p32[ch], &hlen2);
    }

    stage1.hlen = hlen1;
    stage2.hlen = hlen2;
    dst->remcount = count;
    return n;
}
