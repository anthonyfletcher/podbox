/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2025 by Sho Tanimoto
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
#include <stdlib.h>
#include "audio.h"
#include "buffering.h"
#include "core_alloc.h"
#include "metadata.h"
#include "database/tagcache.h"
#include "iap_library.h"
#include "misc.h"
#include "pcm_mixer.h"
#include "pcm_sink.h"
#include "playback.h"
#include "playlist.h"
#include "powermgmt.h"
#include "settings.h"
#include "sound.h"
#include "string-extra.h"
#include "usb_drv.h"
#include "remote_seek.h"
#include "iap_chapters.h"
#include "iap_artwork.h"
#include "platform-macros.h"
#include "usb_log.h"
#include "disk.h"

#include "usb.h"
#include "../usb_iap.h"
#include "debug.h"
#include "libiap/iap.h"
#include "macros.h"
#include "platform.h"

void* iap_platform_malloc(struct IAPContext* iap_ctx, size_t size, int flags) {
    struct Platform* plt = iap_ctx->platform;
    for(size_t i = 0; i < ARRAYLEN(plt->malloc_results); i += 1) {
        if(plt->malloc_results[i].ptr != NULL) {
            continue;
        }
        struct IAPAllocResult result;
        if(flags & IAPPlatformMallocFlags_Uncached) {
            check_act(iap_alloc_usb_send_buffer(size, &result), return NULL);
        } else {
            check_act(iap_alloc_buffer(size, &result), return NULL);
        }
        plt->malloc_results[i] = result;
        return result.ptr;
    }
    ERROR("no free malloc slot");
    return NULL;
}

/* NULL, what a failed iap_init_ctx() leaves, frees nothing */
void iap_platform_free(struct IAPContext* iap_ctx, void* ptr) {
    struct Platform* plt = iap_ctx->platform;
    if(ptr == NULL) {
        return;
    }
    for(size_t i = 0; i < ARRAYLEN(plt->malloc_results); i += 1) {
        if(plt->malloc_results[i].ptr == ptr) {
            core_free(plt->malloc_results[i].handle);
            plt->malloc_results[i].ptr = NULL;
            return;
        }
    }
    ERROR("no matching malloc slot");
}

int iap_platform_send_hid_report(struct IAPContext* iap_ctx, const void* ptr, size_t size) {
    iap_log_report(iap_ctx, ptr, size, true);
#if DEBUG_DUMP_TX == 1
    logf("==== dev ==== %p %u > %d", ptr, size, HID_EP_IN);
    iap_platform_dump_hex(ptr, MIN(size, 48));
#endif
    const int ret = usb_drv_send_nonblocking(HID_EP_IN, (void*)ptr, size);
    return ret == 0 ? (int)size : ret;
}

/* not cryptographic, which is enough while the signature of the
 * authentication challenge isn't verified */
void iap_platform_get_random(struct IAPContext* iap_ctx, void* ptr, size_t size) {
    (void)iap_ctx;
    uint8_t* p = ptr;
    while(size-- > 0) {
        *p++ = rand();
    }
}

IAPBool iap_platform_get_ipod_serial_num(struct IAPContext* iap_ctx, struct IAPSpan* serial) {
    (void)iap_ctx;
    static const char* serial_num = "000000000000";
    return iap_span_append(serial, serial_num, strlen(serial_num) + 1);
}

IAPBool iap_platform_get_ipod_model_num(struct IAPContext* iap_ctx, struct IAPSpan* model) {
    (void)iap_ctx;
    const struct usb_identity* id    = usb_identity();
    const uint8_t              be[4] = {id->model_id >> 24, id->model_id >> 16, id->model_id >> 8, id->model_id};
    return iap_span_append(model, be, sizeof(be)) && iap_span_append(model, id->model, strlen(id->model) + 1);
}

IAPBool iap_platform_get_ipod_name(struct IAPContext* iap_ctx, struct IAPSpan* name) {
    (void)iap_ctx;
    char buf[32];
    iap_player_name(buf, sizeof(buf));
    return iap_span_append(name, buf, strlen(buf) + 1);
}

IAPBool iap_platform_get_chapter(struct IAPContext* iap_ctx, uint32_t index, struct IAPPlatformChapter* chapter) {
    (void)iap_ctx;
    struct iap_chapter_info info;
    if(!iap_current_chapter(&info)) {
        return iap_false;
    }
    if(index != 0xFFFFFFFF && !iap_chapter_at(audio_current_track(), index, &info)) {
        return iap_false;
    }
    chapter->index      = info.index;
    chapter->count      = info.count;
    chapter->offset_ms  = info.offset_ms;
    chapter->length_ms  = info.length_ms;
    chapter->elapsed_ms = info.elapsed_ms;
    if(chapter->name != NULL) {
        return iap_span_append(chapter->name, info.name, strlen(info.name) + 1);
    }
    return iap_true;
}

