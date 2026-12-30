/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/wps.c
 * Copyright (C) 2002 Jerome Kuptz
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The While Playing Screen: the playback UI loop. Handles all playback
 * input and drives the skin engine to repaint; the layout itself lives in
 * skin/.
 *
 * This file owns behaviour, not appearance. It decides what a button does and
 * when a repaint is needed; what the screen looks like is entirely the .wps
 * skin's business. So there is almost no drawing here -- the loop asks the
 * skin engine to render and the skin pulls whatever values it wants through
 * the tag callbacks in skin/.
 *
 * gui_wps_show() is the loop and is most of the file. Entering and leaving
 * the WPS is not just a screen push: the theme is torn down and restored
 * around it (gwps_enter_wps / gwps_leave_wps), because the WPS owns the whole
 * display including the status bar.
 *
 * Parts, in order:
 *   - state init and the track-change event hook
 *   - seeking: ff/rewind, track skip, the "hop" by time or track, and Scrub
 *   - backlight and LCD activation handling
 *   - entering and leaving: theme teardown, restore, and exit paths
 *   - gui_wps_show(): the input loop, one case per action
 *   - gui_wps_show_line_in(): the screen while the USB sound card plays
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "string-extra.h"
#include <stdlib.h>
#include "config.h"

#include "system.h"
#include "file.h"
#include "lcd.h"
#include "font.h"
#include "backlight.h"
#include "rbpaths.h"
#include "input/action.h"
#include "button.h"         /* button_apply_acceleration */
#include "kernel.h"
#include "files/filetypes.h"
#include "settings/settings.h"
#include "skin/skin_engine.h"
#include "audio.h"
#include "usb.h"
#include "audio/play_status.h"
#include "storage.h"
#include "track_info.h"
#include "playlist/playlist.h"
#include "draw/icon_bitmaps.h"
#include "lang.h"
#include "metadata/book_resume.h"
#include "screens/browse/book_shelf.h"   /* the bookmark actions */
#include "system/activity.h"
#include "system/app_util.h"
#include "audio/sound_feedback.h"
#include "system/shutdown.h"
#include "system/volume.h"
#include "sound.h"
#include "screens/context_menu.h"
#include "screens/settings/exported_settings.h"  /* theme_toggle_press */
#include "screens/settings/sound_profiles.h"
#include "audio/ab_repeat.h"
#include "audio/playback.h"
#include "widgets/splash.h"
#include "metadata/cuesheet.h"
#include "ata_idle_notify.h"
#include "idle_sleep.h"     /* idle_sleep_keep_press */
#include "root_menu.h"
#include "screens/covers/album_covers.h"
#include "speech/announce.h"
#include "skin/backdrop.h"
#include "quick_screen.h"
#include "screens/shortcuts.h"
#include "system/appevents.h"
#include "draw/viewport.h"
#include "draw/transition.h"
#include "audio/pcmbuf.h"
#include "widgets/option_select.h"
#include "playlist/viewer.h"
#include "playlist/stations.h"
#include "wps.h"
#include "skin/statusbar_skinned.h"
#include "database/sound_mix.h"
#include "database/tagcache.h"
#include "metadata.h"
#include "skin/wps_internals.h"
#include "speech/talk.h"
#include "audio/spoken_speed.h"   /* spoken_word_track, the rewinds */
#ifdef USB_ENABLE_AUDIO
#include "usbstack/usb_audio.h"   /* whether the sound card streams */
#endif

#define FF_REWIND_MAX_PERCENT 3 /* cap ff/rewind step size at max % of file */
                                /* 3% of 30min file == 54s step size */
#define MIN_FF_REWIND_STEP 500

static struct wps_state wps_state;

static void track_info_callback(unsigned short id, void *param);

#define WPS_DEFAULTCFG WPS_DIR "/rockbox_default.wps"
#define DEFAULT_WPS(screen) (WPS_DEFAULTCFG)

char* wps_default_skin(enum screen_type screen)
{
    static char *skin_buf[NB_SCREENS] = {
            "%X(d)\n"
            "%s%?it<%?in<%in. |>%it|%fn>\n"
            "%s%?ia<%ia|%?d(2)<%d(2)|%(root%)>>\n"
            "%s%?id<%id|%?d(1)<%d(1)|%(root%)>> %?iy<%(%iy%)|>\n\n"
            "%al%pc/%pt%ar[%pp:%pe]\n"
            "%fbkBit %?fv<avg|> %?iv<%(id3v%iv%)|%(no id3%)>\n"
            "%pb\n%pm\n",
        };
    return skin_buf[screen];
}

static void update_non_static(void)
{
    FOR_NB_SCREENS(i)
        skin_update(WPS, i, SKIN_REFRESH_NON_STATIC);
}

void wps_do_action(enum wps_do_action_type action, bool updatewps)
{
    announce_user_pause();

    if (action == WPS_PLAYPAUSE) /* toggle the status */
    {
        struct wps_state *state = get_wps_state();
        if (state->paused)
            action = WPS_PLAY;

        state->paused = !state->paused;
    }

    if (action == WPS_PLAY) /* unpause_action */
    {
        audio_resume();
    }
    else /* WPS_PAUSE pause_action */
    {
        audio_pause();

        int rewind = spoken_pause_rewind(audio_current_track());

        if (rewind) {
            unsigned long elapsed = audio_current_track()->elapsed;
            long newpos = elapsed - (rewind * 1000);

            audio_pre_ff_rewind();
            audio_ff_rewind(newpos > 0 ? newpos : 0);
        }
        if (action == WPS_PLAYPAUSE)
        {
            settings_save();
        }

        /* A book is usually left paused rather than stopped. */
        book_resume_save();
    }

    /* Bugfix only do a skin refresh if in one of the below screens */
    enum current_activity act = get_current_activity();

    bool refresh = (act == ACTIVITY_FM ||
                    act == ACTIVITY_WPS ||
                    act == ACTIVITY_RECORDING);

    if (updatewps && refresh)
        update_non_static();
}


