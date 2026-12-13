/***************************************************************************
 * Original code from RockBox
 * was: apps/menus/sound_menu.c
 * Copyright (C) 2007 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Sound settings menu: volume, bass, treble, balance and the
 * channel/stereo options.
 ****************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <limits.h>
#include "config.h"
#include "sound.h"
#include "lang.h"
#include "input/action.h"
#include "settings/settings.h"
#include "widgets/menu.h"
#include "eq_settings.h"
#include "exported_settings.h"
#include "common_settings.h"
#include "widgets/splash.h"
#include "kernel.h"
#include "speech/talk.h"
#include "widgets/option_select.h"
#include "system/volume.h"
#include "sound_settings.h"
#include "room.h"                       /* ROOM_OFF */
#include "valve.h"                      /* VALVE_OFF */
#include "sound_profiles.h"
#include "hearing_correction.h"
#include "hearing_test.h"
#include "system/output_sound.h"
#include "root_menu.h"              /* GO_TO_PREVIOUS */

#ifdef HAVE_OUTPUT_SOUND
/* A row callback's answer: a hidden row is left out of the list */
static int hide_row(int action, bool hidden)
{
    return action == ACTION_REQUEST_MENUITEM && hidden ?
           ACTION_EXIT_MENUITEM : action;
}

/* While an external output plays, rows that do nothing there are hidden:
 * the codec's own controls, and on a dock or car the player's volume */
static int codec_row_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    return hide_row(action, output_sound_playing() != OUTPUT_TO_HEADPHONES);
}

static bool volume_hidden(void)
{
    return output_sound_playing() == OUTPUT_TO_DOCK;
}

static int volume_callback(int action,
                           const struct menu_item_ex *this_item,
                           struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    return hide_row(action, volume_hidden());
}
#define CODEC_ROW codec_row_callback
#define VOLUME_ROW volume_callback
#else
#define CODEC_ROW NULL
#define VOLUME_ROW NULL
#endif /* HAVE_OUTPUT_SOUND */

static const char* vol_limit_format(char* buffer, size_t buffer_size, int value,
                      const char* unit)
{
    (void)unit;
    format_sound_value(buffer, buffer_size, SOUND_VOLUME, value);
    return buffer;
}

/* Volume Limit as a number range. Its settings table entry is a custom setting,
 * since its range is the codec's, known only at run time; this
 * stands in for it on its own screen and on its menu row. */
const struct settings_list *volume_limit_setting(void)
{
    static struct int_setting volume_limit_int_setting;
    static struct settings_list setting;

    volume_limit_int_setting = (struct int_setting)
    {
        .option_callback = NULL,
        .unit = UNIT_DB,
        .step = sound_steps(SOUND_VOLUME),
        .min = sound_min(SOUND_VOLUME),
        .max = sound_max(SOUND_VOLUME),
        .formatter = vol_limit_format,
        .get_talk_id = NULL
    };

    setting.flags = F_BANFROMQS|F_INT_SETTING|F_T_INT|F_NO_WRAP;
    setting.lang_id = LANG_VOLUME_LIMIT;
    setting.default_val.int_ = volume_limit_default();
    setting.int_setting = &volume_limit_int_setting;
    setting.setting = &global_settings.volume_limit;
    return &setting;
}

static int volume_limit_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;

#ifdef HAVE_OUTPUT_SOUND
    if (action == ACTION_REQUEST_MENUITEM && volume_hidden())
        return ACTION_EXIT_MENUITEM;
#endif
    switch (action)
    {
        case ACTION_ENTER_MENUITEM:
            option_screen(volume_limit_setting(), NULL, false,
                          ID2P(LANG_VOLUME_LIMIT));
            /* Fallthrough */
        case ACTION_EXIT_MENUITEM: /* on exit */
            setvol();
            break;
    }
    return action;
}

/** Sound menu **/
MENUITEM_SETTING(volume, &global_status.volume, VOLUME_ROW);
MENUITEM_SETTING(volume_limit, &global_settings.volume_limit, volume_limit_callback);
MENUITEM_FUNCTION(sound_profiles, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_SOUND_PROFILES), sound_profiles_screen,
                  NULL, Icon_NOICON);
MENUITEM_SETTING(bass, &global_settings.bass,
    CODEC_ROW
);

