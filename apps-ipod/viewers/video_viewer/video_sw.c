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

/*
 * The decoders that run on the CPU, behind the hardware decoders'
 * interface (hw_video_decoder.h): H.264 Baseline by lib/h264bp, MPEG-4
 * Part 2 Simple Profile, its short header (H.263) and data partitioning by
 * lib/mp4v. A damaged picture is concealed and a
 * sample the decoder cannot parse is skipped: only a stream outside what
 * the decoder takes stops the video.
 *
 * The parts:
 *   - H.264
 *   - MPEG-4 Part 2
 *   - the choice
 */

#include <string.h>
#include "config.h"
#include "system.h"
#include "video_sw.h"
#include "video_codecs.h"

#ifdef HAVE_SW_VIDEO_DECODER

static void sw_close(struct hw_video_decoder *dec)
{
    (void)dec;
}

/* ------------------------------------------------------------------ *
 * H.264                                                              *
 * ------------------------------------------------------------------ */
#if (HAVE_SW_VIDEO_DECODER & VIDEO_H264)
#include "h264.h"

/* The largest NAL unit: decoding removes the emulation prevention bytes
 * in place, so each is copied first */
#define H264_NAL_MAX    (512 * 1024)
/* The shared check (video_format.c) allows two reference frames */
#define H264_REFS       2

struct sw_h264
{
    struct h264_dec *d;
    uint8_t *nal;
};

static size_t h264_api_buf_size(int max_w, int max_h)
{
    return 32 + ALIGN_UP(sizeof(struct sw_h264), 32) + H264_NAL_MAX +
           h264_arena_size((max_w + 15) >> 4, (max_h + 15) >> 4, H264_REFS);
}

static struct hw_video_decoder *h264_api_open(void *buf, size_t size,
                                              int max_w, int max_h)
{
    uint8_t *p = (uint8_t *)ALIGN_UP((uintptr_t)buf, 32);
    struct sw_h264 *s = (struct sw_h264 *)p;

    if (size < h264_api_buf_size(max_w, max_h))
        return NULL;
    p += ALIGN_UP(sizeof(*s), 32);
    s->nal = p;
    p += H264_NAL_MAX;
    s->d = h264_open(p, (uint8_t *)buf + size - p);
    return s->d ? (struct hw_video_decoder *)s : NULL;
}

/* One NAL unit: 1 for a picture, 0 for none, < 0 when the stream is
 * outside the decoder */
static int h264_api_nal(struct sw_h264 *s, const uint8_t *nal, uint32_t len)
{
    int r, pictures = 0;

    if (len == 0 || len > H264_NAL_MAX)
        return 0;
    /* once: a resubmit after H264_FRAME_AGAIN must see the NAL the
     * decoder unescaped in place */
    memcpy(s->nal, nal, len);
    do
    {
        r = h264_decode_nal(s->d, s->nal, len);
        if (r == H264_FRAME || r == H264_FRAME_AGAIN)
            pictures = 1;
    } while (r == H264_FRAME_AGAIN);
    if (r == H264_E_UNSUPPORTED || r == H264_E_NOMEM)
        return r;
    return pictures;
}

/* The avcC: its parameter sets, SPS then PPS */
static int h264_api_configure(struct hw_video_decoder *dec,
                              const uint8_t *c, int n)
{
    struct sw_h264 *s = (struct sw_h264 *)dec;
    int pos = 5;

    for (int kind = 0; kind < 2 && pos < n; kind++)
    {
        int sets = c[pos++] & (kind ? 0xff : 0x1f);

        while (sets-- > 0 && pos + 2 <= n)
        {
            int len = c[pos] << 8 | c[pos + 1];

            pos += 2;
            if (pos + len > n || h264_api_nal(s, c + pos, len) < 0)
                return -1;
            pos += len;
        }
    }
    return 0;
}

static int h264_api_decode(struct hw_video_decoder *dec,
                           const uint8_t *sample, int len, int size_len)
{
    struct sw_h264 *s = (struct sw_h264 *)dec;
    int pos = 0, pictures = 0;

    while (pos + size_len <= len)
    {
        uint32_t n = 0;
        int r;

        for (int i = 0; i < size_len; i++)
            n = n << 8 | sample[pos + i];
        pos += size_len;
        if (n > (uint32_t)(len - pos))
            break;
        r = h264_api_nal(s, sample + pos, n);
        if (r < 0)
            return r;
        pictures |= r;
        pos += n;
    }
    return pictures;
}

static void h264_api_get_frame(const struct hw_video_decoder *dec,
                               const uint8_t **y, const uint8_t **cb,
                               const uint8_t **cr, int *w, int *h,
                               int *stride)
{
    const struct h264_picture *p =
        h264_frame(((const struct sw_h264 *)dec)->d);

    *y = p->y;
    *cb = p->u;
    *cr = p->v;
    *w = p->width;
    *h = p->height;
    *stride = p->stride_y;
}