static bool ffwd_rew(int button, bool seek_from_end)
{
    unsigned int step = 0;     /* current ff/rewind step */
    unsigned int max_step = 0; /* maximum ff/rewind step */
    int ff_rewind_count = 0;   /* current ff/rewind count (in ticks) */
    int direction = -1;         /* forward=1 or backward=-1 */
    bool exit = false;
    bool usb = false;
    bool ff_rewind = false;
    const long ff_rw_accel = (global_settings.ff_rewind_accel + 3);
    struct wps_state *gstate = get_wps_state();
    struct mp3entry *old_id3 = gstate->id3;

    if (button == ACTION_NONE)
    {
        play_status_set_ffmode(0);
        return usb;
    }
    while (!exit)
    {
        struct mp3entry *id3 = gstate->id3;
        if (id3 != old_id3)
        {
            ff_rewind = false;
            ff_rewind_count = 0;
            old_id3 = id3;
        }
        if (id3 && seek_from_end)
            id3->elapsed = id3->length;

        switch ( button )
        {
            case ACTION_WPS_SEEKFWD:
                 direction = 1;
                 /* Fallthrough */
            case ACTION_WPS_SEEKBACK:
                if (ff_rewind)
                {
                    if (direction == 1)
                    {
                        /* fast forwarding, calc max step relative to end */
                        max_step = (id3->length -
                                    (id3->elapsed +
                                     ff_rewind_count)) *
                                     FF_REWIND_MAX_PERCENT / 100;
                    }
                    else
                    {
                        /* rewinding, calc max step relative to start */
                        max_step = (id3->elapsed + ff_rewind_count) *
                                   FF_REWIND_MAX_PERCENT / 100;
                    }

                    max_step = MAX(max_step, MIN_FF_REWIND_STEP);

                    if (step > max_step)
                        step = max_step;

                    ff_rewind_count += step * direction;

                    /* smooth seeking by multiplying step by: 1 + (2 ^ -accel) */
                    step += step >> ff_rw_accel;
                }
                else
                {
                    if ((audio_status() & AUDIO_STATUS_PLAY) && id3 && id3->length )
                    {
                        audio_pre_ff_rewind();
                        if (direction > 0)
                            play_status_set_ffmode(STATUS_FASTFORWARD);
                        else
                            play_status_set_ffmode(STATUS_FASTBACKWARD);

                        ff_rewind = true;

                        step = 1000 * global_settings.ff_rewind_min_step;
                    }
                    else
                        break;
                }

                if (direction > 0) {
                    if ((id3->elapsed + ff_rewind_count) > id3->length)
                        ff_rewind_count = id3->length - id3->elapsed;
                }
                else {
                    if ((int)(id3->elapsed + ff_rewind_count) < 0)
                        ff_rewind_count = -id3->elapsed;
                }

                /* set the wps state ff_rewind_count so the progess info
                   displays corectly */
                gstate->ff_rewind_count = ff_rewind_count;

                FOR_NB_SCREENS(i)
                {
                    skin_update(WPS, i,
                                SKIN_REFRESH_PLAYER_PROGRESS |
                                SKIN_REFRESH_DYNAMIC);
                }

                break;

            case ACTION_WPS_STOPSEEK:
                id3->elapsed = id3->elapsed + ff_rewind_count;
                audio_ff_rewind(id3->elapsed);
                gstate->ff_rewind_count = 0;
                ff_rewind = false;
                play_status_set_ffmode(0);
                exit = true;
                break;

            default:
                if(default_event_handler(button) == SYS_USB_CONNECTED) {
                    play_status_set_ffmode(0);
                    usb = true;
                    exit = true;
                }
                break;
        }
        if (!exit)
        {
            button = get_action(CONTEXT_WPS|ALLOW_SOFTLOCK,TIMEOUT_BLOCK);
            if (button != ACTION_WPS_SEEKFWD
                && button != ACTION_WPS_SEEKBACK
                && button != 0 && !IS_SYSEVENT(button))
                button = ACTION_WPS_STOPSEEK;
        }
    }
    /* where it landed */
    if (!usb && global_settings.talk_menu && get_wps_state()->id3)
        talk_value(get_wps_state()->id3->elapsed / 1000, UNIT_TIME, false);
    return usb;
}

static void gwps_caption_backlight(struct wps_state *state)
{
    if (state->id3)
    {
        if (global_settings.caption_backlight)
        {
            /* turn on backlight n seconds before track ends, and turn it off n
               seconds into the new track. n == backlight_timeout, or 5s */
            int n = global_settings.backlight_timeout * 1000;

            if ( n < 1000 )
                n = 5000; /* use 5s if backlight is always on or off */

            if (((state->id3->elapsed < 1000) ||
                 ((state->id3->length - state->id3->elapsed) < (unsigned)n)) &&
                (state->paused == false))
                backlight_on();
        }
    }
}

static void change_dir(int direction)
{
    if (global_settings.prevent_skip)
        return;

    if (direction < 0)
        audio_prev_dir();
    else if (direction > 0)
        audio_next_dir();
    /* prevent the next dir to immediatly start being ffw'd */
    action_wait_for_release();
}

enum peek_result
{
    PEEK_END,       /* past either end of the playlist */
    PEEK_UNKNOWN,   /* a track the database's RAM copy does not have */
    PEEK_FOUND,
};

/* The album of the playlist entry steps away, "" when it has none. Read from
 * the RAM copy only: anything else opens the file, on the UI thread. */
static enum peek_result peek_album(int steps, char *album, size_t size)
{
    static struct mp3entry id3;
    static char buf[MAX_PATH];
    const char *name = playlist_peek(steps, buf, sizeof(buf));

    if (!name)
        return PEEK_END;
    if (!tagcache_fill_tags(&id3, name))
        return PEEK_UNKNOWN;
    strlcpy(album, id3.album ? id3.album : "", size);
    return PEEK_FOUND;
}

/* Skips by album tag rather than by folder, so it works however the
 * playlist was built: forward to the first track of the next album, or back
 * to the first track of the one before the current album. Each step reads
 * the database's RAM copy, so without one it skips by folder instead; a
 * track the copy lacks counts as another album. It looks no further than
 * ALBUM_SCAN_MAX tracks. */
