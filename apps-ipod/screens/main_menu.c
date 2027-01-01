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
#include "system/output_sound.h"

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
            output_sound_reset();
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
          &show_about_item,
#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
          &change_connection_item,
#endif
          &show_info_item, &signal_path_item,
          &show_credits_item, &bg_task_info, &show_license_item,
          &system_power_menu, &debug_menu_item);

/* System's rows as a layout (settings/menu_layout.c), in info_menu's order:
 * which are shown, and in what order. About stays. */
static const struct layout_row system_rows[] = {
    { LAYOUT_KEY("about"),      LANG_ABOUT,         LAYOUT_KEEP },
#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
    { LAYOUT_KEY("connection"), LANG_CHANGE_CONNECTION, 0 },
#endif
    { LAYOUT_KEY("info"),       LANG_ROCKBOX_INFO,  0 },
    { LAYOUT_KEY("signalpath"), LANG_SIGNAL_PATH,   0 },
    { LAYOUT_KEY("credits"),    LANG_CREDITS,       0 },
    { LAYOUT_KEY("bgtasks"),    LANG_BG_TASK_INFO,  0 },
    { LAYOUT_KEY("license"),    LANG_LICENSE,       0 },
    { LAYOUT_KEY("power"),      LANG_POWER,         0 },
    { LAYOUT_KEY("debug"),      LANG_DEBUG,         0 },
};

const struct menu_layout system_layout = {
    system_rows, ARRAYLEN(system_rows), true, &global_settings.system_layout,
    NULL, 0,
};

LAYOUT_CFG_HANDLERS(system_layout, system_layout)

int system_layout_editor(void)
{
    return layout_editor(&system_layout, str(LANG_SYSTEM), NULL, NULL);
}

MENUITEM_FUNCTION(main_menu_config_item, 0, ID2P(LANG_MAIN_MENU_SETTINGS),
                  main_menu_config, NULL, Icon_NOICON);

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
