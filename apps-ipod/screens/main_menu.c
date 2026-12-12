/***************************************************************************
 * Original code from RockBox
 * was: apps/menus/main_menu.c
 * Copyright (C) 2007 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * The main menu: the System menu's screens (System Info is system_info.c),
 * credits, the licence, and the manage-settings submenu.
 ****************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <limits.h>
#include "config.h"
#include "string.h"
#include "lang.h"
#include "kernel.h"
#include "rbpaths.h"
#include "input/action.h"
#include "settings/settings.h"
#include "settings/menu_order.h"
#include "settings/menu_order_tables.h"
#include "widgets/menu.h"
#include "screens/settings/exported_settings.h"
#include "screens/settings/settings_search.h"
#include "screens/settings/settings_changed.h"
#include "screens/browse/browser.h"
#include "storage.h"
#include "widgets/yesno.h"
#include "widgets/keyboard.h"
#include "screens/system/debug_menu.h"
#include "screens/system/bg_task_info.h"
#include "screens/system/signal_path.h"
#include "screens/system/system_info.h"
#include "screens/system/about.h"
#include "screens/playback/wps.h"
#include "skin_buffer.h"
#include "viewers/credits.h"
#include "root_menu.h"
#include "viewers/text_viewer/text_viewer.h"
#include "dir.h"
#include "panic.h"

static const struct browse_folder_info config = {ROCKBOX_DIR, SHOW_CFG};
static int show_info(void);
/** Manage settings menu **/

static int reset_settings(void)
{
    static const char *lines[]={ID2P(LANG_ARE_YOU_SURE), ID2P(LANG_RESET)};
    static const char *yes_lines[]={
        ID2P(LANG_SETTINGS),
        ID2P(LANG_RESET_DONE_CLEAR)
    };
    static const char *no_lines[]={
        ID2P(LANG_SETTINGS),
        ID2P(LANG_CANCEL)
    };
    static const struct text_message message={lines, 2};
    static const struct text_message yes_message={yes_lines, 2};
    static const struct text_message no_message={no_lines, 2};

    switch(gui_syncyesno_run(&message, &yes_message, &no_message))
    {
        case YESNO_YES:
            settings_reset();
            /* Defaults now, not an upgrade: the next boot carries nothing
             * from the Music lists into the carousel */
            global_settings.album_covers_articles_carried = true;
            settings_save();
            settings_apply(true);
            settings_apply_skins();
            break;
        case YESNO_TMO:
        case YESNO_NO:
        case YESNO_CANCEL:
            break;
        case YESNO_USB:
            return 1;
    }
    return 0;
}
static int write_settings_file(void* param)
{
    return settings_save_config((intptr_t)param);
}

MENUITEM_FUNCTION_W_PARAM(browse_configs, 0, ID2P(LANG_CUSTOM_CFG),
                          browse_folder, (void*)&config, NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(save_settings_item, 0, ID2P(LANG_SAVE_SETTINGS),
                          write_settings_file, (void*)SETTINGS_SAVE_ALL,
                          NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(save_theme_item, 0, ID2P(LANG_SAVE_THEME),
                          write_settings_file, (void*)SETTINGS_SAVE_THEME,
                          NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(save_sound_item, 0, ID2P(LANG_SAVE_SOUND),
                          write_settings_file, (void*)SETTINGS_SAVE_SOUND,
                          NULL, Icon_NOICON);
MENUITEM_FUNCTION(reset_settings_item, 0, ID2P(LANG_RESET),
                  reset_settings, NULL, Icon_NOICON);

MENUITEM_SETTING(settings_mode_item, &global_settings.settings_mode, NULL);

MAKE_MENU(manage_settings, ID2P(LANG_MANAGE_MENU), NULL, Icon_Config,
          &settings_mode_item,
          &browse_configs, &reset_settings_item,
          &save_settings_item, &save_sound_item, &save_theme_item);

/** Info menu **/

static int show_credits(void)
{
    return credits_screen();
}

static int show_license(void)
{
    return text_viewer(ROCKBOX_DIR "/docs/COPYING.txt") == GO_TO_ROOT
           ? SYS_USB_CONNECTED : 0;
}

/* The screen reports leaving for the root menu as a bool; the menu wants
 * it as MENU_ATTACHED_USB so it unwinds rather than redrawing. */
static int show_info(void)
{
    return system_info_screen() ? MENU_ATTACHED_USB : 0;
}


MENUITEM_FUNCTION(show_info_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_ROCKBOX_INFO),
                  show_info, NULL, Icon_NOICON);

int time_screen(void* ignored);
MENUITEM_FUNCTION(timedate_item, MENU_FUNC_CHECK_RETVAL, ID2P(LANG_TIME_MENU),
                  time_screen,  NULL, Icon_NOICON);

MENUITEM_FUNCTION(show_about_item, 0, ID2P(LANG_ABOUT),
                  about_screen, NULL, Icon_NOICON);

MENUITEM_FUNCTION(show_credits_item, 0, ID2P(LANG_CREDITS),
                  show_credits, NULL, Icon_NOICON);

/* Hide the Debug entry unless the "Show Debug Menu" setting is on (default off:
 * a menu item whose callback returns ACTION_EXIT_MENUITEM for the count request
 * is left out of the list -- see init_menu_lists() in menu.c). */
static int debug_menu_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !global_settings.show_debug_menu)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(debug_menu_item, MENU_FUNC_CHECK_RETVAL, ID2P(LANG_DEBUG),
                  debug_menu, debug_menu_callback, Icon_NOICON);

MENUITEM_FUNCTION(show_license_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_LICENSE),
                  show_license, NULL, Icon_NOICON);