#define ALBUM_SCAN_MAX 200

static void change_album(int direction)
{
    struct wps_state *state = get_wps_state();
    int amount = MIN(playlist_amount(), ALBUM_SCAN_MAX);
    /* UI thread only, and off its stack */
    static char current[MAX_PATH];
    static char album[MAX_PATH];
    int steps = direction;
    enum peek_result peek = PEEK_END;

    if (global_settings.prevent_skip || !state->id3)
        return;
    if (!tagcache_is_in_ram())
    {
        change_dir(direction);
        return;
    }
    strlcpy(current, state->id3->album ? state->id3->album : "",
            sizeof(current));

    while (abs(steps) < amount)
    {
        peek = peek_album(steps, album, sizeof(album));
        if (peek == PEEK_END)
            return;
        if (peek == PEEK_UNKNOWN || strcmp(album, current))
            break;
        steps += direction;
    }
    if (abs(steps) >= amount)
        return;

    /* An unknown track is an album of one, so only a named one is walked
     * back to its first track */
    if (direction < 0 && peek == PEEK_FOUND)
    {
        strlcpy(current, album, sizeof(current));
        while (abs(steps - 1) < amount
               && peek_album(steps - 1, album, sizeof(album)) == PEEK_FOUND
               && !strcmp(album, current))
            steps--;
    }

    audio_skip(steps);
    action_wait_for_release();
}

static void prev_track(unsigned long skip_thresh)
{
    struct wps_state *state = get_wps_state();
    if (state->id3->elapsed < skip_thresh)
    {
        audio_prev();
        return;
    }
    else
    {
        if (state->id3->cuesheet)
        {
            curr_cuesheet_skip(state->id3->cuesheet, -1, state->id3->elapsed);
            return;
        }

        audio_pre_ff_rewind();
        audio_ff_rewind(0);
    }
}

static void next_track(void)
{
    struct wps_state *state = get_wps_state();
    /* take care of if we're playing a cuesheet */
    if (state->id3->cuesheet)
    {
        if (curr_cuesheet_skip(state->id3->cuesheet, 1, state->id3->elapsed))
        {
            /* if the result was false, then we really want
               to skip to the next track */
            return;
        }
    }

    audio_next();
}

static void play_hop(int direction)
{
    struct wps_state *state = get_wps_state();
    struct cuesheet *cue = state->id3->cuesheet;
    int length = global_settings.spoken_skip_length != -2
                 && spoken_word_track(state->id3)
                 ? global_settings.spoken_skip_length
                 : global_settings.skip_length;
    long step = length*1000;
    long elapsed = state->id3->elapsed;
    long remaining = state->id3->length - elapsed;

    /* if cuesheet is active, then we want the current tracks end instead of
     * the total end */
    if (cue && (cue->curr_track_idx+1 < cue->track_count))
    {
        int next = cue->curr_track_idx+1;
        struct cue_track_info *t = &cue->tracks[next];
        remaining = t->offset - elapsed;
    }

    if (step < 0)
    {
        if (direction < 0)
        {
            prev_track(DEFAULT_SKIP_THRESH);
            return;
        }
        else if (remaining < DEFAULT_SKIP_THRESH*2)
        {
            next_track();
            return;
        }
        else
            elapsed += (remaining - DEFAULT_SKIP_THRESH*2);
    }
    else if (!global_settings.prevent_skip &&
           (!step ||
            (direction > 0 && step >= remaining) ||
            (direction < 0 && elapsed < DEFAULT_SKIP_THRESH)))
    {   /* Do normal track skipping */
        if (direction > 0)
            next_track();
        else if (direction < 0)
        {
            if (step > 0 && global_settings.rewind_across_tracks && elapsed < DEFAULT_SKIP_THRESH && playlist_check(-1))
            {
                bool audio_paused = (audio_status() & AUDIO_STATUS_PAUSE)?true:false;
                if (!audio_paused)
                    audio_pause();
                audio_prev();
                audio_ff_rewind(-step);
                if (!audio_paused)
                    audio_resume();
                return;
            }

            prev_track(DEFAULT_SKIP_THRESH);
        }
        return;
    }
    else if (direction == 1 && step >= remaining)
    {
        system_sound_play(SOUND_TRACK_NO_MORE);
        return;
    }
    else if (direction == -1 && elapsed < step)
    {
        elapsed = 0;
    }
    else
    {
        elapsed += step * direction;
    }
    audio_pre_ff_rewind();
    audio_ff_rewind(elapsed);
}

/* Scrub, as Select does on Apple's firmware: the wheel moves the play
 * position. The music plays on until the wheel rests, then jumps there, so a
 * turn is one seek rather than one per click. The progress tags draw the
 * target through ff_rewind_count, which they add to the elapsed time. */
#define SCRUB_SETTLE    (HZ*4/10)   /* the wheel still this long: seek */
#define SCRUB_IDLE      (HZ*5)      /* no button this long: scrubbing ends */
#define SCRUB_STEPS     200         /* one click moves length / SCRUB_STEPS */

static struct
{
    bool on;
    bool pending;           /* a target not yet sought to */
    long target;            /* ms into the track */
    long last_turn;
    long last_input;
    unsigned int track;     /* track_changes at the start */
} scrub;

/* Counts track changes, which end a scrub: state->id3 is the same pointer
 * for every track */
static unsigned int track_changes;

bool wps_scrubbing(void)
{
    return scrub.on;
}

static bool scrub_start(void)
{
    struct wps_state *state = get_wps_state();

    if (global_settings.party_mode || !state->id3 || !state->id3->length)
        return false;
    scrub.on = true;
    scrub.pending = false;
    scrub.track = track_changes;
    scrub.last_input = current_tick;
    return true;
}

/* Seeks to the target, if the wheel has moved it */
static void scrub_seek(void)
{
    struct wps_state *state = get_wps_state();

    if (scrub.pending && state->id3 && scrub.track == track_changes)
    {
        state->id3->elapsed = scrub.target;
        audio_pre_ff_rewind();
        audio_ff_rewind(scrub.target);
        if (global_settings.talk_menu)
            talk_value(scrub.target / 1000, UNIT_TIME, false);
    }
    scrub.pending = false;
    state->ff_rewind_count = 0;
}

