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

/* An MPEG-4 Part 2 Simple Profile video decoder in portable C, written
 * from ISO/IEC 14496-2. It allocates nothing: the caller hands it one
 * buffer of mp4v_buf_size() bytes. Its output matches FFmpeg's decoder
 * with the simple IDCT bit for bit, which is how it is tested.
 *
 * Accepted is what Apple's players accepted: rectangular, progressive
 * video with H.263 quantisation, I- and P-VOPs, 4MV, unrestricted motion
 * vectors and resync markers, up to the size given to mp4v_open().
 * Refused: B-VOPs (a VOL that allows them is refused; one met anyway is
 * skipped), interlace, sprites, MPEG quantisation,
 * quarter-pel, data partitioning, reduced resolution, scalability. */

#include <stddef.h>
#include <stdint.h>

/* mp4v_configure() and mp4v_decode() return these when they fail */
#define MP4V_E_SYNTAX       (-1)    /* the bitstream breaks a rule */
#define MP4V_E_UNSUPPORTED  (-2)    /* a tool outside the profile */
#define MP4V_E_SIZE         (-3)    /* bigger than mp4v_open()'s size */
#define MP4V_E_NOT_READY    (-4)    /* no VOL header yet */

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
 * many times, and the two frames, which can go in slower memory */
size_t mp4v_ctx_size(int max_w, int max_h);
size_t mp4v_frames_size(int max_w, int max_h, int half);
struct mp4v *mp4v_open_split(void *ctx, size_t ctx_size, void *frames,
                             size_t frames_size, int max_w, int max_h,
                             int half);

/* Whether a VOL header (in an esds's DecoderSpecificInfo) is one this
 * decoder takes, and its picture size: 0, or an MP4V_E_* code. Needs
 * no decoder. */
int mp4v_probe(const uint8_t *data, int len, int *w, int *h);

/* The VOL header, from the esds's DecoderSpecificInfo or the first
 * sample: 0, or an MP4V_E_* code */
int mp4v_configure(struct mp4v *d, const uint8_t *data, int len);

/* The picture size the VOL header gave, or 0 before one */
void mp4v_size(const struct mp4v *d, int *w, int *h);

/* One sample: 1 when a picture is ready for mp4v_frame(), 0 when the
 * sample shows none (a B-VOP, a P-VOP with no reference yet, or headers
 * alone), or an MP4V_E_* code. A damaged macroblock does not fail the
 * VOP: it and the rest of its video packet are copied from the
 * reference. */
int mp4v_decode(struct mp4v *d, const uint8_t *data, int len);

/* The last picture, planar 4:2:0, at half size if opened so; valid
 * until the next mp4v_decode() */
void mp4v_frame(const struct mp4v *d, const uint8_t **y, const uint8_t **u,
                const uint8_t **v, int *w, int *h, int *stride_y,
                int *stride_c);

/* Forget the reference, as at a seek: P-VOPs return 0 until an I-VOP */
void mp4v_flush(struct mp4v *d);

#endif /* MP4V_H */
