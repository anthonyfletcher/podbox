/***************************************************************************
 * Original code from RockBox
 * was: apps/menus/playback_menu.c
 * Copyright (C) 2007 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Playback settings menu: shuffle, repeat, crossfade, replaygain, resume
 * and buffering options.
 ****************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <limits.h>
#include "config.h"
#include "lang.h"
#include "input/action.h"
#include "widgets/splash.h"
#include "settings/settings.h"
#include "widgets/menu.h"
#include "kernel.h"
#include "playlist/playlist.h"
#include "audio.h"
#include "metadata/cuesheet.h"
#include "system/volume.h"
#include "audio/playback.h"
#include "pcm_sampr.h"
#include "speech/talk.h"
#include "exported_settings.h"   /* the playlist and resume menus */
#include "button.h"              /* mikey_supported() */

static int setcrossfadeonexit_callback(int action,
                                       const struct menu_item_ex *this_item,
                                       struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    switch (action)
    {
        case ACTION_EXIT_MENUITEM: /* on exit */
            audio_set_crossfade(global_settings.crossfade);
            break;
    }
    return action;
}


/** Playback menu **/
MENUITEM_SETTING(shuffle_item, &global_settings.playlist_shuffle, NULL);
MENUITEM_SETTING(repeat_mode, &global_settings.repeat_mode, NULL);
MENUITEM_SETTING(play_selected, &global_settings.play_selected, NULL);

/* Short row names under Fast-Forward/Rewind; the settings keep their full
   names for the Quick Screen. */
MENUITEM_SETTING_W_LABEL(ff_rewind_accel, &global_settings.ff_rewind_accel,
                         ID2P(LANG_FFRW_ACCEL_SHORT), NULL);
MENUITEM_SETTING_W_LABEL(ff_rewind_min_step,
                         &global_settings.ff_rewind_min_step,
                         ID2P(LANG_FFRW_STEP_SHORT), NULL);
MENUITEM_SETTING(rewind_across_tracks, &global_settings.rewind_across_tracks, NULL);
MENUITEM_SETTING(resume_rewind, &global_settings.resume_rewind, NULL);
MENUITEM_SETTING(spoken_resume_rewind, &global_settings.spoken_resume_rewind,
                 NULL);
MENUITEM_SETTING(pause_rewind, &global_settings.pause_rewind, NULL);
MENUITEM_SETTING(spoken_pause_rewind, &global_settings.spoken_pause_rewind,
                 NULL);
MAKE_MENU(ff_rewind_settings_menu, ID2P(LANG_WIND_MENU), 0, Icon_NOICON,
          &ff_rewind_min_step, &ff_rewind_accel, &rewind_across_tracks,
          &resume_rewind, &spoken_resume_rewind, &pause_rewind,
          &spoken_pause_rewind);
static int buffermargin_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    switch (action)
    {
        case ACTION_EXIT_MENUITEM: /* on exit */
            audio_set_buffer_margin(global_settings.buffer_margin);
            break;
    }
    return action;
}
MENUITEM_SETTING(buffer_margin, &global_settings.buffer_margin,
                 buffermargin_callback);
MENUITEM_SETTING(fade_on_stop, &global_settings.fade_on_stop, NULL);
MENUITEM_SETTING(single_mode, &global_settings.single_mode, NULL);

/* crossfade submenu: the fade rows show only while crossfade is on */
static int crossfade_row(int action, const struct menu_item_ex *this_item,
                         struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    return action == ACTION_REQUEST_MENUITEM && global_settings.crossfade == 0 ?
           ACTION_EXIT_MENUITEM : action;
}

static int crossfade_exit_row(int action, const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    if (action == ACTION_REQUEST_MENUITEM)
        return crossfade_row(action, this_item, this_list);
    return setcrossfadeonexit_callback(action, this_item, this_list);
}

MENUITEM_SETTING(crossfade, &global_settings.crossfade, setcrossfadeonexit_callback);
MENUITEM_SETTING(crossfade_fade_in_delay,
    &global_settings.crossfade_fade_in_delay, crossfade_row);
MENUITEM_SETTING(crossfade_fade_in_duration,
    &global_settings.crossfade_fade_in_duration, crossfade_row);
MENUITEM_SETTING(crossfade_fade_out_delay,
    &global_settings.crossfade_fade_out_delay, crossfade_exit_row);
MENUITEM_SETTING(crossfade_fade_out_duration,
    &global_settings.crossfade_fade_out_duration, crossfade_exit_row);
MENUITEM_SETTING(crossfade_fade_out_mixmode,
    &global_settings.crossfade_fade_out_mixmode, crossfade_row);
MAKE_MENU(crossfade_settings_menu,ID2P(LANG_CROSSFADE),0, Icon_NOICON,
          &crossfade, &crossfade_fade_in_delay, &crossfade_fade_in_duration,
          &crossfade_fade_out_delay, &crossfade_fade_out_duration,
          &crossfade_fade_out_mixmode);

/* replay gain submenu */