#ifdef AUDIOHW_HAVE_BASS_CUTOFF
MENUITEM_SETTING(bass_cutoff, &global_settings.bass_cutoff, CODEC_ROW);
#endif


MENUITEM_SETTING(treble, &global_settings.treble,
    CODEC_ROW
);

#ifdef AUDIOHW_HAVE_TREBLE_CUTOFF
MENUITEM_SETTING(treble_cutoff, &global_settings.treble_cutoff, CODEC_ROW);
#endif

/* Reference Volume shows only while Loudness Compensation is on; both
 * follow the headphones' volume, so hide with the codec's rows */
static int loudness_reference_row(int action,
                                  const struct menu_item_ex *this_item,
                                  struct gui_synclist *this_list)
{
    if (action == ACTION_REQUEST_MENUITEM && !global_settings.loudness)
        return ACTION_EXIT_MENUITEM;
#ifdef HAVE_OUTPUT_SOUND
    return codec_row_callback(action, this_item, this_list);
#else
    (void)this_item;
    (void)this_list;
    return action;
#endif
}

MENUITEM_SETTING(loudness, &global_settings.loudness, CODEC_ROW);
MENUITEM_SETTING(loudness_reference, &global_settings.loudness_reference,
                 loudness_reference_row);


MENUITEM_SETTING(balance, &global_settings.balance, CODEC_ROW);
MENUITEM_SETTING(channel_config, &global_settings.channel_config,
    lowlatency_callback
);
/* An effect's own rows, hidden while `off`: they would do nothing */
static int effect_row(int action, bool off,
                      const struct menu_item_ex *this_item,
                      struct gui_synclist *this_list)
{
    if (action == ACTION_REQUEST_MENUITEM && off)
        return ACTION_EXIT_MENUITEM;
    return lowlatency_callback(action, this_item, this_list);
}

/* Stereo Width works only on the Custom channel setting */
static int stereo_width_row(int action, const struct menu_item_ex *this_item,
                            struct gui_synclist *this_list)
{
    return effect_row(action,
                      global_settings.channel_config != SOUND_CHAN_CUSTOM,
                      this_item, this_list);
}

MENUITEM_SETTING(stereo_width, &global_settings.stereo_width,
                 stereo_width_row);

static int pbe_row(int action, const struct menu_item_ex *this_item,
                   struct gui_synclist *this_list)
{
    return effect_row(action, global_settings.pbe == 0, this_item, this_list);
}

static int surround_row(int action, const struct menu_item_ex *this_item,
                        struct gui_synclist *this_list)
{
    return effect_row(action, global_settings.surround_enabled == 0,
                      this_item, this_list);
}

static int room_row(int action, const struct menu_item_ex *this_item,
                    struct gui_synclist *this_list)
{
    return effect_row(action, global_settings.room == ROOM_OFF,
                      this_item, this_list);
}

static int compressor_row(int action, const struct menu_item_ex *this_item,
                          struct gui_synclist *this_list)
{
    return effect_row(action,
                      global_settings.compressor_strength != COMPRESSOR_CUSTOM,
                      this_item, this_list);
}

    /* Crossfeed Submenu: each type's rows show only while it is chosen */
static int crossfeed_row(int action, int type,
                         const struct menu_item_ex *this_item,
                         struct gui_synclist *this_list)
{
    return effect_row(action, global_settings.crossfeed != type,
                      this_item, this_list);
}

static int crossfeed_virtual_row(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    return crossfeed_row(action, CROSSFEED_TYPE_VIRTUAL, this_item, this_list);
}

static int crossfeed_custom_row(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list)
{
    return crossfeed_row(action, CROSSFEED_TYPE_CUSTOM, this_item, this_list);
}

    MENUITEM_SETTING_W_LABEL(crossfeed, &global_settings.crossfeed,
                             ID2P(LANG_CROSSFEED_TYPE), lowlatency_callback);
    MENUITEM_SETTING(crossfeed_angle,
                     &global_settings.crossfeed_angle, crossfeed_virtual_row);
    MENUITEM_SETTING(crossfeed_direct_gain,
                     &global_settings.crossfeed_direct_gain, crossfeed_custom_row);
    MENUITEM_SETTING(crossfeed_cross_gain,
                     &global_settings.crossfeed_cross_gain, crossfeed_custom_row);
    MENUITEM_SETTING(crossfeed_hf_attenuation,
                     &global_settings.crossfeed_hf_attenuation, crossfeed_custom_row);
    MENUITEM_SETTING(crossfeed_hf_cutoff,
                     &global_settings.crossfeed_hf_cutoff, crossfeed_custom_row);
    MAKE_MENU(crossfeed_menu,ID2P(LANG_CROSSFEED), NULL, Icon_NOICON,
              &crossfeed, &crossfeed_angle, &crossfeed_direct_gain,
              &crossfeed_cross_gain,
              &crossfeed_hf_attenuation, &crossfeed_hf_cutoff);

    MENUITEM_SETTING(dithering_enabled,
                     &global_settings.dithering_enabled, lowlatency_callback);