/* 'seek' false drops a target the wheel had not yet reached */
static void scrub_end(bool seek)
{
    if (!seek)
        scrub.pending = false;
    scrub_seek();
    scrub.on = false;
}

static void scrub_turn(int direction)
{
    struct wps_state *state = get_wps_state();
    long length = state->id3->length;
    long step = MAX(1000, length / SCRUB_STEPS);
    int clicks = 1;

#ifdef HAVE_WHEEL_ACCELERATION
    clicks = MAX(1, button_apply_acceleration(get_action_data()));
#endif
    if (!scrub.pending)
        scrub.target = state->id3->elapsed;
    scrub.target = MIN(MAX(scrub.target + direction * step * clicks, 0),
                       length);
    scrub.pending = true;
    scrub.last_turn = current_tick;
    state->ff_rewind_count = scrub.target - state->id3->elapsed;
}

/* A button while scrubbing. The wheel and Select are Scrub's own and Play
 * pauses as ever; anything else ends it and then does its usual thing, Menu
 * leaving as Apple's does. Left and Right drop an unsought target, so they
 * skip from where the music is. */
static long scrub_action(long button)
{
    struct wps_state *state = get_wps_state();

    if (!state->id3 || scrub.track != track_changes) /* ended under the wheel */
    {
        scrub_end(false);
        return button;
    }
    switch (button)
    {
        case ACTION_WPS_VOLUP:
        case ACTION_WPS_VOLDOWN:
            scrub.last_input = current_tick;
            scrub_turn(button == ACTION_WPS_VOLUP ? 1 : -1);
            return ACTION_NONE;
        case ACTION_WPS_BROWSE:
            scrub_end(true);
            return ACTION_NONE;
        case ACTION_WPS_PLAY:
        case ACTION_UNKNOWN:    /* a press, whose release is the action */
            scrub.last_input = current_tick;
            return button;
        case ACTION_WPS_SKIPPREV:
        case ACTION_WPS_SKIPNEXT:
        case ACTION_WPS_SEEKBACK:
        case ACTION_WPS_SEEKFWD:
        case ACTION_WPS_STOPSEEK:
            scrub_end(false);
            return button;
        case ACTION_NONE:
        case ACTION_REDRAW:
            if (scrub.pending)
            {
                if (TIME_AFTER(current_tick, scrub.last_turn + SCRUB_SETTLE))
                    scrub_seek();
                else    /* the music moves on under a still target */
                    state->ff_rewind_count = scrub.target - state->id3->elapsed;
            }
            if (TIME_AFTER(current_tick, scrub.last_input + SCRUB_IDLE))
                scrub_end(true);
            return button;
        default:
            scrub_end(true);
            return button;
    }
}

/*
 * If the user is unable to see the wps, because the display is deactivated,
 * we suppress updates until the wps is activated again (the lcd driver will
 * call this hook to issue an instant update)
 * */
static void wps_lcd_activation_hook(unsigned short id, void *param)
{
    (void)id;
    (void)param;
    skin_request_full_update(WPS);
    /* force timeout in wps main loop, so that the update is instantly */
    button_queue_post(BUTTON_NONE, 0);
}

static void gwps_leave_wps(bool theme_enabled)
{
    FOR_NB_SCREENS(i)
    {
        struct gui_wps *gwps = skin_get_gwps(WPS, i);
        gwps->display->scroll_stop();
        if (theme_enabled)
        {
            skin_backdrop_show(sb_get_backdrop(i));
            viewportmanager_theme_undo(i, skin_has_sbs(gwps));
        }
    }

    /* Play safe and unregister the hook */
    remove_event(LCD_EVENT_ACTIVATION, wps_lcd_activation_hook);
    /* unhandle statusbar update delay */
    sb_skin_set_update_delay(DEFAULT_UPDATE_DELAY);
}

static void restore_theme(void)
{
    FOR_NB_SCREENS(i)
    {
        struct gui_wps *gwps = skin_get_gwps(WPS, i);
        struct screen *display = gwps->display;
        display->scroll_stop();
        viewportmanager_theme_enable(i, skin_has_sbs(gwps), NULL);
    }
}

/*
 * display the wps on entering or restoring */
static void gwps_enter_wps(bool theme_enabled)
{
    struct gui_wps *gwps;
    struct screen *display;
    if (theme_enabled)
        restore_theme();
    FOR_NB_SCREENS(i)
    {
        gwps = skin_get_gwps(WPS, i);
        display = gwps->display;
        display->scroll_stop();
        sb_set_title_text(NULL, Icon_NOICON, i);
        /* Update the values in the first (default) viewport - in case the user
           has modified the statusbar or colour settings */
        if (display->depth > 1)
        {
            struct skin_viewport *svp = skin_find_item(VP_DEFAULT_LABEL_STRING,
                                                       SKIN_FIND_VP, gwps->data);
            if (svp)
            {
                struct viewport *vp = &svp->vp;
                vp->fg_pattern = display->get_foreground();
                vp->bg_pattern = display->get_background();
            }
        }
        /* make the backdrop actually take effect */
        skin_backdrop_show(gwps->data->backdrop_id);
        display->clear_display();
        skin_update(WPS, i, SKIN_REFRESH_ALL);

    }
    /* force statusbar/skin update since we just cleared the whole screen */
    send_event(GUI_EVENT_ACTIONUPDATE, (void*)1);
}

/* Leaving for a list: the slide away is begun while the skin still shows,
 * as gwps_leave_wps() takes it down */
static void leave_for_list(void)
{
    transition_begin(TRANSITION_BACK);
    transition_whole_screen();
    sb_skin_hold();
    gwps_leave_wps(true);
}

/* The slide is begun after the stop, which can wait on the disk for longer
 * than a transition's hold lasts */
static long do_wps_exit(long action)
{
    audio_pause();
    update_non_static();
    book_resume_save();
    audio_stop();

    ab_reset_markers();

    transition_begin(TRANSITION_BACK);
    transition_whole_screen();
    gwps_leave_wps(true);
    (void)action;
    if (global_settings.browse_current)
        return GO_TO_PREVIOUS_BROWSER;
    return GO_TO_PREVIOUS;
}

