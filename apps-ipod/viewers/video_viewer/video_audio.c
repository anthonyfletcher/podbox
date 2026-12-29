/***************************************************************************
 * was: apps/plugins/h264_player/video_audio.c
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2025-2026 David Cormier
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
 * AAC audio service for the native S5L8702 H.264 player.
 *
 * The decoder itself remains Rockbox's normal dynamically-loaded aac.codec.
 * That is important on iPod 6G: FAAD's hot code and working state are an IRAM
 * overlay and cannot be linked into the permanent core without overflowing
 * IRAM. This file borrows the existing codec thread, supplies file-buffer
 * callbacks for the MP4, and sends decoded PCM to video_pcm. MPEG audio in
 * Matroska plays the same way through mpa.codec.
 */

#include "config.h"
#include "system.h"
#include <stddef.h>

#include "audio/codec_thread.h"
#include "codecs.h"
#include "file.h"
#include "crc32.h"
#include "kernel.h"
#include "metadata.h"
#include "mp4_demux.h"
#include "video_audio.h"
#include "video_pcm.h"
#include "video_log.h"

#include <stdint.h>
#include <string.h>

/* An ALAC frame of 4096 stereo 24-bit samples needs up to 24.6 KiB.  Each
 * refill is a seek away from the video's reads and holds them up while it
 * runs, so it is large: at 128 kbit/s a refill every 16 s */
#define AUDIO_FILE_BUFFER_SIZE (256u * 1024u)
/* The first after a start or a seek is small: the picture waits for it */
#define AUDIO_FIRST_READ       32768
/* A refill is read this much at a time, and stops between two pieces once
 * it has taken AUDIO_REFILL_US: an MP4's audio is packets of tens of bytes
 * spread through the file, and 4 KiB of them is 100 ms of reads on the 5G */
#define AUDIO_READ_PIECE       4096
#define AUDIO_REFILL_US        200000
/* Queued for this long, the codec yields to the player's thread between
 * frames */
#define AUDIO_SHARE_MS         500
#define AUDIO_PCM_FRAMES       1024
#define AUDIO_START_BUFFER_MS  1000
/* libm4a's sample_offset_t stores a uint32_t sample and file offset. Keep a
 * normal CODEC_SIZE of headroom after the complete Apple chunk map. */
#define AUDIO_CHUNK_LOOKUP_ENTRY_SIZE (2u * sizeof(uint32_t))

extern struct codec_api ci;     /* playback's, from codecs.c */
static struct codec_api video_ci;
static struct mp3entry video_id3;
static int audio_fd = -1;
static off_t audio_file_size;
/* The MPEG audio decoder reads up to 8 bytes past the data it is given */
#define AUDIO_FILE_GUARD 8
static uint8_t *audio_file_buffer;
static off_t audio_file_buffer_offset;
static size_t audio_file_buffer_length;
static int16_t *audio_pcm;
#define AUDIO_PCM_BYTES        (AUDIO_PCM_FRAMES * 2 * sizeof(int16_t))
/* Both live at the end of the codec's workspace, not in the core's RAM */
#define AUDIO_BUFFERS_SIZE     (ALIGN_UP(AUDIO_FILE_BUFFER_SIZE +                                          AUDIO_FILE_GUARD, 32) +                                 AUDIO_PCM_BYTES)
static void *audio_codec_workspace;
static size_t audio_codec_workspace_size;
static uint32_t audio_sample_rate;
static int audio_sample_depth;
static int audio_stereo_mode;
static volatile long audio_action;
static volatile uint32_t audio_seek_target_ms;
static volatile bool audio_paused;
static volatile bool audio_is_ready;
static volatile bool audio_is_playing;
static volatile bool audio_has_error;
static bool audio_initialized;
/* AAC frames decoded before a seek target, and zero frames before the
 * first decoded one, so that the audio clock matches the target. */
#define AUDIO_AAC_FRAME        1024
static uint32_t audio_aac_frame;        /* output samples per AAC frame */
/* An ALAC track: alac.codec neither trims nor drops a frame, and starts
 * at the frame its elapsed time falls in */
static bool audio_alac;
/* An AC-3 track: a52.codec passes each frame as six blocks once the frame
 * is complete, which is at the end of a packet (audio_request_buffer()
 * serves no more), and the blocks follow each other in the frame of the
 * packet at the read position. */
static bool audio_ac3;
static uint32_t audio_ac3_packet;
static uint64_t audio_ac3_sample;
static uint32_t audio_lead_trim;
static uint32_t audio_seek_goal_frames;
static uint32_t audio_discard_frames;
static uint32_t audio_padding_frames;
/* A Matroska audio track: the codec reads an MP4 header in memory in front
 * of the file, and the track may start after the movie timeline. */
static const uint8_t *audio_prefix;
static uint32_t audio_prefix_size;
static uint32_t audio_physical_size;
static uint32_t audio_start_ms;
static uint32_t audio_padding_ms;
/* A track of packets: the codec reads the packets of the table as one
 * stream, after the header in memory of an MP4 track. The PCM of each
 * MPEG audio frame (audio_frame_samples) is placed by the frame's
 * position in the decoded track. audio_next_sample is the position of
 * the next PCM sample written, audio_end_sample the end after the tail
 * trim. */
static const struct mp4v_audio_packet *audio_packets;
static const uint8_t *audio_header;
static uint32_t audio_packet_count;
static uint32_t audio_frame_samples;
static uint64_t audio_next_sample;
static uint64_t audio_end_sample;
/* Uncompressed audio, through wav.codec or aiff.codec ('sowt' or 'twos'):
 * the bytes of a frame. A FLAC track, through flac.codec, or an Opus
 * track, through opus.codec. Such a codec starts where it is told and
 * passes the PCM of the track in a row from there: audio_stream_sample
 * is the position of the next PCM it passes. */