#ifdef HAVE_CODEC_SUPPLY_LEVEL
    MENUITEM_SETTING(codec_supply_full,
                     &global_settings.codec_supply_full, CODEC_ROW);
#endif
#ifdef HAVE_WM8758
    MENUITEM_SETTING(codec_reference,
                     &global_settings.codec_reference, CODEC_ROW);
#endif
#ifdef HAVE_CS42L55
    MENUITEM_SETTING(hp_amp_supply, &global_settings.hp_amp_supply,
                     CODEC_ROW);
#endif
#ifdef AUDIOHW_HAVE_SHORT_ROLL_OFF
    MENUITEM_SETTING(roll_off, &global_settings.roll_off, CODEC_ROW);
#endif
#ifdef HAVE_EROS_QN_CODEC
    MENUITEM_SETTING(hp_lo_select, &global_settings.hp_lo_select, NULL);
#endif
    MENUITEM_SETTING(afr_enabled,
                     &global_settings.afr_enabled, lowlatency_callback);
    MENUITEM_SETTING(pbe,
                     &global_settings.pbe, lowlatency_callback);
    MENUITEM_SETTING(pbe_precut, &global_settings.pbe_precut, pbe_row);
    MENUITEM_SETTING_W_LABEL(surround_enabled,
                             &global_settings.surround_enabled,
                             ID2P(LANG_SURROUND_DELAY), lowlatency_callback);
    MENUITEM_SETTING(surround_balance,
                     &global_settings.surround_balance, surround_row);
    MENUITEM_SETTING(surround_fx1,
                     &global_settings.surround_fx1, surround_row);
    MENUITEM_SETTING(surround_fx2,
                     &global_settings.surround_fx2, surround_row);
    MENUITEM_SETTING(surround_method2,
                     &global_settings.surround_method2, surround_row);
    MENUITEM_SETTING(surround_mix,
                     &global_settings.surround_mix, surround_row);
    MAKE_MENU(surround_menu,ID2P(LANG_SURROUND), NULL, Icon_NOICON,
              &surround_enabled,&surround_balance,&surround_fx1,&surround_fx2,&surround_method2,&surround_mix);

    /* Room Submenu */
    MENUITEM_SETTING_W_LABEL(room, &global_settings.room,
                             ID2P(LANG_ROOM_SIZE), lowlatency_callback);
    MENUITEM_SETTING(room_level, &global_settings.room_level, room_row);
    MENUITEM_SETTING(room_tail, &global_settings.room_tail, room_row);
    MENUITEM_SETTING(room_reflections, &global_settings.room_reflections,
                     room_row);
    MAKE_MENU(room_menu, ID2P(LANG_ROOM), NULL, Icon_NOICON,
              &room, &room_level, &room_tail, &room_reflections);

    /* Spatial Submenu: in the order they are meant to be added */
    MAKE_MENU(spatial_menu, ID2P(LANG_SPATIAL), NULL, Icon_NOICON,
              &crossfeed_menu, &room_menu, &surround_menu);

    /* compressor submenu: the strength, then the six it sets, shown only on
       Custom. The strength is advanced here as well, so Standard hides the
       whole menu and shows the strength as one row of Effects instead. */
    static const struct menu_callback_with_desc compressor_strength__ =
        { lowlatency_callback, ID2P(LANG_COMPRESSOR_STRENGTH), Icon_NOICON };
    static const struct menu_item_ex compressor_strength =
        { MT_SETTING_W_TEXT|MENU_HAS_DESC|MENU_SETTING_LABEL|MENU_ADVANCED,
          { .variable = (void*)&global_settings.compressor_strength },
          { .callback_and_desc = &compressor_strength__ } };
    static const struct menu_item_ex compressor_standard =
        { MT_SETTING|MENU_STANDARD_ONLY,
          { .variable = (void*)&global_settings.compressor_strength },
          { lowlatency_callback } };
    MENUITEM_SETTING(compressor_threshold,
                     &global_settings.compressor_settings.threshold,
                     compressor_row);
    MENUITEM_SETTING(compressor_gain,
                     &global_settings.compressor_settings.makeup_gain,
                     compressor_row);
    MENUITEM_SETTING(compressor_ratio,
                     &global_settings.compressor_settings.ratio,
                     compressor_row);
    MENUITEM_SETTING(compressor_knee,
                     &global_settings.compressor_settings.knee,
                     compressor_row);
    MENUITEM_SETTING(compressor_attack,
                     &global_settings.compressor_settings.attack_time,
                     compressor_row);
    MENUITEM_SETTING(compressor_release,
                     &global_settings.compressor_settings.release_time,
                     compressor_row);
    MAKE_MENU(compressor_menu,ID2P(LANG_COMPRESSOR), NULL, Icon_NOICON,
              &compressor_strength,
              &compressor_threshold, &compressor_gain, &compressor_ratio,
              &compressor_knee, &compressor_attack, &compressor_release);

