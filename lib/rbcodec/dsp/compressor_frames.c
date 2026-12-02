/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The compressor's frame loop: the channels' average through two
 * pre-emphasis high-passes into the sidechain, the gain for that level read
 * from the curve, attack and release smoothing it, and the gain applied to
 * the samples 3 ms behind, a look-ahead limiter pulling it down when even
 * the delayed peak would pass full scale. The output is exactly what the
 * loop in compressor.c gave. compressor_arm.S stands in for this on ARM,
 * with the same output.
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
#include "fracmul.h"
#include "compressor_frames.h"

#if !defined(CPU_ARM) || defined(CPU_ARM_MICRO)
#define UNITY (1L << 24)

/* The gain for a sidechain level, always 1 or less; -1 for a level too far
   past full scale */
static int32_t curve_gain(const struct compressor_run *c, int32_t sample)
{
    if (sample < 0)
        sample = -(sample + 1);
    sample >>= c->shift;

    if (sample < (1 << 15))
    {
        int index = sample >> 9;
        int32_t rem = (sample & 0x1FF) << 22;
        return c->curve[index] -
               FRACMUL(rem, c->curve[index] - c->curve[index + 1]);
    }
    if (sample < (1 << 17))
        return c->curve[64] - FRACMUL(((sample - (1 << 15)) / 3) << 16,
                                      c->curve[64] - c->curve[65]);
    return -1;
}

void compressor_frames(struct compressor_run *c, int32_t *l, int32_t *r,
                       int count)
{
    int32_t * const line[2] = { c->lines, c->lines + COMPRESSOR_DLY };
    int32_t *buf[2] = { l, r };

    while (count-- > 0)
    {
        int32_t x = 0, peak = 0;

        for (int ch = 0; ch < c->channels; ch++)
        {
            int32_t s = *buf[ch];
            x += s;
            line[ch][c->delay_write] = s;
            if (s < 0)
                s = -(s + 1);
            if (s > peak)
                peak = s;
        }
        x >>= c->channels >> 1;

        int32_t t = x - c->hpfx1 + c->hp1y1;
        c->hp1y1 = FRACMUL_SHL(c->hp1ca, t, 7);
        t = x - c->hpfx1 + c->hp2y1;
        c->hp2y1 = FRACMUL_SHL(c->hp2ca, t, 7);
        c->hpfx1 = x;

        int32_t gain = (x >> 1) + c->hp1y1 + (c->hp2y1 << 1);
        gain >>= 1;
        gain += gain >> 1;
        gain = curve_gain(c, gain);

        if (gain <= c->release_gain && gain > 0)
        {
            if (c->attca != UNITY)
                c->release_gain = FRACMUL_SHL(c->release_gain, c->attcb, 7) +
                                  FRACMUL_SHL(gain, c->attca, 7);
            else
                c->release_gain = gain;
            c->release_holdoff = c->delay_time;
        }
        else if (c->release_holdoff > 0)
            c->release_holdoff--;
        else
            c->release_gain = FRACMUL_SHL(c->release_gain, c->rlscb, 7) +
                              FRACMUL_SHL(gain, c->rlsca, 7);

        int32_t total = FRACMUL_SHL(c->release_gain, c->makeup_gain, 7);
        if (FRACMUL_SHL(total, peak, 3) > UNITY)
            c->release_gain -= c->limitca;

        /* At exactly unity the sample stays as it came, undelayed */
        if (total != UNITY)
            for (int ch = 0; ch < c->channels; ch++)
                *buf[ch] = FRACMUL_SHL(total, line[ch][c->delay_read], 7);

        buf[0]++;
        buf[1]++;
        if (++c->delay_write >= COMPRESSOR_DLY)
            c->delay_write = 0;
        if (++c->delay_read >= COMPRESSOR_DLY)
            c->delay_read = 0;
    }
}
#endif /* CPU */
