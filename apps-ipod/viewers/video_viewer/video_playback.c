/***************************************************************************
 * was: apps/plugins/h264_player/video_playback.c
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
 * The video player: an MP4 or Matroska file's tables, its sound
 * (video_audio.c), the controls, the bar and the resume point, and the
 * 6G's loop, which decodes each sample on the S5L8702's H.264 decoder and
 * shows it when the audio clock gets there. The 5G's loop is
 * video_play_bcm.c, #included at the end. What plays is decided once, for
 * both, by video_format.c.
 *
 * Copyright (C) 2025-2026 David Cormier
 */

#include "config.h"
#include "backlight.h"
#include "button.h"
#include "crc32.h"
#include "dir.h"
#include "file.h"
#include "kernel.h"
#include "lang.h"
#include "lcd.h"
#include "widgets/menu.h"
#include "misc.h"
#include "mp4_demux.h"
#include "audio/pcmbuf.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "rbpaths.h"
#include "settings.h"
#include "sound.h"
#include "splash.h"
#include "system.h"
#include "video_audio.h"
#include "video_pcm.h"
#include "video_playback.h"
#include "video_viewer.h"
#include "video_frame.h"
#include "video_codecs.h"
#ifdef HAVE_VIDEO_DECODER
#include "video_sw.h"
#endif
#ifdef HAVE_HW_VIDEO_DISPLAY
#include "hw_video_display.h"
static const struct hw_video_display_api *const hw_video_display =
    &target_hw_video_display_api;
#ifdef IPOD_6G
#include "clcd-6g.h"
#endif
#ifdef HAVE_COMPOSITE_VIDEO_OUT
#include "videoout.h"
#endif
#endif
#include "mkv_demux.h"
#include "avi_demux.h"
#include "video_format.h"
#include "video_log.h"
#include "video_osd.h"
#include "files/video_marks.h"
#include "idle_sleep.h"
#include "powermgmt.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* the simulator has no cache line */
#ifndef CACHEALIGN_SIZE
#define CACHEALIGN_SIZE 32
#endif

/* Samples decoded ahead of the picture output (B-frame reordering) */
#define VIDEO_PTS_RING           32
#ifdef IPOD_NANO4G
/* Presentation dropping handles high-rate input; decoding is not bounded
 * by a frame rate. */
#define VIDEO_MAX_FPS            240
#else
#define VIDEO_MAX_FPS            30
#endif
#define VIDEO_MAX_SAMPLES        400000u
#define VIDEO_MAX_AUDIO_SAMPLES  600000u
#define VIDEO_READ_BUFFER        (512u * 1024u)
/* Read in front of the packets in pieces of this size while waiting */
#define VIDEO_READ_AHEAD_STEP    (16u * 1024u)
#define VIDEO_OUTPUT_BUFFER      (LCD_WIDTH * LCD_HEIGHT * 3u / 2u)
#define VIDEO_PCM_BUFFER         (256u * 1024u)
#define VIDEO_OSD_SHOW_TICKS     (HZ * 4)
#define VIDEO_RESUME_MAGIC       0x48323634u
#define VIDEO_RESUME_DIR         ROCKBOX_DIR "/video"
#define VIDEO_RESUME_FILE        VIDEO_RESUME_DIR "/resume-%08lx.dat"

/* Video is drawn in landscape orientation. Like mpegplayer, treat a
 * portrait display as a landscape screen; lcd_blit_yuv() turns it. */
#if LCD_WIDTH >= LCD_HEIGHT
#define SCREEN_W                 LCD_WIDTH
#define SCREEN_H                 LCD_HEIGHT
#else
#define SCREEN_W                 LCD_HEIGHT
#define SCREEN_H                 LCD_WIDTH
#endif

enum video_input_action
{
    VIDEO_INPUT_NONE = 0,
    VIDEO_INPUT_EXIT,
    VIDEO_INPUT_USB,
    VIDEO_INPUT_SEEK_BACK,
    VIDEO_INPUT_SEEK_FORWARD,
};

struct video_resume_record
{
    uint32_t magic;
    uint32_t path_crc;
    int32_t frame;
    int32_t total_frames;
};

struct video_pool
{
    uint8_t *cursor;
    uint8_t *end;
};

struct video_timing
{
    uint32_t run;
    uint32_t in_run;
    uint64_t ticks;
};

/* Read ahead into the existing packet allocation. The decoder copies inputs
 * to its aligned, guarded DMA staging area before this cache can be reused.
 * The buffer holds the file from offset, count bytes; used is the end of the
 * last packet returned. */
struct video_read_cache
{
    uint8_t *buffer;
    uint32_t capacity, file_size, offset, count, used;
};

#ifdef HAVE_VIDEO_DECODER
/* The display shape of pictures with non-square samples, or 0 */
static int video_aspect_w, video_aspect_h;
#endif

static const uint8_t *video_read_packet(struct video_read_cache *cache,
                                       int fd, uint32_t offset, uint32_t size)
{
    if (!cache || !cache->buffer || !size || size > cache->capacity || offset > cache->file_size ||
        size > cache->file_size - offset)
        return NULL;
    if (offset >= cache->offset && offset - cache->offset <= cache->count &&
        size <= cache->count - (offset - cache->offset))
    {
        cache->used = MAX(cache->used, offset - cache->offset + size);
        return cache->buffer + offset - cache->offset;
    }
    uint32_t count = MAX(size, 64u * 1024u);
    count = MIN(count, cache->capacity);
    count = MIN(count, cache->file_size - offset);
    /* The part of the packet already read moves to the front; the file is
     * read on from where the cache ends. */
    uint32_t keep = 0;
    if (cache->count && offset >= cache->offset &&
        offset - cache->offset <= cache->count)
    {
        keep = cache->count - (offset - cache->offset);
        memmove(cache->buffer, cache->buffer + (offset - cache->offset), keep);
    }
    else if ((!cache->count || offset != cache->offset + cache->count) &&
             lseek(fd, offset, SEEK_SET) < 0)
        return NULL;
    cache->offset = offset;
    cache->count = keep;
    cache->used = 0;
    while (cache->count < count)
    {
        ssize_t got = read(fd, cache->buffer + cache->count, count - cache->count);
        if (got <= 0) { cache->count = 0; return NULL; }
        cache->count += got;
    }
    cache->used = size;
    return cache->buffer;
}

#ifdef HAVE_VIDEO_DECODER
/* Where avi_unpack() reads a chunk: the player's own cache */
struct video_unpack_src
{
    struct video_read_cache *cache;
    int fd;
};

static const uint8_t *video_unpack_read(void *ctx, uint32_t offset,
                                        uint32_t size)
{
    struct video_unpack_src *s = ctx;

    return video_read_packet(s->cache, s->fd, offset, size);
}
#endif

/* While the player waits, read up to step bytes more in front of the last
 * packet when less than half the buffer is left unread. Packets returned
 * before are no longer valid. Returns the bytes read. */