static uint32_t audio_format;
static uint32_t audio_block_align;
static bool audio_flac;
static bool audio_in_row;
/* MPEG audio or AC-3 in pieces of one stream (an AVI's CBR audio): its
 * bytes a second. The codec finds the frames itself and passes the PCM in
 * a row; a start goes to the byte the rate gives. */
static uint32_t audio_bytes;
static uint64_t audio_stream_sample;
/* An Opus track: each packet is read in an Ogg page of its own, whose
 * header audio_page holds for packet audio_page_index. opus.codec drops
 * the pre-skip whenever it starts. */
#define AUDIO_OPUS_PREROLL     19200    /* 400 ms for its state to settle */
static bool audio_opus;
static uint32_t audio_opus_preskip;
static uint32_t audio_page_index;
static uint8_t audio_page[27 + 255];
static uint8_t audio_page_data[256];

/* The rate aac.codec outputs for an AudioSpecificConfig, found as the
 * metadata parser finds it: SBR doubles the core rate, whether it is
 * signalled or implied by a core rate of at most 24 kHz */
static uint32_t audio_aac_rate(const uint8_t *asc, uint32_t len,
                               uint32_t rate, bool *sbr)
{
    static const uint32_t rates[] =
    {
        96000, 88200, 64000, 48000, 44100, 32000,
        24000, 22050, 16000, 12000, 11025, 8000
    };
    uint8_t buf[8] = { 0 };
    uint32_t bits, index, type, core;
    bool signalled = false;

    memcpy(buf, asc, MIN(len, sizeof(buf)));
    bits = (uint32_t)buf[0] << 24 | buf[1] << 16 | buf[2] << 8 | buf[3];
    type = bits >> 27;
    index = (bits >> 23) & 15;
    if (index < ARRAYLEN(rates))
        rate = rates[index];
    core = index;
    *sbr = false;
    if (type == 5 || type == 29)
    {
        *sbr = true;
        index = (bits >> 15) & 15;
        if (index == 15)
            rate = (((uint32_t)buf[2] << 24 | buf[3] << 16 | buf[4] << 8 |
                     buf[5]) >> 7) & 0xffffff;
        else if (index < ARRAYLEN(rates))
            rate = rates[index];
        if (index == core)
            rate *= 2;
    }
    else if (len >= 4 && ((bits >> 5) & 0x7ff) == 0x2b7)
    {
        /* a backward compatible extension: SBR when its flag is set */
        type = bits & 31;
        bits = (uint32_t)buf[4] << 24 | buf[5] << 16 | buf[6] << 8 | buf[7];
        if (type == 5)
        {
            signalled = true;
            *sbr = bits >> 31;
            if (*sbr)
            {
                index = (bits >> 27) & 15;
                if (index == 15)
                    rate = (bits >> 3) & 0xffffff;
                else if (index < ARRAYLEN(rates))
                    rate = rates[index];
                if (index == core)
                    rate *= 2;
            }
        }
    }
    if (!*sbr && !signalled && rate <= 24000)
    {
        rate *= 2;
        *sbr = true;
    }
    return rate;
}

size_t video_audio_workspace_size(const struct mp4v_demux_res *demux)
{
    size_t table_size;

    if (demux == NULL || demux->audio_num_samples == 0 ||
        demux->audio_num_stco == 0 ||
        demux->audio_num_stco >
            (SIZE_MAX - CODEC_SIZE) / AUDIO_CHUNK_LOOKUP_ENTRY_SIZE)
        return 0;
    table_size = (size_t)demux->audio_num_stco *
                 AUDIO_CHUNK_LOOKUP_ENTRY_SIZE;
    return CODEC_SIZE + table_size + AUDIO_BUFFERS_SIZE;
}

static int16_t audio_clip16(int32_t value)
{
    if (value > 32767)
        return 32767;
    if (value < -32768)
        return -32768;
    return (int16_t)value;
}

static void *audio_codec_get_buffer(size_t *size)
{
    *size = audio_codec_workspace_size;
    return audio_codec_workspace;
}

/* Read from the codec's view of the file: the prefix, then the file. */
static ssize_t audio_source_read(off_t position, void *destination,
                                 size_t size)
{
    uint64_t total = (uint64_t)audio_prefix_size + audio_physical_size;
    uint64_t pos = position;
    size_t copied = 0;

    if (pos > total)
        return -1;
    size = MIN(size, total - pos);
    if (pos < audio_prefix_size)
    {
        copied = MIN(size, audio_prefix_size - pos);
        memcpy(destination, audio_prefix + pos, copied);
        pos += copied;
    }
    if (copied < size)
    {
        if (lseek(audio_fd, pos - audio_prefix_size, SEEK_SET) !=
            (off_t)(pos - audio_prefix_size))
            return -1;
        while (copied < size)
        {
            ssize_t n = read(audio_fd, (uint8_t *)destination + copied,
                                 size - copied);

            if (n < 0)
                return -1;
            if (n == 0)
                break;
            copied += n;
        }
    }
    return copied;
}

/* The MPEG audio packet that contains a position of the packet stream */
static uint32_t audio_packet_at(uint32_t position)
{
    uint32_t low = 0, high = audio_packet_count;

    while (high - low > 1)
    {
        uint32_t middle = low + (high - low) / 2;

        if (audio_packets[middle].start <= position)
            low = middle;
        else
            high = middle;
    }
    return low;
}

/* The Ogg page header in front of an Opus packet of the stream, made for
 * the packet in audio_page with the CRC of the whole page. Returns its
 * size, or 0 if the packet cannot be read. */
