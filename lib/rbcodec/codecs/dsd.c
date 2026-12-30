/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 Martin Cai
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
#include "codeclib.h"
#include "dst_decoder.h"

CODEC_HEADER

#define DSF_BLOCK 4096
#define PCM_FRAMES 512
#define ISO_SECTOR 2048

#if (ARCH == ARCH_M68K) || (CONFIG_CPU == PP5020) || (CONFIG_CPU == PP5002) || defined(CPU_TCC780X)
#define IBSS_ATTR_LARGE
#else
#define IBSS_ATTR_LARGE IBSS_ATTR
#endif

static int32_t pcm[PCM_FRAMES * 2] IBSS_ATTR;  /* 4KB */
/* DSD over PCM (id3->dsd_bits): the same buffer as 16-bit stereo frames,
 * each channel's next 16 DSD bits, the earliest bit highest */
#define PACKED_FRAMES (PCM_FRAMES * 2)
static int16_t * const packed = (int16_t *)pcm;
static bool as_bits;
/* Each byte with its bits in time order, the earliest highest */
static unsigned char msb_first[256];
/* DSF: a left block then a right block. DFF and ISO: bytes interleaved
 * left, right, read or gathered into here. */
static unsigned char dsd_buf[DSF_BLOCK * 2];
static unsigned char iso_sector[ISO_SECTOR];
static unsigned char dst_frame[65536 + 8]; /* 64KB */
static unsigned char dst_output[DST_FRAME_BYTES * 2] IBSS_ATTR_LARGE; /* 9K */
static struct dst_decoder dst_state IBSS_ATTR; /* 2K */
/* For each byte, in this file's bit order: its sum, then what it adds to the
 * first and second integrators; the fourth word pads entries to 16 bytes. */
static int32_t cic_table[256][4] IBSS_ATTR; /* 4K */

/* Three integrators by 64, then three combs. The output fits in 19 bits, so
 * 32-bit registers that wrap give it exactly. dsd_arm.S reads this layout. */
struct cic_state
{
    uint32_t integrator[3];
    uint32_t delay[3];
};

static struct cic_state left_cic;
static struct cic_state right_cic;

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t le64(const unsigned char *p)
{
    return le32(p) | ((uint64_t)le32(p + 4) << 32);
}

static uint64_t be64(const unsigned char *p)
{
    uint64_t hi = ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
    uint64_t lo = ((uint32_t)p[4] << 24) | (p[5] << 16) | (p[6] << 8) | p[7];
    return (hi << 32) | lo;
}

static uint32_t be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

static void reset_filter(void)
{
    ci->memset(&left_cic, 0, sizeof(left_cic));
    ci->memset(&right_cic, 0, sizeof(right_cic));
}

static void init_cic_table(bool lsb_first)
{
    for (int value = 0; value < 256; ++value)
    {
        int sum = 0;
        int first = 0;
        int second = 0;
        for (int bit = 0; bit < 8; ++bit)
        {
            int shift = lsb_first ? bit : 7 - bit;
            int sample = (value & (1 << shift)) ? 1 : -1;
            int remaining = 8 - bit;
            sum += sample;
            first += remaining * sample;
            second += remaining * (remaining + 1) / 2 * sample;
        }
        cic_table[value][0] = sum;
        cic_table[value][1] = first;
        cic_table[value][2] = second;
        cic_table[value][3] = 0;
    }
}

static void init_msb_first(bool lsb_first)
{
    for (int value = 0; value < 256; ++value)
    {
        int out = value;
        if (lsb_first)
        {
            out = 0;
            for (int bit = 0; bit < 8; ++bit)
                if (value & (1 << bit))
                    out |= 0x80 >> bit;
        }
        msb_first[value] = out;
    }
}

/* Packed frames from one channel's bytes in each of left and right, two
 * bytes a frame, into packed */
static void pack_planar(const unsigned char *left, const unsigned char *right,
                        int frames)
{
    int16_t *out = packed;
    while (frames-- > 0)
    {
        out[0] = msb_first[left[0]] << 8 | msb_first[left[1]];
        out[1] = msb_first[right[0]] << 8 | msb_first[right[1]];
        left += 2;
        right += 2;
        out += 2;
    }
}

/* Packed frames from bytes interleaved left, right, four bytes a frame,
 * into packed from frame at */