/* Vinyl: its two settings show only while it is on */
static int vinyl_row(int action, const struct menu_item_ex *this_item,
                     struct gui_synclist *this_list)
{
    return effect_row(action, !global_settings.vinyl, this_item, this_list);
}

MENUITEM_SETTING_W_LABEL(vinyl, &global_settings.vinyl, ID2P(LANG_VINYL_SOUND),
                         lowlatency_callback);
MENUITEM_SETTING(vinyl_noise, &global_settings.vinyl_noise, vinyl_row);
MENUITEM_SETTING(vinyl_wow, &global_settings.vinyl_wow, vinyl_row);
MAKE_MENU(vinyl_menu, ID2P(LANG_VINYL), NULL, Icon_NOICON,
          &vinyl, &vinyl_noise, &vinyl_wow);

/* Valve Amp: Sag and Drive show only while it is on */
static int valve_row(int action, const struct menu_item_ex *this_item,
                     struct gui_synclist *this_list)
{
    return effect_row(action, global_settings.valve_amp == VALVE_OFF,
                      this_item, this_list);
}

MENUITEM_SETTING_W_LABEL(valve_amp, &global_settings.valve_amp,
                         ID2P(LANG_VALVE_STRENGTH), lowlatency_callback);
MENUITEM_SETTING(valve_sag, &global_settings.valve_sag, valve_row);
MENUITEM_SETTING(valve_drive, &global_settings.valve_drive, valve_row);
MAKE_MENU(valve_menu, ID2P(LANG_VALVE_AMP), NULL, Icon_NOICON,
          &valve_amp, &valve_sag, &valve_drive);

/* Hearing: the result and the strength show once a test is kept */
static int hearing_kept_row(int action, const struct menu_item_ex *this_item,
                            struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !hearing_result())
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(hearing_take_test, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_HEARING_TAKE_TEST), hearing_test_screen,
                  NULL, Icon_NOICON);
MENUITEM_FUNCTION(hearing_view_result, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_HEARING_RESULT), hearing_result_screen,
                  hearing_kept_row, Icon_NOICON);
MENUITEM_SETTING(hearing_strength, &global_settings.hearing_correction,
                 hearing_kept_row);
MAKE_MENU(hearing_menu, ID2P(LANG_HEARING), NULL, Icon_NOICON,
          &hearing_take_test, &hearing_view_result, &hearing_strength);

MAKE_MENU(effects_menu, ID2P(LANG_EFFECTS), NULL, Icon_NOICON,
          &pbe, &pbe_precut, &afr_enabled, &channel_config, &stereo_width,
          &spatial_menu, &vinyl_menu,
          &valve_menu,
          &compressor_menu, &compressor_standard);

