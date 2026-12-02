/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The compressor's frame loop.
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
#ifndef COMPRESSOR_FRAMES_H
#define COMPRESSOR_FRAMES_H

#include <stdint.h>

#define COMPRESSOR_DLY 960          /* a channel's look-ahead line */

/* compressor_arm.S reads this by offset: keep the two in step. Gains and
   coefficients are s7.24. */
struct compressor_run
{
    int32_t hp1ca, hp2ca;           /* the sidechain's pre-emphasis */
    const int32_t *curve;           /* the 66-point gain curve */
    int shift;                      /* frac_bits - 15, never below 1 */
    int32_t attca, attcb;
    int32_t rlsca, rlscb;
    int32_t makeup_gain;
    int32_t limitca;
    int32_t delay_time;
    int32_t release_holdoff;
    int32_t hpfx1, hp1y1, hp2y1;
    int32_t release_gain;
    int32_t *lines;                 /* [channel][COMPRESSOR_DLY] */
    int delay_write, delay_read;
    int channels;                   /* 1 or 2 */
};

/* l and r (l alone for one channel) through the compressor in place */
void compressor_frames(struct compressor_run *c, int32_t *l, int32_t *r,
                       int count);

#endif /* COMPRESSOR_FRAMES_H */