static int replaygain_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    switch (action)
    {
        case ACTION_EXIT_MENUITEM: /* on exit */
            replaygain_update();
            break;
    }
    return action;
}
MENUITEM_SETTING(replaygain_noclip,
                 &global_settings.replaygain_settings.noclip,
                 replaygain_callback);
MENUITEM_SETTING(replaygain_type,
                 &global_settings.replaygain_settings.type,
                 replaygain_callback);
/* Preamp shows only while ReplayGain is on; Prevent Clipping works either
 * way */
static int replaygain_preamp_callback(int action,
                                      const struct menu_item_ex *this_item,
                                      struct gui_synclist *this_list)
{
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.replaygain_settings.type == REPLAYGAIN_OFF)
        return ACTION_EXIT_MENUITEM;
    return replaygain_callback(action, this_item, this_list);
}
MENUITEM_SETTING(replaygain_preamp,
                 &global_settings.replaygain_settings.preamp,
                 replaygain_preamp_callback);
MAKE_MENU(replaygain_settings_menu,ID2P(LANG_REPLAYGAIN),0, Icon_NOICON,
          &replaygain_type, &replaygain_noclip, &replaygain_preamp);

MENUITEM_SETTING(beep, &global_settings.beep ,NULL);

MENUITEM_SETTING(next_folder, &global_settings.next_folder, NULL);

/* Both settings are served by the one struct cuesheet carried alongside the
   track, so either being switched is what decides whether the buffer has to
   be remade. */
static int cuesheet_buffer_callback(int action,
                                    const struct menu_item_ex *this_item,
                                    struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    switch (action)
    {
        case ACTION_EXIT_MENUITEM: /* on exit */
            audio_set_cuesheet();
    }
    return action;
}
MENUITEM_SETTING(cuesheet, &global_settings.cuesheet,
                 cuesheet_buffer_callback);
MENUITEM_SETTING(chapter_marks, &global_settings.chapter_marks,
                 cuesheet_buffer_callback);

MENUITEM_SETTING(unplug_mode, &global_settings.unplug_mode, NULL);
MENUITEM_SETTING(unplug_autoresume, &global_settings.unplug_autoresume, NULL);
MAKE_MENU(unplug_menu, ID2P(LANG_HEADPHONE_UNPLUG), 0, Icon_NOICON,
          &unplug_mode, &unplug_autoresume);

MENUITEM_SETTING(skip_length, &global_settings.skip_length, NULL);
MENUITEM_SETTING(spoken_skip_length, &global_settings.spoken_skip_length,
                 NULL);
MENUITEM_SETTING(spoken_speed, &global_settings.spoken_speed, NULL);
MENUITEM_SETTING(prevent_skip, &global_settings.prevent_skip, NULL);
#ifdef HAVE_PLAY_FREQ
MENUITEM_SETTING(play_frequency, &global_settings.play_frequency, NULL);
#endif

MENUITEM_SETTING(playback_log, &global_settings.playback_log, NULL);

#if defined(HAVE_MIKEY_REMOTE) && !defined(HAVE_USB_HOST_HID)
/* Hidden where the board has no Mikey to read a remote with -- the same
 * units whose poller never starts. A USB headset's play/pause counts its
 * clicks too, so with those the row stays. */
static int remote_track_skip_callback(int action,
                                      const struct menu_item_ex *this_item,
                                      struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !mikey_supported())
        return ACTION_EXIT_MENUITEM;
    return action;
}
MENUITEM_SETTING(remote_track_skip, &global_settings.remote_track_skip,
                 remote_track_skip_callback);
#elif defined(HAVE_MIKEY_REMOTE) || defined(HAVE_USB_HOST_HID)
MENUITEM_SETTING(remote_track_skip, &global_settings.remote_track_skip, NULL);
#endif

MAKE_MENU(playback_settings,ID2P(LANG_PLAYBACK),0,
          Icon_Playback_menu,
          &shuffle_item, &repeat_mode, &play_selected,
          &ff_rewind_settings_menu,
          &buffer_margin,
          &fade_on_stop, &single_mode,

          &crossfade_settings_menu,

          &replaygain_settings_menu, &beep,

          &next_folder, &cuesheet, &chapter_marks
         ,&unplug_menu
         ,&skip_length, &spoken_skip_length, &spoken_speed, &prevent_skip
#if defined(HAVE_MIKEY_REMOTE) || defined(HAVE_USB_HOST_HID)
         ,&remote_track_skip
#endif
#ifdef HAVE_PLAY_FREQ
          ,&play_frequency
#endif
        ,&playback_log
          /* All three were under General Settings, which is where anything
             that was not obviously Sound or Theme ended up. They are playback
             behaviour: what the player does with a queue, and where it picks
             up from. */
          ,&playlist_settings
          ,&autoresume_menu
          /* The screen you watch music on, and it belongs with the music. It
             was under Appearance, where only its artwork row was about how
             anything looks -- the rest is what the buttons do there. */
          ,&wps_settings
         );