static void pack_interleaved(const unsigned char *src, int at, int frames)
{
    int16_t *out = packed + at * 2;
    while (frames-- > 0)
    {
        out[0] = msb_first[src[0]] << 8 | msb_first[src[2]];
        out[1] = msb_first[src[1]] << 8 | msb_first[src[3]];
        src += 4;
        out += 2;
    }
}

/* count samples of one channel, each from 8 bytes taken stride apart, into
 * every second word of out. */
#ifdef CPU_ARM
void dsd_decimate(struct cic_state *state, const unsigned char *src,
                  int stride, int32_t *out, int count,
                  const int32_t (*table)[4]);
#else
static void dsd_decimate(struct cic_state *state, const unsigned char *src,
                         int stride, int32_t *out, int count,
                         const int32_t (*table)[4])
{
    uint32_t i0 = state->integrator[0];
    uint32_t i1 = state->integrator[1];
    uint32_t i2 = state->integrator[2];
    while (count-- > 0)
    {
        for (int byte = 0; byte < 8; ++byte, src += stride)
        {
            const int32_t *entry = table[*src];
            i2 += i1 * 8 + i0 * 36 + entry[2];
            i1 += i0 * 8 + entry[1];
            i0 += entry[0];
        }
        uint32_t v1 = i2 - state->delay[0];
        uint32_t v2 = v1 - state->delay[1];
        uint32_t v3 = v2 - state->delay[2];
        state->delay[0] = i2;
        state->delay[1] = v1;
        state->delay[2] = v2;
        *out = (int32_t)(v3 << 10);
        out += 2;
    }
    state->integrator[0] = i0;
    state->integrator[1] = i1;
    state->integrator[2] = i2;
}
#endif

/* frames stereo samples from interleaved bytes, 16 to a sample */
static void decimate_interleaved(const unsigned char *src, int32_t *out,
                                 int frames)
{
    dsd_decimate(&left_cic, src, 2, out, frames, cic_table);
    dsd_decimate(&right_cic, src + 1, 2, out + 1, frames, cic_table);
}

static bool read_exact(void *dst, size_t size)
{
    return ci->read_filebuf(dst, size) == size;
}

static bool valid_dsd_rate(uint32_t rate)
{
    //No validation for now...
    //dsd64 (2822400), dsd128(5644800), dsd256(11289600)...
    (void)rate;
    return true;
}

static bool parse_dsf(uint64_t *data_size, uint64_t *sample_count,
                      bool *lsb_first)
{
    unsigned char h[92];
    if (!ci->seek_buffer(0) || !read_exact(h, sizeof(h)) ||
        ci->memcmp(h, "DSD ", 4) || ci->memcmp(h + 28, "fmt ", 4) ||
        le32(h + 52) != 2 || !valid_dsd_rate(le32(h + 56)) ||
        (le32(h + 60) != 1 && le32(h + 60) != 8) ||
        le32(h + 72) != DSF_BLOCK ||
        ci->memcmp(h + 80, "data", 4))
        return false;
    uint64_t chunk_size = le64(h + 84);
    if (chunk_size < 12)
        return false;
    *data_size = chunk_size - 12;
    *sample_count = le64(h + 64);
    *lsb_first = le32(h + 60) == 1;
    return true;
}

static enum codec_status decode_dsf(void)
{
    uint64_t remaining;
    uint64_t sample_count;
    bool lsb_first;
    if (!parse_dsf(&remaining, &sample_count, &lsb_first))
        return CODEC_ERROR;

    uint64_t total = remaining;
    uint64_t total_frames = sample_count / 64;
    uint64_t frames_done = 0;

    intptr_t param = ci->id3->elapsed;
    long action = CODEC_ACTION_NULL;

    reset_filter();
    init_cic_table(lsb_first);
    init_msb_first(lsb_first);

    if (param) {
        action = CODEC_ACTION_SEEK_TIME;
        goto seek;
    } else if (ci->id3->offset) {
        /* TODO: Work out target param */
    }