static long do_party_mode(long action)
{
    if (global_settings.party_mode)
    {
        switch (action)
        {
#ifdef ACTION_WPSAB_SINGLE
            case ACTION_WPSAB_SINGLE:
                if (!ab_repeat_mode_enabled())
                    break;
                /* Note: currently all targets use ACTION_WPS_BROWSE
                 * if mapped to any of below actions this will cause problems */
#endif
            case ACTION_WPS_PLAY:
            case ACTION_WPS_SEEKFWD:
            case ACTION_WPS_SEEKBACK:
            case ACTION_WPS_SKIPPREV:
            case ACTION_WPS_SKIPNEXT:
            case ACTION_WPS_ABSETB_NEXTDIR:
            case ACTION_WPS_ABSETA_PREVDIR:
            case ACTION_WPS_NEXT_ALBUM:
            case ACTION_WPS_PREV_ALBUM:
            case ACTION_WPS_STOP:
            case ACTION_WPS_LONG_PLAY:
                return ACTION_NONE;
                break;
            default:
                break;
        }
    }
    return action;
}

/* Album covers over the WPS, entered with the theme off. True when the WPS
 * is to be left, for the screen in *go_to. */
static bool show_album_covers(long *go_to)
{
    int ret;

    transition_begin(TRANSITION_FORWARD);
    transition_whole_screen();
    gwps_leave_wps(false);
    ret = album_covers(NULL);
    /* The carousel took the picture; this sets the way: on to an album's
     * tracks, or back to here or the root */
    transition_begin(ret == GO_TO_ALBUM_COVERS_TRACKS ? TRANSITION_FORWARD
                                                      : TRANSITION_BACK);
    if (ret == GO_TO_ALBUM_COVERS_TRACKS || ret == GO_TO_ROOT)
        *go_to = ret;
    /* audio stopped in Album covers; return to WPS
       via wpsscrn() which handles playlist resume */
    else if (!(audio_status() & AUDIO_STATUS_PLAY))
        *go_to = GO_TO_WPS;
    else
        return false;

    gwps_leave_wps(true);
    return true;
}

/* Where the context menu or a button's action leaves Now Playing for, from
 * its context_menu_show() result. False to stay. Music stopped in the menu
 * leaves for the root. */
static bool context_go_to(int retval, long *go_to)
{
    if (retval == ONPLAY_LEAVE)
        *go_to = context_menu_leave_for();
    else if (retval == ONPLAY_MAINMENU || !audio_status())
        *go_to = GO_TO_ROOT;
    else if (retval == ONPLAY_REVEAL_FILE)
        *go_to = GO_TO_FILEBROWSER;
    else if (retval == ONPLAY_GO_TO_LIBRARY)
        *go_to = GO_TO_ALBUM_COVERS_TRACKS;
    else if (retval == ONPLAY_PLAYLIST)
        *go_to = GO_TO_PLAYLIST_VIEWER;
    else
        return false;
    return true;
}

static inline int action_wpsab_single(long button)
{
/* The iPods/X5/M5 use a single button for the A-B mode markers,
   defined as ACTION_WPSAB_SINGLE in their config files. */
#ifdef ACTION_WPSAB_SINGLE
        static int wps_ab_state = 0;
        if (button == ACTION_WPSAB_SINGLE && ab_repeat_mode_enabled())
        {
            switch (wps_ab_state)
            {
                case 0: /* set the A spot */
                    button = ACTION_WPS_ABSETA_PREVDIR;
                    break;
                case 1: /* set the B spot */
                    button = ACTION_WPS_ABSETB_NEXTDIR;
                    break;
                case 2:
                    button = ACTION_WPS_ABRESET;
                    break;
            }
            wps_ab_state = (wps_ab_state+1) % 3;
        }
#endif /* def ACTION_WPSAB_SINGLE */
    return button;
}

/* The WPS can be left in two ways:
 *      a)  call a function, which draws over the wps. In this case, the wps
 *          will be still active (i.e. the below function didn't return)
 *      b)  return with a value evaluated by root_menu.c, in this case the wps
 *          is really left, and root_menu will handle the next screen
 *
 * In either way, call gwps_leave_wps(true), in order to restore the correct
 * "main screen" backdrops and statusbars
 */
