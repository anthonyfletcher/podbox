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
 * Read-only AVI index for the video player, after Microsoft's AVI RIFF
 * reference and OpenDML's AVI 2.0 extensions. Packets stay in the file;
 * only the tables are kept in memory.
 *
 * Parts: the reader (a small read cache); the headers (hdrl's strl lists,
 * which choose the streams); the three indexes (OpenDML's ix## chunks,
 * idx1, a walk of the movi lists), all into add_video() and add_audio();
 * the VOL and the audio's frames from the first chunks; avi_unpack().
 */

#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "avi_demux.h"

#define AVI_MAX_VIDEO       400000u
#define AVI_MAX_AUDIO       600000u
#define AVI_MAX_PACKET      (512u * 1024u)
#define AVI_MAX_AUDIO_CHUNK (256u * 1024u)
#define AVI_MAX_MOVI        16      /* movi lists: the RIFF's and AVIX's */
#define AVI_CACHE_SIZE      8192
#define AVI_NVOP_MAX        19      /* FFmpeg's MAX_NVOP_SIZE */
#define AVI_KEYFRAME        0x10    /* idx1's AVIIF_KEYFRAME */

/* A chunk ID as it reads little-endian from the file */
#define FCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | \
                         (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

#define FOURCC_MP4V         MAKEFOURCC('m', 'p', '4', 'v')
#define FOURCC_AC3          MAKEFOURCC('a', 'c', '-', '3')

struct reader
{
    int fd;
    uint32_t size, cached, length;
    uint8_t cache[AVI_CACHE_SIZE];
};

struct stream
{
    uint32_t type, scale, rate, start, sample_size;
    uint32_t compression, width, height;
    uint32_t tag, channels, samples_per_sec, bytes_per_sec;
    uint32_t extra_pos, extra_size;     /* strf past BITMAPINFOHEADER */
    uint32_t super_pos, super_count;    /* OpenDML 'indx' entries */
};

struct context
{
    struct reader r;
    struct mp4v_demux_res *out;
    struct stream video, audio;
    int vnum, anum;                     /* their stream numbers, or -1 */
    bool audio_seen;
    uint32_t movi[AVI_MAX_MOVI][2];     /* each list's data and end */
    unsigned nmovi;
    uint32_t idx1, idx1_size;
    uint32_t video_count, audio_count, keys, lead_ticks;
    uint32_t first_video, first_video_size, first_audio, first_audio_size;
    uint8_t *prefix;
    uint32_t prefix_cap;
};

/* Used only while opening; the player and the video index's walk both
 * open files, so one opening waits for another (as mkv_demux.c) */
static struct context ctx;
static bool ctx_busy;

/* ---- the reader ------------------------------------------------------ */

static bool read_at(struct reader *r, uint32_t pos, void *dst, uint32_t n)
{
    uint8_t *p = dst;

    if (pos > r->size || n > r->size - pos)
        return false;
    while (n)
    {
        if (pos < r->cached || pos - r->cached >= r->length)
        {
            uint32_t want = MIN((uint32_t)sizeof(r->cache), r->size - pos);
            ssize_t got;

            if (lseek(r->fd, pos, SEEK_SET) != (off_t)pos)
                return false;
            got = read(r->fd, r->cache, want);
            if (got <= 0)
                return false;
            r->cached = pos;
            r->length = got;
        }
        uint32_t at = pos - r->cached;
        uint32_t take = MIN(n, r->length - at);

        memcpy(p, r->cache + at, take);
        p += take;
        n -= take;
        pos += take;
    }
    return true;
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t le16(const uint8_t *p)
{
    return p[0] | p[1] << 8;
}

/* A chunk header at pos: its ID and size; *next is past its padded data */
static bool chunk_at(struct reader *r, uint32_t pos, uint32_t end,
                     uint32_t *id, uint32_t *size, uint32_t *next)
{
    uint8_t h[8];

    if (pos > end || end - pos < 8 || !read_at(r, pos, h, 8))
        return false;
    *id = le32(h);
    *size = le32(h + 4);
    if (*size > end - pos - 8)
        return false;
    *next = pos + 8 + *size + (*size & 1);
    return true;
}

/* ---- the headers ----------------------------------------------------- */

/* The FourCCs of MPEG-4 Part 2 in an AVI, upper case; DivX 3 and the
 * other Microsoft MPEG-4s ('DIV3', 'MP43') are another codec */
static bool mpeg4_fourcc(uint32_t fcc)
{
    static const char names[][5] =
    {
        "XVID", "DIVX", "DX50", "FMP4", "MP4V", "M4S2", "MP4S", "3IV2",
        "RMP4", "SEDG", "UMP4", "BLZ0", "XVIX", "DXGM", "WV1F", "LMP4",
    };
    char up[4];

    for (int i = 0; i < 4; i++)
    {
        char ch = (fcc >> (8 * i)) & 0xff;

        up[i] = ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch;
    }
    for (unsigned i = 0; i < ARRAYLEN(names); i++)
        if (!memcmp(up, names[i], 4))
            return true;
    return false;
}

static bool audio_tag_plays(uint32_t tag)
{
    return tag == 0x55 || tag == 0x50 || tag == 0x2000;
}

/* One strl list: its stream chosen if it is the first of its kind that
 * plays */
static bool read_strl(struct context *c, uint32_t pos, uint32_t end, int n)
{
    struct reader *r = &c->r;
    struct stream s;
    uint32_t id, size, next;
    uint8_t b[56];

    memset(&s, 0, sizeof(s));
    for (; pos < end; pos = next)
    {
        if (!chunk_at(r, pos, end, &id, &size, &next))
            return false;
        if (id == FCC('s', 't', 'r', 'h') && size >= 48)
        {
            if (!read_at(r, pos + 8, b, 48))
                return false;
            s.type = le32(b);
            s.scale = le32(b + 20);
            s.rate = le32(b + 24);
            s.start = le32(b + 28);
            s.sample_size = le32(b + 44);
        }
        else if (id == FCC('s', 't', 'r', 'f') &&
                 s.type == FCC('v', 'i', 'd', 's') && size >= 40)
        {
            if (!read_at(r, pos + 8, b, 40))
                return false;
            s.width = le32(b + 4);
            s.height = le32(b + 8);
            if ((int32_t)s.height < 0)
                s.height = -s.height;
            s.compression = le32(b + 16);
            s.extra_pos = pos + 8 + 40;
            s.extra_size = size - 40;
        }
        else if (id == FCC('s', 't', 'r', 'f') &&
                 s.type == FCC('a', 'u', 'd', 's') && size >= 14)
        {
            if (!read_at(r, pos + 8, b, 14))
                return false;
            s.tag = le16(b);
            s.channels = le16(b + 2);
            s.samples_per_sec = le32(b + 4);
            s.bytes_per_sec = le32(b + 8);
        }
        else if (id == FCC('i', 'n', 'd', 'x') && size >= 24)
        {
            /* a super index: entries of 16 bytes after 24 of header */
            if (!read_at(r, pos + 8, b, 24))
                return false;
            if (b[3] == 0 && le16(b) == 4)
            {
                s.super_count = MIN(le32(b + 4), (size - 24) / 16);
                s.super_pos = pos + 8 + 24;
            }
        }
    }
    if (s.type == FCC('v', 'i', 'd', 's') && c->vnum < 0 &&
        mpeg4_fourcc(s.compression) && s.width && s.height &&
        s.width <= 4096 && s.height <= 4096 && s.scale && s.rate)
    {
        c->video = s;
        c->vnum = n;
    }
    else if (s.type == FCC('a', 'u', 'd', 's'))
    {
        c->audio_seen = true;
        if (c->anum < 0 && audio_tag_plays(s.tag) && s.samples_per_sec &&
            s.scale && s.rate)
        {
            c->audio = s;
            c->anum = n;
        }
    }
    return true;
}

static bool read_hdrl(struct context *c, uint32_t pos, uint32_t end)
{
    struct reader *r = &c->r;
    uint32_t id, size, next, type;
    int n = 0;

    for (; pos < end; pos = next)
    {
        if (!chunk_at(r, pos, end, &id, &size, &next))
            return false;
        if (id == FCC('L', 'I', 'S', 'T') && size >= 4 &&
            read_at(r, pos + 8, &type, 4) && type == FCC('s', 't', 'r', 'l'))
        {
            if (!read_strl(c, pos + 12, pos + 8 + size, n++))
                return false;
        }
    }
    return true;
}

/* The top level: the RIFF AVI's hdrl, movi and idx1, then the movi of
 * each RIFF AVIX after it. A file cut short keeps what it holds: a chunk
 * running past the end ends there. */
static bool read_riffs(struct context *c)
{
    struct reader *r = &c->r;
    uint32_t pos = 0, in, next, cnext, cend, size, csize, cid, type;
    bool first = true;
    uint8_t h[12];

    while (r->size - pos >= 12)
    {
        if (!read_at(r, pos, h, 12))
            return false;
        size = le32(h + 4);
        if (le32(h) != FCC('R', 'I', 'F', 'F') ||
            le32(h + 8) != (first ? FCC('A', 'V', 'I', ' ')
                                  : FCC('A', 'V', 'I', 'X')))
        {
            if (first)
                return false;
            break;
        }
        next = size > r->size - pos - 8 ? r->size :
               MIN(pos + 8 + size + (size & 1), r->size);
        for (in = pos + 12; next - in >= 8; in = cnext)
        {
            if (!read_at(r, in, h, 12 <= next - in ? 12 : 8))
                return false;
            cid = le32(h);
            csize = le32(h + 4);
            cend = csize > next - in - 8 ? next : in + 8 + csize;
            cnext = cend == next ? next : MIN(cend + (csize & 1), next);
            if (cid == FCC('L', 'I', 'S', 'T') && cend - in >= 12)
            {
                type = le32(h + 8);
                if (type == FCC('h', 'd', 'r', 'l') && first &&
                    !read_hdrl(c, in + 12, cend))
                    return false;
                if (type == FCC('m', 'o', 'v', 'i') &&
                    c->nmovi < AVI_MAX_MOVI)
                {
                    c->movi[c->nmovi][0] = in + 8;
                    c->movi[c->nmovi][1] = cend;
                    c->nmovi++;
                }
            }
            else if (cid == FCC('i', 'd', 'x', '1') && first)
            {
                c->idx1 = in + 8;
                c->idx1_size = cend - in - 8;
            }
        }
        first = false;
        pos = next;
    }
    return c->nmovi > 0;
}

/* ---- the tables ------------------------------------------------------ */

static bool add_video(struct context *c, uint32_t pos, uint32_t size,
                      bool key)
{
    struct mp4v_demux_res *d = c->out;
    uint32_t n;

    if (!size)
    {
        /* a dropped frame: the picture before it lasts longer */
        n = c->video_count;
        if (!n)
            c->lead_ticks += c->video.scale;
        else if (n - 1 < d->stts_cap)
            d->stts[n - 1].sample_delta += c->video.scale;
        return true;
    }
    if (size > AVI_MAX_PACKET || pos > d->file_size ||
        size > d->file_size - pos)
        return false;
    n = c->video_count++;
    if (n >= AVI_MAX_VIDEO)
        return false;
    if (!n)
    {
        c->first_video = pos;
        c->first_video_size = size;
    }
    if (n < d->sample_sizes_cap)
        d->sample_sizes[n] = size;
    if (n < d->chunk_offsets_cap)
        d->chunk_offsets[n] = pos;
    if (n < d->stts_cap)
    {
        d->stts[n].sample_count = 1;
        d->stts[n].sample_delta = c->video.scale;
    }
    if (key)
    {
        if (c->keys < d->sync_samples_cap)
            d->sync_samples[c->keys] = n + 1;
        c->keys++;
    }
    return true;
}

static bool add_audio(struct context *c, uint32_t pos, uint32_t size)
{
    struct mp4v_audio_packet *p = (void *)c->prefix;
    uint32_t n;

    if (!size)
        return true;
    if (size > AVI_MAX_AUDIO_CHUNK || pos > c->out->file_size ||
        size > c->out->file_size - pos)
        return false;
    n = c->audio_count++;
    if (n >= AVI_MAX_AUDIO)
        return false;
    if (!n)
    {
        c->first_audio = pos;
        c->first_audio_size = size;
    }
    if (p)
    {
        if ((uint64_t)(n + 2) * sizeof(*p) > c->prefix_cap)
            return false;
        if (!n)
            p[0].start = 0;
        p[n].offset = pos;
        p[n + 1].offset = pos + size;
        p[n + 1].start = p[n].start + size;
    }
    return true;
}

/* A chunk of stream n's: true unless it was ours and would not go in */
static bool add_chunk(struct context *c, int n, uint32_t type, uint32_t pos,
                      uint32_t size, bool key)
{
    if (n == c->vnum && (type == FCC(0, 0, 'd', 'c') ||
                         type == FCC(0, 0, 'd', 'b')))
        return add_video(c, pos, size, key);
    if (n == c->anum && type == FCC(0, 0, 'w', 'b'))
        return add_audio(c, pos, size);
    return true;
}

/* A chunk ID's stream number ("00dc" is 0), or -1 */
static int chunk_stream(uint32_t id)
{
    int a = (id & 0xff) - '0', b = ((id >> 8) & 0xff) - '0';

    return a >= 0 && a <= 9 && b >= 0 && b <= 9 ? a * 10 + b : -1;
}

/* OpenDML: each entry of the stream's super index is an ix## chunk of
 * (offset from its base, size, bit 31 not a key) pairs */
static bool read_odml(struct context *c, const struct stream *s, int n)
{
    struct reader *r = &c->r;
    uint8_t e[16], h[32], ent[8];
    uint32_t type = n == c->vnum ? FCC(0, 0, 'd', 'c') : FCC(0, 0, 'w', 'b');

    for (uint32_t i = 0; i < s->super_count; i++)
    {
        uint32_t pos, count, base;

        if (!read_at(r, s->super_pos + 16 * i, e, 16))
            return false;
        if (le32(e + 4))                    /* past 4 GiB */
            return false;
        pos = le32(e);
        /* ix##, its size, 2 longs an entry, a chunk index, the count,
           the chunk ID, a 64-bit base */
        if (!read_at(r, pos, h, 32) || le32(h + 4) < 24 ||
            le16(h + 8) != 2 || h[10] != 0 || h[11] != 1 || le32(h + 24))
            return false;
        count = le32(h + 12);
        base = le32(h + 20);
        if (count > (le32(h + 4) - 24) / 8)
            return false;
        for (uint32_t k = 0; k < count; k++)
        {
            uint32_t off, size;

            if (!read_at(r, pos + 32 + 8 * k, ent, 8))
                return false;
            off = le32(ent);
            size = le32(ent + 4);
            if (base + off < base ||
                !add_chunk(c, n, type, base + off, size & 0x7fffffff,
                           !(size >> 31)))
                return false;
        }
        yield();
    }
    return true;
}

/* idx1: (ID, flags, offset, size), the offsets from the movi list's data
 * or, in some files, from the file's start: the first of our chunks says
 * which */
static bool read_idx1(struct context *c, bool video, bool audio)
{
    struct reader *r = &c->r;
    uint32_t count = c->idx1_size / 16, base = 0;
    bool known = false;
    uint8_t e[16];

    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t id, flags, off, size, at;
        int n;

        if (!read_at(r, c->idx1 + 16 * i, e, 16))
            return false;
        id = le32(e);
        flags = le32(e + 4);
        off = le32(e + 8);
        size = le32(e + 12);
        n = chunk_stream(id);
        if (n < 0 || (!(video && n == c->vnum) && !(audio && n == c->anum)))
            continue;
        if (!known)
        {
            base = c->movi[0][0];
            if (base + off < base || !read_at(r, base + off, &at, 4) ||
                at != id)
            {
                base = 0;
                if (!read_at(r, off, &at, 4) || at != id)
                    return false;
            }
            known = true;
        }
        if (base + off < base || base + off > UINT32_MAX - 8 ||
            !add_chunk(c, n, id & 0xffff0000u, base + off + 8, size,
                       flags & AVI_KEYFRAME))
            return false;
        if (!(i & 4095))
            yield();
    }
    return known;
}

/* No index: the chunks of each movi list, and of the rec lists in it */
static bool scan_movi(struct context *c)
{
    struct reader *r = &c->r;

    for (unsigned m = 0; m < c->nmovi; m++)
    {
        uint32_t pos = c->movi[m][0] + 4, end = c->movi[m][1];
        uint32_t id, size, next, steps = 0;

        while (pos < end && chunk_at(r, pos, end, &id, &size, &next))
        {
            int n = chunk_stream(id);

            if (id == FCC('L', 'I', 'S', 'T'))
                next = pos + 12;            /* into a rec list */
            else if (n >= 0 &&
                     !add_chunk(c, n, id & 0xffff0000u, pos + 8, size,
                                n == c->vnum && c->video_count == 0))
                return false;
            pos = next;
            if (!(++steps & 1023))
                yield();
        }
    }
    return true;
}

/* ---- the first chunks ------------------------------------------------ */

/* The start of an MPEG-4 start code with the code in [lo, hi] in p[0..n),
 * or -1 */
static int find_code(const uint8_t *p, uint32_t n, uint8_t lo, uint8_t hi)
{
    for (uint32_t i = 0; i + 3 < n; i++)
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 &&
            p[i + 3] >= lo && p[i + 3] <= hi)
            return i;
    return -1;
}