IAPBool iap_platform_set_chapter(struct IAPContext* iap_ctx, uint32_t index) {
    (void)iap_ctx;
    return iap_set_chapter(index) ? iap_true : iap_false;
}

uint32_t iap_platform_get_time_ms(struct IAPContext* iap_ctx) {
    (void)iap_ctx;
    return (uint32_t)current_tick * (1000 / HZ);
}

/* The seek itself is remote_seek's; this tells the accessory about it */
void iap_platform_seek_stop(struct IAPContext* ctx) {
    if(!remote_seek_stop()) {
        return;
    }
    iap_notify_track_time_position(ctx, remote_seek_position());
    iap_notify_play_status(ctx, IAPIPodStatePlayStatus_EndFastForwardRewind);
}

void iap_platform_seek_tick(struct IAPContext* ctx) {
    remote_seek_tick();
    if(remote_seek_direction()) {
        iap_notify_track_time_position(ctx, remote_seek_position());
    }
}

static bool start_seek(struct IAPContext* ctx, int direction) {
    if(!remote_seek_start(direction)) {
        return false;
    }
    iap_notify_play_status(ctx, direction > 0 ? IAPIPodStatePlayStatus_FastForward : IAPIPodStatePlayStatus_FastRewind);
    return true;
}

/* A track's art comes from the art cache, which has every track's. The
 * playback engine's slot is the fallback, and has only the playing track's,
 * and only once it is buffered after the accessory connected. */
static fb_data cached_art[IAP_ARTWORK_WIDTH * IAP_ARTWORK_HEIGHT];
#define ART_CACHED ((uintptr_t)-1) /* an artwork's opaque: in cached_art */

static bool slot_art(struct Platform* plt, uint32_t index) {
    return global_settings.car_artwork != CAR_ARTWORK_OFF &&
           (int)index == playlist_get_display_index() - 1 &&
           plt->aa_slot >= 0 && playback_current_aa_hid(plt->aa_slot) >= 0;
}

/* The playing track's art cache answer is kept: the play status carries it,
 * accessories poll that about once a second, and each check opens a file,
 * which keeps the disk from sleeping. It is worked out on the background
 * thread, as the track starts: no thread an accessory waits on may wait on
 * the disk then, since the next track is buffering, a check can take
 * seconds, and a car abandons a request after five. */
void iap_platform_track_changed(uint32_t index) {
    struct mp3entry* id3 = audio_current_track();
    if(id3 != NULL) {
        iap_artwork_playing_check(index, id3->path);
    }
}

static int playing_art_check(uint32_t index) {
    struct mp3entry* id3 = audio_current_track();

    if(id3 == NULL) {
        return iap_artwork_check(index);
    }
    return iap_artwork_playing_check(index, id3->path);
}

/* The playing track's answer goes in the USB log each time it changes */
static bool has_art(struct Platform* plt, uint32_t index) {
    static uint32_t logged  = UINT32_MAX;
    const bool      playing = (int)index == playlist_get_display_index() - 1;
    const int       cache   = playing ? playing_art_check(index) : iap_artwork_check(index);
    const bool      slot    = cache != USB_LOG_IAP_ART_CACHE_OK && slot_art(plt, index);

    if(playing) {
        const uint32_t key = index << 4 | cache << 1 | slot;
        if(key != logged) {
            logged = key;
            usb_log(USB_LOG_IAP_ART, USB_LOG_IAP_ART_REPORTED, index, cache, slot);
        }
    }
    return cache == USB_LOG_IAP_ART_CACHE_OK || slot;
}

IAPBool iap_platform_track_has_art(struct IAPContext* iap_ctx, uint32_t index) {
    return index < (uint32_t)playlist_amount() && has_art(iap_ctx->platform, index);
}

/* The tags carry a release year at most */
static uint32_t track_caps(struct Platform* plt, uint32_t index, const struct mp3entry* id3) {
    uint32_t caps = 0;
    if(has_art(plt, index)) {
        caps |= IAPIPodStateTrackCapBits_HasAlbumArts;
    }
    if(iap_chapter_count(id3) > 0) {
        caps |= IAPIPodStateTrackCapBits_HasChapters;
    }
    if(id3->year > 0) {
        caps |= IAPIPodStateTrackCapBits_HasReleaseDate;
    }
    return caps;
}

IAPBool iap_platform_get_play_status(struct IAPContext* iap_ctx, struct IAPPlatformPlayStatus* status) {
    struct Platform* plt = iap_ctx->platform;

    memset(status, 0, sizeof(*status));
    status->state       = _iap_convert_play_status(audio_status());
    status->track_count = playlist_amount();
    if(status->state == IAPIPodStatePlayStatus_PlaybackStopped) {
        return iap_true;
    }

    struct mp3entry* id3 = audio_current_track();
    check_act(id3 != NULL, return iap_false);
    status->track_total_ms = id3->length;
    status->track_pos_ms   = id3->elapsed;
    if(remote_seek_direction()) {
        status->track_pos_ms = remote_seek_position();
        status->state        = remote_seek_direction() > 0 ? IAPIPodStatePlayStatus_FastForward : IAPIPodStatePlayStatus_FastRewind;
    }
    status->track_index = playlist_get_display_index() - 1;
    status->track_caps  = track_caps(plt, status->track_index, id3);

    return iap_true;
}

