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
 * MPEG-4 Part 2 Simple Profile decoder, from ISO/IEC 14496-2.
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

/*
 * The parts, in order:
 *   - the bit reader and the VLC tables
 *   - the VOL and VOP headers
 *   - intra prediction: DC and AC from the neighbouring blocks
 *   - blocks: the coefficients, their prediction and dequantisation
 *   - motion: vector prediction, decoding and half-pel compensation, and
 *     the half-size path's eighth-pel compensation
 *   - macroblocks, video packets and concealment
 *   - the frame: edges, and the API
 *
 * Neighbours outside the current video packet are unavailable to every
 * prediction (DC, AC and vectors), exactly as outside the picture; a
 * packet id per macroblock answers "same packet" in one compare.
 *
 * Bit-exactness against FFmpeg rests on three things the standard leaves
 * open or FFmpeg does its own way, all kept: the simple IDCT
 * (mp4v_idct.c); dequantised levels are clipped to 12 bits only after a
 * third-type escape; and the stored DC predictor is clipped to 0..2047
 * while the block's own DC is not.
 *
 * At half size (mp4v_open()'s half) the bitstream and every prediction
 * are the same; the pictures are a quarter of the pixels. Each block is
 * transformed by a 4x4 IDCT (mp4v_idct4.c) and predicted bilinearly in
 * eighth pels with no rounding control, which is FFmpeg's lowres 1, and
 * that is what this output is tested against.
 */

#include <string.h>
#include "mp4v_int.h"

#define EDGE        32          /* luma padding; chroma has half */
#define ALIGN(x)    (((x) + 31) & ~(size_t)31)

#define VOP_I       0
#define VOP_P       1
#define VOP_B       2

/* VLC lookup entries: symbol << 5 | length; length 0 = look further */
#define VLC_SYM(e)  ((e) >> 5)
#define VLC_LEN(e)  ((e) & 31)

#define TCOEF_BITS  12
#define DC_L_BITS   11
#define DC_C_BITS   12
#define MCBPC_I_BITS 9
#define MCBPC_P_BITS 9
#define CBPY_BITS   6
#define MVD_BITS    12

struct bits
{
    const uint8_t *buf;
    uint32_t len;               /* bits */
    uint32_t pos;
};

struct vol
{
    int w, h;
    int time_bits;
    int quant_bits;
    int resync;                 /* resync markers may be present */
};

struct plane
{
    uint8_t *org;               /* pixel (0, 0) */
    int stride;
};

struct mp4v
{
    int max_w, max_h;
    int half;                   /* 1: pictures at half size */
    int max_mbw, max_mbh;

    /* the VOL */
    int configured;
    int w, h, mbw, mbh, mbnum, mb_num_bits;
    int time_bits;
    int quant_bits;
    int resync;                 /* resync markers may be present */

    /* the VOP */
    int vop_type, rounding, quant, fcode, dc_thr;
    struct bits b;

    /* frames: [i][plane]; cur is decoded into, ref predicted from */
    struct plane frame[2][3];
    int cur, out, have_ref, have_out;

    /* per macroblock */
    uint16_t *mb_packet;
    uint8_t *mb_intra;
    uint8_t *mb_q;
    uint16_t packet;            /* the current packet's id */
    int packet_start;           /* its first macroblock */

    /* per 8x8 block: vectors in half pels, DC and AC predictors; luma
     * blocks are (2 * mbw) wide, chroma (mbw) */
    int16_t (*mv)[2];
    int16_t *dc[3];
    int16_t (*ac[3])[16];       /* [1..7] left column, [9..15] top row;
                                   two macroblock rows (ac_at()) */

    /* aligned(8): the layout bcmvideo-mp4v.bin is built with, which it
     * rebuilds byte-identical from */
    int16_t block[6][64] __attribute__((aligned(8)));
    int ac_pred;

    /* escapes: the largest level for each run, the largest run for each
     * level; [intra][last] */
    int8_t max_level[2][2][64];
    int8_t max_run[2][2][64];

    uint16_t *vlc_intra, *vlc_inter, *vlc_dc_l, *vlc_dc_c;
    uint16_t *vlc_mcbpc_i, *vlc_mcbpc_p, *vlc_cbpy, *vlc_mvd;
};

/* ------------------------------------------------------------------ *
 * the bit reader and the VLC tables                                  *
 * ------------------------------------------------------------------ */

static void bits_init(struct bits *b, const uint8_t *buf, int len)
{
    b->buf = buf;
    b->len = (uint32_t)len * 8;
    b->pos = 0;
}

/* The next bits, zero past the end: the top 25 at least are valid, which
 * is more than any one read takes (the longest is a resync marker's 23) */