static int h264_api_drain(struct hw_video_decoder *dec)
{
    return h264_flush(((struct sw_h264 *)dec)->d) == H264_FRAME;
}

static const struct hw_video_decoder_api sw_h264_api =
{
    .buf_size = h264_api_buf_size,
    .open = h264_api_open,
    .configure = h264_api_configure,
    .decode_sample = h264_api_decode,
    .get_frame = h264_api_get_frame,
    .close = sw_close,
    .drain = h264_api_drain,
};
#endif /* VIDEO_H264 */

/* ------------------------------------------------------------------ *
 * MPEG-4 Part 2                                                      *
 * ------------------------------------------------------------------ */
#if (HAVE_SW_VIDEO_DECODER & VIDEO_MP4V_CODECS)
#include "mp4v.h"
#include "video_format.h"

/* The size given is the file's, so it also says whether to decode at
 * half size */
static size_t mp4v_api_buf_size(int max_w, int max_h)
{
    return mp4v_buf_size(max_w, max_h, video_mpeg4_half(max_w, max_h));
}

static struct hw_video_decoder *mp4v_api_open(void *buf, size_t size,
                                              int max_w, int max_h)
{
    return (struct hw_video_decoder *)mp4v_open(
        buf, size, max_w, max_h, video_mpeg4_half(max_w, max_h));
}

static int mp4v_api_configure(struct hw_video_decoder *dec,
                              const uint8_t *dsi, int len)
{
    struct mp4v *d = (struct mp4v *)dec;

    mp4v_flush(d);
    return mp4v_configure(d, dsi, len) == 0 ? 0 : -1;
}

/* A sample it cannot parse shows no picture; with B-VOPs the decoder
 * holds one, and drains it at the end */
static int mp4v_api_decode(struct hw_video_decoder *dec,
                           const uint8_t *sample, int len, int size_len)
{
    int ret = mp4v_decode((struct mp4v *)dec, sample, len);

    (void)size_len;
    if (ret == MP4V_E_UNSUPPORTED || ret == MP4V_E_SIZE)
        return ret;
    if (ret < 0 || ret == MP4V_NO_PICTURE)
        return HW_VIDEO_NO_PICTURE;
    return ret;
}

static int mp4v_api_drain(struct hw_video_decoder *dec)
{
    return mp4v_drain((struct mp4v *)dec);
}

/* The chroma stride is half the luma's, as the caller takes it */
static void mp4v_api_get_frame(const struct hw_video_decoder *dec,
                               const uint8_t **y, const uint8_t **cb,
                               const uint8_t **cr, int *w, int *h,
                               int *stride)
{
    int stride_c;

    mp4v_frame((const struct mp4v *)dec, y, cb, cr, w, h, stride,
               &stride_c);
}

static void mp4v_api_set_late(struct hw_video_decoder *dec, int late)
{
    mp4v_skip_b((struct mp4v *)dec, late);
}

static const struct hw_video_decoder_api sw_mp4v_api =
{
    .buf_size = mp4v_api_buf_size,
    .open = mp4v_api_open,
    .configure = mp4v_api_configure,
    .decode_sample = mp4v_api_decode,
    .get_frame = mp4v_api_get_frame,
    .close = sw_close,
    .drain = mp4v_api_drain,
    .set_late = mp4v_api_set_late,
};
#endif /* VIDEO_MP4V_CODECS */

#endif /* HAVE_SW_VIDEO_DECODER */

/* ------------------------------------------------------------------ *
 * the choice                                                         *
 * ------------------------------------------------------------------ */

const struct hw_video_decoder_api *video_decoder(int codec)
{
#ifdef HAVE_HW_VIDEO_DECODER
    if (codec & HAVE_HW_VIDEO_DECODER)
        return target_get_hw_decoder(codec);
#endif
#if defined(HAVE_SW_VIDEO_DECODER) && (HAVE_SW_VIDEO_DECODER & VIDEO_H264)
    if (codec == VIDEO_H264)
        return &sw_h264_api;
#endif
#if defined(HAVE_SW_VIDEO_DECODER) && \
    (HAVE_SW_VIDEO_DECODER & VIDEO_MP4V_CODECS)
    if (codec & HAVE_SW_VIDEO_DECODER & VIDEO_MP4V_CODECS)
        return &sw_mp4v_api;
#endif
    (void)codec;
    return NULL;
}

bool video_decoder_on_cpu(const struct hw_video_decoder_api *api)
{
#if defined(HAVE_SW_VIDEO_DECODER) && (HAVE_SW_VIDEO_DECODER & VIDEO_H264)
    if (api == &sw_h264_api)
        return true;
#endif
#if defined(HAVE_SW_VIDEO_DECODER) && \
    (HAVE_SW_VIDEO_DECODER & VIDEO_MP4V_CODECS)
    if (api == &sw_mp4v_api)
        return true;
#endif
    (void)api;
    return false;
}
