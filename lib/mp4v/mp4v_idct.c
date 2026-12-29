/*
 * Simple IDCT, 8-bit, from FFmpeg's libavcodec/simple_idct_template.c.
 * MPEG-4 Part 2 defines its inverse DCT only to an accuracy bound, so two
 * conforming decoders may differ; this is the one most encoders and
 * decoders use, and the decoder's output is tested against it bit for
 * bit. The row DC shortcut is part of that definition, not an
 * optimisation: it rounds differently from the full row.
 *
 * Copyright (c) 2001 Michael Niedermayer <michaelni@gmx.at>
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */
#include "mp4v_int.h"

#define W1  22725
#define W2  21407
#define W3  19266
#define W4  16383
#define W5  12873
#define W6  8867
#define W7  4520

#define ROW_SHIFT 11
#define COL_SHIFT 20
#define DC_SHIFT  3

static inline uint8_t clip_pixel(int v)
{
    return (v & ~255) ? (uint8_t)((~v) >> 31) : (uint8_t)v;
}

static inline void idct_row(int16_t *row)
{
    unsigned a0, a1, a2, a3, b0, b1, b2, b3;

    if (!(row[1] | row[2] | row[3] | row[4] | row[5] | row[6] | row[7]))
    {
        int16_t t = (int16_t)(uint16_t)(row[0] * (1 << DC_SHIFT));
        row[0] = row[1] = row[2] = row[3] = t;
        row[4] = row[5] = row[6] = row[7] = t;
        return;
    }

    a0 = ((unsigned)W4 * row[0]) + (1 << (ROW_SHIFT - 1));
    a1 = a0;
    a2 = a0;
    a3 = a0;
    a0 += (unsigned)W2 * row[2];
    a1 += (unsigned)W6 * row[2];
    a2 -= (unsigned)W6 * row[2];
    a3 -= (unsigned)W2 * row[2];

    b0 = (unsigned)W1 * row[1] + (unsigned)W3 * row[3];
    b1 = (unsigned)W3 * row[1] - (unsigned)W7 * row[3];
    b2 = (unsigned)W5 * row[1] - (unsigned)W1 * row[3];
    b3 = (unsigned)W7 * row[1] - (unsigned)W5 * row[3];

    if (row[4] | row[5] | row[6] | row[7])
    {
        a0 += (unsigned)W4 * row[4] + (unsigned)W6 * row[6];
        a1 += -(unsigned)W4 * row[4] - (unsigned)W2 * row[6];
        a2 += -(unsigned)W4 * row[4] + (unsigned)W2 * row[6];
        a3 += (unsigned)W4 * row[4] - (unsigned)W6 * row[6];
        b0 += (unsigned)W5 * row[5] + (unsigned)W7 * row[7];
        b1 += -(unsigned)W1 * row[5] - (unsigned)W5 * row[7];
        b2 += (unsigned)W7 * row[5] + (unsigned)W3 * row[7];
        b3 += (unsigned)W3 * row[5] - (unsigned)W1 * row[7];
    }

    row[0] = (int16_t)((int)(a0 + b0) >> ROW_SHIFT);
    row[7] = (int16_t)((int)(a0 - b0) >> ROW_SHIFT);
    row[1] = (int16_t)((int)(a1 + b1) >> ROW_SHIFT);
    row[6] = (int16_t)((int)(a1 - b1) >> ROW_SHIFT);
    row[2] = (int16_t)((int)(a2 + b2) >> ROW_SHIFT);
    row[5] = (int16_t)((int)(a2 - b2) >> ROW_SHIFT);
    row[3] = (int16_t)((int)(a3 + b3) >> ROW_SHIFT);
    row[4] = (int16_t)((int)(a3 - b3) >> ROW_SHIFT);
}

/* One column into a0..b3; the caller writes the eight results */
#define IDCT_COL(col)                                               \
    do {                                                            \
        a0 = (unsigned)W4 * (col[8*0] + ((1 << (COL_SHIFT-1)) / W4)); \
        a1 = a0;                                                    \
        a2 = a0;                                                    \
        a3 = a0;                                                    \
        a0 += (unsigned)W2 * col[8*2];                              \
        a1 += (unsigned)W6 * col[8*2];                              \
        a2 -= (unsigned)W6 * col[8*2];                              \
        a3 -= (unsigned)W2 * col[8*2];                              \
        b0 = (unsigned)W1 * col[8*1] + (unsigned)W3 * col[8*3];     \
        b1 = (unsigned)W3 * col[8*1] - (unsigned)W7 * col[8*3];     \
        b2 = (unsigned)W5 * col[8*1] - (unsigned)W1 * col[8*3];     \
        b3 = (unsigned)W7 * col[8*1] - (unsigned)W5 * col[8*3];     \
        if (col[8*4]) {                                             \
            a0 += (unsigned)W4 * col[8*4];                          \
            a1 -= (unsigned)W4 * col[8*4];                          \
            a2 -= (unsigned)W4 * col[8*4];                          \
            a3 += (unsigned)W4 * col[8*4];                          \
        }                                                           \
        if (col[8*5]) {                                             \
            b0 += (unsigned)W5 * col[8*5];                          \
            b1 -= (unsigned)W1 * col[8*5];                          \
            b2 += (unsigned)W7 * col[8*5];                          \
            b3 += (unsigned)W3 * col[8*5];                          \
        }                                                           \
        if (col[8*6]) {                                             \
            a0 += (unsigned)W6 * col[8*6];                          \
            a1 -= (unsigned)W2 * col[8*6];                          \
            a2 += (unsigned)W2 * col[8*6];                          \
            a3 -= (unsigned)W6 * col[8*6];                          \
        }                                                           \
        if (col[8*7]) {                                             \
            b0 += (unsigned)W7 * col[8*7];                          \
            b1 -= (unsigned)W5 * col[8*7];                          \
            b2 += (unsigned)W3 * col[8*7];                          \
            b3 -= (unsigned)W1 * col[8*7];                          \
        }                                                           \
    } while (0)