long gui_wps_show(void)
{
    long button = 0;
    bool restore = true;
    bool exit = false;
    bool update = false;
    bool theme_enabled = true;
    long last_left = 0, last_right = 0;
    struct wps_state *state = get_wps_state();
    int station = stations_playing();

    ab_reset_markers();

    scrub.on = false;
    wps_state_init();
    while ( 1 )
    {
        bool audio_paused = (audio_status() & AUDIO_STATUS_PAUSE)?true:false;
        /* did someone else (i.e power thread) change audio pause mode? */
        if (state->paused != audio_paused) {
            state->paused = audio_paused;

            /* if another thread paused audio, we are probably in car mode,
               about to shut down. lets save the settings. */
            if (state->paused) {
                settings_save();
            }
        }

        if (restore)
        {
            restore = false;
            add_event(LCD_EVENT_ACTIVATION, wps_lcd_activation_hook);
        /* we remove the update delay since it's not very usable in the wps,
         * e.g. during volume changing or ffwd/rewind */
            sb_skin_set_update_delay(0);
            skin_request_full_update(WPS);
            update = true;
            /* Ahead of the first frame, which judges %Tl too. */
            skin_restart_input_timer();
            gwps_enter_wps(theme_enabled);
            theme_enabled = true;
        }
        else
        {
            gwps_caption_backlight(state);

            FOR_NB_SCREENS(i)
            {
                /* currently, all remotes are readable without backlight
                 * so still update those */
                if (lcd_active() || (i != SCREEN_MAIN))
                {
                    bool full_update = skin_do_full_update(WPS, i);
                    if (update || full_update)
                    {
                        skin_update(WPS, i, full_update ?
                                     SKIN_REFRESH_ALL : SKIN_REFRESH_NON_STATIC);
                    }
                }
            }
            update = false;
        }

        if (exit)
        {
            return do_wps_exit(button);
        }

        if (button && !IS_SYSEVENT(button) )
            storage_spin();

        /* The bar's blurred cover, a band per pass with a short wait between,
         * so that leaving finds it done. With the light off, a panel that
         * reads unlit needs only the clock and position, once a second: each
         * partial update redraws the spectrum and bars whether or not they
         * changed. */
        button = skin_wait_for_action(WPS, CONTEXT_WPS|ALLOW_SOFTLOCK,
                                      sb_skin_prefilter() ? HZ/20 :
                                      skin_screen_seen() ? HZ/5 : HZ);

        /* Exit if audio has stopped playing. This happens e.g. at end of
           playlist or if using the sleep timer. */
        if (!(audio_status() & AUDIO_STATUS_PLAY))
            exit = true;

        /* A station tuned from elsewhere while this is open, as the web page
         * tunes one, is the radio's to show, as on the way in; a paused
         * station played again here stays here */
        if (stations_playing() >= 0 && stations_playing() != station
            && !(audio_status() & AUDIO_STATUS_PAUSE)
            && !global_settings.party_mode)
        {
            gwps_leave_wps(true);
            return GO_TO_WPS;
        }
        button = do_party_mode(button); /* block select actions in party mode */

        button = action_wpsab_single(button); /* iPods/X5/M5 */

        if (scrub.on)
            button = scrub_action(button);

#ifdef HAVE_IDLE_SLEEP
        /* Held Play, acted on now and not slept on. Stop waits for the
         * release instead, so a hold into the sleep does not stop. */
        if (button == ACTION_WPS_LONG_PLAY)
        {
            if (HK_CTX_GET(0, global_settings.wps_long_press_play_action)
                == HOTKEY_STOP)
                button = ACTION_NONE;
            else
            {
                idle_sleep_keep_press();
                button = ACTION_WPS_STOP;
            }
        }
#endif

        switch(button)
        {
            /* The buttons set from one list of actions */
            case ACTION_WPS_BROWSE:
            case ACTION_WPS_MENU:
            case ACTION_WPS_STOP:   /* a long press of Play */
            case ACTION_WPS_HOTKEY:
            {
                int act = HK_CTX_GET(0, button == ACTION_WPS_BROWSE
                                        ? global_settings.wps_select_action
                                      : button == ACTION_WPS_MENU
                                        ? global_settings.wps_menu_action
                                      : button == ACTION_WPS_STOP
                                        ? global_settings.wps_long_press_play_action
                                        : global_settings.context_wps);
                long go_to;
                int ret;

                /* The remote's long press repeats while held */
                if (button == ACTION_WPS_STOP)
                    action_wait_for_release();
                /* Stop leaves through this screen's exit, which saves a
                 * book's place and the resume point. Party mode refuses it,
                 * as it refuses every way of stopping; Menu then leaves
                 * with the music playing, so the screen can still be left. */
                if (act == HOTKEY_STOP)
                {
                    if (!global_settings.party_mode)
                        exit = true;
                    else if (button == ACTION_WPS_MENU)
                    {
                        leave_for_list();
                        return GO_TO_PREVIOUS;
                    }
                    break;
                }
                /* Album Covers opens over this screen, so BACK returns here */
                if (act == HOTKEY_ALBUM_COVERS && button == ACTION_WPS_STOP)
                {
                    theme_enabled = false;
                    if (show_album_covers(&go_to))
                        return go_to;
                    restore = true;
                    break;
                }

                /* Menu leaves even when a config has set it to an action
                 * that stays */
                if (button == ACTION_WPS_MENU
                    && !(get_hotkey(act)->flags & HOTKEY_FLAG_LEAVES))
                {
                    leave_for_list();
                    return GO_TO_PREVIOUS;
                }
                if (act == HOTKEY_OFF)
                    break;
                if (act == HOTKEY_SCRUB)
                {
                    update = scrub_start();
                    break;
                }
                /* Changes the theme in place, so the screen stays */
                if (act == HOTKEY_THEME_TOGGLE)
                {
                    theme_toggle_press();
                    update = true;
                    break;
                }
                /* So too a sound profile, which only changes the sound */
                if (act == HOTKEY_NEXT_SOUND_PROFILE)
                {
                    sound_profile_next();
                    update = true;
                    break;
                }
                /* A NOSBS action's screen owns the display and turns the
                 * theme off itself, so leave without re-enabling it */
                theme_enabled = !(get_hotkey(act)->flags & HOTKEY_FLAG_NOSBS);
                if (get_hotkey(act)->flags & HOTKEY_FLAG_LEAVES)
                    leave_for_list();
                else
                    gwps_leave_wps(theme_enabled);
                ret = context_menu_wps_hotkey(state->id3->path, act);
                if (ret == ONPLAY_STOP)   /* Stop, from the actions' menu */
                {
                    if (!global_settings.party_mode)
                        exit = true;
                }
                else if (context_go_to(ret, &go_to))
                {
                    if (!theme_enabled)
                        gwps_leave_wps(true);   /* returning to the SBS */
                    return go_to;
                }
                restore = true;
            }
            break;

            case ACTION_WPS_CONTEXT:
            {
                long go_to;

                gwps_leave_wps(true);
                if (context_go_to(context_menu_show(state->id3->path,
                                      FILE_ATTR_AUDIO, CONTEXT_WPS, false,
                                      ONPLAY_NO_CUSTOMACTION), &go_to))
                    return go_to;
                restore = true;
            }
            break;

                /* play/pause */
            case ACTION_WPS_PLAY:
                wps_do_action(WPS_PLAYPAUSE, true);
                if (global_settings.talk_menu)
                    talk_id(audio_status() & AUDIO_STATUS_PAUSE
                            ? LANG_PAUSE : LANG_PLAY, false);
                break;

            case ACTION_WPS_VOLUP: /* fall through */
            case ACTION_WPS_VOLDOWN:
                if (button == ACTION_WPS_VOLUP)
                    adjust_volume(1);
                else
                    adjust_volume(-1);

                setvol();
                talk_settle();
                if (global_settings.talk_menu)
                    talk_value_decimal(sound_val2phys(SOUND_VOLUME,
                                                      global_status.volume),
                                       UNIT_DB, sound_numdecimals(SOUND_VOLUME),
                                       false);
                FOR_NB_SCREENS(i)
                {
                    skin_update(WPS, i, SKIN_REFRESH_NON_STATIC);
                }
                update = false;
                break;
            /* fast forward
                OR next dir if this is straight after ACTION_WPS_SKIPNEXT */
            case ACTION_WPS_SEEKFWD:
                if (current_tick -last_right < HZ)
                {
                    if (state->id3->cuesheet && playlist_check(1))
                    {
                        audio_next();
                    }
                    else
                    {
                        change_dir(1);
                    }
                }
                else
                    ffwd_rew(ACTION_WPS_SEEKFWD, false);
                last_right = last_left = 0;
                break;
            /* fast rewind
                OR prev dir if this is straight after ACTION_WPS_SKIPPREV,*/
            case ACTION_WPS_SEEKBACK:
                if (current_tick - last_left < HZ)
                {
                    if (state->id3->cuesheet && playlist_check(-1))
                    {
                        audio_prev();
                    }
                    else
                    {
                        change_dir(-1);
                    }
                } else if (global_settings.rewind_across_tracks
                           && get_wps_state()->id3->elapsed < DEFAULT_SKIP_THRESH
                           && playlist_check(-1))
                {
                    if (!audio_paused)
                        audio_pause();
                    audio_prev();
                    ffwd_rew(ACTION_WPS_SEEKBACK, true);
                    if (!audio_paused)
                        audio_resume();
                }
                else
                    ffwd_rew(ACTION_WPS_SEEKBACK, false);
                last_left = last_right = 0;
                break;

                /* prev / restart */
            case ACTION_WPS_SKIPPREV:
                last_left = current_tick;

                /* if we're in A/B repeat mode and the current position
                   is past the A marker, jump back to the A marker... */
                if ( ab_repeat_mode_enabled() && ab_after_A_marker(state->id3->elapsed) )
                {
                    ab_jump_to_A_marker();
                    break;
                }
                else /* ...otherwise, do it normally */
                    play_hop(-1);
                break;

                /* next
                   OR if skip length set, hop by predetermined amount. */
            case ACTION_WPS_SKIPNEXT:
                last_right = current_tick;

                /* Left this early into it, on a playlist the engine built:
                   whatever the numbers said, this one was not a match. */
                if (state->id3 != NULL)
                    sound_mix_skipped(state->id3->path,
                                      state->id3->elapsed);

                /* if we're in A/B repeat mode and the current position is
                   before the A marker, jump to the A marker... */
                if ( ab_repeat_mode_enabled() )
                {
                    if ( ab_before_A_marker(state->id3->elapsed) )
                    {
                        ab_jump_to_A_marker();
                        break;
                    }
                }
                else /* ...otherwise, do it normally */
                    play_hop(1);
                break;
                /* next / prev directories */
                /* and set A-B markers if in a-b mode */
            case ACTION_WPS_ABSETB_NEXTDIR:
                if (ab_repeat_mode_enabled())
                {
                    ab_set_B_marker(state->id3->elapsed);
                    ab_jump_to_A_marker();
                }
                else
                {
                    change_dir(1);
                }
                break;
            case ACTION_WPS_ABSETA_PREVDIR:
                if (ab_repeat_mode_enabled())
                    ab_set_A_marker(state->id3->elapsed);
                else
                {
                    change_dir(-1);
                }
                break;
            case ACTION_WPS_NEXT_ALBUM:
                change_album(1);
                break;
            case ACTION_WPS_PREV_ALBUM:
                change_album(-1);
                break;
            /* menu key functions */
            case ACTION_WPS_QUICKSCREEN:
            {
                gwps_leave_wps(true);
                bool enter_shortcuts_menu = global_settings.shortcuts_replaces_qs;
                if (!enter_shortcuts_menu)
                {
                    int ret = quick_screen_quick(button);
                    if (ret == QUICKSCREEN_IN_USB)
                        return GO_TO_ROOT;
                    else if (ret == QUICKSCREEN_GOTO_SHORTCUTS_MENU)
                        enter_shortcuts_menu = true;
                    else
                        restore = true;
                }

                if (enter_shortcuts_menu) /* enter_shortcuts_menu */
                {
                    global_status.last_screen = GO_TO_SHORTCUTMENU;
                    int ret = do_shortcut_menu(NULL);
                    return (ret == GO_TO_PREVIOUS ? GO_TO_WPS : ret);
                }
            }
            break;

                /* screen settings */

            /* reset A&B markers */
            case ACTION_WPS_ABRESET:
                if (ab_repeat_mode_enabled())
                {
                    ab_reset_markers();
                    update = true;
                }
                break;


            /* Bound only by a keymap file of the user's own */
            case ACTION_WPS_LIST_BOOKMARKS:
                gwps_leave_wps(true);
                if (book_shelf_playing_marks() == GO_TO_ROOT)
                    return GO_TO_ROOT;
                restore = true;
                break;

            case ACTION_WPS_CREATE_BOOKMARK:
                gwps_leave_wps(true);
                book_shelf_create_mark();
                restore = true;
                break;

            case ACTION_WPS_ID3SCREEN:
            {
                gwps_leave_wps(true);
                if (browse_id3(audio_current_track(),
                        playlist_get_display_index(),
                        playlist_amount(), NULL, 1, NULL))
                    return GO_TO_ROOT;
                restore = true;
            }
            break;
             /* this case is used by the softlock feature
              * it requests a full update here */
            case ACTION_REDRAW:
                skin_request_full_update(WPS);
                skin_request_full_update(CUSTOM_STATUSBAR); /* if SBS is used */
                break;
            case ACTION_NONE: /* Timeout, do a partial update */
                update = true;
                ffwd_rew(button, false); /* hopefully fix the ffw/rwd bug */
                break;
            case ACTION_WPS_VIEW_PLAYLIST:
                leave_for_list();
                return GO_TO_PLAYLIST_VIEWER;
                break;
            default:
                switch(default_event_handler(button))
                {   /* music has been stopped by the default handler */
                    case SYS_USB_CONNECTED:
                    case SYS_CALL_INCOMING:
                    case BUTTON_MULTIMEDIA_STOP:
                        gwps_leave_wps(true);
                        return GO_TO_ROOT;
                }
                update = true;
                break;
        }
    }
    return GO_TO_ROOT; /* unreachable - just to reduce compiler warnings */
}

