/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Haas Surround's frame loop: the left channel goes through, or the side
 * signal does; the right is split into bands by scalings, each band delayed
 * by its own ring, and summed back; an inverted share of the right's middle
 * band is fed to the left after the full delay. Then balance and the dry and
 * wet mix. Every division truncates as C's does, so the output is exactly
 * what the loop in surround.c gave.
 *
 * A ring reads and writes at the same place, so one head serves both, and
 * it follows enqueue()/dequeue()'s rule when a delay shortens under it: it
 * reads where it is, then wraps. surround_arm.S stands in for this on ARM,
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
#include "surround_frames.h"

#if !defined(CPU_ARM) || defined(CPU_ARM_MICRO)
void surround_frames(struct surround_run *s, int32_t *l, int32_t *r,
                     int count)
{
    const int32_t c1 = s->coef[0], c2 = s->coef[1], cb = s->coef[2],
                  ch = s->coef[3];
    int32_t *start[SURROUND_RINGS], *end[SURROUND_RINGS], *d[SURROUND_RINGS];

    for (int k = 0; k < SURROUND_RINGS; k++)
    {
        int step = k == SURROUND_PAIRS ? 2 : 1;
        start[k] = s->ring[k];
        end[k] = start[k] + s->len[k] * step;
        d[k] = start[k] + s->head[k] * step;
    }

    for (int i = 0; i < count; i++)
    {
        int32_t x = l[i], y = r[i];
        int32_t mid = x / 2 + y / 2;
        int32_t f1 = FRACMUL(y, c1), f2 = FRACMUL(y, c2);
        int32_t t0, t1;

        if (!s->side_only)
        {
            t0 = x;
            t1 = f1 - f2;
        }
        else
        {
            int32_t side = x - y;
            t0 = side / 2;
            t1 = FRACMUL(-side, c1) / 2 - FRACMUL(-side, c2) / 2;
        }

        t0 += d[SURROUND_PAIRS][0];
        d[SURROUND_PAIRS][0] = -(t1 / 100 * 35);
        t1 += *d[SURROUND_B0];
        *d[SURROUND_B0] = y - f1;
        t1 = FRACMUL(t1, cb);
        t1 += *d[SURROUND_BB];
        *d[SURROUND_BB] = y - FRACMUL(y, cb);
        t1 += d[SURROUND_PAIRS][1];
        d[SURROUND_PAIRS][1] = f2;
        t1 -= FRACMUL(t1, ch);
        t1 += *d[SURROUND_HH];
        *d[SURROUND_HH] = FRACMUL(y, ch);

        if (s->balance > 0 && !s->side_only)
        {
            t0 -= t0 / 200 * s->balance;
            t1 += t1 / 200 * s->balance;
        }
        else if (s->balance > 0)
        {
            t0 += t0 / 200 * s->balance;
            t1 -= t1 / 200 * s->balance;
        }

        if (s->side_only)
        {
            t0 += mid;
            t1 += mid;
        }

        if (s->mix == 100)
        {
            l[i] = t0;
            r[i] = t1;
        }
        else
        {
            l[i] = x / 100 * (100 - s->mix) + t0 / 100 * s->mix;
            r[i] = y / 100 * (100 - s->mix) + t1 / 100 * s->mix;
        }

        for (int k = 0; k < SURROUND_RINGS; k++)
        {
            d[k] += k == SURROUND_PAIRS ? 2 : 1;
            if (d[k] >= end[k])
                d[k] = start[k];
        }
    }

    for (int k = 0; k < SURROUND_RINGS; k++)
        s->head[k] = (d[k] - start[k]) / (k == SURROUND_PAIRS ? 2 : 1);
}
#endif /* CPU */