    while (remaining >= DSF_BLOCK * 2 && frames_done < total_frames)
    {
        action = ci->get_command(&param);
        if (action == CODEC_ACTION_HALT)
            break;
    seek:
        if (action == CODEC_ACTION_SEEK_TIME)
        {
            uint64_t target_frame = MIN((uint64_t)param * ci->id3->frequency / 1000,
                                        total_frames);
            uint64_t block = target_frame / PCM_FRAMES;
            if (!ci->seek_buffer(92 + block * DSF_BLOCK * 2))
                return CODEC_ERROR;
            frames_done = block * PCM_FRAMES;
            remaining = total - MIN(total, block * DSF_BLOCK * 2);
            reset_filter();
            ci->seek_complete();
        }
        if (!read_exact(dsd_buf, DSF_BLOCK * 2))
            break;
        int frames = MIN((uint64_t)PCM_FRAMES, total_frames - frames_done);
        if (as_bits)
        {
            /* four packed frames to a PCM frame, two passes of packed */
            for (int at = 0; at < frames * 4; at += PACKED_FRAMES)
            {
                int n = MIN(PACKED_FRAMES, frames * 4 - at);
                pack_planar(dsd_buf + at * 2, dsd_buf + DSF_BLOCK + at * 2,
                            n);
                ci->pcmbuf_insert(packed, NULL, n);
            }
        }
        else
        {
            dsd_decimate(&left_cic, dsd_buf, 1, pcm, frames, cic_table);
            dsd_decimate(&right_cic, dsd_buf + DSF_BLOCK, 1, pcm + 1, frames,
                         cic_table);
            ci->pcmbuf_insert(pcm, NULL, frames);
        }
        frames_done += frames;
        remaining -= DSF_BLOCK * 2;
        ci->set_elapsed(frames_done * 1000 / ci->id3->frequency);
        ci->set_offset((size_t) ci->curpos);
    }
    return CODEC_OK;
}

static enum codec_status decode_dff(void)
{
    unsigned char head[16];
    unsigned char chunk[12];
    uint64_t data_size = 0;
    uint64_t total_size = 0;
    size_t data_start = 0;

    intptr_t param = ci->id3->elapsed;
    long action = CODEC_ACTION_NULL;

    if (!ci->seek_buffer(0) || !read_exact(head, sizeof(head)) ||
        ci->memcmp(head, "FRM8", 4) || ci->memcmp(head + 12, "DSD ", 4))
        return CODEC_ERROR;

    const uint32_t pcm_rate = ci->id3->frequency;
    while (read_exact(chunk, sizeof(chunk)))
    {
        uint64_t size = be64(chunk + 4);
        size_t data_start_pos = ci->curpos;
        if (size > (uint64_t)ci->filesize - data_start_pos)
            return CODEC_ERROR;
        if (!ci->memcmp(chunk, "PROP", 4) && size >= 4)
        {
            unsigned char type[4];
            if (!read_exact(type, 4) || ci->memcmp(type, "SND ", 4))
                return CODEC_ERROR;
            continue;
        }
        else if (!ci->memcmp(chunk, "DSD ", 4))
        {
            data_size = size;
            total_size = size;
            data_start = ci->curpos;
            break;
        }
        //can be used to validate dsd rate
/*        else if (!ci->memcmp(chunk, "FS  ", 4) && size >= 4)
        {
            unsigned char value[4];
            if (!read_exact(value, sizeof(value)))
                return CODEC_ERROR;
            rate = be32(value);
            continue;
        }
*/
        if (!ci->memcmp(chunk, "DST ", 4) ||
            !ci->seek_buffer(data_start_pos + size + (size & 1)))
            return CODEC_ERROR;
    }
    if (!data_size)
        return CODEC_ERROR;

    reset_filter();
    init_cic_table(false);
    init_msb_first(false);
    uint64_t frames_done = 0;

    if (param) {
        action = CODEC_ACTION_SEEK_TIME;
        goto seek;
    } else if (ci->id3->offset) {
        /* TODO: Work out target param */
    }

    while (data_size >= 16)
    {
        action  = ci->get_command(&param);
        if (action == CODEC_ACTION_HALT)
            break;
    seek:
        if (action == CODEC_ACTION_SEEK_TIME)
        {
            uint64_t frame = (uint64_t)param * pcm_rate / 1000;
            uint64_t offset = MIN(total_size, frame * 16);

            offset -= offset % 16;
            if (!ci->seek_buffer(data_start + offset))
                return CODEC_ERROR;
            data_size = total_size - offset;
            frames_done = offset / 16;
            reset_filter();
            ci->seek_complete();
        }
        size_t want = MIN((uint64_t)PCM_FRAMES * 16, data_size) & ~15u;
        size_t got = ci->read_filebuf(dsd_buf, want) & ~15u;
        if (!got)
            break;
        int frames = got / 16;
        if (as_bits)
        {
            for (int at = 0; at < frames * 4; at += PACKED_FRAMES)
            {
                int n = MIN(PACKED_FRAMES, frames * 4 - at);
                pack_interleaved(dsd_buf + at * 4, 0, n);
                ci->pcmbuf_insert(packed, NULL, n);
            }
        }
        else
        {
            decimate_interleaved(dsd_buf, pcm, frames);
            ci->pcmbuf_insert(pcm, NULL, frames);
        }
        data_size -= got;
        frames_done += frames;
        ci->set_elapsed(frames_done * 1000 / pcm_rate);
        ci->set_offset((size_t) ci->curpos);
    }
    return CODEC_OK;
}

