/*
 * 4x4 inverse DCT for decoding at half size, from FFmpeg's
 * libavcodec/jrevdct.c (ff_j_rev_dct4), which is FFmpeg's decoder at
 * lowres 1. It reads the block's top-left 4x4 coefficients (row stride 8)
 * as the even half of an 8-point transform, so a picture comes out at half
 * size in each direction. Every branch and truncation is kept: the
 * zero-coefficient cases round differently from the full sums, and the
 * decoder's half-size output is tested against FFmpeg's bit for bit.
 *
 * This software is based in part on the work of the Independent JPEG
 * Group. The original notice follows.
 *
 * This file is part of the Independent JPEG Group's software.
 *
 * The authors make NO WARRANTY or representation, either express or implied,
 * with respect to this software, its quality, accuracy, merchantability, or
 * fitness for a particular purpose.  This software is provided "AS IS", and
 * you, its user, assume the entire risk as to its quality and accuracy.
 *
 * This software is copyright (C) 1991, 1992, Thomas G. Lane.
 * All Rights Reserved except as specified below.
 *
 * Permission is hereby granted to use, copy, modify, and distribute this
 * software (or portions thereof) for any purpose, without fee, subject to
 * these conditions:
 * (1) If any part of the source code for this software is distributed, then
 * this README file must be included, with this copyright and no-warranty
 * notice unaltered; and any additions, deletions, or changes to the original
 * files must be clearly indicated in accompanying documentation.
 * (2) If only executable code is distributed, then the accompanying
 * documentation must state that "this software is based in part on the work
 * of the Independent JPEG Group".
 * (3) Permission for use of this software is granted only if the user accepts
 * full responsibility for any undesirable consequences; the authors accept
 * NO LIABILITY for damages of any kind.
 *
 * These conditions apply to any software derived from or based on the IJG
 * code, not just to the unmodified library.  If you use our work, you ought
 * to acknowledge us.
 *
 * Permission is NOT granted for the use of any IJG author's name or company
 * name in advertising or publicity relating to this software or products
 * derived from it.  This software may be referred to only as "the Independent
 * JPEG Group's software".
 *
 * We specifically permit and encourage the use of this software as the basis
 * of commercial products, provided that all warranty or liability claims are
 * assumed by the product vendor.
 *
 * Changes from the original: the 4x4 transform alone, restyled, with the
 * output stage folded into put and add functions.
 */
#include "mp4v_int.h"

#define CONST_BITS  13
#define PASS1_BITS  2
#define FIX_0_541   4433
#define FIX_0_765   6270
#define FIX_1_306   10703
#define FIX_1_847   15137

static inline uint8_t clip_pixel(int v)
{
    return (v & ~255) ? (uint8_t)((~v) >> 31) : (uint8_t)v;
}

/* The even part of the 8-point transform, by jrevdct's cases */
static inline void even4(int d0, int d2, int d4, int d6, int32_t t[4])
{
    int32_t t0 = (d0 + d4) * (1 << CONST_BITS);
    int32_t t1 = (d0 - d4) * (1 << CONST_BITS);
    int32_t t2, t3;

    if (d6)
    {
        if (d2)
        {
            int32_t z1 = (d2 + d6) * FIX_0_541;

            t2 = z1 + -d6 * FIX_1_847;
            t3 = z1 + d2 * FIX_0_765;
        }
        else
        {
            t2 = -d6 * FIX_1_306;
            t3 = d6 * FIX_0_541;
        }
    }
    else if (d2)
    {
        t2 = d2 * FIX_0_541;
        t3 = d2 * FIX_1_306;
    }
    else
    {
        t[0] = t[3] = t0;
        t[1] = t[2] = t1;
        return;
    }
    t[0] = t0 + t3;
    t[3] = t0 - t3;
    t[1] = t1 + t2;
    t[2] = t1 - t2;
}

/* The transform in place: rows, then columns, as jrevdct */
static void idct4(int16_t *b)
{
    int32_t t[4];

    b[0] = (int16_t)(b[0] + 4);
    for (int r = 0; r < 4; r++)
    {
        int16_t *row = b + r * 8;

        if (!(row[1] | row[2] | row[3]))
        {
            if (row[0])
            {
                int16_t v = (int16_t)(row[0] * (1 << PASS1_BITS));

                row[0] = row[1] = row[2] = row[3] = v;
            }
            continue;
        }
        even4(row[0], row[1], row[2], row[3], t);
        for (int k = 0; k < 4; k++)
            row[k] = (int16_t)((t[k] + (1 << (CONST_BITS - PASS1_BITS - 1)))
                               >> (CONST_BITS - PASS1_BITS));
    }
    for (int c = 0; c < 4; c++)
    {
        int16_t *col = b + c;

        even4(col[0], col[8], col[16], col[24], t);
        for (int k = 0; k < 4; k++)
            col[k * 8] = (int16_t)(t[k] >> (CONST_BITS + PASS1_BITS + 3));
    }
}

void mp4v_idct4_put(uint8_t *dst, int stride, int16_t *block)
{
    idct4(block);
    for (int j = 0; j < 4; j++, dst += stride, block += 8)
        for (int i = 0; i < 4; i++)
            dst[i] = clip_pixel(block[i]);
}

void mp4v_idct4_add(uint8_t *dst, int stride, int16_t *block)
{
    idct4(block);
    for (int j = 0; j < 4; j++, dst += stride, block += 8)
        for (int i = 0; i < 4; i++)
            dst[i] = clip_pixel(dst[i] + block[i]);
}

/* A block with no coefficient but the DC: the row shortcut, then every
 * column alike */
static inline int dc_value4(const int16_t *block)
{
    int16_t d0 = (int16_t)(block[0] + 4);

    /* the column pass's (v << CONST_BITS) >> (CONST_BITS + PASS1_BITS + 3) */
    return (int16_t)(d0 * (1 << PASS1_BITS)) >> (PASS1_BITS + 3);
}

void mp4v_idct4_put_dc(uint8_t *dst, int stride, const int16_t *block)
{
    uint32_t v = clip_pixel(dc_value4(block)) * 0x01010101u;

    /* dst is word aligned */
    for (int j = 0; j < 4; j++, dst += stride)
        *(uint32_t *)dst = v;
}

void mp4v_idct4_add_dc(uint8_t *dst, int stride, const int16_t *block)
{
    int v = dc_value4(block);

    for (int j = 0; j < 4; j++, dst += stride)
        for (int i = 0; i < 4; i++)
            dst[i] = clip_pixel(dst[i] + v);
}