/* The screen reports leaving for the root menu the way simplelist does, as a
 * bool; the menu wants it as MENU_ATTACHED_USB so it unwinds rather than
 * redrawing. */
static int bg_task_info_item(void)
{
    return bg_task_info_screen() ? MENU_ATTACHED_USB : 0;
}

MENUITEM_FUNCTION(bg_task_info, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_BG_TASK_INFO),
                  bg_task_info_item, NULL, Icon_NOICON);

static int signal_path_item_fn(void)
{
    return signal_path_screen() ? MENU_ATTACHED_USB : 0;
}

MENUITEM_FUNCTION(signal_path_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_SIGNAL_PATH),
                  signal_path_item_fn, NULL, Icon_NOICON);

MAKE_MENU(info_menu, ID2P(LANG_SYSTEM), 0, Icon_System_menu,
          &show_about_item, &show_info_item, &signal_path_item,
          &show_credits_item, &bg_task_info, &show_license_item,
          &debug_menu_item);

MENUITEM_FUNCTION(main_menu_config_item, 0, ID2P(LANG_MAIN_MENU_SETTINGS),
                  main_menu_config, NULL, Icon_NOICON);
MENUITEM_FUNCTION(settings_menu_config_item, 0, ID2P(LANG_EDIT_SETTINGS_MENU),
                  settings_menu_config, NULL, Icon_NOICON);

/** Main menu **/

/* At the top of the tree rather than buried in it: the whole point is to not
 * have to know where a setting lives. Walks this same menu, which is why it is
 * declared after everything it can reach. */
MENUITEM_FUNCTION(settings_search_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_DB_SEARCH), settings_search_run,
                  NULL, Icon_NOICON);

/* Reports USB the way the other simplelist screens here do, so the menu
 * unwinds rather than redrawing over the USB screen. */
static int settings_changed_item_fn(void)
{
    return settings_changed_screen() ? MENU_ATTACHED_USB : 0;
}

MENUITEM_FUNCTION(settings_changed_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_SETTINGS_CHANGED), settings_changed_item_fn,
                  NULL, Icon_NOICON);

/* Six branches, cut by what a person is trying to do rather than by which
 * subsystem implements it, so a new setting goes where its user would look
 * for it. Search and Changed Settings bracket the tree: one for knowing what
 * you want and not where it lives, the other for what you have changed. */
MAKE_MENU(main_menu_, ID2P(LANG_SETTINGS), NULL,
        Icon_Submenu_Entered,
        &settings_search_item,
        &sound_settings,
        &playback_settings,
        &library_menu,
        &appearance_menu,
        &power_menu,
        &system_menu,
        /* At the foot of the root rather than buried in System: it changes the
           shape of every screen in the tree, so it belongs where the tree
           starts. Also listed under Settings Files, as the same item. */
        &settings_mode_item,
        &settings_changed_item,
        );