uint32_t iap_platform_get_track_count(struct IAPContext* iap_ctx) {
    (void)iap_ctx;
    return playlist_amount();
}

/* Answered with pending once the library is done with the Queue */
static void hold_for_library(struct Platform* plt, struct IAPPlatformPendingControl pending) {
    plt->control_pending = true;
    plt->pending_control = pending;
}

IAPBool iap_platform_hold_selection(struct IAPContext* iap_ctx, struct IAPPlatformPendingControl pending) {
    struct Platform* plt = iap_ctx->platform;
    if(!iap_library_building() || plt->control_pending) {
        return iap_false;
    }
    hold_for_library(plt, pending);
    return iap_true;
}

bool iap_platform_control_waits(struct IAPContext* ctx) {
    struct Platform* plt = ctx->platform;
    if(!plt->control_pending) {
        return false;
    }
    if(iap_library_building()) {
        return true;
    }
    /* playback starting has usually answered it already, but not where
     * it was playing before and the stream never stopped */
    check_act(iap_control_response(ctx, plt->pending_control, iap_true), );
    plt->control_pending = false;
    return false;
}

void iap_platform_control(struct IAPContext* iap_ctx, enum IAPPlatformControl control, struct IAPPlatformPendingControl pending) {
    struct Platform* plt = iap_ctx->platform;

    IAPBool ret = iap_true;
    /* play, pause, stop and skip end a scan where it has got to */
    if(control <= IAPPlatformControl_Prev) {
        iap_platform_seek_tick(iap_ctx);
        iap_platform_seek_stop(iap_ctx);
    }
    long button = BUTTON_NONE;
    if(control == IAPPlatformControl_Play || (control == IAPPlatformControl_TogglePlayPause && !(audio_status() & AUDIO_STATUS_PLAY))) {
        /* One held answer at a time: holding a second would leave the
         * first's transaction unanswered */
        if(plt->control_pending) {
            ret = iap_false;
            goto exit;
        }
        if(iap_library_building()) {
            /* The library starts playback once the Queue is built, and an
             * accessory told before then asks about a Queue half made */
            hold_for_library(plt, pending);
            return;
        }
        /* Stopped, the play key would act on the screen with focus, and
         * outside the WPS open the highlighted row */
        if(!(audio_status() & AUDIO_STATUS_PLAY)) {
            if(!iap_library_start(playlist_get_current()->index)) {
                ret = iap_false;
                goto exit;
            }
            hold_for_library(plt, pending);
            return;
        }
    }
    switch(control) {
    case IAPPlatformControl_TogglePlayPause:
        button = BUTTON_MULTIMEDIA_PLAYPAUSE;
        break;
    case IAPPlatformControl_Play:
        if(audio_status() & AUDIO_STATUS_PAUSE) {
            button = BUTTON_MULTIMEDIA_PLAYPAUSE;
        }
        break;
    case IAPPlatformControl_Pause:
        if((audio_status() & AUDIO_STATUS_PLAY) && !(audio_status() & AUDIO_STATUS_PAUSE)) {
            button = BUTTON_MULTIMEDIA_PLAYPAUSE;
        }
        break;
    case IAPPlatformControl_Stop:
        button = BUTTON_MULTIMEDIA_STOP;
        break;
    case IAPPlatformControl_Next:
        button = BUTTON_MULTIMEDIA_NEXT;
        break;
    case IAPPlatformControl_Prev:
        /* Two seconds into a track, Previous goes back to its start, where
         * the multimedia key always skips */
        if((audio_status() & AUDIO_STATUS_PLAY) && audio_current_track() && audio_current_track()->elapsed > 2000) {
            audio_pre_ff_rewind();
            audio_ff_rewind(0);
        } else {
            button = BUTTON_MULTIMEDIA_PREV;
        }
        break;
    case IAPPlatformControl_VolumeUp:
        adjust_volume(1);
        break;
    case IAPPlatformControl_VolumeDown:
        adjust_volume(-1);
        break;
    case IAPPlatformControl_ToggleMute:
        /* rockbox has no mute/unmute */
        break;
    case IAPPlatformControl_StartFF:
    case IAPPlatformControl_StartRew:
        ret = start_seek(iap_ctx, control == IAPPlatformControl_StartFF ? 1 : -1);
        break;
    case IAPPlatformControl_EndFFRew:
        iap_platform_seek_tick(iap_ctx);
        iap_platform_seek_stop(iap_ctx);
        break;
    case IAPPlatformControl_NextChapter:
    case IAPPlatformControl_PrevChapter:
        iap_platform_seek_stop(iap_ctx);
        if(!iap_skip_chapter(control == IAPPlatformControl_NextChapter ? 1 : -1)) {
            button = control == IAPPlatformControl_NextChapter ? BUTTON_MULTIMEDIA_NEXT : BUTTON_MULTIMEDIA_PREV;
        }
        break;
    }
    logf("control=%d button=0x%04lX", control, button);

    if(button == BUTTON_NONE) {
        goto exit;
    }
    check_act(button_queue_try_post(button, 0), ret = false);
exit:
    check_act(iap_control_response(iap_ctx, pending, ret), );
}

