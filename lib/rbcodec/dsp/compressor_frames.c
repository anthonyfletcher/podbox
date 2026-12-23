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
 * the samples 3 ms behind. compressor_arm.S stands in for this on ARM, with
 * the same output.
 *
 * The look-ahead limiter: a frame arriving whose peak would pass full scale
 * at the gain in force starts a ramp that brings the gain, by the time that
 * frame comes out, to the most that holds it at full scale, and holds off
 * the release until it has. A frame going out is checked again, against a
 * release that rose while it waited. So no frame comes out past full scale,
 * whatever the makeup gain. Every frame comes out delayed, unity gain too.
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

#define UNITY (1L << 24)

/* A frame peaking at `peak` comes out at full scale, 2^(shift + 15), or
 * under while the total gain t holds t * peak <= 2^(shift + 39), the output
 * being t * sample >> 24; the total is gain * makeup >> 24. Only reached
 * for a frame that would pass full scale, so its peak is not 0. */
int32_t compressor_limit_most(const struct compressor_run *c, int32_t peak)
{
    int64_t total_most = ((int64_t)1 << (c->shift + 39)) / peak;
    return (int32_t)((total_most << 24) / c->makeup_gain);
}

/* The gain is above the most here, so the step is at least 1 */
int32_t compressor_limit_step(const struct compressor_run *c, int32_t gain,
                              int32_t peak)
{
    int64_t over = (int64_t)gain - compressor_limit_most(c, peak);
    int32_t delay = c->delay_time;
    return over > 0 ? (int32_t)((over + delay - 1) / delay) : 1;
}

#if !defined(CPU_ARM) || defined(CPU_ARM_MICRO)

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
    /* full scale, as FRACMUL_SHL(total, peak, 3) gives it */
    const int32_t full = 1L << (c->shift + 11);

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
        if (FRACMUL_SHL(total, peak, 3) > full)
        {
            int32_t step = compressor_limit_step(c, c->release_gain, peak);
            if (c->limit_left == 0 || step > c->limit_step)
                c->limit_step = step;
            c->limit_left = c->delay_time;
            c->release_holdoff = c->delay_time;
        }
        if (c->limit_left > 0)
        {
            c->release_gain -= c->limit_step;
            if (c->release_gain < 0)
                c->release_gain = 0;
            c->limit_left--;
            total = FRACMUL_SHL(c->release_gain, c->makeup_gain, 7);
        }

        /* The frame going out: one that arrived while the gain was lower can
           still pass full scale if the release has raised it since, so the
           gain drops to what holds it, and the release waits again */
        int32_t out_peak = 0;
        for (int ch = 0; ch < c->channels; ch++)
        {
            int32_t s = line[ch][c->delay_read];
            if (s < 0)
                s = -(s + 1);
            if (s > out_peak)
                out_peak = s;
        }
        if (FRACMUL_SHL(total, out_peak, 3) > full)
        {
            c->release_gain = compressor_limit_most(c, out_peak);
            c->release_holdoff = c->delay_time;
            total = FRACMUL_SHL(c->release_gain, c->makeup_gain, 7);
        }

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