#ifdef HAVE_VIDEO_DECODER
static uint32_t video_read_ahead(struct video_read_cache *cache, int fd,
                                 uint32_t step)
{
    if (!cache || !cache->buffer || !cache->count || fd < 0)
        return 0;
    uint32_t end = cache->offset + cache->count;
    uint32_t unread = cache->count - cache->used;
    if (end >= cache->file_size || unread >= cache->capacity / 2)
        return 0;
    if (cache->capacity - cache->count < step)
    {
        memmove(cache->buffer, cache->buffer + cache->used, unread);
        cache->offset += cache->used;
        cache->count = unread;
        cache->used = 0;
    }
    step = MIN(step, cache->capacity - cache->count);
    step = MIN(step, cache->file_size - end);
    ssize_t got = read(fd, cache->buffer + cache->count, step);
    if (got <= 0)
    {
        cache->count = 0;       /* the next packet seeks */
        return 0;
    }
    cache->count += got;
    return got;
}

/* Drop presentation only: reference pictures must still reach the decoder.
 * Keep the first/last picture and refresh at least every quarter second when
 * decoding itself cannot keep up. Timestamps are relative to the media. */
static bool video_schedule_drop(uint32_t end_ms, uint32_t clock_ms,
                                uint32_t last_present_ms,
                                bool have_frame, bool last_frame)
{
    return have_frame && !last_frame && clock_ms >= end_ms &&
           clock_ms >= last_present_ms && clock_ms - last_present_ms < 250;
}
#endif

/* The audio starts once a second of it is buffered: the first picture
 * waits for that (two seconds at most), so the picture does not stand
 * still on screen while the sound gets going */
static void video_wait_audio(bool have_audio)
{
    long end = current_tick + 2 * HZ;

    while (have_audio && !video_audio_ready() && !video_audio_failed() &&
           TIME_BEFORE(current_tick, end))
        sleep(1);
    if (have_audio && video_audio_ready())
        video_log_audio_ready();
}

static void *video_pool_take(struct video_pool *pool, size_t size,
                             size_t alignment)
{
    uintptr_t current;
    uintptr_t aligned;

    if (pool == NULL || alignment == 0)
        return NULL;
    current = (uintptr_t)pool->cursor;
    aligned = (current + alignment - 1) & ~(uintptr_t)(alignment - 1);
    if (aligned < current || aligned > (uintptr_t)pool->end ||
        size > (size_t)(pool->end - (uint8_t *)aligned))
        return NULL;
    pool->cursor = (uint8_t *)aligned + size;
    return (void *)aligned;
}

static bool video_tables_sane(const struct mp4v_demux_res *demux)
{
    uint64_t timed_samples = 0, ticks = 0;
    uint32_t i;
    bool video_sane =
        demux->num_samples > 0 &&
        demux->num_samples <= VIDEO_MAX_SAMPLES &&
        demux->num_stco > 0 &&
        demux->num_stco <= demux->num_samples &&
        demux->num_stsc > 0 &&
        demux->num_stsc <= demux->num_stco &&
        demux->num_stts > 0 &&
        demux->num_stss <= demux->num_samples &&
        demux->timescale > 0;
    bool audio_sane =
        (demux->audio_num_samples == 0 &&
         demux->audio_num_stco == 0 && demux->audio_num_stsc == 0) ||
        (demux->audio_num_samples > 0 &&
         demux->audio_num_samples <= VIDEO_MAX_AUDIO_SAMPLES &&
         demux->audio_num_stco > 0 &&
         demux->audio_num_stco <= demux->audio_num_samples &&
         demux->audio_num_stsc > 0 &&
         demux->audio_num_stsc <= demux->audio_num_stco);

    if (!video_sane || !audio_sane)
        return false;
    /* The first, probing pass reads no stts entries */
    if (demux->stts == NULL)
        return true;
    for (i = 0; i < demux->num_stts; i++)
    {
        /* Matroska pictures may share a timestamp */
        if (demux->stts[i].sample_count == 0 ||
            (!demux->matroska && demux->stts[i].sample_delta == 0))
            return false;
        timed_samples += demux->stts[i].sample_count;
        if (timed_samples > demux->num_samples)
            return false;
        ticks += (uint64_t)demux->stts[i].sample_count *
                 demux->stts[i].sample_delta;
    }
    /* Variable frame rate files have single frames faster than the limit;
     * only the average rate must stay within it */
    return timed_samples == demux->num_samples &&
           ticks * VIDEO_MAX_FPS >= (uint64_t)demux->timescale *
                                    demux->num_samples;
}

/* Validate the actual video mapping after the second, full table pass.  The
 * old independent stco/stsc caps rejected long files authored by iTunes,
 * whose normal layout is one video sample per chunk and may therefore have
 * hundreds of thousands of chunks.  The MP4 relationships themselves give
 * tighter bounds: every chunk contains samples and every stsc run starts at
 * a real chunk. */
static bool video_stsc_sane(const struct mp4v_demux_res *demux)
{
    uint64_t mapped_samples = 0;
    uint32_t i;

    if (demux->stsc == NULL || demux->num_stsc == 0 ||
        demux->stsc_cap < demux->num_stsc ||
        demux->sample_sizes == NULL ||
        demux->sample_sizes_cap < demux->num_samples ||
        demux->chunk_offsets == NULL ||
        demux->chunk_offsets_cap < demux->num_stco ||
        (demux->num_stss > 0 &&
         (demux->sync_samples == NULL ||
          demux->sync_samples_cap < demux->num_stss)))
        return false;
    for (i = 0; i < demux->num_stsc; i++)
    {
        const struct mp4v_stsc_entry *entry = &demux->stsc[i];
        uint32_t next_chunk = i + 1 < demux->num_stsc ?
            demux->stsc[i + 1].first_chunk : demux->num_stco + 1;

        if ((i == 0 && entry->first_chunk != 1) ||
            entry->first_chunk == 0 || entry->first_chunk > demux->num_stco ||
            next_chunk <= entry->first_chunk ||
            next_chunk > demux->num_stco + 1 ||
            entry->samples_per_chunk == 0 || entry->sample_desc_index == 0)
            return false;
        mapped_samples +=
            (uint64_t)(next_chunk - entry->first_chunk) *
            entry->samples_per_chunk;
        if (mapped_samples > demux->num_samples)
            return false;
    }
    if (mapped_samples != demux->num_samples)
        return false;
    for (i = 0; i < demux->num_stss; i++)
    {
        if (demux->sync_samples[i] == 0 ||
            demux->sync_samples[i] > demux->num_samples ||
            (i > 0 && demux->sync_samples[i] <=
                      demux->sync_samples[i - 1]))
            return false;
    }
    return true;
}

static uint32_t video_pts_ms(const struct mp4v_demux_res *demux,
                             const struct video_timing *timing)
{
    if (demux->timescale == 0)
        return 0;
    return demux->start_ms +
           (uint32_t)(timing->ticks * 1000u / demux->timescale);
}