static uint8_t normalize_8(int val, int min, int max) {
    return 0xFF * (val - min) / (max - min);
}

IAPBool iap_platform_get_volume(struct IAPContext* iap_ctx, struct IAPPlatformVolumeStatus* status) {
    status->muted  = iap_ctx->notification_data.mute_state;
    status->volume = status->muted ? 0 : _iap_convert_volume(global_status.volume);
    return iap_true;
}

IAPBool iap_platform_get_power_status(struct IAPContext* iap_ctx, struct IAPPlatformPowerStatus* status) {
    (void)iap_ctx;
    status->battery_level = _iap_convert_battery_level(battery_level());
    status->state         = _iap_convert_charge_status(charge_state);
    return iap_true;
}

IAPBool iap_platform_get_shuffle_setting(struct IAPContext* iap_ctx, uint8_t* status) {
    (void)iap_ctx;
    *status = _iap_convert_shuffle_state(global_settings.playlist_shuffle);
    return iap_true;
}

static void apply_shuffle(bool shuffle, bool save) {
    global_settings.playlist_shuffle = shuffle;
    if(save) {
        settings_save();
    }
    if((audio_status() & AUDIO_STATUS_PLAY)
       && !iap_library_queue_is_station()) {
        if(shuffle) {
            playlist_randomise(NULL, current_tick, true);
        } else {
            playlist_sort(NULL, true);
        }
    }
}

IAPBool iap_platform_set_shuffle_setting(struct IAPContext* iap_ctx, uint8_t status, IAPBool restore_on_exit) {
    struct Platform* plt = iap_ctx->platform;

    if(iap_library_queue_lent()) {
        return iap_false;
    }
    const bool shuffle = status == IAPIPodStateShuffleSettingState_Tracks;
    if(status > IAPIPodStateShuffleSettingState_Tracks) {
        return iap_true;
    }
    if(!restore_on_exit) {
        plt->saved_shuffle = -1; /* a lasting change replaces the owner's */
    }
    if(shuffle == global_settings.playlist_shuffle) {
        return iap_true;
    }
    if(restore_on_exit) {
        /* the owner's: one chosen on the player since the accessory's last
         * such change is the one to put back */
        if(plt->saved_shuffle < 0 || global_settings.playlist_shuffle != plt->acc_shuffle) {
            plt->saved_shuffle = global_settings.playlist_shuffle;
        }
        plt->acc_shuffle = shuffle;
    }
    apply_shuffle(shuffle, !restore_on_exit);
    return iap_true;
}

IAPBool iap_platform_get_repeat_setting(struct IAPContext* iap_ctx, uint8_t* status) {
    (void)iap_ctx;
    *status = _iap_convert_repeat_state(global_settings.repeat_mode);
    return iap_true;
}

static void apply_repeat(int mode, bool save) {
    global_settings.repeat_mode = mode;
    if(save) {
        settings_save();
    }
    if(audio_status() & AUDIO_STATUS_PLAY) {
        audio_flush_and_reload_tracks();
    }
}

IAPBool iap_platform_set_repeat_setting(struct IAPContext* iap_ctx, uint8_t status, IAPBool restore_on_exit) {
    struct Platform* plt = iap_ctx->platform;

    if(!restore_on_exit) {
        plt->saved_repeat_mode = -1; /* a lasting change replaces the owner's */
    }
    /* there are more repeat options in Rockbox rather than iAP.
     * e.g. RB Repeat One and AB are both mapped to iAP Repeat One.
     * so we should not accept iAP Repeat One as RB Repeat One, if we have
     * RB Repeat AB set. */
    if(_iap_convert_repeat_state(global_settings.repeat_mode) == status) {
        /* already the same (or equievalent) mode set */
        return iap_true;
    }

    static const uint8_t table[] = {
        [IAPIPodStateRepeatSettingState_Off] = REPEAT_OFF,
        [IAPIPodStateRepeatSettingState_One] = REPEAT_ONE,
        [IAPIPodStateRepeatSettingState_All] = REPEAT_ALL,
    };
    check_act(status < ARRAY_SIZE(table), return iap_false);
    /* a Volvo XC40 sets repeat all, restored on exit, whenever it starts
     * playback: kept to the session rather than saved */
    if(restore_on_exit) {
        if(plt->saved_repeat_mode < 0 || global_settings.repeat_mode != plt->acc_repeat_mode) {
            plt->saved_repeat_mode = global_settings.repeat_mode;
        }
        plt->acc_repeat_mode = table[status];
    }
    apply_repeat(table[status], !restore_on_exit);
    return iap_true;
}

