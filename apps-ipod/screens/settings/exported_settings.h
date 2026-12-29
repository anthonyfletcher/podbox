/***************************************************************************
 * Original code from RockBox
 * was: apps/menus/exported_menus.h
 * Copyright (C) 2006 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Declares the menu roots that other menus embed as submenus.
 ****************************************************************************/
#ifndef _EXPORTED_MENUS_H
#define _EXPORTED_MENUS_H

#include "widgets/menu.h"
/* not needed for plugins */

extern const struct menu_item_ex
        playback_settings,          /* playback_menu.c  */
        sound_settings,             /* sound_menu.c     */
        playlist_settings,          /* playlist_menu.c  */
        viewer_settings_menu,       /* playlist_menu.c  */
        equalizer_menu,             /* eq_menu.c        */
        theme_menu                  /* theme_menu.c     */
        , album_covers_menu         /* album_covers_settings.c */
        , art_cache_menu            /* album_covers_settings.c */
        , carousel_appearance_menu  /* album_covers_settings.c -- under
                                       Appearance */
        , text_viewer_menu          /* text_viewer_settings.c */
        , lyric_viewer_menu         /* lyric_viewer_settings.c */
        , spun_menu                 /* spun_settings.c */
        , wps_settings              /* general_settings.c -- shown under
                                       Playback, defined beside the browser and
                                       hotkey settings it shares a screen
                                       with */
        , wps_appearance_menu       /* general_settings.c -- under
                                       Appearance */
        , music_appearance_menu     /* theme_settings.c -- under
                                       Library > Music */
        , theme_options_item        /* theme_options_menu.c -- under
                                       Appearance, and on Now Playing's
                                       context menu */
        , scroll_settings_menu      /* display_settings.c -- shown under UI
                                       Settings, defined beside the other
                                       LCD scroll settings it configures */
        /* The six top-level branches, and the pieces they share.
           general_settings.c builds Library, Battery & Power and System;
           theme_settings.c builds Appearance. */
        , library_menu              /* general_settings.c */
        , power_menu                /* general_settings.c */
        , system_menu               /* general_settings.c */
        , appearance_menu           /* theme_settings.c   */
        , viewers_menu              /* general_settings.c -- listed under both
                                       Appearance and Library */
        , peak_meter_menu           /* display_settings.c -- under Appearance */
        , backlight_menu            /* display_settings.c -- under Battery &
                                       Power */
        , brightness_item           /* display_settings.c -- listed under both
                                       Appearance and Battery & Power, as one
                                       item so there is only one callback */
        , codepage_setting          /* display_settings.c -- under System >
                                       Language & Text */
        , autoresume_menu           /* general_settings.c -- under Playback */
        , car_adapter_mode_menu     /* general_settings.c -- under Battery */
        , system_power_menu         /* general_settings.c -- on the main
                                       menu's System screen */
        , shutdown_item;            /* general_settings.c -- under Power, and
                                       Now Playing's Power */
#ifdef HAVE_USB_HOST_AUDIO
/* general_settings.c -- Turn On/Off USB DAC, on Now Playing's context menu */
extern const struct menu_item_ex wps_usb_dac_item;
#endif

struct browse_folder_info {
    const char* dir;
    int show_options;
};
int browse_folder(void *param); /* in theme_menu.c as it is mostly used there */
int main_menu_config(void); /* in main_menu_config.c */
/* Theme Options from a Now Playing button: says Unavailable, rather than
 * opening, while the theme has no options or one that reloads the theme.
 * Returns MENU_ATTACHED_USB to leave for the root. In theme_options_menu.c */
int theme_options_from_wps(void);
/* Theme Toggle: "Toggle <option>" while the option assigned in Theme Options
 * is the loaded theme's and changes without a reload, otherwise NULL; and the
 * press, which moves it to its next choice or says Unavailable. Both read the
 * theme's files. In theme_options_menu.c */
const char *theme_toggle_label(void);
int theme_toggle_press(void);
/* The main menu's own long press on 'item': whether it can be hidden (all
 * but Settings, the way back to this), hiding it, and keeping it where Move
 * dropped it, straight after 'after' (first for NULL). */
bool main_menu_item_hideable(const struct menu_item_ex *item);
void main_menu_hide_item(const struct menu_item_ex *item);
void main_menu_place_item(const struct menu_item_ex *item,
                          const struct menu_item_ex *after);

/* Edit Menus > System, and config.cfg's "system layout" (main_menu.c) */
int system_layout_editor(void);
LAYOUT_CFG_DECLARE(system_layout);

#endif /*_EXPORTED_MENUS_H */
