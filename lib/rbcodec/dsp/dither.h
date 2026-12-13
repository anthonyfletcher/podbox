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
#ifndef DITHER_H
#define DITHER_H

#include <stdbool.h>
#include <stdint.h>

/* From this output rate up, the noise is shaped by a 4-tap filter */
#define DITHER_HIRES_HZ 88200

/* One channel's history. dither_arm.S reads error[0], error[1] and random
   at these offsets. */
struct dither_state
{
    int32_t error[4];   /* 00h: error term history */
    uint32_t random;    /* 10h: last random value */
};

/* count samples of one channel quantised to 16 bits by dropping scale
   bits, with noise-shaped triangular dither; dst steps by two, for
   interleaved stereo. dither_channel() is for output below
   DITHER_HIRES_HZ, dither_channel_hires() for output from it up. */
void dither_channel(struct dither_state *st, const int32_t *src,
                    int16_t *dst, int count, int scale);
void dither_channel_hires(struct dither_state *st, const int32_t *src,
                          int16_t *dst, int count, int scale);

/* Whether no sample of the block has a bit set below the output's LSB, so
   that dropping scale bits loses nothing */
bool dither_block_exact(int32_t * const p32[], int channels, int count,
                        int scale);

#endif /* DITHER_H */