/* Every row here is advanced, so Standard hides the whole menu */
MAKE_MENU(output_quality_menu, ID2P(LANG_OUTPUT_QUALITY), NULL, Icon_NOICON,
          &dithering_enabled
#ifdef HAVE_CODEC_SUPPLY_LEVEL
          ,&codec_supply_full
#endif
#ifdef HAVE_WM8758
          ,&codec_reference
#endif
#ifdef HAVE_CS42L55
          ,&hp_amp_supply
#endif
#ifdef AUDIOHW_HAVE_SHORT_ROLL_OFF
          ,&roll_off
#endif
#ifdef HAVE_EROS_QN_CODEC
          ,&hp_lo_select
#endif
         );

#ifdef HAVE_OUTPUT_SOUND
/* An output's own set, edited with or without the output attached: the
 * listening rows, working on that set for as long as the menu is open */
MAKE_MENU(edit_usb_dac_menu, ID2P(LANG_EDIT_USB_DAC_SOUND), NULL, Icon_Audio,
          &equalizer_menu, &pbe, &pbe_precut, &afr_enabled, &channel_config,
          &stereo_width, &spatial_menu, &vinyl_menu,
          &valve_menu,
          &compressor_menu,
          &compressor_standard);
MAKE_MENU(edit_dock_menu, ID2P(LANG_EDIT_DOCK_CAR_SOUND), NULL, Icon_Audio,
          &equalizer_menu, &pbe, &pbe_precut, &afr_enabled, &channel_config,
          &stereo_width, &spatial_menu, &vinyl_menu,
          &valve_menu,
          &compressor_menu,
          &compressor_standard);
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
MAKE_MENU(edit_bluetooth_menu, ID2P(LANG_EDIT_BLUETOOTH_SOUND), NULL,
          Icon_Audio,
          &equalizer_menu, &pbe, &pbe_precut, &afr_enabled, &channel_config,
          &stereo_width, &spatial_menu, &vinyl_menu,
          &valve_menu,
          &compressor_menu,
          &compressor_standard);
#endif

static int edit_sound(void *param)
{
    enum output_sound_to to = (intptr_t)param;
    int ret;

    output_sound_edit_begin(to);
    ret = do_menu(to == OUTPUT_TO_USB_DAC ? &edit_usb_dac_menu
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
                  : to == OUTPUT_TO_BLUETOOTH ? &edit_bluetooth_menu
#endif
                  : &edit_dock_menu,
                  NULL, NULL, false);
    output_sound_edit_end();
    settings_save();
    /* Back returns to the output's menu; Menu and USB go on up */
    return ret == GO_TO_PREVIOUS ? 0 : ret;
}

/* While an output plays, its menu is reached from the top row instead */
static int output_menu_callback(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list);
#endif /* HAVE_OUTPUT_SOUND */

#ifdef HAVE_OUTPUT_SOUND_DAC
static int edit_usb_dac_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    /* Edit is offered only while the output is set to Own */
    return hide_row(action, global_settings.usb_dac_sound != OUTPUT_SOUND_OWN);
}

MENUITEM_SETTING(usb_dac_sound, &global_settings.usb_dac_sound, NULL);
MENUITEM_FUNCTION_W_PARAM(edit_usb_dac, MENU_FUNC_CHECK_RETVAL,
                          ID2P(LANG_EDIT_USB_DAC_SOUND), edit_sound,
                          (void *)OUTPUT_TO_USB_DAC, edit_usb_dac_callback,
                          Icon_NOICON);
MAKE_MENU(usb_dac_sound_menu, ID2P(LANG_USB_DAC_SOUND), output_menu_callback,
          Icon_NOICON,
          &usb_dac_sound, &edit_usb_dac);
#endif

#ifdef HAVE_OUTPUT_SOUND_DOCK
static int edit_dock_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    return hide_row(action, global_settings.dock_sound != OUTPUT_SOUND_OWN);
}

MENUITEM_SETTING(dock_sound, &global_settings.dock_sound, NULL);
MENUITEM_FUNCTION_W_PARAM(edit_dock, MENU_FUNC_CHECK_RETVAL,
                          ID2P(LANG_EDIT_DOCK_CAR_SOUND), edit_sound,
                          (void *)OUTPUT_TO_DOCK, edit_dock_callback,
                          Icon_NOICON);
MAKE_MENU(dock_sound_menu, ID2P(LANG_DOCK_CAR_SOUND), output_menu_callback,
          Icon_NOICON,
          &dock_sound, &edit_dock);
#endif