static inline uint32_t bits_peek32(const struct bits *b)
{
    uint32_t byte = b->pos >> 3, sh = b->pos & 7;
    const uint8_t *p = b->buf + byte;

    if (byte + 4 <= (b->len >> 3))
        return ((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
                (uint32_t)p[2] << 8 | p[3]) << sh;
    {
        uint64_t w = 0;

        for (uint32_t i = 0; i < 5; i++)
            w = w << 8 | (byte + i < (b->len >> 3) ? p[i] : 0);
        /* 40 bits gathered: drop the top sh and the bottom 8 - sh */
        return (uint32_t)(w >> (8 - sh));
    }
}

static inline uint32_t bits_show(const struct bits *b, int n)
{
    return bits_peek32(b) >> (32 - n);
}

static inline void bits_skip(struct bits *b, int n)
{
    b->pos += n;
}

static inline uint32_t bits_get(struct bits *b, int n)
{
    uint32_t v;

    if (n == 0)
        return 0;
    v = bits_show(b, n);
    b->pos += n;
    return v;
}

static inline int bits_get1(struct bits *b)
{
    return bits_get(b, 1);
}

static inline int bits_left(const struct bits *b)
{
    return (int)b->len - (int)b->pos;
}

/* A signed n-bit field in two's complement */
static inline int bits_get_s(struct bits *b, int n)
{
    uint32_t v = bits_get(b, n);

    return (int)(v ^ (1u << (n - 1))) - (1 << (n - 1));
}

/* Build a lookup of `bits` bits from n (code, length) pairs; codes
 * longer than the lookup are found by vlc_slow() */
static void vlc_build(uint16_t *tab, int bits, int n, const uint8_t *t8,
                      const uint16_t *t16)
{
    memset(tab, 0, sizeof(*tab) << bits);
    for (int i = 0; i < n; i++)
    {
        int code = t8 ? t8[2 * i] : t16[2 * i];
        int len = t8 ? t8[2 * i + 1] : t16[2 * i + 1];

        if (len == 0 || len > bits)
            continue;
        for (int j = 0; j < 1 << (bits - len); j++)
            tab[(code << (bits - len)) | j] = (uint16_t)(i << 5 | len);
    }
}

static int vlc_slow(struct bits *b, int bits, int n, const uint8_t *t8,
                    const uint16_t *t16)
{
    uint32_t v = bits_show(b, 16);

    for (int i = 0; i < n; i++)
    {
        int code = t8 ? t8[2 * i] : t16[2 * i];
        int len = t8 ? t8[2 * i + 1] : t16[2 * i + 1];

        if (len > bits && (int)(v >> (16 - len)) == code)
        {
            bits_skip(b, len);
            return i;
        }
    }
    return -1;
}

static inline int vlc_get(struct bits *b, const uint16_t *tab, int bits)
{
    uint16_t e = tab[bits_show(b, bits)];

    if (!VLC_LEN(e))
        return -1;
    bits_skip(b, VLC_LEN(e));
    return VLC_SYM(e);
}

static int get_mcbpc_p(struct mp4v *d)
{
    int v = vlc_get(&d->b, d->vlc_mcbpc_p, MCBPC_P_BITS);

    if (v < 0)
        v = vlc_slow(&d->b, MCBPC_P_BITS, 28, &mp4v_inter_mcbpc[0][0],
                     NULL);
    return v;
}

static void tables_init(struct mp4v *d)
{
    vlc_build(d->vlc_intra, TCOEF_BITS, 103, NULL, &mp4v_intra_vlc[0][0]);
    vlc_build(d->vlc_inter, TCOEF_BITS, 103, NULL, &mp4v_inter_vlc[0][0]);
    vlc_build(d->vlc_dc_l, DC_L_BITS, 13, &mp4v_dc_lum[0][0], NULL);
    vlc_build(d->vlc_dc_c, DC_C_BITS, 13, &mp4v_dc_chrom[0][0], NULL);
    vlc_build(d->vlc_mcbpc_i, MCBPC_I_BITS, 9, &mp4v_intra_mcbpc[0][0],
              NULL);
    vlc_build(d->vlc_mcbpc_p, MCBPC_P_BITS, 28, &mp4v_inter_mcbpc[0][0],
              NULL);
    vlc_build(d->vlc_cbpy, CBPY_BITS, 16, &mp4v_cbpy[0][0], NULL);
    vlc_build(d->vlc_mvd, MVD_BITS, 33, &mp4v_mvd[0][0], NULL);

    memset(d->max_level, 0, sizeof(d->max_level));
    memset(d->max_run, 0, sizeof(d->max_run));
    for (int intra = 0; intra < 2; intra++)
    {
        const int8_t *run = intra ? mp4v_intra_run : mp4v_inter_run;
        const int8_t *level = intra ? mp4v_intra_level : mp4v_inter_level;
        int first_last = intra ? MP4V_INTRA_LAST : MP4V_INTER_LAST;

        for (int i = 0; i < MP4V_ESCAPE; i++)
        {
            int last = i >= first_last;

            if (level[i] > d->max_level[intra][last][run[i]])
                d->max_level[intra][last][run[i]] = level[i];
            if (run[i] > d->max_run[intra][last][level[i]])
                d->max_run[intra][last][level[i]] = run[i];
        }
    }
}

/* ------------------------------------------------------------------ *
 * the VOL and VOP headers                                            *
 * ------------------------------------------------------------------ */

static int log2_ceil(int v)          /* bits to hold 0 .. v - 1, at least 1 */
{
    int n = 1;

    while ((1 << n) < v)
        n++;
    return n;
}

static int marker(struct bits *b)
{
    return bits_get1(b) ? 0 : MP4V_E_SYNTAX;
}

/* The VOL header's fields, whatever the decoder's size */
static int parse_vol_fields(struct vol *v, struct bits *b)
{
    int verid = 1, shape, res, w, h;

    bits_skip(b, 1);                            /* random_accessible_vol */
    bits_skip(b, 8);                            /* video_object_type */
    if (bits_get1(b))                           /* is_object_layer_id */
    {
        verid = bits_get(b, 4);
        bits_skip(b, 3);
    }
    if (bits_get(b, 4) == 15)                   /* extended PAR */
        bits_skip(b, 16);
    if (bits_get1(b))                           /* vol_control_parameters */
    {
        if (bits_get(b, 2) != 1)                /* chroma_format 4:2:0 */
            return MP4V_E_UNSUPPORTED;
        if (!bits_get1(b))                      /* low_delay: 0 when */
            return MP4V_E_UNSUPPORTED;          /* B-VOPs may follow */
        if (bits_get1(b))                       /* vbv_parameters */
            bits_skip(b, 15 + 1 + 15 + 1 + 15 + 1 + 3 + 11 + 1 + 15 + 1);
    }
    shape = bits_get(b, 2);
    if (shape != 0)
        return MP4V_E_UNSUPPORTED;
    if (marker(b))
        return MP4V_E_SYNTAX;
    res = bits_get(b, 16);
    if (res == 0)
        return MP4V_E_SYNTAX;
    v->time_bits = log2_ceil(res);
    if (marker(b))
        return MP4V_E_SYNTAX;
    if (bits_get1(b))                           /* fixed_vop_rate */
        bits_skip(b, v->time_bits);
    if (marker(b))
        return MP4V_E_SYNTAX;
    w = bits_get(b, 13);
    if (marker(b))
        return MP4V_E_SYNTAX;
    h = bits_get(b, 13);
    if (marker(b))
        return MP4V_E_SYNTAX;
    if (bits_get1(b))                           /* interlaced */
        return MP4V_E_UNSUPPORTED;
    if (!bits_get1(b))                          /* obmc_disable */
        return MP4V_E_UNSUPPORTED;
    if (bits_get(b, verid == 1 ? 1 : 2))        /* sprite_enable */
        return MP4V_E_UNSUPPORTED;
    v->quant_bits = 5;
    if (bits_get1(b))                           /* not_8_bit */
    {
        v->quant_bits = bits_get(b, 4);
        if (bits_get(b, 4) != 8)
            return MP4V_E_UNSUPPORTED;
        if (v->quant_bits < 3 || v->quant_bits > 9)
            return MP4V_E_SYNTAX;
    }
    if (bits_get1(b))                           /* quant_type: MPEG */
        return MP4V_E_UNSUPPORTED;
    if (verid != 1 && bits_get1(b))             /* quarter_sample */
        return MP4V_E_UNSUPPORTED;
    if (!bits_get1(b))                          /* complexity_estimation */
        return MP4V_E_UNSUPPORTED;
    v->resync = !bits_get1(b);                  /* resync_marker_disable */
    if (bits_get1(b))                           /* data_partitioned */
        return MP4V_E_UNSUPPORTED;
    if (verid != 1)
    {
        if (bits_get1(b))                       /* newpred_enable */
            return MP4V_E_UNSUPPORTED;
        if (bits_get1(b))                       /* reduced_resolution */
            return MP4V_E_UNSUPPORTED;
    }
    if (bits_get1(b))                           /* scalability */
        return MP4V_E_UNSUPPORTED;
    if (bits_left(b) < 0)
        return MP4V_E_SYNTAX;

    if (w < 16 || h < 16)
        return MP4V_E_SYNTAX;
    v->w = w;
    v->h = h;
    return 0;
}

static int parse_vol(struct mp4v *d, struct bits *b)
{
    struct vol v;
    int ret = parse_vol_fields(&v, b);

    if (ret)
        return ret;
    if (v.w > d->max_w || v.h > d->max_h)
        return MP4V_E_SIZE;
    d->w = v.w;
    d->h = v.h;
    d->time_bits = v.time_bits;
    d->quant_bits = v.quant_bits;
    d->resync = v.resync;
    d->mbw = (v.w + 15) >> 4;
    d->mbh = (v.h + 15) >> 4;
    d->mbnum = d->mbw * d->mbh;
    d->mb_num_bits = log2_ceil(d->mbnum);
    d->configured = 1;
    d->have_ref = 0;
    d->have_out = 0;
    return 0;
}

/* The VOP header: 1 when coded, 0 when not, or an MP4V_E_* code */
static int parse_vop(struct mp4v *d, struct bits *b)
{
    d->vop_type = bits_get(b, 2);
    while (bits_get1(b))                        /* modulo_time_base */
        if (bits_left(b) <= 0)
            return MP4V_E_SYNTAX;
    if (marker(b))
        return MP4V_E_SYNTAX;
    bits_skip(b, d->time_bits);                 /* vop_time_increment */
    if (marker(b))
        return MP4V_E_SYNTAX;
    if (!bits_get1(b))                          /* vop_coded */
        return 0;
    if (d->vop_type > VOP_B)
        return MP4V_E_UNSUPPORTED;              /* sprite VOP */
    d->rounding = 0;
    if (d->vop_type == VOP_P)
        d->rounding = bits_get1(b);
    d->dc_thr = mp4v_dc_threshold[bits_get(b, 3)];
    d->quant = bits_get(b, d->quant_bits);
    if (d->quant == 0)
        return MP4V_E_SYNTAX;
    if (d->quant > 31)
        d->quant = 31;
    d->fcode = 1;
    if (d->vop_type != VOP_I)
    {
        d->fcode = bits_get(b, 3);
        if (d->fcode == 0)
            return MP4V_E_SYNTAX;
    }
    if (d->vop_type == VOP_B)
        bits_skip(b, 3);
    return bits_left(b) < 0 ? MP4V_E_SYNTAX : 1;
}

/* ------------------------------------------------------------------ *
 * intra prediction                                                   *
 * ------------------------------------------------------------------ */

static inline int iabs(int v)
{
    return v < 0 ? -v : v;
}

/* Whether macroblock (mx, my) can predict the current one's intra
 * blocks: inside the picture, in this packet and intra */
static inline int intra_avail(const struct mp4v *d, int mx, int my)
{
    int i;

    if (mx < 0 || my < 0 || mx >= d->mbw)
        return 0;
    i = my * d->mbw + mx;
    return d->mb_packet[i] == d->packet && d->mb_intra[i];
}

/* Block n's position in its plane's block grid, and the plane */
static inline int block_pos(const struct mp4v *d, int n, int mbx, int mby,
                            int *bx, int *by, int *bw)
{
    if (n < 4)
    {
        *bx = 2 * mbx + (n & 1);
        *by = 2 * mby + (n >> 1);
        *bw = 2 * d->mbw;
        return 0;
    }
    *bx = mbx;
    *by = mby;
    *bw = d->mbw;
    return n - 3;
}

static inline int block_avail(const struct mp4v *d, int n, int bx, int by)
{
    if (bx < 0 || by < 0)
        return 0;
    return n < 4 ? intra_avail(d, bx >> 1, by >> 1) : intra_avail(d, bx, by);
}

/* The DC prediction of block n: the quantised predictor, and the
 * direction AC prediction follows (0 from the left, 1 from above) */
static int dc_predict(const struct mp4v *d, int n, int mbx, int mby,
                      int scale, int *dir)
{
    int bx, by, bw, p = block_pos(d, n, mbx, mby, &bx, &by, &bw);
    const int16_t *dc = d->dc[p];
    int a, b, c, pred;

    a = block_avail(d, n, bx - 1, by) ? dc[by * bw + bx - 1] : 1024;
    b = block_avail(d, n, bx - 1, by - 1) ? dc[(by - 1) * bw + bx - 1] : 1024;
    c = block_avail(d, n, bx, by - 1) ? dc[(by - 1) * bw + bx] : 1024;

    if (iabs(a - b) < iabs(b - c))
    {
        pred = c;
        *dir = 1;
    }
    else
    {
        pred = a;
        *dir = 0;
    }
    return (pred + (scale >> 1)) / scale;
}

static void dc_store(struct mp4v *d, int n, int mbx, int mby, int level,
                     int scale)
{
    int bx, by, bw, p = block_pos(d, n, mbx, mby, &bx, &by, &bw);

    level *= scale;
    if (level & ~2047)
        level = level < 0 ? 0 : 2047;
    d->dc[p][by * bw + bx] = (int16_t)level;
}

/* A block's AC predictors: only the row above is ever read, so the
 * store holds two macroblock rows, in turn */
static inline int16_t *ac_at(struct mp4v *d, int p, int bw, int bx, int by)
{
    return d->ac[p][(by & (p ? 1 : 3)) * bw + bx];
}

/* Add the AC prediction to block n and remember its own first row and
 * column for the blocks after it */
static void ac_predict(struct mp4v *d, int16_t *block, int n, int mbx,
                       int mby, int dir)
{
    int bx, by, bw, p = block_pos(d, n, mbx, mby, &bx, &by, &bw);
    int16_t *own = ac_at(d, p, bw, bx, by);
    int q = d->quant;

    if (d->ac_pred)
    {
        if (dir == 0)
        {
            if (block_avail(d, n, bx - 1, by))
            {
                const int16_t *src = ac_at(d, p, bw, bx - 1, by);
                int nq = d->mb_q[mby * d->mbw + mbx -
                                 (n == 1 || n == 3 ? 0 : 1)];

                if (mbx == 0 || nq == q || n == 1 || n == 3)
                    for (int i = 1; i < 8; i++)
                        block[i << 3] += src[i];
                else
                    for (int i = 1; i < 8; i++)
                    {
                        int v = src[i] * nq;
                        block[i << 3] += (v > 0 ? v + (q >> 1)
                                                : v - (q >> 1)) / q;
                    }
            }
        }
        else
        {
            if (block_avail(d, n, bx, by - 1))
            {
                const int16_t *src = ac_at(d, p, bw, bx, by - 1);
                int nq = d->mb_q[(mby - (n == 2 || n == 3 ? 0 : 1)) *
                                 d->mbw + mbx];

                if (mby == 0 || nq == q || n == 2 || n == 3)
                    for (int i = 1; i < 8; i++)
                        block[i] += src[i + 8];
                else
                    for (int i = 1; i < 8; i++)
                    {
                        int v = src[i + 8] * nq;
                        block[i] += (v > 0 ? v + (q >> 1)
                                           : v - (q >> 1)) / q;
                    }
            }
        }
    }
    for (int i = 1; i < 8; i++)
    {
        own[i] = block[i << 3];
        own[i + 8] = block[i];
    }
}

/* ------------------------------------------------------------------ *
 * blocks                                                             *
 * ------------------------------------------------------------------ */

/* One TCOEF event: 0, with *esc3 set after a third-type escape, or -1 */
static int __attribute__((noinline))
read_tcoef(struct mp4v *d, int intra, int *run, int *level, int *last,
           int *esc3)
{
    struct bits *b = &d->b;
    const uint16_t *tab = intra ? d->vlc_intra : d->vlc_inter;
    const int8_t *runs = intra ? mp4v_intra_run : mp4v_inter_run;
    const int8_t *levels = intra ? mp4v_intra_level : mp4v_inter_level;
    int first_last = intra ? MP4V_INTRA_LAST : MP4V_INTER_LAST;
    int sym = vlc_get(b, tab, TCOEF_BITS);

    *esc3 = 0;
    if (sym < 0)
        return -1;
    if (sym != MP4V_ESCAPE)
    {
        *run = runs[sym];
        *level = levels[sym];
        *last = sym >= first_last;
    }
    else if (!bits_get1(b))                     /* type 1: level offset */
    {
        sym = vlc_get(b, tab, TCOEF_BITS);
        if (sym < 0 || sym == MP4V_ESCAPE)
            return -1;
        *run = runs[sym];
        *last = sym >= first_last;
        *level = levels[sym] + d->max_level[intra][*last][*run];
    }
    else if (!bits_get1(b))                     /* type 2: run offset */
    {
        sym = vlc_get(b, tab, TCOEF_BITS);
        if (sym < 0 || sym == MP4V_ESCAPE)
            return -1;
        *last = sym >= first_last;
        *level = levels[sym];
        *run = runs[sym] + d->max_run[intra][*last][*level] + 1;
    }
    else                                        /* type 3: fixed length */
    {
        *last = bits_get1(b);
        *run = bits_get(b, 6);
        if (!bits_get1(b))
            return -1;
        *level = bits_get_s(b, 12);
        if (!bits_get1(b))
            return -1;
        *esc3 = 1;
        return 0;
    }
    if (bits_get1(b))
        *level = -*level;
    return 0;
}

/* read_tcoef() for the common event, a code in the lookup with its sign,
 * from one read of the bitstream; escapes and long codes go the long way */
static inline __attribute__((always_inline))
int tcoef(struct mp4v *d, int intra, int *run, int *level, int *last,
          int *esc3)
{
    const uint16_t *tab = intra ? d->vlc_intra : d->vlc_inter;
    uint32_t w = bits_peek32(&d->b);
    int e = tab[w >> (32 - TCOEF_BITS)], len = VLC_LEN(e), sym = VLC_SYM(e);

    if (len && sym != MP4V_ESCAPE)
    {
        int l = (intra ? mp4v_intra_level : mp4v_inter_level)[sym];

        *run = (intra ? mp4v_intra_run : mp4v_inter_run)[sym];
        *last = sym >= (intra ? MP4V_INTRA_LAST : MP4V_INTER_LAST);
        *level = (w << len) & 0x80000000u ? -l : l;
        *esc3 = 0;
        bits_skip(&d->b, len + 1);
        return 0;
    }
    return read_tcoef(d, intra, run, level, last, esc3);
}

/* Whether a coefficient position (row-major) is one the 4x4 IDCT reads */
#define IN_4X4(p)   (!((p) & 0x24))

/* An intra block: DC, coefficients, prediction and dequantisation, the
 * pixels put at dst */
static int intra_block(struct mp4v *d, int n, int mbx, int mby, int coded,
                       int dc_vlc, uint8_t *dst, int stride)
{
    int16_t *block = d->block[n];
    int scale = n < 4 ? mp4v_y_dc_scale[d->quant] : mp4v_c_dc_scale[d->quant];
    int dir, pred, i;
    const uint8_t *scan;

    memset(block, 0, sizeof(d->block[0]));
    pred = dc_predict(d, n, mbx, mby, scale, &dir);
    i = -1;
    if (dc_vlc)
    {
        int size = vlc_get(&d->b, n < 4 ? d->vlc_dc_l : d->vlc_dc_c,
                           n < 4 ? DC_L_BITS : DC_C_BITS);
        int level = 0;

        if (size < 0)
            return -1;
        if (size)
        {
            uint32_t v = bits_get(&d->b, size);

            level = (v >> (size - 1)) ? (int)v
                                      : (int)v - (int)((1u << size) - 1);
            if (size > 8)
                bits_skip(&d->b, 1);            /* marker */
        }
        block[0] = (int16_t)(level + pred);
        i = 0;
    }

    /* the AC positions read, outside the first row and column when AC
     * prediction will add to those; only these need dequantising */
    uint8_t pos[64];
    int npos = 0, ac = 0;

    if (coded)
    {
        int run, level, last, esc3;

        scan = !d->ac_pred ? mp4v_zigzag
                           : dir == 0 ? mp4v_alt_vertical
                                      : mp4v_alt_horizontal;
        do
        {
            int p;

            if (tcoef(d, 1, &run, &level, &last, &esc3))
                return -1;
            i += run + 1;
            if (i > 63)
                return -1;
            p = scan[i];
            block[p] = (int16_t)level;
            if (p && !(d->ac_pred && (p < 8 || !(p & 7))))
                pos[npos++] = (uint8_t)p;
        } while (!last);
    }

    if (!dc_vlc)
        block[0] = (int16_t)(block[0] + pred);
    dc_store(d, n, mbx, mby, block[0], scale);
    ac_predict(d, block, n, mbx, mby, dir);

    /* H.263 dequantisation: the DC by its scale, the AC read, and with AC
     * prediction the whole first row and column; at half size only what
     * the 4x4 IDCT reads */
    {
        int qmul = d->quant << 1, qadd = (d->quant - 1) | 1;

        block[0] = (int16_t)(block[0] * scale);
        for (int k = 0; k < npos; k++)
        {
            int p = pos[k], l = block[p];

            if (d->half && !IN_4X4(p))
                continue;
            block[p] = (int16_t)(l < 0 ? l * qmul - qadd : l * qmul + qadd);
            ac |= l;
        }
        if (d->ac_pred)
            for (int k = 1; k < 8; k++)
            {
                int l = block[k];

                if (l && (!d->half || k < 4))
                {
                    block[k] = (int16_t)(l < 0 ? l * qmul - qadd
                                               : l * qmul + qadd);
                    ac = 1;
                }
                l = block[k << 3];
                if (l && (!d->half || k < 4))
                {
                    block[k << 3] = (int16_t)(l < 0 ? l * qmul - qadd
                                                    : l * qmul + qadd);
                    ac = 1;
                }
            }
    }
    if (d->half)
    {
        if (!ac)
            mp4v_idct4_put_dc(dst, stride, block);
        else
            mp4v_idct4_put(dst, stride, block);
    }
    else if (!ac)
        mp4v_idct_put_dc(dst, stride, block);
    else
        mp4v_idct_put(dst, stride, block);
    return 0;
}

/* An inter block's residual, added at dst */
static int inter_block(struct mp4v *d, int n, uint8_t *dst, int stride)
{
    int16_t *block = d->block[n];
    int qmul = d->quant << 1, qadd = (d->quant - 1) | 1;
    int i = -1, run, level, last, esc3, ac = 0;

    memset(block, 0, sizeof(d->block[0]));
    do
    {
        int p;

        if (tcoef(d, 0, &run, &level, &last, &esc3))
            return -1;
        i += run + 1;
        if (i > 63)
            return -1;
        level = level < 0 ? level * qmul - qadd : level * qmul + qadd;
        if (esc3 && (unsigned)(level + 2048) > 4095)
            level = level < 0 ? -2048 : 2047;
        p = mp4v_zigzag[i];
        block[p] = (int16_t)level;
        ac |= d->half ? p && IN_4X4(p) : i;
    } while (!last);
    if (d->half)
    {
        if (ac)
            mp4v_idct4_add(dst, stride, block);
        else
            mp4v_idct4_add_dc(dst, stride, block);
    }
    else if (ac)
        mp4v_idct_add(dst, stride, block);
    else
        mp4v_idct_add_dc(dst, stride, block);
    return 0;
}

/* ------------------------------------------------------------------ *
 * motion                                                             *
 * ------------------------------------------------------------------ */

static inline int median3(int a, int b, int c)
{
    if (a > b)
    {
        int t = a;
        a = b;
        b = t;
    }
    return c < a ? a : c > b ? b : c;
}

/* Whether the vector of luma block (bx, by) can predict: inside the
 * picture and in the current packet */
static inline int mv_avail(const struct mp4v *d, int bx, int by)
{
    if (bx < 0 || by < 0 || bx >= 2 * d->mbw)
        return 0;
    return (by >> 1) * d->mbw + (bx >> 1) >= d->packet_start;
}

/* The prediction of block n's vector (n = 0 for a 16x16 vector) */
static void mv_predict(const struct mp4v *d, int n, int mbx, int mby,
                       int *px, int *py)
{
    /* left, above, above right; for block 3 the third is above left */
    static const int8_t off[4][3][2] = {
        { { -1, 0 }, { 0, -1 }, { 2, -1 } },
        { { -1, 0 }, { 0, -1 }, { 1, -1 } },
        { { -1, 0 }, { 0, -1 }, { 1, -1 } },
        { { -1, 0 }, { 0, -1 }, { -1, -1 } },
    };
    int bx = 2 * mbx + (n & 1), by = 2 * mby + (n >> 1);
    int bw = 2 * d->mbw, valid[3], cand[3][2], nvalid = 0;

    for (int i = 0; i < 3; i++)
    {
        int x = bx + off[n][i][0], y = by + off[n][i][1];

        valid[i] = mv_avail(d, x, y);
        cand[i][0] = valid[i] ? d->mv[y * bw + x][0] : 0;
        cand[i][1] = valid[i] ? d->mv[y * bw + x][1] : 0;
        nvalid += valid[i];
    }
    if (nvalid == 1)
    {
        /* the two invalid ones take the valid one's vector */
        for (int i = 0; i < 3; i++)
            if (valid[i])
            {
                *px = cand[i][0];
                *py = cand[i][1];
                return;
            }
    }
    *px = median3(cand[0][0], cand[1][0], cand[2][0]);
    *py = median3(cand[0][1], cand[1][1], cand[2][1]);
}

/* One vector component around pred, or 0x10000 on a bad code */
static int mv_decode(struct mp4v *d, int pred)
{
    int code = vlc_get(&d->b, d->vlc_mvd, MVD_BITS);
    int shift = d->fcode - 1, val, bits = 5 + d->fcode;

    if (code < 0)
        return 0x10000;
    if (code == 0)
        return pred;
    val = code;
    if (bits_get1(&d->b))
        val = -val;
    if (shift)
    {
        int sign = val < 0;

        val = ((sign ? -val : val) - 1) << shift;
        val |= bits_get(&d->b, shift);
        val++;
        if (sign)
            val = -val;
    }
    val += pred;
    /* wrap into the range f_code allows */
    val = (int)((unsigned)val << (32 - bits)) >> (32 - bits);
    return val;
}

/* A bw x bh block from (x, y) in full pels of src, half pels by dxy
 * (bit 0 across, bit 1 down), to dst. Positions off the stored edges
 * read the picture's nearest pixel, as the edges hold. */
static void mc(uint8_t *dst, int dstride, const struct plane *src,
               int pw, int ph, int aw, int ah, int edge, int x, int y,
               int dxy, int bw, int bh, int rnd)
{
    uint8_t tmp[17 * 17];
    const uint8_t *s;
    int ss;

    if (x >= -edge && y >= -edge && x + bw + 1 <= aw + edge &&
        y + bh + 1 <= ah + edge)
    {
        s = src->org + y * src->stride + x;
        ss = src->stride;
    }
    else
    {
        for (int j = 0; j <= bh; j++)
        {
            int yy = y + j < 0 ? 0 : y + j >= ph ? ph - 1 : y + j;

            for (int i = 0; i <= bw; i++)
            {
                int xx = x + i < 0 ? 0 : x + i >= pw ? pw - 1 : x + i;

                tmp[j * 17 + i] = src->org[yy * src->stride + xx];
            }
        }
        s = tmp;
        ss = 17;
    }

    switch (dxy)
    {
    case 0:
        if (!(((uintptr_t)s | ss) & 3))
        {
            /* dst and its stride are always word aligned */
            for (int j = 0; j < bh; j++)
            {
                const uint32_t *sw = (const uint32_t *)(s + j * ss);
                uint32_t *dw = (uint32_t *)(dst + j * dstride);

                for (int i = 0; i < bw / 4; i++)
                    dw[i] = sw[i];
            }
        }
        else
            for (int j = 0; j < bh; j++)
                for (int i = 0; i < bw; i++)
                    dst[j * dstride + i] = s[j * ss + i];
        break;
    case 1:
        for (int j = 0; j < bh; j++)
            for (int i = 0; i < bw; i++)
                dst[j * dstride + i] =
                    (s[j * ss + i] + s[j * ss + i + 1] + 1 - rnd) >> 1;
        break;
    case 2:
        for (int j = 0; j < bh; j++)
            for (int i = 0; i < bw; i++)
                dst[j * dstride + i] =
                    (s[j * ss + i] + s[(j + 1) * ss + i] + 1 - rnd) >> 1;
        break;
    default:
        for (int j = 0; j < bh; j++)
            for (int i = 0; i < bw; i++)
                dst[j * dstride + i] =
                    (s[j * ss + i] + s[j * ss + i + 1] +
                     s[(j + 1) * ss + i] + s[(j + 1) * ss + i + 1] +
                     2 - rnd) >> 2;
        break;
    }
}

/* Predict macroblock (mbx, mby) of cur from ref: one vector, or four
 * when four */
static void mc_mb(struct mp4v *d, int mbx, int mby, int four)
{
    const struct plane *ref = d->frame[d->cur ^ 1];
    struct plane *cur = d->frame[d->cur];
    int bw = 2 * d->mbw, aw = d->mbw * 16, ah = d->mbh * 16;
    int cw = d->w >> 1, ch = d->h >> 1;
    int16_t (*mv)[2] = &d->mv[2 * mby * bw + 2 * mbx];
    uint8_t *dy = cur[0].org + mby * 16 * cur[0].stride + mbx * 16;
    int cx, cy, cdxy;

    if (!four)
    {
        int mx = mv[0][0], my = mv[0][1];

        mc(dy, cur[0].stride, &ref[0], d->w, d->h, aw, ah, EDGE,
           mbx * 16 + (mx >> 1), mby * 16 + (my >> 1),
           (mx & 1) | (my & 1) << 1, 16, 16, d->rounding);
        cx = mbx * 8 + (mx >> 2);
        cy = mby * 8 + (my >> 2);
        cdxy = ((mx & 3) != 0) | ((my & 3) != 0) << 1;
    }
    else
    {
        int sx = 0, sy = 0;

        for (int i = 0; i < 4; i++)
        {
            int16_t *v = mv[(i >> 1) * bw + (i & 1)];

            mc(dy + (i >> 1) * 8 * cur[0].stride + (i & 1) * 8,
               cur[0].stride, &ref[0], d->w, d->h, aw, ah, EDGE,
               mbx * 16 + (i & 1) * 8 + (v[0] >> 1),
               mby * 16 + (i >> 1) * 8 + (v[1] >> 1),
               (v[0] & 1) | (v[1] & 1) << 1, 8, 8, d->rounding);
            sx += v[0];
            sy += v[1];
        }
        sx = mp4v_chroma_round[sx & 15] + (sx >> 3);
        sy = mp4v_chroma_round[sy & 15] + (sy >> 3);
        cx = mbx * 8 + (sx >> 1);
        cy = mby * 8 + (sy >> 1);
        cdxy = (sx & 1) | (sy & 1) << 1;
    }
    for (int p = 1; p < 3; p++)
        mc(cur[p].org + mby * 8 * cur[p].stride + mbx * 8, cur[p].stride,
           &ref[p], cw, ch, aw >> 1, ah >> 1, EDGE >> 1, cx, cy, cdxy,
           8, 8, d->rounding);
}

/* A bw x bh block from (x, y) in full pels of src, plus fx, fy in eighth
 * pels, to dst: bilinear, rounded to nearest, as H.264's chroma (which is
 * how FFmpeg predicts at half size). Positions off the stored edges read
 * the picture's nearest pixel. */
static void mc_eighth(uint8_t *dst, int dstride, const struct plane *src,
                      int pw, int ph, int aw, int ah, int edge, int x, int y,
                      int fx, int fy, int bw, int bh)
{
    uint8_t tmp[9 * 9];
    const uint8_t *s;
    int ss;
    int a = (8 - fx) * (8 - fy), b = fx * (8 - fy), c = (8 - fx) * fy;
    int e = fx * fy;

    if (x >= -edge && y >= -edge && x + bw + 1 <= aw + edge &&
        y + bh + 1 <= ah + edge)
    {
        s = src->org + y * src->stride + x;
        ss = src->stride;
    }
    else
    {
        for (int j = 0; j <= bh; j++)
        {
            int yy = y + j < 0 ? 0 : y + j >= ph ? ph - 1 : y + j;

            for (int i = 0; i <= bw; i++)
            {
                int xx = x + i < 0 ? 0 : x + i >= pw ? pw - 1 : x + i;

                tmp[j * 9 + i] = src->org[yy * src->stride + xx];
            }
        }
        s = tmp;
        ss = 9;
    }

    if (!(fx | fy))
    {
        for (int j = 0; j < bh; j++)
            for (int i = 0; i < bw; i++)
                dst[j * dstride + i] = s[j * ss + i];
        return;
    }
    for (int j = 0; j < bh; j++, s += ss, dst += dstride)
        for (int i = 0; i < bw; i++)
            dst[i] = (uint8_t)((a * s[i] + b * s[i + 1] + c * s[ss + i] +
                                e * s[ss + i + 1] + 32) >> 6);
}

/* mc_mb() at half size. A half-pel vector is a quarter pel here: its low
 * two bits are the fraction, made eighths. A one-vector macroblock's
 * chroma takes its fraction from the luma vector as FFmpeg does, the
 * position from the luma block's halved. */
static void mc_mb_half(struct mp4v *d, int mbx, int mby, int four)
{
    const struct plane *ref = d->frame[d->cur ^ 1];
    struct plane *cur = d->frame[d->cur];
    int bw = 2 * d->mbw, aw = d->mbw * 8, ah = d->mbh * 8;
    int pw = d->w >> 1, ph = d->h >> 1;
    int16_t (*mv)[2] = &d->mv[2 * mby * bw + 2 * mbx];
    uint8_t *dy = cur[0].org + mby * 8 * cur[0].stride + mbx * 8;
    int cx, cy, cfx, cfy;

    if (!four)
    {
        int mx = mv[0][0], my = mv[0][1];
        int sx = mx & 3, sy = my & 3;
        int x = mbx * 8 + (mx >> 2), y = mby * 8 + (my >> 2);

        mc_eighth(dy, cur[0].stride, &ref[0], pw, ph, aw, ah, EDGE, x, y,
                  sx * 2, sy * 2, 8, 8);
        cx = x >> 1;
        cy = y >> 1;
        cfx = (((mx >> 1) & 3) | (sx & 1)) * 2;
        cfy = (((my >> 1) & 3) | (sy & 1)) * 2;
    }
    else
    {
        int sx = 0, sy = 0;

        for (int i = 0; i < 4; i++)
        {
            int16_t *v = mv[(i >> 1) * bw + (i & 1)];

            mc_eighth(dy + (i >> 1) * 4 * cur[0].stride + (i & 1) * 4,
                      cur[0].stride, &ref[0], pw, ph, aw, ah, EDGE,
                      (2 * mbx + (i & 1)) * 4 + (v[0] >> 2),
                      (2 * mby + (i >> 1)) * 4 + (v[1] >> 2),
                      (v[0] & 3) * 2, (v[1] & 3) * 2, 4, 4);
            sx += v[0];
            sy += v[1];
        }
        sx = mp4v_chroma_round[sx & 15] + (sx >> 3);
        sy = mp4v_chroma_round[sy & 15] + (sy >> 3);
        cx = mbx * 4 + (sx >> 2);
        cy = mby * 4 + (sy >> 2);
        cfx = (sx & 3) * 2;
        cfy = (sy & 3) * 2;
    }
    for (int p = 1; p < 3; p++)
        mc_eighth(cur[p].org + mby * 4 * cur[p].stride + mbx * 4,
                  cur[p].stride, &ref[p], d->w >> 2, d->h >> 2, aw >> 1,
                  ah >> 1, EDGE >> 1, cx, cy, cfx, cfy, 4, 4);
}

static void predict_mb(struct mp4v *d, int mbx, int mby, int four)
{
    if (d->half)
        mc_mb_half(d, mbx, mby, four);
    else
        mc_mb(d, mbx, mby, four);
}

/* ------------------------------------------------------------------ *
 * macroblocks, video packets and concealment                         *
 * ------------------------------------------------------------------ */

static void set_mb_mv(struct mp4v *d, int mbx, int mby, int x, int y)
{
    int bw = 2 * d->mbw;
    int16_t (*mv)[2] = &d->mv[2 * mby * bw + 2 * mbx];

    mv[0][0] = mv[1][0] = mv[bw][0] = mv[bw + 1][0] = (int16_t)x;
    mv[0][1] = mv[1][1] = mv[bw][1] = mv[bw + 1][1] = (int16_t)y;
}

static void block_dst(const struct mp4v *d, int n, int mbx, int mby,
                      uint8_t **dst, int *stride)
{
    const struct plane *f = d->frame[d->cur];
    int bs = 8 >> d->half;

    if (n < 4)
    {
        *stride = f[0].stride;
        *dst = f[0].org + (mby * 2 + (n >> 1)) * bs * f[0].stride +
               (mbx * 2 + (n & 1)) * bs;
    }
    else
    {
        *stride = f[n - 3].stride;
        *dst = f[n - 3].org + mby * bs * f[n - 3].stride + mbx * bs;
    }
}

static void set_quant(struct mp4v *d, int dq)
{
    static const int8_t tab[4] = { -1, -2, 1, 2 };

    d->quant += tab[dq];
    if (d->quant < 1)
        d->quant = 1;
    if (d->quant > 31)
        d->quant = 31;
}

static int decode_mb(struct mp4v *d, int mb)
{
    struct bits *b = &d->b;
    int mbx = mb % d->mbw, mby = mb / d->mbw;
    int mcbpc, cbpy, cbp, intra, dquant, four = 0, dc_vlc;

    d->mb_packet[mb] = d->packet;

    if (d->vop_type == VOP_P)
    {
        if (bits_get1(b))                       /* not_coded */
        {
            d->mb_intra[mb] = 0;
            d->mb_q[mb] = (uint8_t)d->quant;
            set_mb_mv(d, mbx, mby, 0, 0);
            predict_mb(d, mbx, mby, 0);
            return 0;
        }
        do
            mcbpc = get_mcbpc_p(d);
        while (mcbpc == 20);
        if (mcbpc < 0 || mcbpc > 27 || (mcbpc > 20 && mcbpc < 24))
            return -1;
        dquant = mcbpc & 8;
        intra = mcbpc & 4;
        four = mcbpc & 16;
    }
    else
    {
        do
            mcbpc = vlc_get(b, d->vlc_mcbpc_i, MCBPC_I_BITS);
        while (mcbpc == 8);
        if (mcbpc < 0)
            return -1;
        dquant = mcbpc & 4;
        intra = 1;
    }

    if (intra)
    {
        d->ac_pred = bits_get1(b);
        cbpy = vlc_get(b, d->vlc_cbpy, CBPY_BITS);
        if (cbpy < 0)
            return -1;
        cbp = (mcbpc & 3) | cbpy << 2;
        dc_vlc = d->quant < d->dc_thr;
        if (dquant)
            set_quant(d, bits_get(b, 2));
        d->mb_intra[mb] = 1;
        d->mb_q[mb] = (uint8_t)d->quant;
        set_mb_mv(d, mbx, mby, 0, 0);
        for (int n = 0; n < 6; n++)
        {
            uint8_t *dst;
            int stride;

            block_dst(d, n, mbx, mby, &dst, &stride);
            if (intra_block(d, n, mbx, mby, cbp & (32 >> n), dc_vlc, dst,
                            stride))
                return -1;
        }
        return 0;
    }

    cbpy = vlc_get(b, d->vlc_cbpy, CBPY_BITS);
    if (cbpy < 0)
        return -1;
    cbp = (mcbpc & 3) | (cbpy ^ 15) << 2;
    if (dquant)
        set_quant(d, bits_get(b, 2));
    d->mb_intra[mb] = 0;
    d->mb_q[mb] = (uint8_t)d->quant;

    if (!four)
    {
        int px, py, mx, my;

        mv_predict(d, 0, mbx, mby, &px, &py);
        mx = mv_decode(d, px);
        my = mv_decode(d, py);
        if (mx == 0x10000 || my == 0x10000)
            return -1;
        set_mb_mv(d, mbx, mby, mx, my);
    }
    else
    {
        int bw = 2 * d->mbw;

        for (int i = 0; i < 4; i++)
        {
            int px, py, mx, my;
            int16_t *v = d->mv[(2 * mby + (i >> 1)) * bw + 2 * mbx + (i & 1)];

            mv_predict(d, i, mbx, mby, &px, &py);
            mx = mv_decode(d, px);
            my = mv_decode(d, py);
            if (mx == 0x10000 || my == 0x10000)
                return -1;
            v[0] = (int16_t)mx;
            v[1] = (int16_t)my;
        }
    }
    predict_mb(d, mbx, mby, four);

    for (int n = 0; n < 6; n++)
    {
        uint8_t *dst;
        int stride;

        if (!(cbp & (32 >> n)))
            continue;
        block_dst(d, n, mbx, mby, &dst, &stride);
        if (inter_block(d, n, dst, stride))
            return -1;
    }
    return 0;
}

/* The resync marker's zeros: 16 in an I-VOP, 15 + f_code in a P-VOP */
static int resync_zeros(const struct mp4v *d)
{
    return d->vop_type == VOP_I ? 16 : 15 + d->fcode;
}

/* Whether a video packet starts here: stuffing to the byte (a zero, then
 * ones) and the resync marker */
static int at_resync(const struct mp4v *d)
{
    struct bits t = d->b;
    int n = 8 - (t.pos & 7), z = resync_zeros(d);

    if (bits_get(&t, n) != (1u << (n - 1)) - 1)
        return 0;
    return bits_left(&t) > z && bits_show(&t, z + 1) == 1;
}

/* After the marker: the packet's first macroblock, or -1 */
static int parse_packet(struct mp4v *d)
{
    struct bits *b = &d->b;
    int mb, q;

    bits_skip(b, 8 - (b->pos & 7));
    bits_skip(b, resync_zeros(d) + 1);
    mb = bits_get(b, d->mb_num_bits);
    q = bits_get(b, d->quant_bits);
    if (q)
        d->quant = q > 31 ? 31 : q;
    if (bits_get1(b))                           /* header_extension */
    {
        while (bits_get1(b))
            if (bits_left(b) <= 0)
                return -1;
        if (marker(b))
            return -1;
        bits_skip(b, d->time_bits);
        if (marker(b))
            return -1;
        bits_skip(b, 2 + 3);                    /* type, intra_dc_vlc_thr */
        if (d->vop_type != VOP_I)
            bits_skip(b, 3);
    }
    if (bits_left(b) < 0 || mb <= 0 || mb >= d->mbnum)
        return -1;
    return mb;
}

/* Move to the next video packet: its first macroblock, or mbnum */
static int next_packet(struct mp4v *d)
{
    struct bits *b = &d->b;
    int z = resync_zeros(d);

    b->pos = (b->pos + 7) & ~7u;
    while (bits_left(b) > z + 8)
    {
        /* a marker begins at a byte, after the stuffing byte or bits */
        if (bits_show(b, z + 1) == 1)
        {
            int mb;

            b->pos -= 8;
            mb = parse_packet(d);
            if (mb > 0)
                return mb;
            b->pos = (b->pos + 7) & ~7u;
        }
        b->pos += 8;
    }
    return d->mbnum;
}

/* Copy macroblocks [from, to) from the reference, vectors zero */
static void conceal(struct mp4v *d, int from, int to)
{
    for (int mb = from; mb < to; mb++)
    {
        int mbx = mb % d->mbw, mby = mb / d->mbw;

        d->mb_packet[mb] = d->packet;
        d->mb_intra[mb] = 0;
        d->mb_q[mb] = (uint8_t)d->quant;
        set_mb_mv(d, mbx, mby, 0, 0);
        if (d->have_ref)
        {
            int saved = d->rounding;

            d->rounding = 0;
            predict_mb(d, mbx, mby, 0);
            d->rounding = saved;
        }
    }
}

static void decode_vop_data(struct mp4v *d)
{
    int mb = 0;

    d->packet++;
    d->packet_start = 0;
    while (mb < d->mbnum)
    {
        if (mb > 0 && d->resync && at_resync(d))
        {
            int next = parse_packet(d);

            if (next < mb)
                next = next_packet(d);
            conceal(d, mb, next);
            mb = next;
            d->packet++;
            d->packet_start = mb;
            continue;
        }
        if (decode_mb(d, mb))
        {
            int next = d->resync ? next_packet(d) : d->mbnum;

            if (next <= mb)
                next = d->mbnum;
            conceal(d, mb, next);
            mb = next;
            d->packet++;
            d->packet_start = mb;
            continue;
        }
        mb++;
    }
}

/* ------------------------------------------------------------------ *
 * the frame                                                          *
 * ------------------------------------------------------------------ */

/* Replicate the picture's outer pixels into the stored edges */
static void pad_plane(const struct plane *p, int w, int h, int aw, int ah,
                      int edge)
{
    for (int y = 0; y < h; y++)
    {
        uint8_t *row = p->org + y * p->stride;

        memset(row - edge, row[0], edge);
        memset(row + w, row[w - 1], aw + edge - w);
    }
    for (int y = -edge; y < 0; y++)
        memcpy(p->org + y * p->stride - edge, p->org - edge, aw + 2 * edge);
    for (int y = h; y < ah + edge; y++)
        memcpy(p->org + y * p->stride - edge,
               p->org + (h - 1) * p->stride - edge, aw + 2 * edge);
}

static void pad_frame(struct mp4v *d)
{
    const struct plane *f = d->frame[d->cur];
    int sh = d->half, aw = (d->mbw * 16) >> sh, ah = (d->mbh * 16) >> sh;
    int w = d->w >> sh, h = d->h >> sh;

    pad_plane(&f[0], w, h, aw, ah, EDGE);
    pad_plane(&f[1], w >> 1, h >> 1, aw >> 1, ah >> 1, EDGE >> 1);
    pad_plane(&f[2], w >> 1, h >> 1, aw >> 1, ah >> 1, EDGE >> 1);
}

/* Bytes of each part of the decoder's memory: the context (decoder,
 * tables, per-macroblock state) and the two frames */
struct layout
{
    size_t dec, vlc, mb, mv, dc, ac, frame_y, frame_c;
};

static void layout(int max_w, int max_h, int half, struct layout *l)
{
    int mbw = (max_w + 15) >> 4, mbh = (max_h + 15) >> 4, mbn = mbw * mbh;

    l->dec = ALIGN(sizeof(struct mp4v));
    l->vlc = ALIGN(sizeof(uint16_t) *
                   ((2 << TCOEF_BITS) + (1 << DC_L_BITS) + (1 << DC_C_BITS) +
                    (1 << MCBPC_I_BITS) + (1 << MCBPC_P_BITS) +
                    (1 << CBPY_BITS) + (1 << MVD_BITS)));
    l->mb = ALIGN(mbn * (sizeof(uint16_t) + 2));
    l->mv = ALIGN(4 * mbn * 2 * sizeof(int16_t));
    l->dc = ALIGN(6 * mbn * sizeof(int16_t));
    l->ac = ALIGN(12 * mbw * 16 * sizeof(int16_t));
    l->frame_y = ALIGN((size_t)(((mbw * 16) >> half) + 2 * EDGE) *
                       (((mbh * 16) >> half) + 2 * EDGE));
    l->frame_c = ALIGN((size_t)(((mbw * 8) >> half) + EDGE) *
                       (((mbh * 8) >> half) + EDGE));
}

size_t mp4v_ctx_size(int max_w, int max_h)
{
    struct layout l;

    layout(max_w, max_h, 0, &l);
    return 32 + l.dec + l.vlc + l.mb + l.mv + l.dc + l.ac;
}

size_t mp4v_frames_size(int max_w, int max_h, int half)
{
    struct layout l;

    layout(max_w, max_h, half, &l);
    return 32 + 2 * (l.frame_y + 2 * l.frame_c);
}

size_t mp4v_buf_size(int max_w, int max_h, int half)
{
    return mp4v_ctx_size(max_w, max_h) + mp4v_frames_size(max_w, max_h, half);
}

static uint8_t *align32(void *p)
{
    return (uint8_t *)(((uintptr_t)p + 31) & ~(uintptr_t)31);
}

struct mp4v *mp4v_open_split(void *ctx, size_t ctx_size, void *frames,
                             size_t frames_size, int max_w, int max_h,
                             int half)
{
    struct layout l;
    uint8_t *p = align32(ctx);
    struct mp4v *d;
    int mbw = (max_w + 15) >> 4, mbh = (max_h + 15) >> 4, mbn = mbw * mbh;

    if (max_w < 16 || max_h < 16 || ctx_size < mp4v_ctx_size(max_w, max_h) ||
        frames_size < mp4v_frames_size(max_w, max_h, half))
        return NULL;
    half = !!half;
    layout(max_w, max_h, half, &l);
    d = (struct mp4v *)p;
    memset(d, 0, sizeof(*d));
    p += l.dec;
    d->max_w = max_w;
    d->max_h = max_h;
    d->max_mbw = mbw;
    d->max_mbh = mbh;
    d->half = half;

    d->vlc_intra = (uint16_t *)p;
    d->vlc_inter = d->vlc_intra + (1 << TCOEF_BITS);
    d->vlc_dc_l = d->vlc_inter + (1 << TCOEF_BITS);
    d->vlc_dc_c = d->vlc_dc_l + (1 << DC_L_BITS);
    d->vlc_mcbpc_i = d->vlc_dc_c + (1 << DC_C_BITS);
    d->vlc_mcbpc_p = d->vlc_mcbpc_i + (1 << MCBPC_I_BITS);
    d->vlc_cbpy = d->vlc_mcbpc_p + (1 << MCBPC_P_BITS);
    d->vlc_mvd = d->vlc_cbpy + (1 << CBPY_BITS);
    p += l.vlc;
    d->mb_packet = (uint16_t *)p;
    d->mb_intra = p + mbn * sizeof(uint16_t);
    d->mb_q = d->mb_intra + mbn;
    p += l.mb;
    d->mv = (int16_t (*)[2])p;
    p += l.mv;
    d->dc[0] = (int16_t *)p;
    d->dc[1] = d->dc[0] + 4 * mbn;
    d->dc[2] = d->dc[1] + mbn;
    p += l.dc;
    d->ac[0] = (int16_t (*)[16])p;
    d->ac[1] = d->ac[0] + 4 * 2 * mbw;
    d->ac[2] = d->ac[1] + 2 * mbw;

    p = align32(frames);
    for (int i = 0; i < 2; i++)
    {
        int sy = ((mbw * 16) >> half) + 2 * EDGE;
        int sc = ((mbw * 8) >> half) + EDGE;

        d->frame[i][0].stride = sy;
        d->frame[i][0].org = p + EDGE * sy + EDGE;
        memset(p, 16, l.frame_y);
        p += l.frame_y;
        for (int c = 1; c < 3; c++)
        {
            d->frame[i][c].stride = sc;
            d->frame[i][c].org = p + (EDGE / 2) * sc + EDGE / 2;
            memset(p, 128, l.frame_c);
            p += l.frame_c;
        }
    }

    tables_init(d);
    return d;
}

struct mp4v *mp4v_open(void *buf, size_t size, int max_w, int max_h,
                       int half)
{
    size_t c = mp4v_ctx_size(max_w, max_h);

    if (size < mp4v_buf_size(max_w, max_h, half))
        return NULL;
    return mp4v_open_split(buf, c, (uint8_t *)buf + c, size - c, max_w,
                           max_h, half);
}

/* The next start code at or after pos (in bytes): its value, its
 * payload's offset in *at; -1 when there is none */
static int next_start(const uint8_t *data, int len, int pos, int *at)
{
    for (int i = pos; i + 3 < len; i++)
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1)
        {
            *at = i + 4;
            return data[i + 3];
        }
    return -1;
}