static bool read_iso_sector(uint32_t lsn, unsigned char *sector)
{
    return ci->seek_buffer((size_t)lsn * ISO_SECTOR) &&
           read_exact(sector, ISO_SECTOR);
}

static bool find_iso_area(uint32_t *start, uint32_t *end,
                          unsigned long *duration_ms, bool *dst_encoded)
{
    if (!read_iso_sector(510, iso_sector) ||
        ci->memcmp(iso_sector, "SACDMTOC", 8))
        return false;

    uint32_t areas[2] = { be32(iso_sector + 64), be32(iso_sector + 72) };
    for (int i = 0; i < 2; ++i)
    {
        if (!areas[i] || !read_iso_sector(areas[i], iso_sector) ||
            ci->memcmp(iso_sector, "TWOCHTOC", 8) || iso_sector[32] != 2)
            continue;
        *dst_encoded = (iso_sector[21] & 0x0f) == 0;
        *start = be32(iso_sector + 72);
        *end = be32(iso_sector + 76);
        *duration_ms = (iso_sector[64] * 60ul + iso_sector[65]) * 1000ul +
                       iso_sector[66] * 1000ul / 75;
        return *start && *end >= *start && *duration_ms;
    }
    return false;
}

/* Decimates, or packs, the whole 16-byte groups of data; returns
 * the bytes used. *frames counts what waits in the buffer: PCM frames, or
 * packed frames, four to a group. */
static size_t output_dsd(const unsigned char *data, size_t size, int *frames)
{
    const int group = as_bits ? 4 : 1;
    const int most = as_bits ? PACKED_FRAMES : PCM_FRAMES;
    int left = size / 16 * group;
    while (left > 0)
    {
        int run = MIN(left, most - *frames);
        if (as_bits)
            pack_interleaved(data, *frames, run);
        else
            decimate_interleaved(data, pcm + *frames * 2, run);
        data += run * 16 / group;
        left -= run;
        *frames += run;
        if (*frames == most)
        {
            ci->pcmbuf_insert(pcm, NULL, *frames);
            *frames = 0;
        }
    }
    return size & ~(size_t)15;
}

static int output_dst_frame(size_t frame_size, int *frames)
{
    ci->memset(dst_frame + frame_size, 0, 8);
    int decoded = dst_decode(&dst_state, dst_frame, frame_size, dst_output);
    if (decoded != DST_FRAME_BYTES * 2)
        return -1;
    output_dsd(dst_output, decoded, frames);
    return 0;
}

static enum codec_status decode_iso(void)
{
    uint32_t start = 0, end = 0;
    unsigned long duration_ms = 0;
    bool dst_encoded;
    if (!find_iso_area(&start, &end, &duration_ms, &dst_encoded))
        return CODEC_ERROR;

    uint32_t lsn = start;
    size_t staged = 0; /* plain DSD bytes in dsd_buf, short of a group */
    int frames = 0;
    size_t dst_size = 0;
    bool dst_started = false;
    int dst_sectors = 0;
    reset_filter();
    init_cic_table(false);
    init_msb_first(false);
    if (!ci->seek_buffer((size_t)start * ISO_SECTOR))
        return CODEC_ERROR;

    intptr_t param = ci->id3->elapsed;
    long action = CODEC_ACTION_NULL;

    if (param) {
        action = CODEC_ACTION_SEEK_TIME;
        goto seek;
    } else if (ci->id3->offset) {
        /* TODO: Work out target param */
    }