/* The codecdata: the headers before the first VOP, from strf's extra data
 * or the first frame; there must be a VOL among them */
static bool read_vol(struct context *c)
{
    struct mp4v_demux_res *d = c->out;
    uint8_t *b = d->codecdata;
    uint32_t n;
    int vop;

    n = MIN(c->video.extra_size, (uint32_t)MP4V_MAX_CODECDATA);
    if (n < 4 || !read_at(&c->r, c->video.extra_pos, b, n) ||
        find_code(b, n, 0x20, 0x2f) < 0)
    {
        n = MIN(c->first_video_size, (uint32_t)MP4V_MAX_CODECDATA);
        if (!c->video_count || !read_at(&c->r, c->first_video, b, n))
            return false;
    }
    vop = find_code(b, n, 0xb6, 0xb6);
    if (vop >= 0)
        n = vop;
    if (find_code(b, n, 0x20, 0x2f) < 0)
        return false;
    d->codecdata_len = n;
    return true;
}

/* The MPEG audio's layer and frame length from the first frame header in
 * its first chunk; by the tag if none is found */
static void read_mpeg_audio(struct context *c)
{
    struct mp4v_demux_res *d = c->out;
    uint8_t b[512];
    uint32_t n = MIN(c->first_audio_size, (uint32_t)sizeof(b));
    int layer = c->audio.tag == 0x55 ? 3 : 2;
    bool mpeg1 = c->audio.samples_per_sec >= 32000;

    if (n >= 4 && read_at(&c->r, c->first_audio, b, n))
        for (uint32_t i = 0; i + 1 < n; i++)
            if (b[i] == 0xff && (b[i + 1] & 0xe0) == 0xe0 &&
                (b[i + 1] & 0x06))
            {
                layer = 4 - ((b[i + 1] >> 1) & 3);
                mpeg1 = (b[i + 1] & 0x18) == 0x18;
                break;
            }
    d->audio_format = MAKEFOURCC('.', 'm', 'p', '0' + layer);
    d->audio_frame_samples = layer == 1 ? 384 :
                             layer == 3 && !mpeg1 ? 576 : 1152;
}