static uint32_t audio_opus_page(uint32_t index)
{
    const struct mp4v_audio_packet *p = &audio_packets[index];
    uint32_t total = p[1].start - p->start - 28;
    uint32_t size = total - total / 256, laces = size / 255 + 1;
    uint64_t granule = MIN((uint64_t)(index + 1) * audio_frame_samples,
                           audio_end_sample);
    uint32_t crc, done = 0;

    if (p[1].start - p->start < 28 || laces > 255)
        return 0;
    if (index == audio_page_index)
        return 27 + laces;
    /* the capture pattern, version, flags, granule position, the serial
     * number of the header pages, page number, CRC, lacing values */
    memcpy(audio_page, audio_header, 26);
    audio_page[5] = 0;
    for (unsigned i = 0; i < 8; i++)
        audio_page[6 + i] = granule >> (8 * i);
    for (unsigned i = 0; i < 4; i++)
    {
        audio_page[18 + i] = (index + 2) >> (8 * i);
        audio_page[22 + i] = 0;
    }
    audio_page[26] = laces;
    memset(audio_page + 27, 255, laces - 1);
    audio_page[26 + laces] = size % 255;
    crc = crc_32(audio_page, 27 + laces, 0);
    if (lseek(audio_fd, p->offset, SEEK_SET) != (off_t)p->offset)
        return 0;
    while (done < size)
    {
        ssize_t n = read(audio_fd, audio_page_data,
                             MIN(size - done, sizeof(audio_page_data)));

        if (n <= 0)
            return 0;
        crc = crc_32(audio_page_data, n, crc);
        done += n;
    }
    for (unsigned i = 0; i < 4; i++)
        audio_page[22 + i] = crc >> (8 * i);
    audio_page_index = index;
    return 27 + laces;
}

/* ---- Sharing the processor with the player's thread -------------------- */

/* When the audio thread last let the player's thread run: the Video log's
 * audio column is its longest stretch without doing so */
static uint32_t audio_run_since;

static void audio_rest(void)
{
    video_log_max(VIDEO_LOG_AUDIO, (USEC_TIMER - audio_run_since) / 1000);
}

static void audio_rested(void)
{
    audio_run_since = USEC_TIMER;
}

/* A sleep of the audio thread's, which lets every thread run */
static void audio_sleep(void)
{
    audio_rest();
    sleep(1);
    audio_rested();
}

/* A turn for the player's thread. The codec runs above it, where a plain
 * yield comes straight back, so this one yields at the player's priority. */
static void audio_yield(void)
{
    audio_rest();
#ifdef HAVE_PRIORITY_SCHEDULING
    int priority = thread_set_priority(thread_self(),
                                       PRIORITY_USER_INTERFACE);

    yield();
    thread_set_priority(thread_self(), priority);
#else
    yield();
#endif
    audio_rested();
}

/* Read from the codec's view of a track of packets: the header in
 * memory, if any, then the packets, of Opus each in its Ogg page */
static ssize_t audio_packets_read(off_t position, void *destination,
                                  size_t size)
{
    off_t total = audio_packets[audio_packet_count].start;
    size_t copied = 0;

    if (position < 0 || position > total)
        return -1;
    size = MIN(size, (size_t)(total - position));
    if ((uint64_t)position < audio_packets[0].start)
    {
        copied = MIN(size, audio_packets[0].start - position);
        memcpy(destination, audio_header + position, copied);
    }
    while (copied < size)
    {
        uint32_t pos = position + copied;
        uint32_t index = audio_packet_at(pos);
        const struct mp4v_audio_packet *p = &audio_packets[index];
        uint32_t page = audio_opus ? audio_opus_page(index) : 0;
        off_t offset = p->offset + (pos - p->start) - page;
        ssize_t n;

        if (audio_opus && !page)
            return -1;
        if (pos - p->start < page)
        {
            n = MIN(size - copied, page - (pos - p->start));
            memcpy((uint8_t *)destination + copied,
                       audio_page + (pos - p->start), n);
            copied += n;
            continue;
        }
        if (lseek(audio_fd, offset, SEEK_SET) != offset)
            return -1;
        n = read(audio_fd, (uint8_t *)destination + copied,
                     MIN(size - copied, p[1].start - pos));
        if (n < 0)
            return -1;
        if (n == 0)
            break;
        copied += n;
        /* each packet is a seek and a read, often without a wait the disk
         * driver would yield in: the player's thread runs between */
        audio_yield();
    }
    return copied;
}

/* Start a codec that passes the PCM in a row before the sample goal of
 * the decoded track: uncompressed audio at the goal itself, FLAC at the
 * frame of the goal, Opus 400 ms before the goal after the pre-skip */
static void audio_row_start(uint64_t goal)
{
    video_id3.elapsed = 0;
    if (audio_opus)
    {
        /* Opus the pre-skip and a pre-roll early: the decoder's state
         * then settles as when it decodes the track through */
        uint64_t early = audio_opus_preskip + AUDIO_OPUS_PREROLL;
        uint32_t frame = goal > early ?
            MIN((goal - early) / audio_frame_samples, audio_packet_count - 1) :
            0;

        audio_stream_sample = (uint64_t)frame * audio_frame_samples +
                              audio_opus_preskip;
        video_id3.offset = audio_packets[frame].start;
        return;
    }
    if (audio_bytes)
    {
        /* two frames early, as audio_packets_start(), and a few bytes
         * before the frame so the codec's search finds its header */
        uint64_t frame = goal / audio_frame_samples;
        uint64_t first = frame > 2 ? frame - 2 : 0;
        uint64_t pos = first * audio_frame_samples * audio_bytes /
                       audio_sample_rate;
        uint32_t size = audio_file_size - audio_packets[0].start;

        pos = pos > 8 ? pos - 8 : 0;
        audio_stream_sample = first * audio_frame_samples;
        video_id3.offset = audio_packets[0].start + MIN(pos, (uint64_t)size);
        return;
    }
    if (audio_flac)
    {
        uint32_t frame = MIN(goal / audio_frame_samples,
                             audio_packet_count - 1);

        audio_stream_sample = (uint64_t)frame * audio_frame_samples;
        video_id3.offset = audio_packets[frame].start;
        return;
    }
    audio_stream_sample = MIN(goal, audio_end_sample);
    video_id3.offset = audio_packets[0].start +
                       audio_stream_sample * audio_block_align;
}