    while (lsn <= end)
    {
        action = ci->get_command(&param);
        if (action == CODEC_ACTION_HALT)
            break;
    seek:
        if (action == CODEC_ACTION_SEEK_TIME)
        {
            uint64_t span = (uint64_t)end - start + 1;
            lsn = start + MIN(span - 1, span * (uint64_t)param / duration_ms);
            staged = 0;
            frames = 0;
            dst_size = 0;
            dst_started = false;
            dst_sectors = 0;
            reset_filter();
            if (!ci->seek_buffer((size_t)lsn * ISO_SECTOR))
                return CODEC_ERROR;
            ci->seek_complete();
        }
        if (!read_exact(iso_sector, ISO_SECTOR))
            return CODEC_ERROR;
        ++lsn;

        unsigned header = iso_sector[0];
        unsigned packet_count = (header >> 5) & 7;
        unsigned frame_count = (header >> 2) & 7;
        if (!!(header & 1) != dst_encoded)
            return CODEC_ERROR;
        size_t frame_info_size = dst_encoded ? 4 : 3;
        size_t offset = 1 + packet_count * 2 + frame_count * frame_info_size;
        if (offset > ISO_SECTOR)
            return CODEC_ERROR;
        unsigned frame_info = 0;

        for (unsigned packet = 0; packet < packet_count; ++packet)
        {
            unsigned char *info = iso_sector + 1 + packet * 2;
            bool frame_start = info[0] & 0x80;
            unsigned type = (info[0] >> 3) & 7;
            unsigned length = ((info[0] & 7) << 8) | info[1];
            if (offset + length > ISO_SECTOR)
                return CODEC_ERROR;
            if (type == 2)
            {
                if (dst_encoded)
                {
                    if (frame_start)
                    {
                        if (dst_started && dst_size &&
                            output_dst_frame(dst_size, &frames) < 0)
                            return CODEC_ERROR;
                        if (frame_info >= frame_count)
                            return CODEC_ERROR;
                        unsigned char count = iso_sector[1 + packet_count * 2 +
                                                         frame_info * 4 + 3];
                        dst_sectors = (count >> 2) & 0x1f;
                        dst_size = 0;
                        dst_started = true;
                        ++frame_info;
                    }
                    if (dst_started)
                    {
                        if (dst_size + length > 65536)
                            return CODEC_ERROR;
                        ci->memcpy(dst_frame + dst_size, iso_sector + offset, length);
                        dst_size += length;
                        if (--dst_sectors == 0)
                        {
                            if (output_dst_frame(dst_size, &frames) < 0)
                                return CODEC_ERROR;
                            dst_size = 0;
                            dst_started = false;
                        }
                    }
                    offset += length;
                    continue;
                }
                ci->memcpy(dsd_buf + staged, iso_sector + offset, length);
                staged += length;
                size_t used = output_dsd(dsd_buf, staged, &frames);
                if (used)
                {
                    ci->memcpy(dsd_buf, dsd_buf + used, staged - used);
                    staged -= used;
                }
            }
            offset += length;
        }
        ci->set_elapsed((uint64_t)(lsn - start) * duration_ms /
                        ((uint64_t)end - start + 1));
        ci->set_offset((uint64_t) ci->curpos);
    }
    if (dst_encoded && dst_started && dst_size &&
        output_dst_frame(dst_size, &frames) < 0)
        return CODEC_ERROR;
    if (frames)
        ci->pcmbuf_insert(pcm, NULL, frames);
    return CODEC_OK;
}

enum codec_status codec_main(enum codec_entry_call_reason reason)
{
    if (reason == CODEC_LOAD)
        ci->configure(DSP_SET_SAMPLE_DEPTH, 28);
    return CODEC_OK;
}

enum codec_status codec_run(void)
{
    unsigned char magic[16];
    if (codec_init())
        return CODEC_ERROR;
    codec_set_replaygain(ci->id3);
    /* Every run: the codec stays loaded across tracks, DSD to a DAC or not */
    as_bits = ci->id3->dsd_bits;
    ci->configure(DSP_SET_SAMPLE_DEPTH, as_bits ? 16 : 28);
    ci->configure(DSP_SET_FREQUENCY, ci->id3->frequency);
    ci->configure(DSP_SET_STEREO_MODE, STEREO_INTERLEAVED);
    if (!ci->seek_buffer(0) || !read_exact(magic, sizeof(magic)))
        return CODEC_ERROR;
    if (!ci->memcmp(magic, "DSD ", 4))
        return decode_dsf();
    if (!ci->memcmp(magic, "FRM8", 4))
        return decode_dff();
    return decode_iso();
}
