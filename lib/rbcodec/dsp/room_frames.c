/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Room's per-frame loop. Each frame is stored in the lines as 16 bits of
 * full scale, saturated; each ear sums its taps from them, ipsi and contra
 * apart, as 16 x 16 products in s0.30, shifted to the buffer's frac_bits.
 * Contra goes through the head's one-pole, the sum through the walls', and
 * the result is added to the dry sound. room_tail() is the room's echo
 * after the reflections, run on what room_frames() leaves: the same 16-bit
 * lines, read and mixed in s4.27.
 * room_arm.S stands in for both on ARM, with the same output.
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
#include "room_frames.h"

/* The high word of a 32 x 32 product, doubled: s0.31 coefficients */
static inline int32_t mulhi2(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)(((int64_t)a * b) >> 32) << 1);
}

static inline int16_t sat16(int32_t x, int shift)
{
    x >>= shift;
    if (x > 32767)
        return 32767;
    if (x < -32768)
        return -32768;
    return x;
}

#if !defined(CPU_ARM) || defined(CPU_ARM_MICRO)
/* Line k's sample at frame f */
#define TAIL_AT(line, f, k) (line)[(k) * TAIL_STRIDE + ((f) & TAIL_MASK)]

void room_tail(struct room_tail *t, int32_t *l, int32_t *r, int n)
{
    int16_t *line = t->lines;
    int w = t->w;
    int32_t d0 = t->d[0], d1 = t->d[1], d2 = t->d[2], d3 = t->d[3];
    const int32_t a = t->a_damp;
    const int sh = t->shift;

    for (int i = 0; i < n; i++)
    {
        d0 += mulhi2(((int32_t)TAIL_AT(line, w - t->len[0], 0) << 12) - d0, a);
        d1 += mulhi2(((int32_t)TAIL_AT(line, w - t->len[1], 1) << 12) - d1, a);
        d2 += mulhi2(((int32_t)TAIL_AT(line, w - t->len[2], 2) << 12) - d2, a);
        d3 += mulhi2(((int32_t)TAIL_AT(line, w - t->len[3], 3) << 12) - d3, a);

        int32_t s01 = d0 + d1, m01 = d0 - d1, s23 = d2 + d3, m23 = d2 - d3;
        int32_t in_l = l[i] >> sh, in_r = r[i] >> sh;

        TAIL_AT(line, w, 0) = sat16(mulhi2(s01 + s23, t->fb[0]) + in_l, 12);
        TAIL_AT(line, w, 1) = sat16(mulhi2(m01 + m23, t->fb[1]) + in_r, 12);
        TAIL_AT(line, w, 2) = sat16(mulhi2(s01 - s23, t->fb[2]) + in_l, 12);
        TAIL_AT(line, w, 3) = sat16(mulhi2(m01 - m23, t->fb[3]) + in_r, 12);

        l[i] += mulhi2(d0 + d2, t->out) << sh;
        r[i] += mulhi2(d1 + d3, t->out) << sh;
        w = (w + 1) & TAIL_MASK;
    }

    t->w = w;
    t->d[0] = d0;
    t->d[1] = d1;
    t->d[2] = d2;
    t->d[3] = d3;
}

/* The reflections at p, through the filters: y[1] and y[3] are the ears'
   wet sound after */
static void reflect(struct room_run *s, const int16_t *p)
{
    const int width = s->width, side = (width - 2) / 2;
    const int ws = s->wet_shift;
    int32_t il = 0, cl = 0, ir = 0, cr = 0;

    for (int k = 0; k < width; k++)
    {
        /* a: the left line at this tap's delay; b: the right line */
        int32_t a = *(const int16_t *)((const char *)p - s->tap[k].dl);
        int32_t b = *(const int16_t *)((const char *)p - s->tap[k].dr);
        int32_t g = s->tap[k].gain;

        if (k < side)               /* own speaker, ipsi */
            il += a * g, ir += b * g;
        else if (k == side)         /* own speaker, contra */
            cl += a * g, cr += b * g;
        else if (k == side + 1)     /* other speaker, ipsi */
            il += b * g, ir += a * g;
        else                        /* other speaker, contra */
            cl += b * g, cr += a * g;
    }

    s->y[0] += mulhi2((cl >> ws) - s->y[0], s->a_head);
    s->y[1] += mulhi2(s->y[0] + (il >> ws) - s->y[1], s->a_wall);
    s->y[2] += mulhi2((cr >> ws) - s->y[2], s->a_head);
    s->y[3] += mulhi2(s->y[2] + (ir >> ws) - s->y[3], s->a_wall);
}

void room_frames(struct room_run *s, int32_t *l, int32_t *r, int n)
{
    int16_t *p = s->p;

    for (int i = 0; i < n; i++, p++)
    {
        int32_t wl, wr;

        if (!s->half)
        {
            reflect(s, p);
            wl = s->y[1];
            wr = s->y[3];
            p[0] = sat16(l[i], s->shift);
            p[ROOM_LINE] = sat16(r[i], s->shift);
        }
        else
        {
            if (!s->phase)
            {
                int32_t old_l = s->y[1], old_r = s->y[3];
                reflect(s, p);
                wl = (old_l + s->y[1]) >> 1;
                wr = (old_r + s->y[3]) >> 1;
            }
            else
            {
                wl = s->y[1];
                wr = s->y[3];
            }
            s->phase ^= 1;
            p[0] = sat16((s->prev[0] >> 1) + (l[i] >> 1), s->shift);
            p[ROOM_LINE] = sat16((s->prev[1] >> 1) + (r[i] >> 1), s->shift);
            s->prev[0] = l[i];
            s->prev[1] = r[i];
        }

        l[i] = wl + mulhi2(l[i], s->dry);
        r[i] = wr + mulhi2(r[i], s->dry);
    }

    s->p = p;
}
#endif /* CPU */