/* Restart the MPEG audio codec for the sample goal of the decoded track.
 * The bit reservoir reaches up to 511 bytes back from a frame, and the
 * frame before the goal must decode in full to rebuild the overlap, so
 * start at least two frames and 1 KiB early; the PCM before the goal is
 * then discarded. */
static void audio_packets_start(uint64_t goal)
{
    uint32_t target, first;

    audio_ac3_packet = UINT32_MAX;
    audio_discard_frames = audio_padding_frames = 0;
    audio_next_sample = goal;
    if (audio_in_row)
    {
        audio_row_start(goal);
        return;
    }
    target = MIN(goal / audio_frame_samples, audio_packet_count);
    first = target;
    while (first > 0 && (target - first < 2 ||
           audio_packets[target].start - audio_packets[first].start < 1024))
        first--;
    video_id3.offset = audio_packets[first].start;
    video_id3.elapsed = (uint64_t)first * audio_frame_samples * 1000 /
                        audio_sample_rate;
}

/* The buffer refilled from position, at least 'least' bytes of it (the
 * first after a start or a seek all AUDIO_FIRST_READ), in pieces with the
 * player's thread running between. Past 'least' it stops at
 * AUDIO_REFILL_US: an MP4's audio packets are spread through the file, and
 * reading far ahead at once drains the decoded audio, which the codec then
 * makes up in one long run. */
static bool audio_refill(off_t position, size_t least)
{
    uint32_t began = USEC_TIMER;
    ssize_t count = 0;
    size_t size;

    if (position < 0 || position > audio_file_size)
        return false;
    size = AUDIO_FILE_BUFFER_SIZE;
    if (!audio_file_buffer_length)
        size = least = AUDIO_FIRST_READ;
    while ((size_t)count < size)
    {
        size_t piece = MIN(size - count, AUDIO_READ_PIECE);
        ssize_t n = audio_packets ?
            audio_packets_read(position + count, audio_file_buffer + count,
                               piece) :
            audio_source_read(position + count, audio_file_buffer + count,
                              piece);

        if (n < 0)
            return false;
        count += n;
        if ((size_t)n < piece ||
            ((size_t)count >= least && USEC_TIMER - began >= AUDIO_REFILL_US))
            break;
        audio_yield();
    }
    memset(audio_file_buffer + count, 0, AUDIO_FILE_GUARD);
    audio_file_buffer_offset = position;
    audio_file_buffer_length = (size_t)count;
    return true;
}

static size_t audio_read_filebuf(void *destination, size_t size)
{
    size_t done = 0;

    while (done < size && video_ci.curpos < audio_file_size)
    {
        size_t in_buffer;
        size_t chunk;

        if (video_ci.curpos < audio_file_buffer_offset ||
            video_ci.curpos >= audio_file_buffer_offset +
                               (off_t)audio_file_buffer_length)
        {
            if (!audio_refill(video_ci.curpos, size - done))
                break;
        }
        in_buffer = (size_t)(video_ci.curpos - audio_file_buffer_offset);
        chunk = audio_file_buffer_length - in_buffer;
        if (chunk > size - done)
            chunk = size - done;
        if (chunk == 0)
            break;
        memcpy((uint8_t *)destination + done,
               audio_file_buffer + in_buffer, chunk);
        video_ci.curpos += chunk;
        done += chunk;
    }
    return done;
}

static void *audio_request_buffer(size_t *real_size, size_t requested)
{
    size_t available;
    size_t in_buffer;
    size_t needed;
    off_t remaining;

    if (video_ci.curpos >= audio_file_size)
    {
        *real_size = 0;
        return audio_file_buffer;
    }

    remaining = audio_file_size - video_ci.curpos;
    if (audio_ac3 && !audio_bytes)
        remaining = audio_packets[audio_packet_at(video_ci.curpos) + 1].start -
                    video_ci.curpos;
    needed = requested;
    if ((off_t)needed > remaining)
        needed = (size_t)remaining;

    if (video_ci.curpos < audio_file_buffer_offset ||
        video_ci.curpos >= audio_file_buffer_offset +
                           (off_t)audio_file_buffer_length)
    {
        if (!audio_refill(video_ci.curpos, needed))
        {
            *real_size = 0;
            return audio_file_buffer;
        }
    }
    in_buffer = (size_t)(video_ci.curpos - audio_file_buffer_offset);
    available = audio_file_buffer_length - in_buffer;

    /* codec_api.request_buffer promises the requested span whenever that
     * many file bytes remain. Do not return the short tail of our 8 KiB
     * cache: FAAD treats a truncated AAC frame as a fatal decode error. */
    if (available < needed)
    {
        if (!audio_refill(video_ci.curpos, needed))
        {
            *real_size = 0;
            return audio_file_buffer;
        }
        in_buffer = 0;
        available = audio_file_buffer_length;
    }

    if (available > needed)
        available = needed;
    *real_size = available;
    return audio_file_buffer + in_buffer;
}