static void video_timing_advance(const struct mp4v_demux_res *demux,
                                 struct video_timing *timing)
{
    const struct mp4v_stts_entry *entry;

    if (timing->run >= demux->num_stts)
        return;
    entry = &demux->stts[timing->run];
    timing->ticks += entry->sample_delta;
    timing->in_run++;
    if (timing->in_run >= entry->sample_count)
    {
        timing->run++;
        timing->in_run = 0;
    }
}

static uint32_t video_duration_ms(const struct mp4v_demux_res *demux)
{
    uint64_t ticks = 0;
    uint32_t i;

    if (demux->timescale == 0)
        return 0;
    for (i = 0; i < demux->num_stts; i++)
        ticks += (uint64_t)demux->stts[i].sample_count *
                 demux->stts[i].sample_delta;
    return demux->start_ms + (uint32_t)(ticks * 1000u / demux->timescale);
}

static void video_timing_for_sample(const struct mp4v_demux_res *demux,
                                    uint32_t sample,
                                    struct video_timing *timing)
{
    uint32_t remaining = sample;

    memset(timing, 0, sizeof(*timing));
    while (timing->run < demux->num_stts)
    {
        const struct mp4v_stts_entry *entry =
            &demux->stts[timing->run];

        if (remaining < entry->sample_count)
        {
            timing->in_run = remaining;
            timing->ticks += (uint64_t)remaining * entry->sample_delta;
            return;
        }
        timing->ticks += (uint64_t)entry->sample_count *
                         entry->sample_delta;
        remaining -= entry->sample_count;
        timing->run++;
    }
}

static uint32_t video_sample_for_ms(const struct mp4v_demux_res *demux,
                                    uint32_t target_ms,
                                    struct video_timing *timing)
{
    uint64_t target_ticks;
    uint64_t ticks = 0;
    uint32_t sample = 0;
    uint32_t run;

    if (demux->timescale == 0)
    {
        memset(timing, 0, sizeof(*timing));
        return 0;
    }
    target_ticks = (uint64_t)(target_ms > demux->start_ms ?
                              target_ms - demux->start_ms : 0) *
                   demux->timescale / 1000u;
    for (run = 0; run < demux->num_stts; run++)
    {
        const struct mp4v_stts_entry *entry = &demux->stts[run];
        uint64_t run_ticks = (uint64_t)entry->sample_count *
                             entry->sample_delta;

        if (target_ticks < ticks + run_ticks)
        {
            uint32_t in_run = entry->sample_delta == 0 ? 0 :
                (uint32_t)((target_ticks - ticks) / entry->sample_delta);

            if (in_run >= entry->sample_count)
                in_run = entry->sample_count - 1;
            sample += in_run;
            break;
        }
        ticks += run_ticks;
        sample += entry->sample_count;
    }
    if (sample >= demux->num_samples)
        sample = demux->num_samples - 1;
    while (sample > 0 && !mp4v_is_keyframe(demux, sample))
        sample--;
    video_timing_for_sample(demux, sample, timing);
    return sample;
}

static void video_resume_filename(const char *path, char *filename,
                                  size_t size, uint32_t *crc_out)
{
    uint32_t crc = crc_32(path, strlen(path), 0xffffffff);

    snprintf(filename, size, VIDEO_RESUME_FILE, (unsigned long)crc);
    if (crc_out != NULL)
        *crc_out = crc;
}

static uint32_t video_resume_load(const char *path, uint32_t total_samples)
{
    struct video_resume_record record;
    char filename[MAX_PATH];
    uint32_t crc;
    int fd;

    video_resume_filename(path, filename, sizeof(filename), &crc);
    fd = open(filename, O_RDONLY);
    if (fd < 0)
        return 0;
    if (read(fd, &record, sizeof(record)) != sizeof(record))
    {
        close(fd);
        return 0;
    }
    close(fd);
    if (record.magic != VIDEO_RESUME_MAGIC || record.path_crc != crc ||
        record.total_frames != (int32_t)total_samples || record.frame <= 0 ||
        record.frame >= (int32_t)(total_samples * 95u / 100u))
        return 0;
    return (uint32_t)record.frame;
}

static void video_resume_save(const char *path, uint32_t sample,
                              uint32_t total_samples)
{
    struct video_resume_record record;
    char filename[MAX_PATH];
    uint32_t crc;
    int fd;

    video_resume_filename(path, filename, sizeof(filename), &crc);
    if (sample == 0 || sample >= total_samples * 95u / 100u)
    {
        remove(filename);
        return;
    }
    mkdir(VIDEO_RESUME_DIR);
    record.magic = VIDEO_RESUME_MAGIC;
    record.path_crc = crc;
    record.frame = (int32_t)sample;
    record.total_frames = (int32_t)total_samples;
    fd = open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    (void)write(fd, &record, sizeof(record));
    close(fd);
}

static void video_resume_clear(const char *path)
{
    char filename[MAX_PATH];

    video_resume_filename(path, filename, sizeof(filename), NULL);
    remove(filename);
}

static void video_volume_change(int delta)
{
    int minimum = sound_min(SOUND_VOLUME);
    int maximum = sound_max(SOUND_VOLUME);
    int volume = global_status.volume + delta;

    if (volume < minimum)
        volume = minimum;
    if (volume > maximum)
        volume = maximum;
    if (volume != global_status.volume)
        sound_set(SOUND_VOLUME, volume);
}

/* The video's hold on the CPU clock, chosen once per video: the middle
 * clock while the display controller shows the hardware decoder's
 * pictures, which leaves the CPU little but the sound, else a boost */
static bool video_boost_mid;

static void video_cpu_boost(bool on)
{
    (void)on;                       /* where neither does anything */
    if (video_boost_mid)
    {
        cpu_boost_mid(on);
    }
    else
    {
        cpu_boost(on);
    }
}

static void video_set_paused(bool pause, bool *paused, long *start_tick,
                             long *pause_started, bool have_audio,
                             bool *cpu_boosted)
{
    if (pause == *paused)
        return;
    if (pause)
    {
        *paused = true;
        *pause_started = current_tick;
        if (have_audio)
        {
            video_audio_pause();
            video_pcm_pause(true);
        }
        if (*cpu_boosted)
        {
            video_cpu_boost(false);
            *cpu_boosted = false;
        }
    }
    else
    {
        if (!*cpu_boosted)
        {
            video_cpu_boost(true);
            *cpu_boosted = true;
        }
        *paused = false;
        *start_tick += current_tick - *pause_started;
        if (have_audio)
        {
            video_audio_resume();
            video_pcm_pause(false);
        }
    }
}

/* Until when the bar shows the volume rather than the position */
static long video_osd_volume_until;

static bool video_osd_volume(void)
{
    return TIME_BEFORE(current_tick, video_osd_volume_until);
}

/* What a screen shows of the bar: it is drawn again only when it changes,
 * which is once a second while playing */