#ifndef MP4V_ARM
void mp4v_idct_put(uint8_t *dst, int stride, int16_t *block)
{
    unsigned a0, a1, a2, a3, b0, b1, b2, b3;
    int i;

    for (i = 0; i < 8; i++)
        idct_row(block + 8 * i);
    for (i = 0; i < 8; i++)
    {
        const int16_t *col = block + i;
        uint8_t *d = dst + i;

        IDCT_COL(col);
        d[0]          = clip_pixel((int)(a0 + b0) >> COL_SHIFT);
        d[stride]     = clip_pixel((int)(a1 + b1) >> COL_SHIFT);
        d[2 * stride] = clip_pixel((int)(a2 + b2) >> COL_SHIFT);
        d[3 * stride] = clip_pixel((int)(a3 + b3) >> COL_SHIFT);
        d[4 * stride] = clip_pixel((int)(a3 - b3) >> COL_SHIFT);
        d[5 * stride] = clip_pixel((int)(a2 - b2) >> COL_SHIFT);
        d[6 * stride] = clip_pixel((int)(a1 - b1) >> COL_SHIFT);
        d[7 * stride] = clip_pixel((int)(a0 - b0) >> COL_SHIFT);
    }
}

void mp4v_idct_add(uint8_t *dst, int stride, int16_t *block)
{
    unsigned a0, a1, a2, a3, b0, b1, b2, b3;
    int i;

    for (i = 0; i < 8; i++)
        idct_row(block + 8 * i);
    for (i = 0; i < 8; i++)
    {
        const int16_t *col = block + i;
        uint8_t *d = dst + i;

        IDCT_COL(col);
        d[0] = clip_pixel(d[0] + ((int)(a0 + b0) >> COL_SHIFT));
        d[stride] = clip_pixel(d[stride] + ((int)(a1 + b1) >> COL_SHIFT));
        d[2 * stride] =
            clip_pixel(d[2 * stride] + ((int)(a2 + b2) >> COL_SHIFT));
        d[3 * stride] =
            clip_pixel(d[3 * stride] + ((int)(a3 + b3) >> COL_SHIFT));
        d[4 * stride] =
            clip_pixel(d[4 * stride] + ((int)(a3 - b3) >> COL_SHIFT));
        d[5 * stride] =
            clip_pixel(d[5 * stride] + ((int)(a2 - b2) >> COL_SHIFT));
        d[6 * stride] =
            clip_pixel(d[6 * stride] + ((int)(a1 - b1) >> COL_SHIFT));
        d[7 * stride] =
            clip_pixel(d[7 * stride] + ((int)(a0 - b0) >> COL_SHIFT));
    }
}
#endif /* MP4V_ARM */

/* A block whose only coefficient is the DC: the row pass's shortcut,
 * then every column alike, so one value for all 64 pixels */
static inline int dc_value(const int16_t *block)
{
    int t = (int16_t)(uint16_t)(block[0] * (1 << DC_SHIFT));

    return (int)((unsigned)W4 * (t + ((1 << (COL_SHIFT - 1)) / W4)))
           >> COL_SHIFT;
}

void mp4v_idct_put_dc(uint8_t *dst, int stride, const int16_t *block)
{
    uint32_t v = clip_pixel(dc_value(block)) * 0x01010101u;

    /* dst is word aligned */
    for (int j = 0; j < 8; j++, dst += stride)
    {
        ((uint32_t *)dst)[0] = v;
        ((uint32_t *)dst)[1] = v;
    }
}

void mp4v_idct_add_dc(uint8_t *dst, int stride, const int16_t *block)
{
    int v = dc_value(block);

    for (int j = 0; j < 8; j++, dst += stride)
        for (int i = 0; i < 8; i++)
            dst[i] = clip_pixel(dst[i] + v);
}
