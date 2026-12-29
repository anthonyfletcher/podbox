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
#ifndef AVI_DEMUX_H
#define AVI_DEMUX_H

#include "mp4_demux.h"

/* Index an AVI file into the same tables as mp4v_demux_open(), with the
 * same two passes. The video is MPEG-4 Part 2 (DivX, Xvid and the like),
 * whose VOL, which an AVI carries in the first frame, becomes the
 * codecdata. Each chunk is a sample, timed by the stream's rate; an empty
 * chunk (a dropped frame) lengthens the sample before it. The audio, MPEG
 * audio or AC-3, goes in the packet table in audio_prefix: a chunk a frame
 * where the stream says so (VBR), else pieces of one stream read at
 * audio_byte_rate. The index is OpenDML's, else idx1, else the chunks
 * themselves.
 *
 * Returns 0 on success, -1 on error; fail_box 0 when there is no video
 * track it plays. */
int avi_demux_open(const char *path, struct mp4v_demux_res *res,
                   uint32_t *sizes, uint32_t sizes_cap,
                   uint32_t *offsets, uint32_t offsets_cap,
                   struct mp4v_stsc_entry *chunks, uint32_t chunks_cap,
                   uint32_t *sync, uint32_t sync_cap,
                   struct mp4v_stts_entry *times, uint32_t times_cap,
                   uint8_t *audio_prefix, uint32_t audio_cap);

/* DivX's packed B-frames: a chunk holding a P-VOP and the B-VOP shown
 * before it, then a placeholder N-VOP chunk. As FFmpeg's
 * mpeg4_unpack_bframes, the B-VOP becomes the next sample in the
 * placeholder's place, which the timing of a reordering decoder expects.
 * avi_unpack() turns sample i's chunk (*offset, *size) into the range to
 * decode, a part of this chunk or of the one before, reading the chunk
 * through read to find a second VOP. Samples come in order; any other
 * sample starts afresh, which at a key is right. Returns 0, or -1 when
 * read fails. */
struct avi_unpack
{
    uint32_t at;                /* the last sample given, or UINT32_MAX */
    uint32_t off, size;         /* its range */
    uint32_t held_off, held_size;   /* a VOP for the sample after */
    bool held;
};

typedef const uint8_t *avi_read_fn(void *ctx, uint32_t offset,
                                   uint32_t size);

void avi_unpack_init(struct avi_unpack *u);
int avi_unpack(struct avi_unpack *u, uint32_t i, uint32_t *offset,
               uint32_t *size, avi_read_fn *read, void *ctx);

#endif /* AVI_DEMUX_H */