struct video_osd_shown
{
    bool shown;
    bool volume_bar;
    int volume;
    uint32_t second;
};

#ifdef HAVE_VIDEO_DECODER
/* The panel's, where the CPU draws the picture */
static struct video_osd_shown osd_panel;
#endif

/* Whether the bar at position_ms differs from what 'k' says is shown; if
 * so, 'k' takes it as shown */
static bool video_osd_stale(struct video_osd_shown *k, uint32_t position_ms)
{
    struct video_osd_shown now =
    {
        .shown = true, .volume_bar = video_osd_volume(),
        .volume = global_status.volume, .second = position_ms / 1000,
    };

    if (k->shown && k->volume_bar == now.volume_bar &&
        k->volume == now.volume && k->second == now.second)
        return false;
    *k = now;
    return true;
}

/* When playing last told power management it is not idle */
static long watched_tick;

#ifdef HAVE_IDLE_SLEEP
/* Asleep this long, the video leaves at its resume point, so that its
 * decoder powers down and the sleep can go deeper */
#define VIDEO_ASLEEP_LEAVE (30 * HZ)
static bool video_asleep;
static long video_asleep_tick;
#endif

static enum video_input_action video_input(bool *paused, long *start_tick,
                                           long *pause_started,
                                           bool have_audio,
                                           bool *cpu_boosted,
                                           long *overlay_until,
                                           bool *redraw)
{
    int action;

    *redraw = false;
    if (video_viewer_usb_pending())
        return VIDEO_INPUT_USB;
    /* a power-off taken while the video loaded */
    if (video_viewer_event_owed())
        return VIDEO_INPUT_EXIT;
#ifdef HAVE_IDLE_SLEEP
    /* asleep, by a held Play or the Sleep Timer: the video waits for Play,
     * then leaves after VIDEO_ASLEEP_LEAVE */
    if (!idle_sleep_asleep())
        video_asleep = false;
    else if (!video_asleep)
    {
        video_asleep = true;
        video_asleep_tick = current_tick;
    }
    else if (TIME_AFTER(current_tick, video_asleep_tick + VIDEO_ASLEEP_LEAVE))
        return VIDEO_INPUT_EXIT;
    if (video_asleep && !*paused)
    {
        video_set_paused(true, paused, start_tick, pause_started,
                         have_audio, cpu_boosted);
        return VIDEO_INPUT_NONE;
    }
#endif
    /* watching is not idle */
    if (!*paused && TIME_AFTER(current_tick, watched_tick + HZ))
    {
        watched_tick = current_tick;
        reset_poweroff_timer();
    }
    action = get_action(CONTEXT_WPS, TIMEOUT_NOBLOCK);
    /* the buffer must be gone before the USB screen runs, and the resume
     * point written before a power-off: both are answered after */
    if (action == SYS_USB_CONNECTED)
    {
        video_viewer_usb_connected(button_get_data());
        return VIDEO_INPUT_USB;
    }
    if (action == SYS_POWEROFF || action == SYS_REBOOT)
    {
        video_viewer_owe_event(action);
        return VIDEO_INPUT_EXIT;
    }
    if (action == ACTION_NONE)
        return VIDEO_INPUT_NONE;
    /* the headphones out pause the video as they pause playback */
    if (action == SYS_PHONE_UNPLUGGED && global_settings.unplug_mode &&
        pcm_current_sink() == PCM_SINK_BUILTIN)
    {
        video_set_paused(true, paused, start_tick, pause_started,
                         have_audio, cpu_boosted);
        *overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
    }
    /* Menu leaves the video, at its resume point */
    if (action == ACTION_WPS_MENU)
        return VIDEO_INPUT_EXIT;
    if (action == ACTION_WPS_STOP)
        return VIDEO_INPUT_EXIT;
    if (action == ACTION_WPS_VOLUP)
    {
        video_volume_change(1);
        video_osd_volume_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        *overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
        return VIDEO_INPUT_NONE;
    }
    if (action == ACTION_WPS_VOLDOWN)
    {
        video_volume_change(-1);
        video_osd_volume_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        *overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
        return VIDEO_INPUT_NONE;
    }
    video_osd_volume_until = current_tick;
    if (action == ACTION_WPS_SKIPPREV || action == ACTION_WPS_SEEKBACK)
        return VIDEO_INPUT_SEEK_BACK;
    if (action == ACTION_WPS_SKIPNEXT || action == ACTION_WPS_SEEKFWD)
        return VIDEO_INPUT_SEEK_FORWARD;
    if (action == ACTION_WPS_PLAY)
    {
        video_set_paused(!*paused, paused, start_tick, pause_started,
                         have_audio, cpu_boosted);
        *overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        *redraw = true;
    }
    if (default_event_handler(action) == SYS_USB_CONNECTED)
        return VIDEO_INPUT_USB;
    return VIDEO_INPUT_NONE;
}



#if defined(HAVE_VIDEO_DECODER) || defined(HAVE_BCMFW_VIDEO)
static fb_data osd_strip[SCREEN_W * VIDEO_OSD_MAX_ROWS]
    __attribute__((aligned(32)));

/* The bar as it should be now */
static const fb_data *video_osd_strip(uint32_t position_ms,
                                      uint32_t duration_ms)
{
    video_osd_draw(osd_strip, SCREEN_W, video_osd_volume(), position_ms,
                   duration_ms);
    return osd_strip;
}
#endif

#ifdef HAVE_VIDEO_DECODER
/* The hardware decoder and the codec of the video track: H.264 or
 * MPEG-4 Part 2 */
static const struct hw_video_decoder_api *vdec;
#if (VIDEO_CODECS & VIDEO_MPEG4)
static int vcodec;
#else
#define vcodec VIDEO_H264
#endif

#ifdef HAVE_HW_VIDEO_DISPLAY
/* Whether the picture goes through the display controller. TV out copies
 * what the LCD driver draws, so while it shows a picture the CPU draws. */
static bool video_hw_shown(void)
{
#ifdef HAVE_COMPOSITE_VIDEO_OUT
    return !videoout_active();
#else
    return true;
#endif
}

/* TV out turned on or off mid-video moves the hold to the clock the
 * pictures' route now needs, the new hold taken before the old is let go */
static bool video_on_cpu;       /* the decoder is software: full clock */

static void video_boost_follow(bool boosted)
{
    bool mid = video_hw_shown() && !video_on_cpu;

    if (mid == video_boost_mid)
        return;
    if (boosted)
    {
        if (mid)
        {
            cpu_boost_mid(true);
            cpu_boost(false);
        }
        else
        {
            cpu_boost(true);
            cpu_boost_mid(false);
        }
    }
    video_boost_mid = mid;
}

/* Fit the frame to the screen and start its transfer, once the previous
 * transfer has finished. The transfer runs on while the next picture is
 * decoded; a decoder keeps its last output picture until the next one. */