int mp4v_configure(struct mp4v *d, const uint8_t *data, int len)
{
    int pos = 0, at, code, ret = MP4V_E_NOT_READY;

    while ((code = next_start(data, len, pos, &at)) >= 0)
    {
        if (code >= 0x20 && code <= 0x2f)
        {
            bits_init(&d->b, data + at, len - at);
            ret = parse_vol(d, &d->b);
            if (ret)
                return ret;
        }
        pos = at;
    }
    return ret;
}

int mp4v_probe(const uint8_t *data, int len, int *w, int *h)
{
    int pos = 0, at, code;

    while ((code = next_start(data, len, pos, &at)) >= 0)
    {
        if (code >= 0x20 && code <= 0x2f)
        {
            struct bits b;
            struct vol v;
            int ret;

            bits_init(&b, data + at, len - at);
            ret = parse_vol_fields(&v, &b);
            if (ret == 0)
            {
                *w = v.w;
                *h = v.h;
            }
            return ret;
        }
        pos = at;
    }
    return MP4V_E_NOT_READY;
}

void mp4v_size(const struct mp4v *d, int *w, int *h)
{
    *w = d->configured ? d->w : 0;
    *h = d->configured ? d->h : 0;
}

int mp4v_decode(struct mp4v *d, const uint8_t *data, int len)
{
    int pos = 0, at, code, ret, vol = 0;

    while ((code = next_start(data, len, pos, &at)) >= 0)
    {
        if (code >= 0x20 && code <= 0x2f)
        {
            bits_init(&d->b, data + at, len - at);
            ret = parse_vol(d, &d->b);
            if (ret)
                return ret;
            vol = 1;
        }
        else if (code == 0xb6)
            break;
        pos = at;
    }
    if (code != 0xb6)
        return vol ? 0 : MP4V_E_SYNTAX;     /* headers alone show nothing */
    if (!d->configured)
        return MP4V_E_NOT_READY;

    bits_init(&d->b, data + at, len - at);
    ret = parse_vop(d, &d->b);
    if (ret < 0)
        return ret;
    if (ret == 0)                               /* not coded: repeat */
        return d->have_out;
    if (d->vop_type == VOP_B)
        return 0;
    if (d->vop_type == VOP_P && !d->have_ref)
        return 0;

    if (d->have_ref)
        d->cur ^= 1;
    decode_vop_data(d);
    pad_frame(d);
    d->have_ref = 1;
    d->have_out = 1;
    d->out = d->cur;
    return 1;
}

void mp4v_frame(const struct mp4v *d, const uint8_t **y, const uint8_t **u,
                const uint8_t **v, int *w, int *h, int *stride_y,
                int *stride_c)
{
    const struct plane *f = d->frame[d->out];

    *y = f[0].org;
    *u = f[1].org;
    *v = f[2].org;
    *w = (d->w + d->half) >> d->half;
    *h = (d->h + d->half) >> d->half;
    *stride_y = f[0].stride;
    *stride_c = f[1].stride;
}

void mp4v_flush(struct mp4v *d)
{
    d->have_ref = 0;
}