static void audio_advance_buffer(size_t amount)
{
    off_t remaining = audio_file_size - video_ci.curpos;

    if ((off_t)amount > remaining)
        amount = remaining > 0 ? (size_t)remaining : 0;
    video_ci.curpos += amount;
    video_id3.offset = video_ci.curpos;
}

static bool audio_seek_buffer(size_t position)
{
    if ((off_t)position > audio_file_size)
        return false;
    video_ci.curpos = position;
    video_id3.offset = position;
    return true;
}

static void audio_seek_complete(void)
{
    /* AAC's sparse seek index can return an earlier packet. Discard that
     * pre-roll instead of assigning it the requested PCM clock position.
     * elapsed is the start of that packet's frame in whole milliseconds:
     * round it up to the frame. The codec, started anew, trims the lead
     * from the first frame it decodes. */
    uint64_t first = (uint64_t)video_id3.elapsed * audio_sample_rate / 1000;
    if (first)
        first = (first + audio_aac_frame - 1) / audio_aac_frame *
                audio_aac_frame + audio_lead_trim;
    else
        first = MAX(audio_lead_trim, audio_aac_frame);
    audio_discard_frames = first < audio_seek_goal_frames ?
        audio_seek_goal_frames - first : 0;
}

static void audio_set_elapsed(unsigned long elapsed)
{
    video_id3.elapsed = elapsed;
}

static void audio_set_offset(size_t offset)
{
    video_id3.offset = offset;
}

static void audio_configure(int setting, intptr_t value)
{
    switch (setting)
    {
        case DSP_SET_FREQUENCY:
            if (value > 0)
                audio_sample_rate = (uint32_t)value;
            break;
        case DSP_SET_SAMPLE_DEPTH:
            audio_sample_depth = (int)value;
            break;
        case DSP_SET_STEREO_MODE:
            audio_stereo_mode = (int)value;
            break;
        default:
            break;
    }
}

static long audio_get_command(intptr_t *parameter)
{
    long action;

    while (audio_paused && audio_action == CODEC_ACTION_NULL)
        audio_sleep();
    yield();
    action = audio_action;
    if (action == CODEC_ACTION_SEEK_TIME)
    {
        if (parameter != NULL)
            *parameter = (intptr_t)audio_seek_target_ms;
        /* A seek is a one-shot command.  HALT deliberately remains latched
         * until codec teardown so the producer cannot resume behind us. */
        audio_action = CODEC_ACTION_NULL;
    }
    return action;
}

static bool audio_loop_track(void)
{
    return false;
}

static void audio_strip_filesize(off_t size)
{
    video_ci.filesize = size;
}

static int32_t audio_sample_value(const void *channel, int index)
{
    if (audio_sample_depth <= 16)
        return ((const int16_t *)channel)[index];

    {
        int shift = audio_sample_depth + 1 - 16;
        int32_t value = ((const int32_t *)channel)[index];
        int32_t bias = shift > 0 ? (int32_t)1 << (shift - 1) : 0;

        return shift > 0 ? (value + bias) >> shift : value;
    }
}

/* Write silence; a long silence is ready to play like decoded audio */
static void audio_write_silence(uint64_t frames)
{
    memset(audio_pcm, 0, AUDIO_PCM_BYTES);
    while (frames && audio_action != CODEC_ACTION_HALT)
    {
        while (audio_paused && audio_action != CODEC_ACTION_HALT)
            audio_sleep();
        if (audio_action == CODEC_ACTION_HALT)
            break;
        int written = video_pcm_write(audio_pcm,
                                      MIN(frames, AUDIO_PCM_FRAMES));
        frames -= written;
        if (video_pcm_buffered_samples() >=
            audio_sample_rate * AUDIO_START_BUFFER_MS / 1000)
            audio_is_ready = true;
        if (!written)
            audio_sleep();
    }
}

static void audio_pcm_insert(const void *channel1, const void *channel2,
                             int count)
{
    int consumed = 0;

    if (audio_frame_samples || audio_block_align)
    {
        /* The codec passes the PCM of the frame that ends at its read
         * position, after any samples it skipped at the start, or
         * passes them in a row. Fill a frame that did not decode
         * with silence, and drop what lies before the next sample or
         * after the end. */
        uint64_t end, last, first;

        if (audio_in_row)
            end = audio_stream_sample += count;
        else if (audio_ac3)
        {
            uint32_t packet = audio_packet_at(video_ci.curpos);

            if (packet != audio_ac3_packet)
            {
                audio_ac3_packet = packet;
                audio_ac3_sample = (uint64_t)packet * audio_frame_samples;
            }
            end = audio_ac3_sample += count;
        }
        else
            end = (uint64_t)(audio_packet_at(MAX(video_ci.curpos, 1) - 1) +
                             1) * audio_frame_samples;
        last = MIN(end, audio_end_sample);
        first = MIN(end - MIN(end, (uint64_t)count), last);

        if (last <= audio_next_sample)
            return;
        if (first > audio_next_sample)
            audio_write_silence(first - audio_next_sample);
        else
            consumed = audio_next_sample - first;
        count = last - first;
        audio_next_sample = last;
    }
    else
    {
        consumed = MIN((uint32_t)count, audio_discard_frames);
        audio_discard_frames -= consumed;
    }
    while (consumed < count && audio_action != CODEC_ACTION_HALT)
    {
        int frames;
        int written = 0;
        int i;

        while (audio_paused && audio_action != CODEC_ACTION_HALT)
            audio_sleep();
        if (audio_action == CODEC_ACTION_HALT)
            break;

        frames = count - consumed;
        if (frames > AUDIO_PCM_FRAMES)
            frames = AUDIO_PCM_FRAMES;
        for (i = 0; i < frames; i++)
        {
            int source = consumed + i;
            int32_t left;
            int32_t right;

            if (audio_stereo_mode == STEREO_INTERLEAVED)
            {
                left = audio_sample_value(channel1, source * 2);
                right = audio_sample_value(channel1, source * 2 + 1);
            }
            else
            {
                left = audio_sample_value(channel1, source);
                right = audio_stereo_mode == STEREO_MONO ? left :
                        audio_sample_value(channel2, source);
            }
            audio_pcm[i * 2] = audio_clip16(left);
            audio_pcm[i * 2 + 1] = audio_clip16(right);
        }
        while (written < frames && audio_action != CODEC_ACTION_HALT)
        {
            int amount;

            while (audio_paused && audio_action != CODEC_ACTION_HALT)
                audio_sleep();
            amount = video_pcm_write(audio_pcm + written * 2,
                                     frames - written);
            if (amount == 0)
            {
                audio_sleep();
                continue;
            }
            written += amount;
        }
        consumed += frames;
        /* Catching up after a refill, the codec decodes without a pause
         * until the buffer is full: with enough queued, the player's
         * thread runs between frames */
        if (video_pcm_buffered_samples() >=
            audio_sample_rate * AUDIO_SHARE_MS / 1000)
            audio_yield();
        if (!audio_is_ready && audio_sample_rate > 0 &&
            video_pcm_buffered_samples() >=
                audio_sample_rate * AUDIO_START_BUFFER_MS / 1000)
            audio_is_ready = true;
    }
}