static void video_display_hardware(const struct hw_video_frame *frame)
{
    const struct hw_video_display_api *hw = hw_video_display;
    int w, h, aspect_w, aspect_h;

    if (frame->width < 2 || frame->height < 2 ||
        frame->width > 4096 || frame->height > 4096 || hw->finish() < 0)
        return;
    aspect_w = video_aspect_w ? video_aspect_w : frame->width;
    aspect_h = video_aspect_w ? video_aspect_h : frame->height;
    w = SCREEN_W;
    h = aspect_h * SCREEN_W / aspect_w;
    if (h > SCREEN_H)
    {
        h = SCREEN_H;
        w = aspect_w * SCREEN_H / aspect_h;
    }
    w &= ~1;
    h &= ~1;
    hw->present(frame, ((SCREEN_W - w) / 2) & ~1,
                ((SCREEN_H - h) / 2) & ~1, w, h);
}

/* Show the bar over the video, or remove it */
static void video_hw_overlay(uint32_t position_ms, uint32_t duration_ms,
                             bool visible)
{
    const struct hw_video_display_api *hw = hw_video_display;

    if (!hw->set_overlay)
        return;
    if (!visible)
        hw->set_overlay(NULL, 0, 0);
    else
        hw->set_overlay(video_osd_strip(position_ms, duration_ms),
                        SCREEN_H - video_osd_rows(), video_osd_rows());
}

/* Wait for the last transfer before its frame goes away */
static void video_display_finish(void)
{
    hw_video_display->finish();
}
#endif

/* The bar on the panel, below whatever picture it shows, if it changed */
static void video_osd_panel(uint32_t position_ms, uint32_t duration_ms)
{
#ifdef HAVE_HW_VIDEO_DISPLAY
    if (video_hw_shown())
    {
        video_hw_overlay(position_ms, duration_ms, true);
        return;
    }
#endif
    int top = SCREEN_H - video_osd_rows();

    if (!video_osd_stale(&osd_panel, position_ms))
        return;
    lcd_bitmap(video_osd_strip(position_ms, duration_ms), 0, top, SCREEN_W,
               video_osd_rows());
    lcd_update_rect(0, top, SCREEN_W, video_osd_rows());
}

static void video_draw_frame(const struct hw_video_frame *frame,
                             uint8_t *scaled, uint32_t position_ms,
                             uint32_t duration_ms, bool overlay_visible)
{
#ifdef HAVE_HW_VIDEO_DISPLAY
    /* The bar goes over the hardware video as an overlay strip where the
     * display has one, redrawn once the last transfer, which reads it, has
     * ended. A frame the display refuses is not shown. */
    if (video_hw_shown())
    {
        if (hw_video_display->finish() < 0)
            return;
        video_hw_overlay(position_ms, duration_ms, overlay_visible);
        video_display_hardware(frame);
        osd_panel.shown = false;
        return;
    }
#endif
    /* The picture above the bar, then the bar if it changed: a second
     * transfer each picture would take most of a picture's time */
    int rows = overlay_visible ? SCREEN_H - video_osd_rows() : SCREEN_H;
    unsigned char *planes[3];

    /* A picture the screen's size, planar: straight from the decoder's
     * planes */
    if (frame->format == HW_VIDEO_I420 &&
        frame->width == SCREEN_W && frame->height == SCREEN_H &&
        !video_aspect_w && frame->stride[1] == frame->stride[0] / 2 &&
        frame->stride[2] == frame->stride[1])
    {
        planes[0] = (unsigned char *)frame->plane[0];
        planes[1] = (unsigned char *)frame->plane[1];
        planes[2] = (unsigned char *)frame->plane[2];
        lcd_blit_yuv(planes, 0, 0, frame->stride[0], 0, 0, SCREEN_W, rows);
    }
    else
    {
        if (video_frame_scale(frame, scaled, SCREEN_W, SCREEN_H,
                              video_aspect_w, video_aspect_h) < 0)
            return;
        planes[0] = scaled;
        planes[1] = scaled + SCREEN_W * SCREEN_H;
        planes[2] = planes[1] + SCREEN_W * SCREEN_H / 4;
        lcd_blit_yuv(planes, 0, 0, SCREEN_W, 0, 0, SCREEN_W, rows);
    }
#ifndef HAVE_HW_VIDEO_DECODER
    /* the generic lcd_blit_yuv() draws into the frame buffer only; the
     * hardware decoders' players send the picture to the panel */
    lcd_update_rect(0, 0, SCREEN_W, rows);
#endif
    if (!overlay_visible)
        osd_panel.shown = false;
    else
        video_osd_panel(position_ms, duration_ms);
}

static void video_redraw_frame(struct hw_video_decoder *decoder,
                               uint8_t *scaled, uint32_t position_ms,
                               uint32_t duration_ms, bool overlay_visible)
{
    struct hw_video_frame frame;

    if (video_frame_acquire(vdec, decoder, &frame, 1) < 0)
        return;
    video_draw_frame(&frame, scaled, position_ms, duration_ms,
                     overlay_visible);
}

#endif /* HAVE_VIDEO_DECODER */

#if defined(HAVE_LCD_ENABLE) || defined(HAVE_LCD_SLEEP)
/* The backlight thread wakes the LCD asynchronously. Pictures drawn before
 * it is awake are lost, so wait for it before the first one. */
static bool video_display_wake(void)
{
    backlight_on();
    for (int i = 0; i < 2 * HZ && !lcd_active(); i++)
        sleep(1);
    return lcd_active();
}
#endif

#ifdef HAVE_VIDEO_DECODER
int video_h264_play(const char *filepath, void *buffer, size_t buffer_size)
{
    static struct mp4v_demux_res demux;
    static uint32_t probe_video_sample[1];
    static uint32_t probe_video_chunk[1];
    static uint32_t probe_video_sync[1];
    struct video_pool pool;
    struct video_timing timing;
    /* Playback draws on black; restore the caller's text colour after it. */
    unsigned background = lcd_get_background();
    struct mp4v_sample_cursor sample_cursor = {0};
    struct video_read_cache input_cache = {0};
    static struct avi_unpack unpack;    /* an AVI's packed B-frames */
    struct video_unpack_src unpack_src;
    bool unpacking = false;
    uint32_t pts_ring[VIDEO_PTS_RING];
    uint32_t lead = 0;                  /* samples decoded ahead of output */
    uint32_t displayed_end_ms = 0;
    uint32_t last_present_clock_ms = 0;
    struct hw_video_decoder *decoder = NULL;
    struct mp4v_stsc_entry *video_stsc;
    uint32_t *video_samples;
    uint32_t *video_chunks;
    uint32_t *video_sync;
    struct mp4v_stts_entry *video_stts;
    uint8_t *audio_prefix = NULL;
    int parsed;
    bool audio_failure_shown = false;
    uint8_t *decoder_buffer;
    uint8_t *read_buffer;
    uint8_t *scale_buffer;
    void *audio_codec_workspace;
    void *pcm_buffer;
    size_t decoder_size;
    size_t audio_codec_workspace_size;
    int video_fd = -1;
    uint32_t duration_ms;
    uint32_t displayed_ms = 0;
    uint32_t sample = 0;
    uint32_t last_sample = 0;
    long start_tick;
    long pause_started = 0;
    long overlay_until;
    bool paused = false;
    bool cpu_boosted = false;
    bool have_audio = false;
    bool have_frame = false;
    bool late = false;          /* the last picture's time had passed */
    bool audio_master = false;
    enum video_input_action action = VIDEO_INPUT_NONE;
    const char *why;
    int result = -1;

    if (filepath == NULL || filepath[0] == '\0' || buffer == NULL ||
        buffer_size == 0)
        return -1;
    buffer_size -= video_log_begin(filepath, buffer, buffer_size);

#ifdef HAVE_HW_VIDEO_DISPLAY
    video_boost_mid = video_hw_shown();
#endif
    video_cpu_boost(true);
    cpu_boosted = true;
    /* Keep the screen on while the movie loads and plays */
    backlight_ignore_timeout();
#if defined(HAVE_LCD_ENABLE) || defined(HAVE_LCD_SLEEP)
    if (!video_display_wake())
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR), "LCD did not wake");
        goto cleanup;
    }