/* each mode only while it is still the accessory's: one chosen on the
 * player since stays */
void iap_platform_restore_on_exit(struct Platform* plt) {
    bool restored = false;
    if(plt->saved_repeat_mode >= 0) {
        if(global_settings.repeat_mode == plt->acc_repeat_mode &&
           global_settings.repeat_mode != plt->saved_repeat_mode) {
            apply_repeat(plt->saved_repeat_mode, false);
            restored = true;
        }
        plt->saved_repeat_mode = -1;
    }
    if(plt->saved_shuffle >= 0) {
        /* a lent Queue is not reordered, as the setter refuses to */
        if(global_settings.playlist_shuffle == plt->acc_shuffle &&
           global_settings.playlist_shuffle != plt->saved_shuffle &&
           !iap_library_queue_lent()) {
            apply_shuffle(plt->saved_shuffle, false);
            restored = true;
        }
        plt->saved_shuffle = -1;
    }
    /* anything saved during the session stored the session's values */
    if(restored) {
        settings_save();
    }
}

IAPBool iap_platform_get_date_time(struct IAPContext* iap_ctx, struct IAPDateTime* time) {
    (void)iap_ctx;
    _iap_convert_datetime(get_time(), time);
    return iap_true;
}

IAPBool iap_platform_get_backlight_level(struct IAPContext* iap_ctx, uint8_t* level) {
    (void)iap_ctx;

#ifdef HAVE_BACKLIGHT_BRIGHTNESS
    *level = normalize_8(global_settings.brightness, MIN_BRIGHTNESS_SETTING, MAX_BRIGHTNESS_SETTING);
#else
    *level = 0xFF;
#endif
    return iap_true;
}

IAPBool iap_platform_get_hold_switch_state(struct IAPContext* iap_ctx, IAPBool* state) {
    (void)iap_ctx;

#ifdef HAS_BUTTON_HOLD
    *state = button_hold();
#else
    *state = iap_false;
#endif
    return iap_true;
}

IAPBool iap_platform_get_lineout_usage(struct IAPContext* iap_ctx, IAPBool* used) {
    (void)iap_ctx;
    *used = global_settings.lineout_active ? iap_true : iap_false;
    return iap_true;
}

/* Spoken Word Speed as the nearest of the three */
uint8_t iap_platform_get_audiobook_speed(struct IAPContext* iap_ctx) {
    (void)iap_ctx;
    const int pct = global_settings.spoken_speed;
    return pct < 100   ? IAPIPodStateAudiobookSpeeed_Slower
           : pct > 100 ? IAPIPodStateAudiobookSpeeed_Faster
                       : IAPIPodStateAudiobookSpeeed_Normal;
}

IAPBool iap_platform_get_storage_space(struct IAPContext* iap_ctx, uint64_t* total, uint64_t* avail) {
    sector_t size_kib, free_kib;

    (void)iap_ctx;
    volume_size(IF_MV(0,) &size_kib, &free_kib);
    *total = (uint64_t)size_kib * 1024;
    *avail = (uint64_t)free_kib * 1024;
    return iap_true;
}

/* taken from iap-core.c */
static bool get_trackinfo(const unsigned int track, struct mp3entry* id3) {
    int tracknum = track;
    tracknum += playlist_get_first_index(NULL);
    if(tracknum >= playlist_amount()) {
        tracknum -= playlist_amount();
    }

    /* Stopped, the current track's tags are empty */
    if(playlist_next(0) != tracknum || !(audio_status() & AUDIO_STATUS_PLAY)) {
        struct playlist_track_info info;
        if(playlist_get_track_info(NULL, tracknum, &info) < 0) {
            return false;
        }
        /* The database first: a dock listing a playlist asks for every
         * track, and the file is a parse each. A file neither can read
         * leaves id3 cleared, and goes with empty tags. */
        if(!tagcache_fill_tags(id3, info.filename)) {
            get_metadata(id3, -1, info.filename);
        }
    } else {
        const struct mp3entry* current = audio_current_track();
        if(current == NULL) {
            return false;
        }
        /* a copy whose strings are its own: playback rewrites the live one */
        copy_mp3entry(id3, current);
    }
    return true;
}