/** The Settings tree's row order **/

/* One stable key per row of main_menu_, in the tree's default order. The keys
 * are persisted in config.cfg ("settings menu order"): append-only, never
 * renamed, never reused, never derived from a display position. */
static const char *const settings_menu_keys[] = {
    "search", "sound", "playback", "library", "appearance",
    "power", "system", "settingsmode", "changed", NULL,
};

#define SETTINGS_MENU_ROWS (sizeof(main_menu__) / sizeof(main_menu__[0]))

_Static_assert(sizeof(settings_menu_keys) / sizeof(settings_menu_keys[0]) - 1
               == SETTINGS_MENU_ROWS,
               "one Settings-tree key per main_menu_ row");
_Static_assert(SETTINGS_MENU_ROWS <= 255,
               "menu_order counts rows in an unsigned char");

/* The row order as it is and as it started: entry i holds the row shown at
 * position i. One list feeds both tables, so a new main_menu_ row is added
 * once, and the assert refuses a table shorter than the menu. */
#define SETTINGS_MENU_IDENTITY 0, 1, 2, 3, 4, 5, 6, 7, 8
static const unsigned char settings_menu_default[] = {SETTINGS_MENU_IDENTITY};
static unsigned char settings_menu_live[] = {SETTINGS_MENU_IDENTITY};

_Static_assert(SETTINGS_MENU_ROWS <= sizeof(settings_menu_default),
               "extend SETTINGS_MENU_IDENTITY with the new main_menu_ row");

/* The live order the setting loads, writes and compares, and the editor in
 * main_menu_config.c edits. */
struct menu_order settings_menu_order = {
    settings_menu_keys, settings_menu_default, settings_menu_live,
    SETTINGS_MENU_ROWS, NULL, 0, NULL, 0, NULL, false
};

/* Put main_menu__'s rows in the loaded order. The first arrangement is kept,
 * so a load always rebuilds from it instead of permuting what a previous load
 * left behind. */
static void settings_menu_apply(void)
{
    static const struct menu_item_ex *rows[SETTINGS_MENU_ROWS];
    static bool rows_kept;
    unsigned i;

    if (!rows_kept)
    {
        memcpy(rows, main_menu__, sizeof(rows));
        rows_kept = true;
    }
    for (i = 0; i < SETTINGS_MENU_ROWS; i++)
        main_menu__[i] = rows[settings_menu_order.order[i]];
}

void settings_menu_order_load_from_cfg(void *setting, char *value)
{
    menu_order_load(&settings_menu_order, value);
    settings_menu_apply();
    if (setting)
        *(bool *)setting = true;
}

char *settings_menu_order_write_to_cfg(void *setting, char *buf, int buf_len)
{
    (void)setting;
    return menu_order_write(&settings_menu_order, buf, buf_len);
}

bool settings_menu_order_is_changed(void *setting, void *defaultval)
{
    (void)setting;
    (void)defaultval;
    return menu_order_is_changed(&settings_menu_order);
}

void settings_menu_order_set_default(void *setting, void *defaultval)
{
    (void)defaultval;
    menu_order_set_default(&settings_menu_order);
    settings_menu_apply();
    if (setting)
        *(bool *)setting = false;
}

/** The Settings tree's hidden rows **/

/* One byte per tree row, by default index: a row the owner switched off in
 * the Edit Settings Menu screen. Independent of the display order above --
 * reordering never moves a bit -- and of Settings Mode, which the tree
 * filter ANDs it with (widgets/menu.c). */
static unsigned char settings_hidden_rows[SETTINGS_MENU_ROWS];

bool settings_tree_row_hidden(unsigned idx)
{
    return idx < SETTINGS_MENU_ROWS && settings_hidden_rows[idx];
}

void settings_hidden_rows_load_from_cfg(void *setting, char *value)
{
    menu_order_hide_parse(settings_menu_keys, SETTINGS_MENU_ROWS, value,
                          settings_hidden_rows);
    if (setting)
        *(bool *)setting = true;
}

char *settings_hidden_rows_write_to_cfg(void *setting, char *buf, int buf_len)
{
    (void)setting;
    return menu_order_hide_write(settings_menu_keys, SETTINGS_MENU_ROWS,
                                 settings_hidden_rows, buf, buf_len);
}