#endif
    memset(&demux, 0, sizeof(demux));
    if (mp4v_demux_open(filepath, &demux,
                        probe_video_sample, 1,
                        probe_video_chunk, 1, NULL, 0,
                        probe_video_sync, 1,
                        NULL, 0, NULL, 0) < 0)
    {
        if (demux.file_size == 0)
            splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                        "Cannot read video file");
        else if (demux.fail_box == 0 && !demux.matroska && !demux.avi)
            result = 3; /* the caller plays it as audio */
        else if (demux.fail_box == 0)
        {
            splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                        "No supported video track");
            result = 0; /* not an error: back to the browser */
        }
        else
            error_splashf(HZ * 2, "Cannot read movie at %c%c%c%c (0x%lx)",
                          (int)(demux.fail_box >> 24) & 0xff,
                          (int)(demux.fail_box >> 16) & 0xff,
                          (int)(demux.fail_box >> 8) & 0xff,
                          (int)demux.fail_box & 0xff,
                          (unsigned long)demux.fail_pos);
        goto cleanup;
    }
#if (VIDEO_CODECS & VIDEO_MPEG4)
    vcodec = video_codec(&demux);
#endif
    /* What plays is decided once, for every player */
    if (!video_format_supported(&demux, &why))
    {
        splashf(HZ * 3, ID2P(LANG_ERROR_FORMATSTR), why);
        result = 0;
        goto cleanup;
    }
    vdec = video_decoder(vcodec);
#ifdef HAVE_HW_VIDEO_DISPLAY
    video_on_cpu = video_decoder_on_cpu(vdec);
    video_boost_follow(cpu_boosted);