IAPBool iap_platform_get_indexed_track_info(struct IAPContext* iap_ctx, uint32_t index, struct IAPPlatformTrackInfo* info) {
    struct Platform* plt = iap_ctx->platform;

    struct playlist_track_info track;
    /* 3 KB, and only the USB thread asks: off its stack, which the metadata
     * parse below already strains */
    static struct mp3entry     id3;
    check_act(playlist_get_track_info(NULL, index, &track) == 0, return iap_false);
    check_act(get_trackinfo(index, &id3), return iap_false);

    if(info->total_ms != NULL) {
        *info->total_ms = id3.length;
    }
    if(info->caps != NULL) {
        *info->caps = track_caps(plt, index, &id3);
    }
    if(info->chapter_count != NULL) {
        *info->chapter_count = iap_chapter_count(&id3);
    }
    if(info->release_date != NULL) {
        /* a year only, as 1 January */
        const bool year = id3.year > 0;
        memset(info->release_date, 0, sizeof(*info->release_date));
        info->release_date->year  = year ? id3.year : 0;
        info->release_date->month = year ? 1 : 0;
        info->release_date->day   = year ? 1 : 0;
    }
    if(info->genre != NULL) {
        const char* s = id3.genre_string ? id3.genre_string : "";
        check_act(iap_span_append(info->genre, s, strlen(s) + 1), return iap_false);
    }
    /* A tag the track does not carry is NULL, and goes as an empty string */
    if(info->artist != NULL) {
        const char* s = id3.artist ? id3.artist : "";
        check_act(iap_span_append(info->artist, s, strlen(s) + 1), return iap_false);
    }
    if(info->composer != NULL) {
        const char* s = id3.composer ? id3.composer : "";
        check_act(iap_span_append(info->composer, s, strlen(s) + 1), return iap_false);
    }
    if(info->album != NULL) {
        const char* s = id3.album ? id3.album : "";
        check_act(iap_span_append(info->album, s, strlen(s) + 1), return iap_false);
    }
    if(info->title != NULL) {
        const char* s = id3.title ? id3.title : "";
        check_act(iap_span_append(info->title, s, strlen(s) + 1), return iap_false);
    }
    return iap_true;
}

IAPBool iap_platform_set_playing_track(struct IAPContext* iap_ctx, uint32_t index) {
    (void)iap_ctx;
    /* audio_skip() locks up on an offset past the end rather than refusing it */
    check_act(index < (uint32_t)playlist_amount(), return iap_false);
    /* stopped, a skip has nothing to move, and audio_skip() drops it */
    if(!(audio_status() & AUDIO_STATUS_PLAY)) {
        return iap_library_start((playlist_get_first_index(NULL) + index) % playlist_amount());
    }
    audio_skip((int)index - (playlist_get_display_index() - 1));
    return iap_true;
}

/* The library browsed from an accessory lives in apps-ipod (iap_library.h);
 * only the Queue's tracks are named and chosen here. */
IAPBool iap_platform_get_db_count(struct IAPContext* iap_ctx, uint8_t type, uint32_t* count) {
    (void)iap_ctx;
    return iap_library_count(type, count);
}

IAPBool iap_platform_get_db_record(struct IAPContext* iap_ctx, uint8_t type, uint32_t index, struct IAPSpan* name) {
    struct IAPSpan saved = *name;
    if(type == IAPDatabaseType_Track && iap_library_tracks_are_queue()) {
        struct IAPPlatformTrackInfo info = {.title = name};
        if(iap_platform_get_indexed_track_info(iap_ctx, index, &info)) {
            return iap_true;
        }
    } else if(name->size > 0 && iap_library_name(type, index, (char*)name->ptr, name->size)) {
        return iap_span_alloc(name, strlen((char*)name->ptr) + 1) != NULL;
    }
    /* a record that cannot be read goes with an empty name */
    *name = saved;
    return iap_span_append(name, "", 1);
}

IAPBool iap_platform_select_db_record(struct IAPContext* iap_ctx, uint8_t type, uint32_t index, uint8_t sort) {
    if(iap_library_building()) {
        /* an accessory asking again while the Queue is built */
        return iap_true;
    }
    if(type == IAPDatabaseType_Track && iap_library_tracks_are_queue()) {
        return iap_platform_set_playing_track(iap_ctx, index);
    }
    return iap_library_select(type, index, sort);
}

void iap_platform_reset_db_selection(struct IAPContext* iap_ctx) {
    (void)iap_ctx;
    iap_library_reset();
}

IAPBool iap_platform_set_position(struct IAPContext* iap_ctx, uint32_t pos_ms) {
    (void)iap_ctx;
    if(!(audio_status() & AUDIO_STATUS_PLAY)) {
        return iap_false;
    }
    audio_pre_ff_rewind();
    audio_ff_rewind(pos_ms);
    return iap_true;
}

/* Muted is the lowest volume, until the next change of volume, and is
 * reported as level 0, muted, as the serial side reports it */
void iap_platform_set_volume(struct IAPContext* iap_ctx, uint8_t volume, IAPBool muted) {
    const int min = sound_min(SOUND_VOLUME);
    const int max = sound_max(SOUND_VOLUME);
    if(muted) {
        sound_set_volume(min);
        iap_notify_volume(iap_ctx, 0, iap_true);
        return;
    }
    global_status.volume = min + (volume * (max - min) + 127) / 255;
    setvol();
}