/* Start from a copy of playback's api struct, which already carries
 * everything a codec needs from the kernel and string.h, and replace what
 * decides where the bytes come from and where the audio goes. The dsp is
 * cleared: a codec that reached for it would reach playback's. */
static void audio_codec_api_init(void)
{
    video_ci = ci;
    video_ci.dsp = NULL;
    video_ci.codec_get_buffer = audio_codec_get_buffer;
    video_ci.pcmbuf_insert = audio_pcm_insert;
    video_ci.set_elapsed = audio_set_elapsed;
    video_ci.read_filebuf = audio_read_filebuf;
    video_ci.request_buffer = audio_request_buffer;
    video_ci.advance_buffer = audio_advance_buffer;
    video_ci.seek_buffer = audio_seek_buffer;
    video_ci.seek_complete = audio_seek_complete;
    video_ci.set_offset = audio_set_offset;
    video_ci.configure = audio_configure;
    video_ci.get_command = audio_get_command;
    video_ci.loop_track = audio_loop_track;
    video_ci.strip_filesize = audio_strip_filesize;
}

static void audio_codec_worker(void)
{
    int status;
#ifdef HAVE_PRIORITY_SCHEDULING
    /* Match mpegplayer: core DSP/AAC yields often enough that the normal
     * codec priority can be starved by the video render loop. */
    int old_priority = thread_set_priority(thread_self(),
                                            PRIORITY_PLAYBACK - 4);
#endif
    audio_rested();

    /* Silence up to the first decoded frame after a seek near the start,
     * and before an audio track that starts after the movie timeline */
    audio_write_silence(audio_padding_frames +
        (uint64_t)audio_padding_ms * audio_sample_rate / 1000u);
    status = audio_action == CODEC_ACTION_HALT ? -1 :
        codec_load_file(audio_block_align ?
                            (audio_format == MAKEFOURCC('t', 'w', 'o', 's') ?
                             "aiff" : "wav") :
                            audio_flac ? "flac" : audio_opus ? "opus" :
                            audio_ac3 ? "a52" :
                            audio_frame_samples ? "mpa" :
                            audio_alac ? "alac" : "aac", &video_ci);
    if (status >= 0)
        status = codec_run_proc();
    /* opus.codec fails at the end of the stream */
    if (audio_opus && status < 0 && video_ci.curpos >= audio_file_size)
        status = 0;
    codec_close();
#ifdef HAVE_PRIORITY_SCHEDULING
    thread_set_priority(thread_self(), old_priority);
#endif
    if (status < 0 && audio_action != CODEC_ACTION_HALT)
        audio_has_error = true;
    /* Let the queued samples play out, then end the mixer stream. */
    if (status >= 0 && audio_action != CODEC_ACTION_HALT)
        video_pcm_end();
    audio_is_ready = true;
    audio_is_playing = false;
}