#endif
    if (vdec == NULL || demux.width == 0 || demux.height == 0)
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    vcodec == VIDEO_H264 ?
                    "H.264 decoder init failed" :
                    "MPEG-4 Simple Profile only");
        result = 0;
        goto cleanup;
    }
    if (!video_tables_sane(&demux))
    {
        splashf(HZ * 3, ID2P(LANG_ERROR_FORMATSTR),
                    "Movie tables exceed safe limit");
        result = 0;
        goto cleanup;
    }

    pool.cursor = buffer;
    pool.end = (uint8_t *)buffer + buffer_size;
    video_samples = video_pool_take(
        &pool, demux.num_samples * sizeof(*video_samples), 32);
    video_chunks = video_pool_take(
        &pool, demux.num_stco * sizeof(*video_chunks), 32);
    video_stsc = video_pool_take(
        &pool, demux.num_stsc * sizeof(*video_stsc), 32);
    video_sync = demux.num_stss > 0 ? video_pool_take(
        &pool, demux.num_stss * sizeof(*video_sync), 32) : NULL;
    video_stts = video_pool_take(
        &pool, demux.num_stts * sizeof(*video_stts), 32);
    decoder_size = vdec->buf_size(
        (demux.width + 15) & ~15, (demux.height + 15) & ~15);
    decoder_buffer = video_pool_take(&pool, decoder_size, 4096);
    read_buffer = video_pool_take(&pool, VIDEO_READ_BUFFER, 32);
    scale_buffer = video_pool_take(&pool, VIDEO_OUTPUT_BUFFER, 32);
    audio_codec_workspace_size = demux.audio_num_samples > 0 ?
        video_audio_workspace_size(&demux) : 0;
    audio_codec_workspace = audio_codec_workspace_size > 0 ?
        video_pool_take(&pool, audio_codec_workspace_size,
                        CACHEALIGN_SIZE) : NULL;
    pcm_buffer = audio_codec_workspace_size > 0 ?
        video_pool_take(&pool, VIDEO_PCM_BUFFER, CACHEALIGN_SIZE) : NULL;
    if (demux.audio_prefix_size > 0)
    {
        audio_prefix = video_pool_take(&pool, demux.audio_prefix_size, 32);
        if (audio_prefix == NULL)
        {
            splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                        "Not enough audio index memory");
            goto cleanup;
        }
    }
    if (video_samples == NULL || video_chunks == NULL ||
        video_stsc == NULL ||
        video_stts == NULL ||
        (demux.num_stss > 0 && video_sync == NULL) ||
        decoder_buffer == NULL || read_buffer == NULL ||
        scale_buffer == NULL ||
        (demux.audio_num_samples > 0 &&
         (audio_codec_workspace == NULL || pcm_buffer == NULL)))
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    "Not enough video memory");
        goto cleanup;
    }
    if (demux.matroska)
        parsed = mkv_demux_open(filepath, &demux,
                                video_samples, demux.num_samples,
                                video_chunks, demux.num_stco,
                                video_stsc, demux.num_stsc,
                                video_sync, demux.num_stss,
                                video_stts, demux.num_stts,
                                audio_prefix, demux.audio_prefix_size);
    else
        parsed = mp4v_demux_open(filepath, &demux,
                                 video_samples, demux.num_samples,
                                 video_chunks, demux.num_stco,
                                 video_stsc, demux.num_stsc,
                                 video_sync, demux.num_stss,
                                 video_stts, demux.num_stts,
                                 audio_prefix, demux.audio_prefix_size);
    if (parsed < 0 ||
        !video_tables_sane(&demux) || !video_stsc_sane(&demux))
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    "MP4 table parse failed");
        goto cleanup;
    }
    /* The track's display size gives the shape of anamorphic video */
    video_aspect_w = video_aspect_h = 0;
    if (demux.display_width && demux.display_height &&
        (uint64_t)demux.display_width * demux.height * 100 / demux.width /
        demux.display_height - 99 > 2)
    {
        video_aspect_w = demux.display_width;
        video_aspect_h = demux.display_height;
    }
    duration_ms = video_duration_ms(&demux);
    video_log_size(demux.width, demux.height);
    sample = video_resume_load(filepath, demux.num_samples);
    while (sample > 0 && !mp4v_is_keyframe(&demux, sample))
        sample--;
    video_timing_for_sample(&demux, sample, &timing);

    /* Preparation, decode, and LCD presentation need the 108 MHz bus clock.
     * Keep one boost reference from table parsing through active playback. */
    decoder = (vdec->open)(
        decoder_buffer, decoder_size,
        (demux.width + 15) & ~15, (demux.height + 15) & ~15);
    if (decoder == NULL ||
        vdec->configure(decoder, demux.codecdata,
                        demux.codecdata_len) < 0)
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    vcodec == VIDEO_H264 ?
                    "H.264 decoder init failed" :
                    "MPEG-4 Simple Profile only");
        result = 0;
        goto cleanup;
    }
    video_fd = open(filepath, O_RDONLY);
    if (video_fd < 0)
        goto cleanup;
    input_cache.buffer = read_buffer;
    input_cache.capacity = VIDEO_READ_BUFFER;
    input_cache.file_size = demux.file_size;
    unpack_src.cache = &input_cache;
    unpack_src.fd = video_fd;
    unpacking = demux.avi && vcodec != VIDEO_H264 &&
                video_mpeg4_bvops(&demux);
    avi_unpack_init(&unpack);

    pcmbuf_fade(false, true);
    sound_set(SOUND_VOLUME, global_status.volume);
    /* before the clock starts, which the splash would leave behind */
    if (demux.audio_unsupported)
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    "Audio unsupported; playing video");
    start_tick = current_tick -
        (long)((uint64_t)video_pts_ms(&demux, &timing) * HZ / 1000u);
    overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
    if (!demux.audio_unsupported &&
        (demux.audio_frame_samples > 0 || demux.audio_table ||
         (demux.audio_format == MAKEFOURCC('m', 'p', '4', 'a') &&
          demux.audio_codecdata_len > 0)) &&
        video_audio_init(filepath, &demux, audio_codec_workspace,
                         audio_codec_workspace_size, pcm_buffer,
                         VIDEO_PCM_BUFFER) == 0)
    {
        uint32_t initial_ms = video_pts_ms(&demux, &timing);

        have_audio = true;
        audio_master = true;
        video_audio_play();
        /* Audio waits for the first picture (video_pcm_set_limit_ms). */
        if (sample > 0 && initial_ms > 0)
            video_audio_seek(initial_ms);
        if (video_audio_failed())
        {
            video_audio_stop();
            have_audio = false;
            audio_master = false;
        }
    }
    /* An audio track that did not start plays the video alone */
    if (!have_audio && !demux.audio_unsupported && demux.audio_format)
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    "Audio unsupported; playing video");
    video_wait_audio(have_audio);

    /* Discard the launch button and wheel events queued while loading */
    video_viewer_clear_buttons();
    lcd_set_background(LCD_BLACK);
    lcd_clear_display();
    lcd_update();
    lcd_set_background(background);
    osd_panel.shown = false;
    backlight_on();
    while ((sample < demux.num_samples ||
            ((have_audio || lead) && sample == demux.num_samples)) &&
           action == VIDEO_INPUT_NONE)
    {
        uint32_t offset;
        uint32_t size;
        uint32_t pts_ms = video_pts_ms(&demux, &timing);
        bool seek_requested = false;
        int decoded;
        /* The decoder holds 'lead' pictures for reordering: the picture
         * the next decode outputs is that of an earlier sample. At the end
         * the held pictures are drained, then the last one is shown until
         * the audio reaches its end. */
        bool sample_decoded = false;
        bool no_picture = false;        /* shows none, and none is held */
        bool draining = sample == demux.num_samples && lead;
        bool end_of_video = sample == demux.num_samples && !draining;
        struct video_timing next_timing = timing;
        uint32_t show_ms;
        uint32_t end_ms;

#ifdef HAVE_HW_VIDEO_DISPLAY
        video_boost_follow(cpu_boosted);
#endif
        pts_ring[sample % VIDEO_PTS_RING] = pts_ms;
        show_ms = end_of_video ? displayed_end_ms :
            pts_ring[(sample - lead) % VIDEO_PTS_RING];
        video_timing_advance(&demux, &next_timing);
        end_ms = lead ? pts_ring[(sample - lead + 1) % VIDEO_PTS_RING] :
            video_pts_ms(&demux, &next_timing);
        decoded = 0;

        while (action == VIDEO_INPUT_NONE)
        {
            uint32_t clock_ms;
            bool redraw_requested;

            action = video_input(&paused, &start_tick,
                                 &pause_started, have_audio, &cpu_boosted,
                                 &overlay_until, &redraw_requested);
            /* After a decode ahead the decoder's picture is not shown yet */
            if (redraw_requested && have_frame && !sample_decoded)
            {
                video_redraw_frame(decoder, scale_buffer,
                                   displayed_ms, duration_ms, true);
            }
            if (action == VIDEO_INPUT_SEEK_BACK ||
                action == VIDEO_INPUT_SEEK_FORWARD)
            {
                int64_t target =
                    (int64_t)(audio_master ? video_pcm_get_clock_ms() :
                              pts_ms) +
                    (action == VIDEO_INPUT_SEEK_BACK ? -10000 : 10000);

                if (target < 0)
                    target = 0;
                if ((uint64_t)target >= duration_ms && duration_ms > 0)
                    target = duration_ms - 1;
                sample = video_sample_for_ms(&demux, (uint32_t)target,
                                             &timing);
                pts_ms = video_pts_ms(&demux, &timing);
#ifdef HAVE_HW_VIDEO_DISPLAY
                video_display_finish();
#endif
                (vdec->close)(decoder);
                decoder = (vdec->open)(
                    decoder_buffer, decoder_size,
                    (demux.width + 15) & ~15,
                    (demux.height + 15) & ~15);
                if (decoder == NULL ||
                    vdec->configure(decoder, demux.codecdata,
                                    demux.codecdata_len) < 0)
                {
                    splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                                vcodec == VIDEO_H264 ?
                                "H.264 decoder init failed" :
                                "MPEG-4 Simple Profile only");
                    result = 0;
                    goto cleanup;
                }
                if (have_audio)
                {
                    video_audio_seek(pts_ms);
                    /* also after the audio had ended */
                    audio_master = true;
                }
                have_frame = false;
                late = false;
                lead = 0;
                start_tick = current_tick -
                    (long)((uint64_t)pts_ms * HZ / 1000u);
                overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
                action = VIDEO_INPUT_NONE;
                seek_requested = true;
                break;
            }
            if (action != VIDEO_INPUT_NONE)
                break;
            /* Paused, the bar stays up over the picture shown: the decoder's
             * may be the next one */
            if (paused)
            {
                if (have_frame)
                    video_osd_panel(displayed_ms, duration_ms);
                sleep(1);
                continue;
            }
            /* Decode ahead while audio for the displayed picture plays.
             * Only the presentation waits for the audio clock. */
            if (end_of_video && !sample_decoded)
            {
                decoded = 1;
                sample_decoded = true;
            }
            if (!sample_decoded && draining)
            {
                decoded = vdec->drain(decoder);
                sample_decoded = true;
                if (decoded <= 0)
                {
                    lead = 0;
                    end_of_video = true;
                    break;
                }
            }
            if (!sample_decoded)
            {
                const uint8_t *packet;
                uint32_t t0 = USEC_TIMER;

                if (mp4v_get_sample_cached(&demux, &sample_cursor, sample,
                                           &offset, &size) < 0 ||
                    (unpacking &&
                     avi_unpack(&unpack, sample, &offset, &size,
                                video_unpack_read, &unpack_src) < 0) ||
                    !(packet = video_read_packet(&input_cache, video_fd,
                                                 offset, size)))
                {
                    splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                                "Video sample read failed");
                    goto cleanup;
                }
                video_log_max(VIDEO_LOG_IO, (USEC_TIMER - t0) / 1000);
                t0 = USEC_TIMER;
                if (vdec->set_late)
                    vdec->set_late(decoder, late);
                decoded = vdec->decode_sample(
                    decoder, packet, size, demux.nalu_len_size);
                video_log_max(VIDEO_LOG_DECODE, (USEC_TIMER - t0) / 1000);
                sample_decoded = true;
                if (vdec->drain && decoded == HW_VIDEO_NO_PICTURE)
                {
                    no_picture = true;
                    decoded = 0;
                }
            }
            if (decoded <= 0)
                break;
            /* Audio may start before the first picture: let it play up to
             * that picture, then, giving audio priority, run freely. */
            if (have_audio && !have_frame && show_ms && video_audio_ready())
                video_pcm_set_limit_ms(show_ms);
            if (have_audio && have_frame && video_audio_ready())
                video_pcm_release();
            clock_ms = audio_master ? video_pcm_get_clock_ms() :
                (uint32_t)((current_tick - start_tick) * 1000 / HZ);
            video_log_second(clock_ms);
            if (audio_master &&
                (video_audio_failed() ||
                 (!video_audio_is_active() && video_pcm_empty())))
            {
                /* The audio service stays available for a seek back. */
                audio_master = false;
                /* A decoding error ends the audio: say so, once */
                if (video_audio_failed() && !audio_failure_shown)
                {
                    audio_failure_shown = true;
                    splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                                "Audio unsupported; playing video");
                }
                start_tick = current_tick -
                    (long)((uint64_t)clock_ms * HZ / 1000u);
            }
            /* No early tolerance for the last picture's end, which would
             * cut the final audio samples. Sleep whole ticks, but yield
             * within the last one so that the picture is not late. */
            if (clock_ms + (end_of_video ? 0u : 2u) >= show_ms)
                break;
            /* read ahead while the picture is early, else sleep */
            if (show_ms - clock_ms > 1000u / HZ &&
                video_read_ahead(&input_cache, video_fd,
                                 VIDEO_READ_AHEAD_STEP))
                continue;
            if (show_ms - clock_ms > 1000u / HZ)
            {
                uint32_t t0 = USEC_TIMER;

                sleep(1);
                video_log_max(VIDEO_LOG_WAIT, (USEC_TIMER - t0) / 1000);
            }
            else
                yield();
        }
        if (action != VIDEO_INPUT_NONE)
            break;
        if (seek_requested)
            continue;
        if (end_of_video)
            break;
        /* A held picture; H.264 errors resume at the next IDR picture on
         * the Nano 4G. */
        if (decoded == 0 && !no_picture && vdec->drain &&
            lead < VIDEO_PTS_RING - 1)
            lead++;