IAPBool iap_platform_get_track_chapter(struct IAPContext* iap_ctx, uint32_t track, uint32_t index, struct IAPPlatformChapter* chapter) {
    (void)iap_ctx;
    struct iap_chapter_info info;
    if(!(audio_status() & AUDIO_STATUS_PLAY) || (int)track != playlist_get_display_index() - 1 ||
       !iap_chapter_at(audio_current_track(), index, &info)) {
        return iap_false;
    }
    chapter->index      = info.index;
    chapter->count      = info.count;
    chapter->offset_ms  = info.offset_ms;
    chapter->length_ms  = info.length_ms;
    chapter->elapsed_ms = info.elapsed_ms;
    if(chapter->name != NULL) {
        return iap_span_append(chapter->name, info.name, strlen(info.name) + 1);
    }
    return iap_true;
}

void iap_platform_chapter_tick(struct IAPContext* ctx) {
    struct iap_chapter_info info;
    const bool              has = iap_current_chapter(&info);
    iap_notify_chapter_index(ctx, has ? info.index : 0xFFFFFFFF, has ? info.count : 0);
}

/* Here rather than in the playback callbacks, so that every route to a new
 * track is seen, and the art check is never asked from the audio thread. An
 * art check still pending reads as no art, and its answer as a change. */
void iap_platform_track_tick(struct IAPContext* ctx) {
    struct Platform* plt = ctx->platform;
    struct mp3entry* id3 = audio_current_track();
    if(id3 == NULL || !(audio_status() & AUDIO_STATUS_PLAY)) {
        return;
    }

    iap_platform_track_id(ctx);

    const uint32_t caps = track_caps(plt, playlist_get_display_index() - 1, id3);
    if(caps != plt->track_caps) {
        plt->track_caps = caps;
        iap_notify_track_caps(ctx, caps);
    }
}

void iap_platform_track_id(struct IAPContext* ctx) {
    struct Platform* plt = ctx->platform;
    struct mp3entry* id3 = audio_current_track();
    if(id3 == NULL) {
        return;
    }

    const uint64_t key = iap_library_key(id3->path);
    if(key != plt->track_key) {
        plt->track_key = key;
        iap_notify_track_unique_id(ctx, key);
    }
}

IAPBool iap_platform_open_artwork(struct IAPContext* iap_ctx, uint32_t index, struct IAPPlatformArtwork* artwork) {
    struct Platform* plt   = iap_ctx->platform;
    const int        cache = iap_artwork_check(index);
    if(cache == USB_LOG_IAP_ART_CACHE_OK &&
       iap_artwork_load(index, IAP_ARTWORK_WIDTH, cached_art, sizeof(cached_art))) {
        artwork->color  = iap_true;
        artwork->width  = IAP_ARTWORK_WIDTH;
        artwork->height = IAP_ARTWORK_HEIGHT;
        artwork->opaque = ART_CACHED;
        usb_log(USB_LOG_IAP_ART, USB_LOG_IAP_ART_SENT, index, cache, 0);
        return iap_true;
    }
    const int      hid = slot_art(plt, index) ? playback_current_aa_hid(plt->aa_slot) : -1;
    struct bitmap* bmp;
    if(hid < 0 || bufgetdata(hid, 0, (void*)&bmp) <= 0) {
        usb_log(USB_LOG_IAP_ART, USB_LOG_IAP_ART_REFUSED, index, cache, 0);
        return iap_false;
    }
    artwork->color  = iap_true;
    artwork->width  = bmp->width;
    artwork->height = bmp->height;
    artwork->opaque = hid;
    usb_log(USB_LOG_IAP_ART, USB_LOG_IAP_ART_SENT, index, cache, 1);
    return iap_true;
}

IAPBool iap_platform_get_artwork_ptr(struct IAPContext* iap_ctx, struct IAPPlatformArtwork* artwork, struct IAPSpan* span) {
    struct Platform* plt = iap_ctx->platform;

    if(artwork->opaque == ART_CACHED) {
        span->ptr  = (uint8_t*)cached_art;
        span->size = sizeof(cached_art);
        return iap_true;
    }

    /* check the albumart has not reloaded */
    /* FIXME: not a correct check due to possibility of hid confliction */
    const int hid = playback_current_aa_hid(plt->aa_slot);
    check_act(hid == (int)artwork->opaque, return iap_false);

    struct bitmap* bmp;
    /* more checks */
    check_act(bufgetdata(hid, 0, (void*)&bmp) > 0, return iap_false);
    check_act(bmp->width == artwork->width && bmp->height == artwork->height, return iap_false);

    span->ptr  = bmp->data;
    span->size = bmp->width * bmp->height * 2;
    return iap_true;
}

IAPBool iap_platform_close_artwork(struct IAPContext* iap_ctx, struct IAPPlatformArtwork* artwork) {
    (void)iap_ctx;
    (void)artwork;
    return iap_true;
}