#ifdef USB_ENABLE_AUDIO
/* Now Playing while a computer plays through the sound card: the skin shows a
 * stand-in track with playback's Line In picture as its art. Only the volume
 * and the ways out work; the screen is left when the stream stops. */
static struct mp3entry line_in_id3;

bool wps_line_in_showing(void)
{
    return get_wps_state()->id3 == &line_in_id3;
}

long gui_wps_show_line_in(void)
{
    struct wps_state *state = get_wps_state();
    bool restore = true;
    bool art_drawn = false;
    long ret = GO_TO_PREVIOUS;

    wipe_mp3entry(&line_in_id3);
    line_in_id3.title = str(LANG_USB_LINE_IN);
    line_in_id3.artist = str(LANG_SIGNAL_PATH_COMPUTER);
    line_in_id3.album = str(LANG_USB_DAC);
    state->id3 = &line_in_id3;
    state->nid3 = NULL;
    state->paused = false;
    state->ff_rewind_count = 0;
    audio_show_line_in_art(true);

    while (usb_audio_get_active() && usb_audio_get_playing())
    {
        if (restore)
        {
            restore = false;
            add_event(LCD_EVENT_ACTIVATION, wps_lcd_activation_hook);
            sb_skin_set_update_delay(0);
            skin_request_full_update(WPS);
            skin_restart_input_timer();
            gwps_enter_wps(true);
        }
        else if (lcd_active())
        {
            /* The picture loads behind the screen's first frame */
            if (!art_drawn && audio_line_in_art_loaded())
            {
                art_drawn = true;
                skin_request_full_update(WPS);
            }
            FOR_NB_SCREENS(i)
                skin_update(WPS, i, skin_do_full_update(WPS, i) ?
                            SKIN_REFRESH_ALL : SKIN_REFRESH_NON_STATIC);
        }

        long button = skin_wait_for_action(WPS, CONTEXT_WPS|ALLOW_SOFTLOCK,
                                           HZ/5);
        switch (button)
        {
            case ACTION_WPS_VOLUP:
            case ACTION_WPS_VOLDOWN:
                adjust_volume(button == ACTION_WPS_VOLUP ? 1 : -1);
                setvol();
                talk_settle();
                if (global_settings.talk_menu)
                    talk_value_decimal(sound_val2phys(SOUND_VOLUME,
                                                      global_status.volume),
                                       UNIT_DB, sound_numdecimals(SOUND_VOLUME),
                                       false);
                break;

            case ACTION_WPS_MENU:
            case ACTION_WPS_BROWSE:
                leave_for_list();
                goto out;

            case ACTION_REDRAW:
                skin_request_full_update(WPS);
                skin_request_full_update(CUSTOM_STATUSBAR);
                break;

            case ACTION_NONE:
                break;

            default:
                if (default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    gwps_leave_wps(true);
                    ret = GO_TO_ROOT;
                    goto out;
                }
                break;
        }
    }

    /* The stream stopped */
    transition_begin(TRANSITION_BACK);
    transition_whole_screen();
    gwps_leave_wps(true);
out:
    audio_show_line_in_art(false);
    state->id3 = NULL;
    return ret;
}
#endif /* USB_ENABLE_AUDIO */