#ifdef IPOD_NANO4G
        if (decoded < 0 && vcodec != VIDEO_H264)
#else
        if (decoded < 0)
#endif
        {
            error_splashf(HZ * 2, "VPU sample %lu failed (%d)",
                          (unsigned long)sample, decoded);
            goto cleanup;
        }
        if (decoded > 0)
        {
            uint32_t clock_ms = audio_master ? video_pcm_get_clock_ms() :
                (uint32_t)((current_tick - start_tick) * 1000 / HZ);
            /* Late pictures are decoded for reference but not shown */
            bool drop = video_schedule_drop(end_ms, clock_ms,
                                            last_present_clock_ms, have_frame,
                                            end_ms >= duration_ms);

            late = clock_ms >= end_ms;
            if (clock_ms > show_ms)
                video_log_max(VIDEO_LOG_LATE, clock_ms - show_ms);
            if (drop)
                video_log_dropped(1);
            if (!drop)
            {
                bool overlay_visible =
                    TIME_BEFORE(current_tick, overlay_until);
                uint32_t t0 = USEC_TIMER;

                video_redraw_frame(decoder, scale_buffer, show_ms,
                                   duration_ms, overlay_visible);
                video_log_max(VIDEO_LOG_DRAW, (USEC_TIMER - t0) / 1000);
                video_log_shown(1);
                video_log_first_picture();
                last_present_clock_ms = clock_ms;
                displayed_ms = show_ms;
                displayed_end_ms = end_ms;
                have_frame = true;
            }
        }
        /* Advance the audio unless the decoder holds the picture */
        if (have_audio && (decoded != 0 || no_picture || !vdec->drain))
        {
            video_pcm_set_limit_ms(end_ms);
            if (have_frame && video_audio_ready())
                video_pcm_release();
        }
        if (draining)
            lead--;
        else
        {
            last_sample = sample;
            timing = next_timing;
            sample++;
        }
    }
    result = action == VIDEO_INPUT_USB ? 2 :
        (action == VIDEO_INPUT_EXIT ? 1 : 0);
    if (result == 0)
        video_resume_clear(filepath);
    else
        video_resume_save(filepath, last_sample, demux.num_samples);
    video_marks_left(filepath, demux.num_samples ?
                     (uint64_t)last_sample * 1000 / demux.num_samples : 0,
                     result == 0);

cleanup:
    video_log_end(NULL);
    if (have_audio)
        video_audio_stop();
    if (video_fd >= 0)
        close(video_fd);
#ifdef HAVE_HW_VIDEO_DISPLAY
    /* the last picture's transfer reads a decoder frame store */
    video_display_finish();
    if (hw_video_display->set_overlay)
        hw_video_display->set_overlay(NULL, 0, 0);
#ifdef IPOD_6G
    clcd_video_off();
#endif
#endif
    if (decoder != NULL)
        (vdec->close)(decoder);
    pcmbuf_fade(false, false);
    backlight_use_settings();
    lcd_set_background(LCD_BLACK);
    lcd_clear_display();
    lcd_update();
    lcd_set_background(background);
    if (cpu_boosted)
        video_cpu_boost(false);
    return result;
}
#endif /* HAVE_VIDEO_DECODER */

#ifdef HAVE_BCMFW_VIDEO
#include "video_play_bcm.c"
#endif