void iap_platform_dump_hex(const void* ptr, size_t size) {
    if(ptr == NULL) {
        logf("(null)");
        return;
    }

#if DEBUG_HEXDUMP_NOLIMIT != 1
    size = MIN(size, 32);
#endif

    static const char chars[] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};

    char line[4 * (8 + 1) + 1];
    for(size_t l = 0; l * 16 < size; l += 1) {
        char* c = line;
        for(size_t b = 0; b < 4; b += 1) {
            for(size_t i = 0; i < 4; i += 1) {
                size_t index = l * 16 + b * 4 + i;
                if(index >= size) {
                    break;
                }
                *c++ = chars[((uint8_t*)ptr)[index] >> 4];
                *c++ = chars[((uint8_t*)ptr)[index] & 0xF];
            }
            *c++ = ' ';
        }
        *c++ = '\0';
        logf("%04X: %s", l * 16, line);
    }
}

IAPBool iap_platform_on_acc_samprs_received(struct IAPContext* iap_ctx, struct IAPSpan* samprs) {
    (void)iap_ctx;

    check_act(iap_audio_accessory_rates(samprs), return iap_false);
    return iap_platform_take_sink() ? iap_true : iap_false;
}

bool iap_platform_take_sink(void) {
    check_act(mixer_switch_sink(PCM_SINK_IAP), return false);
    usb_iap_end_reset_hold(false);
    iap_audio_connected();
    queue_broadcast(SYS_ACCESSORY_CONNECTED, 0);
    return true;
}

void iap_platform_on_audio_attrs_ack(struct IAPContext* iap_ctx, IAPBool success) {
    (void)iap_ctx;
    iap_audio_attrs_ack(success);
}

/* Into the USB log eight bytes a line, hex and text, to read an accessory's
 * name and versions in place */
void iap_platform_on_acc_info(struct IAPContext* iap_ctx, const struct IAPSpan* info) {
    (void)iap_ctx;
    const size_t n = MIN(info->size, 64);
    for(size_t off = 0; off < n; off += 8) {
        uint32_t c = 0, d = 0;
        for(size_t i = 0; i < 4; i++) {
            c = c << 8 | (off + i < n ? info->ptr[off + i] : 0);
            d = d << 8 | (off + 4 + i < n ? info->ptr[off + 4 + i] : 0);
        }
        usb_log(USB_LOG_IAP2_PARAMS, MIN(n - off, 8), off, c, d);
    }
}

uint8_t _iap_convert_play_status(int rb_audio_status) {
    if(rb_audio_status & AUDIO_STATUS_PAUSE) {
        return IAPIPodStatePlayStatus_PlaybackPaused;
    } else if(rb_audio_status & AUDIO_STATUS_PLAY) {
        return IAPIPodStatePlayStatus_Playing;
    } else {
        return IAPIPodStatePlayStatus_PlaybackStopped;
    }
}

uint8_t _iap_convert_volume(int rb_volume) {
    return normalize_8(rb_volume, sound_min(SOUND_VOLUME), sound_max(SOUND_VOLUME));
}

uint8_t _iap_convert_shuffle_state(bool rb_state) {
    return rb_state ? IAPIPodStateShuffleSettingState_Tracks : IAPIPodStateShuffleSettingState_Off;
}

uint8_t _iap_convert_repeat_state(int rb_state) {
    static const uint8_t table[] = {
        [REPEAT_OFF]     = IAPIPodStateRepeatSettingState_Off,
        [REPEAT_ALL]     = IAPIPodStateRepeatSettingState_All,
        [REPEAT_ONE]     = IAPIPodStateRepeatSettingState_One,
        [REPEAT_SHUFFLE] = IAPIPodStateRepeatSettingState_All,
#ifdef AB_REPEAT_ENABLE
        [REPEAT_AB] = IAPIPodStateRepeatSettingState_One,
#endif
    };

    check_act(rb_state < ARRAY_SIZE(table), return iap_false);
    return table[rb_state];
}

uint8_t _iap_convert_battery_level(int rb_battery_level) {
    return 0xFF * rb_battery_level / 100;
}

uint8_t _iap_convert_charge_status(enum charge_state_type rb_charge_state) {
    switch(rb_charge_state) {
    case CHARGING:
        return IAPIPodStatePowerState_ExternalCharging;
    case TOPOFF:
    case TRICKLE:
        return IAPIPodStatePowerState_ExternalCharged;
        break;
    default:
        return IAPIPodStatePowerState_Internal;
    }
}

void _iap_convert_datetime(struct tm* rb_time, struct IAPDateTime* time) {
    time->year    = rb_time->tm_year + 1900;
    time->month   = rb_time->tm_mon + 1;
    time->day     = rb_time->tm_mday;
    time->hour    = rb_time->tm_hour;
    time->minute  = rb_time->tm_min;
    time->seconds = rb_time->tm_sec;
}