struct wps_state *get_wps_state(void)
{
    return &wps_state;
}

/* From the USB and iAP threads, so it only asks for a redraw */
void wps_set_seek_preview(struct mp3entry *id3, unsigned long position)
{
    struct wps_state *state = get_wps_state();
    long offset = 0;

    if (id3 && state->id3 == id3)
        offset = (long)position - (long)id3->elapsed;
    state->ff_rewind_count = offset;
    skin_request_full_update(WPS);
}

/* this is called from the playback thread so NO DRAWING! */
static void track_info_callback(unsigned short id, void *param)
{
    struct wps_state *state = get_wps_state();

    if (id == PLAYBACK_EVENT_TRACK_CHANGE || id == PLAYBACK_EVENT_TRACK_SKIP)
        track_changes++;
    if (id == PLAYBACK_EVENT_TRACK_CHANGE || id == PLAYBACK_EVENT_CUR_TRACK_READY)
    {
        state->id3 = ((struct track_event *)param)->id3;
        state->ff_rewind_count = 0;
        if (state->id3->cuesheet)
        {
            cue_find_current_track(state->id3->cuesheet, state->id3->elapsed);
        }
    }
    else if (id == PLAYBACK_EVENT_TRACK_SKIP)
    {
        state->id3 = audio_current_track();
    }
    if (id == PLAYBACK_EVENT_NEXTTRACKID3_AVAILABLE)
        state->nid3 = audio_next_track();
    skin_request_full_update(WPS);
}

void wps_state_init(void)
{
    struct wps_state *state = get_wps_state();
    state->paused = false;
    if(audio_status() & AUDIO_STATUS_PLAY)
    {
        state->id3 = audio_current_track();
        state->nid3 = audio_next_track();
    }
    else
    {
        state->id3 = NULL;
        state->nid3 = NULL;
    }
    /* We'll be updating due to restore initialized with true */
    skin_request_full_update(WPS);
    /* add the WPS track event callbacks */
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, track_info_callback);
    add_event(PLAYBACK_EVENT_NEXTTRACKID3_AVAILABLE, track_info_callback);
    /* Use the same callback as ..._TRACK_CHANGE for when remaining handles have
       finished */
    add_event(PLAYBACK_EVENT_CUR_TRACK_READY, track_info_callback);
    add_event(PLAYBACK_EVENT_TRACK_SKIP, track_info_callback);
}