/* ---- opening --------------------------------------------------------- */

static int open_locked(const char *path, struct mp4v_demux_res *d,
                       uint32_t *sizes, uint32_t sizes_cap,
                       uint32_t *offsets, uint32_t offsets_cap,
                       struct mp4v_stsc_entry *chunks, uint32_t chunks_cap,
                       uint32_t *sync, uint32_t sync_cap,
                       struct mp4v_stts_entry *times, uint32_t times_cap,
                       uint8_t *prefix, uint32_t prefix_cap)
{
    struct context *c = &ctx;
    struct reader *r = &c->r;
    struct stream *v = &c->video, *a = &c->audio;
    uint32_t vstart, astart, base;
    bool odml_v, odml_a;
    off_t size;
    int result = -1;

    if (!path || !d || (sizes_cap && !sizes) || (offsets_cap && !offsets) ||
        (chunks_cap && !chunks) || (sync_cap && !sync) ||
        (times_cap && !times))
        return -1;
    memset(c, 0, sizeof(*c));
    memset(d, 0, sizeof(*d));
    c->out = d;
    c->vnum = c->anum = -1;
    c->prefix = prefix;
    c->prefix_cap = prefix_cap;
    d->avi = true;
    d->sample_sizes = sizes;
    d->sample_sizes_cap = sizes_cap;
    d->chunk_offsets = offsets;
    d->chunk_offsets_cap = offsets_cap;
    d->stsc = chunks;
    d->stsc_cap = chunks_cap;
    d->sync_samples = sync;
    d->sync_samples_cap = sync_cap;
    d->stts = times;
    d->stts_cap = times_cap;
    r->fd = open(path, O_RDONLY);
    if (r->fd < 0)
        return -1;
    size = ffilesize(r->fd);
    if (size <= 0 || (uint64_t)size > UINT32_MAX - 8u)
        goto done;
    d->file_size = r->size = size;

    if (!read_riffs(c))
        goto done;
    if (c->vnum < 0)
    {
        close(r->fd);
        return -1;                      /* fail_box 0: no video it plays */
    }

    /* each stream by its own OpenDML index if it has one, the rest by
     * idx1, and without either by the chunks */
    odml_v = v->super_count > 0;
    odml_a = c->anum >= 0 && a->super_count > 0;
    if (odml_v && !read_odml(c, v, c->vnum))
        goto done;
    if (odml_a && !read_odml(c, a, c->anum))
        goto done;
    if ((!odml_v || (c->anum >= 0 && !odml_a)) &&
        !(c->idx1 && read_idx1(c, !odml_v, c->anum >= 0 && !odml_a)))
    {
        if (odml_v || odml_a)
            goto done;
        c->video_count = c->audio_count = c->keys = c->lead_ticks = 0;
        if (!scan_movi(c))
            goto done;
    }
    if (!c->video_count || !read_vol(c))
        goto done;

    d->format = FOURCC_MP4V;
    d->width = v->width;
    d->height = v->height;
    d->display_width = v->width;
    d->display_height = v->height;
    d->timescale = v->rate;
    d->num_samples = d->num_stco = d->num_stts = c->video_count;
    d->num_stsc = 1;
    d->num_stss = c->keys;
    if (chunks_cap)
    {
        chunks[0].first_chunk = 1;
        chunks[0].samples_per_chunk = 1;
        chunks[0].sample_desc_index = 1;
    }

    vstart = (uint64_t)(v->start * (uint64_t)v->scale + c->lead_ticks) *
             1000 / v->rate;
    astart = vstart;
    d->audio_unsupported = c->audio_seen && c->anum < 0;
    if (c->anum >= 0 && c->audio_count)
    {
        astart = (uint64_t)a->start * a->scale * 1000 / a->rate;
        d->audio_sample_rate = a->samples_per_sec;
        if (a->tag == 0x2000)
        {
            d->audio_format = FOURCC_AC3;
            d->audio_frame_samples = 1536;
        }
        else
            read_mpeg_audio(c);
        /* a VBR stream's chunk is a frame; a CBR one's are pieces */
        if (a->sample_size)
        {
            d->audio_byte_rate = a->bytes_per_sec;
            /* a52.codec divides by the frame's size in bytes */
            if (!d->audio_byte_rate || (a->tag == 0x2000 &&
                (uint64_t)a->bytes_per_sec * 1536 / a->samples_per_sec == 0))
                d->audio_unsupported = true;
        }
        d->audio_num_samples = d->audio_num_stco = c->audio_count;
        d->audio_num_stsc = 1;
        d->audio_prefix_size = (c->audio_count + 1u) *
                               sizeof(struct mp4v_audio_packet);
        if (prefix && prefix_cap != d->audio_prefix_size)
            goto done;
        d->audio_prefix = prefix;
    }
    else if (c->anum >= 0)
        d->audio_unsupported = true;
    base = MIN(vstart, astart);
    d->start_ms = vstart - base;
    d->audio_start_ms = astart - base;
    result = 0;
done:
    if (result)
    {
        d->fail_box = MAKEFOURCC('A', 'V', 'I', ' ');
        d->fail_pos = 0;
    }
    close(r->fd);
    return result;
}