bool settings_hidden_rows_is_changed(void *setting, void *defaultval)
{
    (void)setting;
    (void)defaultval;
    return menu_order_hide_is_changed(SETTINGS_MENU_ROWS,
                                     settings_hidden_rows);
}

void settings_hidden_rows_set_default(void *setting, void *defaultval)
{
    (void)defaultval;
    menu_order_hide_clear(SETTINGS_MENU_ROWS, settings_hidden_rows);
    if (setting)
        *(bool *)setting = false;
}

/** The Settings submenus' row orders (m6) **/

/* The order line is written into config.cfg's line buffer: one size for both
 * reader and writer, or a value could be written that cannot be read back. */
_Static_assert(MENU_ORDER_LINE_MAX == SETTINGS_MAX_LINE,
               "the order line buffer mirrors the settings line buffer");

/* The 83 menus of the Settings tree below main_menu_ (docs/plans/m6/CONTRACT.md
 * section 1), in the order the tables list them. main_menu_ itself keeps
 * "settings menu order". */
extern const struct menu_item_ex album_covers_filter_menu;
extern const struct menu_item_ex album_covers_menu;
extern const struct menu_item_ex album_covers_sort_menu;
extern const struct menu_item_ex art_cache_menu;
extern const struct menu_item_ex carousel_appearance_link;
extern const struct menu_item_ex carousel_appearance_menu;
extern const struct menu_item_ex backlight_menu;
extern const struct menu_item_ex peak_meter_menu;
extern const struct menu_item_ex scroll_settings_menu;
extern const struct menu_item_ex sel_backlight;
extern const struct menu_item_ex equalizer_menu;
extern const struct menu_item_ex accessories_menu;
extern const struct menu_item_ex album_sort_menu;
extern const struct menu_item_ex autoresume_menu;
extern const struct menu_item_ex car_adapter_mode_menu;
extern const struct menu_item_ex debug_logs_menu;
extern const struct menu_item_ex extra_rows_menu;
extern const struct menu_item_ex file_menu;
extern const struct menu_item_ex file_sort_menu;
extern const struct menu_item_ex keyclick_menu;
extern const struct menu_item_ex language_menu;
extern const struct menu_item_ex library_menu;
extern const struct menu_item_ex limits_menu;
extern const struct menu_item_ex liner_notes_menu;
extern const struct menu_item_ex maintenance_menu;
extern const struct menu_item_ex music_menu;
extern const struct menu_item_ex music_sort_menu;
extern const struct menu_item_ex playlist_engine_menu;
extern const struct menu_item_ex power_menu;
extern const struct menu_item_ex search_menu;
extern const struct menu_item_ex sleep_timer_menu;
extern const struct menu_item_ex startup_shutdown_menu;
extern const struct menu_item_ex storage_menu;
extern const struct menu_item_ex system_menu;
extern const struct menu_item_ex tagcache_menu;
#ifdef HAVE_COMPOSITE_VIDEO_OUT
extern const struct menu_item_ex tv_out_menu;
#endif
#ifdef HAVE_USB_HOST_AUDIO
extern const struct menu_item_ex usb_dac_menu;
#endif
extern const struct menu_item_ex usb_menu;
extern const struct menu_item_ex viewers_menu;
extern const struct menu_item_ex voice_settings_menu;
extern const struct menu_item_ex wps_appearance_link;
extern const struct menu_item_ex wps_appearance_menu;
extern const struct menu_item_ex wps_settings;
extern const struct menu_item_ex lyric_viewer_menu;
extern const struct menu_item_ex manage_settings;
extern const struct menu_item_ex crossfade_settings_menu;
extern const struct menu_item_ex ff_rewind_settings_menu;
extern const struct menu_item_ex playback_settings;
extern const struct menu_item_ex replaygain_settings_menu;
extern const struct menu_item_ex unplug_menu;
extern const struct menu_item_ex currentplaylist_settings_menu;
extern const struct menu_item_ex playlist_options;
extern const struct menu_item_ex playlist_settings;
extern const struct menu_item_ex viewer_settings_menu;
extern const struct menu_item_ex lib_menu;
extern const struct menu_item_ex compressor_menu;
extern const struct menu_item_ex crossfeed_menu;
#ifdef HAVE_OUTPUT_SOUND_DOCK
extern const struct menu_item_ex dock_sound_menu;
#endif
#ifdef HAVE_OUTPUT_SOUND
extern const struct menu_item_ex edit_dock_menu;
extern const struct menu_item_ex edit_usb_dac_menu;
#endif
extern const struct menu_item_ex effects_menu;
extern const struct menu_item_ex output_quality_menu;
#if defined(HAVE_OUTPUT_SOUND_DAC) || defined(HAVE_OUTPUT_SOUND_DOCK)
extern const struct menu_item_ex outputs_menu;
#endif
extern const struct menu_item_ex room_menu;
extern const struct menu_item_ex sound_settings;
extern const struct menu_item_ex spatial_menu;
extern const struct menu_item_ex surround_menu;
#ifdef HAVE_OUTPUT_SOUND_DAC
extern const struct menu_item_ex usb_dac_sound_menu;
#endif
extern const struct menu_item_ex spun_menu;
extern const struct menu_item_ex text_viewer_menu;
extern const struct menu_item_ex activity_indicators_menu;
extern const struct menu_item_ex appearance_menu;
extern const struct menu_item_ex art_rows_menu;
#ifndef HAVE_LCD_SHADOW_GREY
extern const struct menu_item_ex colours_menu;
#endif
extern const struct menu_item_ex context_menus_menu;
extern const struct menu_item_ex edit_context_menus_menu;
extern const struct menu_item_ex dialog_settings;
extern const struct menu_item_ex elements_menu;
#ifndef HAVE_LCD_SHADOW_GREY
extern const struct menu_item_ex lss_settings;
#endif
extern const struct menu_item_ex menus_menu;
extern const struct menu_item_ex music_appearance_menu;
extern const struct menu_item_ex scrollbar_menu;
extern const struct menu_item_ex skins_menu;
extern const struct menu_item_ex time_menu;

