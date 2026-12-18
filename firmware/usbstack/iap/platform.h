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
#pragma once
#include <stdint.h>

#include "libiap/datetime.h"
#include "libiap/platform.h"
#include "powermgmt.h"
#include "time.h"

#include "buffer.h"

/* usb_iap.c */
struct IAPContext* _iap_acquire_ctx(bool lock);
void               _iap_release_ctx(void);

struct Platform {
    struct IAPAllocResult            malloc_results[4]; /* allow up to 4 mallocs */
    struct IAPPlatformPendingControl pending_control;
    bool                             control_pending;

    int aa_slot;

    /* the playing track as last told to the accessory */
    uint64_t track_key;
    uint32_t track_caps;

    /* the owner's settings, put back when the accessory detaches, for a
     * change it asked to have restored on exit (-1: nothing to restore) */
    int8_t saved_repeat_mode;
    int8_t saved_shuffle;
    /* the modes the accessory set last for its session, read only while one
     * is saved: a mode other than these was chosen on the player since */
    int8_t acc_repeat_mode;
    int8_t acc_shuffle;
};

/* At disconnect: the settings the accessory changed for its session only */
void iap_platform_restore_on_exit(struct Platform* plt);

void iap_platform_seek_tick(struct IAPContext* ctx);
void iap_platform_seek_stop(struct IAPContext* ctx);
/* As a track starts: its art is looked up on the background thread */
void iap_platform_track_changed(uint32_t index);
/* Playback moves to the iAP sink, from the rates the sink offers */
bool iap_platform_take_sink(void);

/* helper functions */
uint8_t _iap_convert_play_status(int rb_audio_status);
uint8_t _iap_convert_volume(int rb_volume);
uint8_t _iap_convert_shuffle_state(bool rb_state);
uint8_t _iap_convert_repeat_state(int rb_state);
uint8_t _iap_convert_battery_level(int rb_battery_level);
uint8_t _iap_convert_charge_status(enum charge_state_type rb_charge_state);
void    _iap_convert_datetime(struct tm* rb_time, struct IAPDateTime* time);

/* Answers a play or a selection held back once playback starts, or once
 * the library has the Queue; true while one is still held. Called every
 * tick. */
bool    iap_platform_control_waits(struct IAPContext* ctx);
/* Each tick: the playing chapter, for the accessory to hear of a change */
void    iap_platform_chapter_tick(struct IAPContext* ctx);
/* Each tick: the playing track's unique ID and caps, likewise */
void    iap_platform_track_tick(struct IAPContext* ctx);
/* The playing track's unique ID, if it has changed: also called on a track
 * change, ahead of the new index */
void    iap_platform_track_id(struct IAPContext* ctx);