int video_audio_init(const char *filepath,
                     const struct mp4v_demux_res *demux,
                     void *codec_workspace, size_t workspace_size,
                     void *pcm_buffer, size_t pcm_buffer_size)
{
    size_t required_workspace = video_audio_workspace_size(demux);

    if (audio_initialized || filepath == NULL || demux == NULL ||
        codec_workspace == NULL || pcm_buffer == NULL ||
        required_workspace == 0 ||
        workspace_size < required_workspace ||
        (demux->audio_format != MAKEFOURCC('m', 'p', '4', 'a') &&
         !demux->audio_frame_samples && !demux->audio_table) ||
        demux->audio_sample_rate == 0 || demux->audio_num_samples == 0)
        return -1;

    audio_fd = open(filepath, O_RDONLY);
    if (audio_fd < 0)
        return -1;
    audio_file_size = ffilesize(audio_fd);
    if (audio_file_size <= 0 ||
        (uint64_t)audio_file_size > UINT32_MAX - demux->audio_prefix_size ||
        (demux->audio_prefix_size && demux->audio_prefix == NULL) ||
        ((demux->audio_frame_samples || demux->audio_table) &&
         demux->audio_prefix_size != (demux->audio_num_samples + 1ull) *
                                     sizeof(struct mp4v_audio_packet) +
                                     demux->audio_header_size))
    {
        close(audio_fd);
        audio_fd = -1;
        return -1;
    }
    audio_physical_size = audio_file_size;
    audio_prefix = demux->audio_prefix;
    audio_prefix_size = demux->audio_prefix_size;
    audio_file_size += audio_prefix_size;
    audio_start_ms = demux->audio_start_ms;
    audio_packets = NULL;
    audio_frame_samples = 0;
    audio_ac3 = false;
    audio_format = demux->audio_format;
    audio_block_align = demux->audio_block_align;
    audio_flac = demux->audio_format == MAKEFOURCC('f', 'L', 'a', 'C');
    audio_opus = demux->audio_format == MAKEFOURCC('O', 'p', 'u', 's');
    audio_bytes = demux->audio_frame_samples ? demux->audio_byte_rate : 0;
    audio_in_row = audio_block_align || audio_flac || audio_opus ||
                   audio_bytes;
    audio_page_index = UINT32_MAX;
    if (demux->audio_frame_samples || demux->audio_table)
    {
        /* The codec reads the packets in the table, not the file */
        audio_packets = (const void *)audio_prefix;
        audio_packet_count = demux->audio_num_samples;
        audio_frame_samples = demux->audio_frame_samples;
        audio_header = audio_prefix + audio_prefix_size -
                       demux->audio_header_size;
        audio_prefix_size = 0;
        audio_file_size = audio_packets[audio_packet_count].start;
    }

    audio_codec_workspace_size = ALIGN_DOWN(workspace_size -
                                            AUDIO_BUFFERS_SIZE, 32);
    audio_codec_workspace = codec_workspace;
    audio_file_buffer = (uint8_t *)codec_workspace +
                        audio_codec_workspace_size;
    audio_pcm = (int16_t *)(audio_file_buffer +
                            ALIGN_UP(AUDIO_FILE_BUFFER_SIZE +
                                     AUDIO_FILE_GUARD, 32));
    audio_file_buffer_offset = 0;
    audio_file_buffer_length = 0;
    audio_sample_rate = demux->audio_sample_rate;
    audio_sample_depth = 29;
    audio_stereo_mode = STEREO_NONINTERLEAVED;
    audio_action = CODEC_ACTION_NULL;
    audio_seek_target_ms = 0;
    audio_paused = false;
    audio_is_ready = false;
    audio_is_playing = false;
    audio_has_error = false;

    memset(&video_id3, 0, sizeof(video_id3));
    video_id3.codectype = AFMT_MP4_AAC;
    video_id3.frequency = demux->audio_sample_rate;
    video_id3.lead_trim = demux->audio_lead_trim;
    video_id3.tail_trim = demux->audio_tail_trim;
    audio_lead_trim = demux->audio_lead_trim;
    audio_aac_frame = AUDIO_AAC_FRAME;
    audio_alac = demux->audio_format == MAKEFOURCC('a', 'l', 'a', 'c');
    if (audio_alac)
    {
        /* frames of the configuration's length, whole: the service
         * discards the lead itself */
        const uint8_t *c = demux->audio_codecdata + 12;

        video_id3.codectype = AFMT_MP4_ALAC;
        video_id3.lead_trim = 0;
        audio_aac_frame = (uint32_t)c[0] << 24 | c[1] << 16 | c[2] << 8 |
                          c[3];
        audio_discard_frames = audio_lead_trim;
    }
    else if (!audio_frame_samples && !audio_block_align)
    {
        /* With SBR the decoder outputs two samples for each one of the
         * track's rate and of its 1024-sample frames, and the lead trim
         * is in output samples */
        bool sbr;
        uint32_t rate = audio_aac_rate(demux->audio_codecdata,
                                       demux->audio_codecdata_len,
                                       demux->audio_sample_rate, &sbr);

        if (sbr)
        {
            video_id3.codectype = AFMT_MP4_AAC_HE;
            video_id3.needs_upsampling_correction = true;
            audio_aac_frame = 2 * AUDIO_AAC_FRAME;
        }
        audio_lead_trim = (uint64_t)audio_lead_trim * rate /
                          demux->audio_sample_rate;
        video_id3.lead_trim = audio_lead_trim;
        video_id3.frequency = audio_sample_rate = rate;
    }
    audio_seek_goal_frames = 0;
    if (!audio_alac)
        audio_discard_frames = 0;
    /* The AAC decoder drops its first frame, which a lead trim of a
     * frame covers; without it the timeline keeps that interval. */
    audio_padding_frames = !audio_alac && audio_aac_frame > audio_lead_trim ?
        audio_aac_frame - audio_lead_trim : 0;
    audio_padding_ms = audio_start_ms;
    if (audio_block_align)
    {
        /* frames from the lead on, all through the codec */
        video_id3.codectype = audio_format == MAKEFOURCC('t', 'w', 'o', 's') ?
                              AFMT_AIFF : AFMT_PCM_WAV;
        video_id3.filesize = audio_file_size;
        video_id3.lead_trim = 0;
        video_id3.tail_trim = 0;
        audio_end_sample = (audio_file_size - audio_packets[0].start) /
                           audio_block_align;
        audio_packets_start(audio_lead_trim);
    }
    else if (audio_flac || audio_opus)
    {
        /* frames of one length, the last one maybe shorter. The track
         * starts after the pre-skip of Opus at the earliest. */
        video_id3.codectype = audio_opus ? AFMT_OPUS : AFMT_FLAC;
        audio_opus_preskip = audio_opus ? demux->audio_codecdata[2] << 8 |
                                          demux->audio_codecdata[3] : 0;
        audio_lead_trim = MAX(audio_lead_trim, audio_opus_preskip);
        video_id3.filesize = audio_file_size;
        video_id3.lead_trim = 0;
        video_id3.tail_trim = 0;
        audio_end_sample = (uint64_t)audio_packet_count *
                           audio_frame_samples - demux->audio_tail_trim;
        audio_packets_start(audio_lead_trim);
    }
    else if (audio_frame_samples)
    {
        /* '.mp1' to '.mp3'. The codec would trim the tail from the start
         * of the last PCM it passes: audio_end_sample trims it instead. */
        audio_ac3 = demux->audio_format == MAKEFOURCC('a', 'c', '-', '3');
        video_id3.layer = (demux->audio_format & 0xff) - '1';
        video_id3.codectype = AFMT_MPA_L1 + video_id3.layer;
        if (audio_ac3)
        {
            /* a52.codec counts the start position in frames of this
             * size; the frames are placed by packet instead */
            video_id3.codectype = AFMT_A52;
            video_id3.layer = 0;
            video_id3.bytesperframe = audio_bytes ?
                (uint64_t)audio_bytes * audio_frame_samples /
                audio_sample_rate :
                audio_packets[1].start - audio_packets[0].start;
        }
        video_id3.filesize = audio_file_size;
        /* The codec would skip the lead from the frames it decodes first,
         * the placement already drops what lies before it */
        video_id3.lead_trim = 0;
        video_id3.tail_trim = 0;
        if (audio_bytes)
            audio_end_sample = (uint64_t)(audio_file_size -
                                          audio_packets[0].start) *
                               audio_sample_rate / audio_bytes;
        else
            audio_end_sample = (uint64_t)audio_packet_count *
                               audio_frame_samples - demux->audio_tail_trim;
        audio_packets_start(audio_lead_trim);
    }

    audio_codec_api_init();
    video_ci.filesize = audio_file_size;
    video_ci.curpos = 0;
    video_ci.id3 = &video_id3;
    video_ci.audio_hid = -1;
    /* a rate the hardware lacks would play at another, and the pictures
     * follow the sound: the video plays without it */
    if (!mp4v_audio_rate_plays(audio_sample_rate) ||
        !video_pcm_init(audio_sample_rate, pcm_buffer, pcm_buffer_size))
    {
        close(audio_fd);
        audio_fd = -1;
        audio_codec_workspace = NULL;
        audio_codec_workspace_size = 0;
        return -1;
    }
    audio_initialized = true;
    return 0;
}

