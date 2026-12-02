/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Haas Surround's frame loop.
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
#ifndef SURROUND_FRAMES_H
#define SURROUND_FRAMES_H

#include <stdint.h>

/* The rings, in ring[] order: the left channel's inverted crossfeed and
   the right's high band, interleaved, as both are delayed by the full
   delay; then the right's low band (an eighth of it), its band under half
   the low cutoff (a quarter) and its doubled high band (a half). */
#define SURROUND_PAIRS  0
#define SURROUND_B0     1
#define SURROUND_BB     2
#define SURROUND_HH     3
#define SURROUND_RINGS  4

/* surround_arm.S reads this by offset: keep the two in step */
struct surround_run
{
    int32_t coef[4];        /* tcoef1, tcoef2, bcoef, hcoef, s0.31 */
    int balance;            /* percent, 0 to 99 */
    int mix;                /* percent wet, 0 to 100 */
    int side_only;
    int32_t *ring[SURROUND_RINGS];
    int len[SURROUND_RINGS];    /* in frames, at least one */
    int head[SURROUND_RINGS];   /* where each ring is up to */
};

/* l and r through the effect in place */
void surround_frames(struct surround_run *s, int32_t *l, int32_t *r,
                     int count);

#endif /* SURROUND_FRAMES_H */