/* Bind one descriptor to its menu's live row array, and refuse a key table
 * that does not name exactly the rows the menu has: a count mismatch would
 * silently map saved keys to the wrong rows. */
#define MENU_ORDER_BIND(menu)                                                \
    do {                                                                     \
        menu_order_bind(&menu_order_settings_##menu, (menu).submenus,        \
                        sizeof((menu).submenus[0]));                           \
        if (menu_order_settings_##menu.count != MENU_GET_COUNT((menu).flags)) \
            panicf("menu order: %s has %d rows, table %d", #menu,             \
                   MENU_GET_COUNT((menu).flags),                              \
                   menu_order_settings_##menu.count);                          \
    } while (0)

void menu_order_bind_settings_menus(void)
{
    static bool bound;

    if (bound)
        return;
    bound = true;
    MENU_ORDER_BIND(album_covers_filter_menu);
    MENU_ORDER_BIND(album_covers_menu);
    MENU_ORDER_BIND(album_covers_sort_menu);
    MENU_ORDER_BIND(art_cache_menu);
    MENU_ORDER_BIND(carousel_appearance_link);
    MENU_ORDER_BIND(carousel_appearance_menu);
    MENU_ORDER_BIND(backlight_menu);
    MENU_ORDER_BIND(peak_meter_menu);
    MENU_ORDER_BIND(scroll_settings_menu);
    MENU_ORDER_BIND(sel_backlight);
    MENU_ORDER_BIND(equalizer_menu);
    MENU_ORDER_BIND(accessories_menu);
    MENU_ORDER_BIND(album_sort_menu);
    MENU_ORDER_BIND(autoresume_menu);
    MENU_ORDER_BIND(car_adapter_mode_menu);
    MENU_ORDER_BIND(debug_logs_menu);
    MENU_ORDER_BIND(extra_rows_menu);
    MENU_ORDER_BIND(file_menu);
    MENU_ORDER_BIND(file_sort_menu);
    MENU_ORDER_BIND(keyclick_menu);
    MENU_ORDER_BIND(language_menu);
    MENU_ORDER_BIND(library_menu);
    MENU_ORDER_BIND(limits_menu);
    MENU_ORDER_BIND(liner_notes_menu);
    MENU_ORDER_BIND(maintenance_menu);
    MENU_ORDER_BIND(music_menu);
    MENU_ORDER_BIND(music_sort_menu);
    MENU_ORDER_BIND(playlist_engine_menu);
    MENU_ORDER_BIND(power_menu);
    MENU_ORDER_BIND(search_menu);
    MENU_ORDER_BIND(sleep_timer_menu);
    MENU_ORDER_BIND(startup_shutdown_menu);
    MENU_ORDER_BIND(storage_menu);
    MENU_ORDER_BIND(system_menu);
    MENU_ORDER_BIND(tagcache_menu);
#ifdef HAVE_COMPOSITE_VIDEO_OUT
    MENU_ORDER_BIND(tv_out_menu);
#endif
#ifdef HAVE_USB_HOST_AUDIO
    MENU_ORDER_BIND(usb_dac_menu);
#endif
    MENU_ORDER_BIND(usb_menu);
    MENU_ORDER_BIND(viewers_menu);
    MENU_ORDER_BIND(voice_settings_menu);
    MENU_ORDER_BIND(wps_appearance_link);
    MENU_ORDER_BIND(wps_appearance_menu);
    MENU_ORDER_BIND(wps_settings);
    MENU_ORDER_BIND(lyric_viewer_menu);
    MENU_ORDER_BIND(manage_settings);
    MENU_ORDER_BIND(crossfade_settings_menu);
    MENU_ORDER_BIND(ff_rewind_settings_menu);
    MENU_ORDER_BIND(playback_settings);
    MENU_ORDER_BIND(replaygain_settings_menu);
    MENU_ORDER_BIND(unplug_menu);
    MENU_ORDER_BIND(currentplaylist_settings_menu);
    MENU_ORDER_BIND(playlist_options);
    MENU_ORDER_BIND(playlist_settings);
    MENU_ORDER_BIND(viewer_settings_menu);
    MENU_ORDER_BIND(lib_menu);
    MENU_ORDER_BIND(compressor_menu);
    MENU_ORDER_BIND(crossfeed_menu);
#ifdef HAVE_OUTPUT_SOUND_DOCK
    MENU_ORDER_BIND(dock_sound_menu);
#endif
#ifdef HAVE_OUTPUT_SOUND
    MENU_ORDER_BIND(edit_dock_menu);
    MENU_ORDER_BIND(edit_usb_dac_menu);
#endif
    MENU_ORDER_BIND(effects_menu);
    MENU_ORDER_BIND(output_quality_menu);
#if defined(HAVE_OUTPUT_SOUND_DAC) || defined(HAVE_OUTPUT_SOUND_DOCK)
    MENU_ORDER_BIND(outputs_menu);
#endif
    MENU_ORDER_BIND(room_menu);
    MENU_ORDER_BIND(sound_settings);
    MENU_ORDER_BIND(spatial_menu);
    MENU_ORDER_BIND(surround_menu);
#ifdef HAVE_OUTPUT_SOUND_DAC
    MENU_ORDER_BIND(usb_dac_sound_menu);
#endif
    MENU_ORDER_BIND(spun_menu);
    MENU_ORDER_BIND(text_viewer_menu);
    MENU_ORDER_BIND(activity_indicators_menu);
    MENU_ORDER_BIND(appearance_menu);
    MENU_ORDER_BIND(art_rows_menu);
#ifndef HAVE_LCD_SHADOW_GREY
    MENU_ORDER_BIND(colours_menu);
#endif
    MENU_ORDER_BIND(context_menus_menu);
    MENU_ORDER_BIND(dialog_settings);
    MENU_ORDER_BIND(elements_menu);
#ifndef HAVE_LCD_SHADOW_GREY
    MENU_ORDER_BIND(lss_settings);
#endif
    MENU_ORDER_BIND(menus_menu);
    MENU_ORDER_BIND(music_appearance_menu);
    MENU_ORDER_BIND(scrollbar_menu);
    MENU_ORDER_BIND(skins_menu);
    MENU_ORDER_BIND(time_menu);
}

/* Every descriptor, for the boot path: the settings' own loaders call this
 * before they parse a line, so a menu is bound before its order is applied. */
void menu_order_bind_menus(void)
{
    menu_order_bind_settings_menus();
    menu_order_bind_context_menus();
}