void video_audio_play(void)
{
    if (!audio_initialized || audio_is_playing)
        return;
    audio_action = CODEC_ACTION_NULL;
    audio_paused = false;
    audio_is_playing = true;
    codec_thread_do_callback(audio_codec_worker, NULL);
}

void video_audio_pause(void)
{
    audio_paused = true;
}

void video_audio_resume(void)
{
    audio_paused = false;
}

void video_audio_seek(uint32_t target_ms)
{
    bool was_paused = audio_paused;
    uint32_t first = MAX(audio_aac_frame, audio_lead_trim);

    if (!audio_initialized)
        return;

    /* Join the producer before flushing: it may be blocked inserting an
     * old AAC frame into the full ring. This also restarts audio that has
     * reached its end. */
    audio_action = CODEC_ACTION_HALT;
    audio_paused = false;
    codec_thread_do_callback(NULL, NULL);
    audio_is_playing = false;
    audio_is_ready = false;
    audio_has_error = false;
    audio_file_buffer_length = 0;
    video_ci.curpos = 0;
    video_id3.offset = 0;
    /* The track's own time; silence before its start */
    audio_seek_goal_frames = (uint64_t)(target_ms > audio_start_ms ?
                                        target_ms - audio_start_ms : 0) *
                             audio_sample_rate / 1000 + audio_lead_trim;
    audio_padding_ms = target_ms < audio_start_ms ?
                       audio_start_ms - target_ms : 0;
    /* Start at least one AAC frame early to rebuild the overlap state. */
    video_id3.elapsed = audio_seek_goal_frames > audio_aac_frame ?
        (uint64_t)(audio_seek_goal_frames - audio_aac_frame) * 1000 /
        audio_sample_rate : 0;
    audio_discard_frames = !video_id3.elapsed &&
        audio_seek_goal_frames > first ? audio_seek_goal_frames - first : 0;
    audio_padding_frames = !video_id3.elapsed &&
        first > audio_seek_goal_frames ? first - audio_seek_goal_frames : 0;
    if (audio_frame_samples || audio_block_align)
        audio_packets_start(audio_seek_goal_frames);
    if (audio_alac)
    {
        /* an elapsed time within the goal's frame, and the samples of
         * the frame before the goal */
        uint64_t frame = audio_seek_goal_frames / audio_aac_frame;

        video_id3.elapsed = (frame * audio_aac_frame * 1000 +
                             audio_sample_rate - 1) / audio_sample_rate;
        audio_discard_frames = audio_seek_goal_frames -
                               frame * audio_aac_frame;
        audio_padding_frames = 0;
    }
    video_pcm_flush(target_ms, audio_sample_rate);
    video_audio_play();
    audio_paused = was_paused;
}

void video_audio_stop(void)
{
    if (!audio_initialized)
        return;

    audio_action = CODEC_ACTION_HALT;
    audio_paused = false;
    codec_thread_do_callback(NULL, NULL);
    video_pcm_stop();
    if (audio_fd >= 0)
    {
        close(audio_fd);
        audio_fd = -1;
    }
    audio_codec_workspace = NULL;
    audio_codec_workspace_size = 0;
    audio_initialized = false;
    audio_is_playing = false;
}

bool video_audio_ready(void)
{
    return audio_is_ready || audio_has_error;
}

bool video_audio_is_active(void)
{
    return audio_is_playing;
}

bool video_audio_failed(void)
{
    return audio_has_error;
}