#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
static int edit_bluetooth_callback(int action,
                                   const struct menu_item_ex *this_item,
                                   struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    return hide_row(action,
                    global_settings.bluetooth_sound != OUTPUT_SOUND_OWN);
}

MENUITEM_SETTING(bluetooth_sound, &global_settings.bluetooth_sound, NULL);
MENUITEM_FUNCTION_W_PARAM(edit_bluetooth, MENU_FUNC_CHECK_RETVAL,
                          ID2P(LANG_EDIT_BLUETOOTH_SOUND), edit_sound,
                          (void *)OUTPUT_TO_BLUETOOTH, edit_bluetooth_callback,
                          Icon_NOICON);
MAKE_MENU(bluetooth_sound_menu, ID2P(LANG_BLUETOOTH_SOUND),
          output_menu_callback, Icon_NOICON,
          &bluetooth_sound, &edit_bluetooth);
#endif

#ifdef HAVE_OUTPUT_SOUND
MAKE_MENU(outputs_menu, ID2P(LANG_OUTPUTS), NULL, Icon_NOICON
#ifdef HAVE_OUTPUT_SOUND_DAC
          ,&usb_dac_sound_menu
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
          ,&dock_sound_menu
#endif
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
          ,&bluetooth_sound_menu
#endif
         );
#endif

#ifdef HAVE_OUTPUT_SOUND
/* The menu of the external output that is playing, or NULL */
static const struct menu_item_ex *playing_menu(void)
{
    switch (output_sound_playing())
    {
#ifdef HAVE_OUTPUT_SOUND_DAC
        case OUTPUT_TO_USB_DAC:
            return &usb_dac_sound_menu;
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
        case OUTPUT_TO_DOCK:
            return &dock_sound_menu;
#endif
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
        case OUTPUT_TO_BLUETOOTH:
            return &bluetooth_sound_menu;
#endif
        default:
            return NULL;
    }
}

static int output_menu_callback(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list)
{
    (void)this_list;
    return hide_row(action, this_item == playing_menu());
}

/* The top row while an external output plays: names it, so the rows hidden
 * below are explained, and opens its menu */
static int playing_to(void)
{
    const struct menu_item_ex *menu = playing_menu();
    int ret;

    /* The list is not rebuilt when the output stops, so the row can
     * outlive it */
    if (menu == NULL)
        return 0;
    ret = do_menu(menu, NULL, NULL, false);

    /* Back returns here; Menu and USB go on up */
    return ret == GO_TO_PREVIOUS ? 0 : ret;
}

static char *playing_to_name(int selected_item, void *data,
                             char *buffer, size_t buffer_len)
{
    (void)selected_item;
    (void)data;
    (void)buffer;
    (void)buffer_len;
    switch (output_sound_playing())
    {
        case OUTPUT_TO_USB_DAC:
            return str(LANG_PLAYING_TO_USB_DAC);
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
        case OUTPUT_TO_BLUETOOTH:
            return str(LANG_PLAYING_TO_BLUETOOTH);
#endif
        default:
            return str(LANG_PLAYING_TO_DOCK_CAR);
    }
}

static int playing_to_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    return hide_row(action, playing_menu() == NULL);
}

MENUITEM_FUNCTION_DYNTEXT(playing_to_item, MENU_FUNC_CHECK_RETVAL,
                          playing_to, playing_to_name, NULL, NULL,
                          playing_to_callback, Icon_NOICON);
#endif /* HAVE_OUTPUT_SOUND */

MAKE_MENU(sound_settings, ID2P(LANG_SOUND_SETTINGS), NULL, Icon_Audio,
#ifdef HAVE_OUTPUT_SOUND
          &playing_to_item,
#endif
          &volume
          ,&volume_limit
          ,&sound_profiles
          ,&equalizer_menu
          ,&hearing_menu
          ,&bass
#ifdef AUDIOHW_HAVE_BASS_CUTOFF
          ,&bass_cutoff
#endif
          ,&treble
#ifdef AUDIOHW_HAVE_TREBLE_CUTOFF
          ,&treble_cutoff
#endif
          ,&balance
          ,&loudness
          ,&loudness_reference
          ,&effects_menu
#ifdef HAVE_OUTPUT_SOUND
          ,&outputs_menu
#endif
          ,&output_quality_menu
         );
