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
#ifndef MP4V_H
#define MP4V_H

/* An MPEG-4 Part 2 video decoder in portable C, Simple Profile and the
 * Advanced Simple tools encoders use, written from ISO/IEC 14496-2. It allocates nothing: the caller hands it one
 * buffer of mp4v_buf_size() bytes. Its output matches FFmpeg's decoder
 * with the simple IDCT bit for bit, which is how it is tested.
 *
 * Accepted is what Apple's players accepted: rectangular, progressive
 * video with H.263 quantisation, I- and P-VOPs, 4MV, unrestricted motion
 * vectors and resync markers, up to the size given to mp4v_open(); and
 * B-VOPs (Xvid's and DivX's B-frames), data partitioning, and the short
 * header, which is H.263 baseline (3GP's video), and MPEG quantisation.
 * Refused: interlace, sprites and GMC, reversible VLC, reduced resolution, scalability, and
 * H.263's optional annexes.
 *
 * With B-VOPs the pictures come out in display order, one I- or P-VOP
 * behind: such a VOP shows the one before it, and mp4v_drain() the last
 * at the end. */

#include <stddef.h>
#include <stdint.h>

/* mp4v_configure() and mp4v_decode() return these when they fail */
#define MP4V_E_SYNTAX       (-1)    /* the bitstream breaks a rule */
#define MP4V_E_UNSUPPORTED  (-2)    /* a tool outside the profile */
#define MP4V_E_SIZE         (-3)    /* bigger than mp4v_open()'s size */
#define MP4V_E_NOT_READY    (-4)    /* no VOL header yet */

/* mp4v_decode() returns this for a sample that shows no picture and
 * leaves none held: a B-VOP with a reference missing, as after a seek */
#define MP4V_NO_PICTURE     2

struct mp4v;

/* max_w x max_h is the largest picture the decoder takes. With half, it
 * decodes every picture at half the width and height, a quarter of the
 * work and memory for the frames: the bitstream is read as always, but
 * each block is transformed and predicted at the smaller size. The
 * output then matches FFmpeg's at lowres 1 instead, bit for bit. */
size_t mp4v_buf_size(int max_w, int max_h, int half);

/* NULL when the buffer is too small */
struct mp4v *mp4v_open(void *buf, size_t size, int max_w, int max_h,
                       int half);

/* The same in two pieces: the context, which every macroblock reads
 * many times, and the frames, which can go in slower memory. Without
 * bvops the frames take a third less, and B-VOPs are not shown. */
size_t mp4v_ctx_size(int max_w, int max_h);
size_t mp4v_frames_size(int max_w, int max_h, int half, int bvops);
struct mp4v *mp4v_open_split(void *ctx, size_t ctx_size, void *frames,
                             size_t frames_size, int max_w, int max_h,
                             int half);

/* The tools a VOL header allows beyond Simple Profile, which hardware
 * decoders tend not to take */
#define MP4V_TOOL_PARTITIONED   (1 << 0)
#define MP4V_TOOL_BVOP          (1 << 1)    /* low_delay 0 */
#define MP4V_TOOL_MPEG_QUANT    (1 << 2)

/* Whether a VOL header (in an esds's DecoderSpecificInfo) is one this
 * decoder takes, its picture size, and its MP4V_TOOL_* (tools may be
 * NULL): 0, or an MP4V_E_* code. Needs no decoder. */
int mp4v_probe(const uint8_t *data, int len, int *w, int *h,
               unsigned *tools);

/* The VOL header, from the esds's DecoderSpecificInfo or the first
 * sample: 0, or an MP4V_E_* code. With len 0 the stream is short header
 * (an 's263' track), which has no VOL: its first picture configures. */
int mp4v_configure(struct mp4v *d, const uint8_t *data, int len);

/* The picture size the VOL header or short header gave, or 0 before one */
void mp4v_size(const struct mp4v *d, int *w, int *h);

/* One sample: 1 when a picture is ready for mp4v_frame(), 0 when its
 * picture is held (a reference while B-VOPs may follow),
 * MP4V_NO_PICTURE when it shows none (a VOP with no reference to predict
 * from, or headers alone), or an MP4V_E_* code. A damaged macroblock does not fail the
 * VOP: it and the rest of its video packet are copied from the
 * reference. */
int mp4v_decode(struct mp4v *d, const uint8_t *data, int len);

/* The last picture, planar 4:2:0, at half size if opened so; valid
 * until the next mp4v_decode() */
void mp4v_frame(const struct mp4v *d, const uint8_t **y, const uint8_t **u,
                const uint8_t **v, int *w, int *h, int *stride_y,
                int *stride_c);

/* While skip is set, a B-VOP is parsed but not decoded, and returns
 * MP4V_NO_PICTURE: nothing is predicted from one, so a player behind its
 * clock catches up */
void mp4v_skip_b(struct mp4v *d, int skip);

/* At the end of the stream, with B-VOPs: 1 when the last reference is
 * ready for mp4v_frame(), 0 when there is none left */
int mp4v_drain(struct mp4v *d);

/* Forget the references, as at a seek: P- and B-VOPs return 0 until an
 * I-VOP */
void mp4v_flush(struct mp4v *d);

#endif /* MP4V_H */
