/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The dithered output's per-channel loops, from dsp_sample_output.c, where
 * the rest of the dither still lives, and automatic dither's test of each
 * block. dither_arm.S stands in for the loop below DITHER_HIRES_HZ on ARM,
 * with the same output.
 *
 * The "dither" code to convert the 24-bit samples produced by libmad was
 * taken from the coolplayer project - coolplayer.sourceforge.net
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
#include "platform.h"
#include "dsp-util.h"
#include "dither.h"

/* Eight at a time, so a source that is not exact, which shows on almost its
   first samples, costs almost nothing */
bool dither_block_exact(int32_t * const p32[], int channels, int count,
                        int scale)
{
    const int32_t mask = (1L << scale) - 1;

    for (int ch = 0; ch < channels; ch++)
    {
        const int32_t *s = p32[ch];
        int i = 0;

        for (; i + 8 <= count; i += 8)
            if ((s[i] | s[i + 1] | s[i + 2] | s[i + 3] |
                 s[i + 4] | s[i + 5] | s[i + 6] | s[i + 7]) & mask)
                return false;

        for (; i < count; i++)
            if (s[i] & mask)
                return false;
    }

    return true;
}

/* Dither, quantize to the output range and save the quantization error */
static inline int16_t dither_quantize(struct dither_state *dither,
                                      int32_t sample, int scale)
{
    /* 1/2 bit of significance for correct rounding */
    int32_t output = sample + (1L << (scale - 1));

    /* Dither, highpass triangle PDF, from the upper bits since the lower
       ones repeat after few samples */
    uint32_t random = dither->random*0x0019660dUL + 0x3c6ef35fUL;
    output += (int32_t)(random >> (32 - scale)) -
              (int32_t)(dither->random >> (32 - scale));
    dither->random = random;

    /* Quantize sample to output range */
    output >>= scale;

    /* Error feedback of quantization */
    dither->error[0] = sample - (output << scale);

    return clip_sample_16(output);
}

#if DSP_OUT_MAX_HZ >= DITHER_HIRES_HZ
/* 1 - 33/16 z^-1 + 38/16 z^-2 - 24/16 z^-3 + 7/16 z^-4: lowers the noise
   up to 20kHz and raises it above */
void dither_channel_hires(struct dither_state *dither, const int32_t *s,
                          int16_t *d, int count, int scale)
{
    for (int i = 0; i < count; i++, s++, d += 2)
    {
        int32_t sample = *s + ((33*dither->error[0] -
                                38*dither->error[1] +
                                24*dither->error[2] -
                                 7*dither->error[3]) >> 4);
        dither->error[3] = dither->error[2];
        dither->error[2] = dither->error[1];
        dither->error[1] = dither->error[0];

        *d = dither_quantize(dither, sample, scale);
    }
}
#endif /* DSP_OUT_MAX_HZ */

#if !defined(CPU_ARM) || defined(CPU_ARM_MICRO)
/* 1 - z^-1 + 1/2 z^-2 */
void dither_channel(struct dither_state *dither, const int32_t *s,
                    int16_t *d, int count, int scale)
{
    for (int i = 0; i < count; i++, s++, d += 2)
    {
        int32_t sample = *s + dither->error[0] - dither->error[1];
        dither->error[1] = dither->error[0] / 2;

        *d = dither_quantize(dither, sample, scale);
    }
}
#endif /* CPU */
