/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 PodBox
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
#ifndef MP4V_INT_H
#define MP4V_INT_H

#include <stdint.h>
#include "mp4v.h"

#define MP4V_INTER_LAST 58      /* first last = 1 entry of the inter table */
#define MP4V_INTRA_LAST 67
#define MP4V_ESCAPE     102

extern const uint8_t mp4v_intra_mcbpc[9][2];
extern const uint8_t mp4v_inter_mcbpc[28][2];
extern const uint8_t mp4v_cbpy[16][2];
extern const uint8_t mp4v_mvd[33][2];
extern const uint8_t mp4v_dc_lum[13][2];
extern const uint8_t mp4v_dc_chrom[13][2];
extern const uint16_t mp4v_inter_vlc[103][2];
extern const int8_t mp4v_inter_level[102];
extern const int8_t mp4v_inter_run[102];
extern const uint16_t mp4v_intra_vlc[103][2];
extern const int8_t mp4v_intra_level[102];
extern const int8_t mp4v_intra_run[102];
extern const uint8_t mp4v_y_dc_scale[32];
extern const uint8_t mp4v_c_dc_scale[32];
extern const uint8_t mp4v_dc_threshold[8];
extern const uint8_t mp4v_zigzag[64];
extern const uint8_t mp4v_alt_horizontal[64];
extern const uint8_t mp4v_alt_vertical[64];
extern const uint8_t mp4v_chroma_round[16];

/* The inverse DCT of block into dst, replacing (put) or adding to (add)
 * the pixels there; block is overwritten */
void mp4v_idct_put(uint8_t *dst, int stride, int16_t *block);
void mp4v_idct_add(uint8_t *dst, int stride, int16_t *block);
/* The same for a block with no coefficient but the DC, which they give
 * bit for bit */
void mp4v_idct_put_dc(uint8_t *dst, int stride, const int16_t *block);
void mp4v_idct_add_dc(uint8_t *dst, int stride, const int16_t *block);
/* The same at half size (mp4v_idct4.c): 4x4 pixels from the block's
 * top-left 4x4 coefficients */
void mp4v_idct4_put(uint8_t *dst, int stride, int16_t *block);
void mp4v_idct4_add(uint8_t *dst, int stride, int16_t *block);
void mp4v_idct4_put_dc(uint8_t *dst, int stride, const int16_t *block);
void mp4v_idct4_add_dc(uint8_t *dst, int stride, const int16_t *block);

/* ARMv5TE (mp4v_arm.S): mp4v_idct_put() and mp4v_idct_add(), and mc()'s,
 * mc_eighth()'s and a B-VOP's averaging loops, bit for bit. groups is the
 * width in fours; mode dxy | rnd << 2, fxfy fx | fy << 8. */
#if defined(__arm__) && defined(__ARM_FEATURE_DSP) && !defined(__thumb__)
#define MP4V_ARM 1
void mp4v_mc_arm(uint8_t *dst, int dstride, const uint8_t *src, int sstride,
                 int groups, int h, int mode);
void mp4v_mc8_arm(uint8_t *dst, int dstride, const uint8_t *src,
                  int sstride, int groups, int h, int fxfy);
void mp4v_avg_arm(uint8_t *dst, int dstride, const uint8_t *src,
                  int sstride, int groups, int h);
#endif

#endif /* MP4V_INT_H */