int avi_demux_open(const char *path, struct mp4v_demux_res *d,
                   uint32_t *sizes, uint32_t sizes_cap,
                   uint32_t *offsets, uint32_t offsets_cap,
                   struct mp4v_stsc_entry *chunks, uint32_t chunks_cap,
                   uint32_t *sync, uint32_t sync_cap,
                   struct mp4v_stts_entry *times, uint32_t times_cap,
                   uint8_t *prefix, uint32_t prefix_cap)
{
    int r;

    while (ctx_busy)
        yield();
    ctx_busy = true;
    r = open_locked(path, d, sizes, sizes_cap, offsets, offsets_cap,
                    chunks, chunks_cap, sync, sync_cap, times, times_cap,
                    prefix, prefix_cap);
    ctx_busy = false;
    return r;
}

/* ---- packed B-frames ------------------------------------------------- */

/* The VOPs in p[0..n), and where the second starts */
static int count_vops(const uint8_t *p, uint32_t n, uint32_t *second)
{
    int count = 0;

    for (uint32_t i = 0; i + 3 < n; i++)
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && p[i + 3] == 0xb6)
        {
            if (++count == 2)
                *second = i;
            i += 3;
        }
    return count;
}

void avi_unpack_init(struct avi_unpack *u)
{
    memset(u, 0, sizeof(*u));
    u->at = UINT32_MAX;
}

int avi_unpack(struct avi_unpack *u, uint32_t i, uint32_t *offset,
               uint32_t *size, avi_read_fn *read_fn, void *ctx_)
{
    uint32_t o = *offset, s = *size, second = 0;
    int vops = 1;

    if (u->at != UINT32_MAX && i == u->at)
    {
        *offset = u->off;
        *size = u->size;
        return 0;
    }
    if (u->at == UINT32_MAX || i != u->at + 1)
        u->held = false;
    if (s > AVI_NVOP_MAX)
    {
        const uint8_t *p = read_fn(ctx_, o, s);

        if (!p)
            return -1;
        vops = count_vops(p, s, &second);
    }
    if (vops == 1 && u->held)
    {
        /* the held B-VOP in this chunk's place; an N-VOP goes, anything
         * else is held in turn */
        *offset = u->held_off;
        *size = u->held_size;
        u->held = s > AVI_NVOP_MAX;
        u->held_off = o;
        u->held_size = s;
    }
    else if (vops >= 2)
    {
        *size = second;
        u->held = true;
        u->held_off = o + second;
        u->held_size = s - second;
    }
    u->at = i;
    u->off = *offset;
    u->size = *size;
    return 0;
}
