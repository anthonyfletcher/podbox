/***************************************************************************
 * Original code from RockBox
 * was: apps/menus/theme_menu.c
 * Copyright (C) 2007 Jonathan Gordon
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * Theme settings menu: skin selection, fonts, colours and backdrop.
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>
#include <limits.h>
#include <string.h>
#include "config.h"
#include "lang.h"
#include "kernel.h"
#include "input/action.h"
#include "settings/settings.h"
#include "rbpaths.h"
#include "widgets/menu.h"
#include "dir.h"
#include "screens/browse/browser.h"
#include "widgets/list.h"
#include "widgets/color_picker.h"
#include "lcd.h"
#ifdef HAVE_LCD_COLOUR_MODE
#include "lcd-colour.h"
#include "system/screen_colour.h"
#endif
#include "skin/backdrop.h"
#include "exported_settings.h"
#include "system/appevents.h"
#include "draw/viewport.h"
#include "draw/color.h"
#include "skin/skin_albumart_color.h"
#include "skin/statusbar_skinned.h"
#include "skin/skin_engine.h"
#include "widgets/splash.h"
#include "draw/icon_bitmaps.h"
#include "files/filetypes.h"
#include "screens/context_menu.h"
#include "screens/context_menu_config.h"
#include "screens/browse/browser_disk.h"   /* playlists_layout_editor */
#include "screens/browse/ebook_shelf.h"    /* ebook_shelf_layout_editor */
#include "files/videos.h"                   /* HAVE_VIDEO_SHELF */
#ifdef HAVE_VIDEO_SHELF
#include "screens/browse/video_shelf.h"    /* video_shelf_layout_editor */
#endif
#include "screens/browse/browser_db.h"     /* browser_db_layout_editor */
#include "playlist/mood_screen.h"          /* moods_layout_editor */

/**
* Menu to clear the backdrop image
 */
static int clear_main_backdrop(void)
{
    global_settings.backdrop_file[0] = '-';
    global_settings.backdrop_file[1] = '\0';
    /* Written without a settings screen, so the tweak is marked by hand --
     * otherwise "no backdrop" lasts only until the next theme load. */
    settings_mark_user_tweak(find_setting(global_settings.backdrop_file));
    skin_backdrop_load_setting();
    viewportmanager_theme_enable(SCREEN_MAIN, false, NULL);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
    settings_save();
    return 0;
}
MENUITEM_FUNCTION(clear_main_bd, 0, ID2P(LANG_CLEAR_BACKDROP),
                  clear_main_backdrop, NULL, Icon_NOICON);

/* Throw away the appearance changes made by hand under this theme and reload
 * it, so it looks the way its author shipped it. The way back from having
 * tweaked something into a corner, and the only way to empty the overlay. */
static int forget_theme_tweaks(void)
{
    if (!settings_forget_theme_tweaks())
        splash(HZ, ID2P(LANG_THEME_NO_TWEAKS));
    return 0;
}
MENUITEM_FUNCTION(forget_tweaks_item, 0, ID2P(LANG_THEME_FORGET_TWEAKS),
                  forget_theme_tweaks, NULL, Icon_NOICON);

/* A grey panel has no colours to pick, so none of the pickers below are
 * built for it: its theme's .cfg sets the greys. */
#ifndef HAVE_LCD_SHADOW_GREY
enum Colors {
    COLOR_FG = 0,
    COLOR_BG,
    COLOR_LSS,
    COLOR_LSE,
    COLOR_LST,
    COLOR_SEP,
    /* The nine modal-dialog colours. Only used when Dialog Colours is On --
       Auto derives them and ignores what is set here. */
    COLOR_DLG_BOX_FG,
    COLOR_DLG_BOX_BG,
    COLOR_DLG_BOX_BORDER,
    COLOR_DLG_BTN_FG,
    COLOR_DLG_BTN_BG,
    COLOR_DLG_BTN_BORDER,
    COLOR_DLG_BTN_FG_SEL,
    COLOR_DLG_BTN_BG_SEL,
    COLOR_DLG_BTN_BORDER_SEL,
    /* Not one of the nine: the shadow applies whatever Dialog Colours says. */
    COLOR_DLG_BOX_SHADOW,
    COLOR_COUNT
};
static struct colour_info
{
    int *setting;
    int lang_id;
} colors[COLOR_COUNT] = {
    [COLOR_FG] = {&global_settings.fg_color, LANG_FOREGROUND_COLOR},
    [COLOR_BG] = {&global_settings.bg_color, LANG_BACKGROUND_COLOR},
    [COLOR_LSS] = {&global_settings.lss_color, LANG_SELECTOR_START_COLOR},
    [COLOR_LSE] = {&global_settings.lse_color, LANG_SELECTOR_END_COLOR},
    [COLOR_LST] = {&global_settings.lst_color, LANG_SELECTOR_TEXT_COLOR},
    [COLOR_SEP] = {&global_settings.list_separator_color, LANG_LIST_SEPARATOR_COLOR},
    [COLOR_DLG_BOX_FG] = {&global_settings.dialog_box_fg, LANG_DIALOG_BOX_FG},
    [COLOR_DLG_BOX_BG] = {&global_settings.dialog_box_bg, LANG_DIALOG_BOX_BG},
    [COLOR_DLG_BOX_BORDER] = {&global_settings.dialog_box_border,
                              LANG_DIALOG_BOX_BORDER},
    [COLOR_DLG_BTN_FG] = {&global_settings.dialog_btn_fg, LANG_DIALOG_BTN_FG},
    [COLOR_DLG_BTN_BG] = {&global_settings.dialog_btn_bg, LANG_DIALOG_BTN_BG},
    [COLOR_DLG_BTN_BORDER] = {&global_settings.dialog_btn_border,
                              LANG_DIALOG_BTN_BORDER},
    [COLOR_DLG_BTN_FG_SEL] = {&global_settings.dialog_btn_fg_sel,
                              LANG_DIALOG_BTN_FG_SEL},
    [COLOR_DLG_BTN_BG_SEL] = {&global_settings.dialog_btn_bg_sel,
                              LANG_DIALOG_BTN_BG_SEL},
    [COLOR_DLG_BTN_BORDER_SEL] = {&global_settings.dialog_btn_border_sel,
                                  LANG_DIALOG_BTN_BORDER_SEL},
    [COLOR_DLG_BOX_SHADOW] = {&global_settings.dialog_box_shadow_color,
                              LANG_DIALOG_BOX_SHADOW_COLOR},
};

/**
 * Menu for fore/back/selection colors
 */
static int set_color_func(void* color)
{
    int res, c = (intptr_t)color, banned_color=-1, old_color;
    /* Don't let foreground be set the same as background and vice-versa */
    if (c == COLOR_BG)
        banned_color = *colors[COLOR_FG].setting;
    else if (c == COLOR_FG || c == COLOR_SEP)
        banned_color = *colors[COLOR_BG].setting;

    /* A theme's palette word opens the picker at the album's colour for it,
     * and stays unless a colour is picked */
    old_color = *colors[c].setting;
    int pick = (old_color & COLOR_WORD) ? (int)dynamic_colors_resolve(old_color)
                                        : old_color;
    int opened = pick;
    res = (int)set_color(str(colors[c].lang_id), &pick, banned_color);
    if (pick != opened)
        *colors[c].setting = pick;
    if (old_color != *colors[c].setting)
    {
        /* Colours never reach option_screen() -- every row here is a
         * MENUITEM_FUNCTION running the picker -- so the tweak is marked by
         * hand. One call covers all fifteen, since they share this function. */
        settings_mark_user_tweak(find_setting(colors[c].setting));

        /* settings_apply_skins() re-parses every skin, which is long enough to
         * read as a hang -- the picker has closed and nothing else is on screen
         * yet. splash(0, ...) draws and returns; the reload overdraws it. */
        splash(0, ID2P(LANG_WAIT));
        settings_save();
        settings_apply(false);
        settings_apply_skins();
    }
    return res;
}

static int reset_color(void)
{
    global_settings.fg_color = LCD_DEFAULT_FG;
    global_settings.bg_color = LCD_DEFAULT_BG;
    global_settings.lss_color = LCD_DEFAULT_LS;
    global_settings.lse_color = LCD_DEFAULT_BG;
    global_settings.lst_color = LCD_DEFAULT_FG;
    global_settings.list_separator_color = LCD_DARKGRAY;
    global_settings.colors_file[0] = '-';
    global_settings.colors_file[1] = '\0';

    read_color_theme_file();
    settings_save();
    settings_apply(false);
    settings_apply_skins();
    return 0;
}
MENUITEM_FUNCTION_W_PARAM(set_bg_col, 0, ID2P(LANG_BACKGROUND_COLOR),
                          set_color_func, (void*)COLOR_BG, NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_fg_col, 0, ID2P(LANG_FOREGROUND_COLOR),
                          set_color_func, (void*)COLOR_FG, NULL, Icon_NOICON);
/* Which of the three the selector actually reads depends on its type: the
   pointer and the inverted bar read none of them, a flat bar reads the primary
   and the text colour, and only a gradient reads the secondary. Listed when
   read and not otherwise, so the screen never offers a colour that cannot
   show. Line Selector Type is in Elements. */
static bool selector_is_coloured(void)
{
    return global_settings.cursor_style == SYNCLIST_CURSOR_COLOR
        || global_settings.cursor_style == SYNCLIST_CURSOR_GRADIENT;
}

static int selector_color_callback(int action,
                                   const struct menu_item_ex *this_item,
                                   struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !selector_is_coloured())
        return ACTION_EXIT_MENUITEM;
    return action;
}

/* The second colour of the gradient, and nothing else draws one. */
static int selector_end_color_callback(int action,
                                       const struct menu_item_ex *this_item,
                                       struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.cursor_style != SYNCLIST_CURSOR_GRADIENT)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION_W_PARAM(set_lss_col, 0, ID2P(LANG_SELECTOR_START_COLOR),
                          set_color_func, (void*)COLOR_LSS,
                          selector_color_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_lse_col, 0, ID2P(LANG_SELECTOR_END_COLOR),
                          set_color_func, (void*)COLOR_LSE,
                          selector_end_color_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_lst_col, 0, ID2P(LANG_SELECTOR_TEXT_COLOR),
                          set_color_func, (void*)COLOR_LST,
                          selector_color_callback, Icon_NOICON);

/* Drawn only where a separator has a height to draw. */
static int separator_color_callback(int action,
                                    const struct menu_item_ex *this_item,
                                    struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.list_separator_height == 0)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION_W_PARAM(set_sep_col, 0, ID2P(LANG_LIST_SEPARATOR_COLOR),
                          set_color_func, (void*)COLOR_SEP,
                          separator_color_callback, Icon_NOICON);
MENUITEM_FUNCTION(reset_colors, 0, ID2P(LANG_RESET_COLORS),
                  reset_color, NULL, Icon_NOICON);

/* The submenu goes with its rows: without the callback it would still be
   listed and would open on an empty screen. */
MAKE_MENU(lss_settings, ID2P(LANG_SELECTOR_COLOR_MENU),
            selector_color_callback, Icon_NOICON,
            &set_lss_col, &set_lse_col, &set_lst_col
         );
#endif /* !HAVE_LCD_SHADOW_GREY */

/* Modal dialog chrome. Every setting here is F_THEMERESET: loading a theme
   returns all of them to the shipped defaults, so a theme that says nothing
   about dialogs cannot inherit the last theme's. That applies to changes made
   here too -- they last until the next theme is loaded. */

/* The nine below are read only in DIALOG_COLORS_ON: Auto derives its three
   from the theme (or the album), and Off inherits them. Listing them in the
   other two modes would be listing nine rows that change nothing, so they are
   hidden until the mode that reads them is chosen. */
#ifndef HAVE_LCD_SHADOW_GREY
static int dialog_palette_callback(int action,
                                   const struct menu_item_ex *this_item,
                                   struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.dialog_colors != DIALOG_COLORS_ON)
        return ACTION_EXIT_MENUITEM;
    return action;
}

/* A border's colour, shown only while that border has a width */
static int box_border_callback(int action, const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.dialog_box_border_width == 0)
        return ACTION_EXIT_MENUITEM;
    return dialog_palette_callback(action, this_item, this_list);
}

static int btn_border_callback(int action, const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.dialog_btn_border_width == 0)
        return ACTION_EXIT_MENUITEM;
    return dialog_palette_callback(action, this_item, this_list);
}

MENUITEM_FUNCTION_W_PARAM(set_dlg_box_fg, 0, ID2P(LANG_DIALOG_BOX_FG),
                          set_color_func, (void*)COLOR_DLG_BOX_FG,
                          dialog_palette_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_box_bg, 0, ID2P(LANG_DIALOG_BOX_BG),
                          set_color_func, (void*)COLOR_DLG_BOX_BG,
                          dialog_palette_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_box_border, 0, ID2P(LANG_DIALOG_BOX_BORDER),
                          set_color_func, (void*)COLOR_DLG_BOX_BORDER,
                          box_border_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_btn_fg, 0, ID2P(LANG_DIALOG_BTN_FG),
                          set_color_func, (void*)COLOR_DLG_BTN_FG,
                          dialog_palette_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_btn_bg, 0, ID2P(LANG_DIALOG_BTN_BG),
                          set_color_func, (void*)COLOR_DLG_BTN_BG,
                          dialog_palette_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_btn_border, 0, ID2P(LANG_DIALOG_BTN_BORDER),
                          set_color_func, (void*)COLOR_DLG_BTN_BORDER,
                          btn_border_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_btn_fg_sel, 0, ID2P(LANG_DIALOG_BTN_FG_SEL),
                          set_color_func, (void*)COLOR_DLG_BTN_FG_SEL,
                          dialog_palette_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_btn_bg_sel, 0, ID2P(LANG_DIALOG_BTN_BG_SEL),
                          set_color_func, (void*)COLOR_DLG_BTN_BG_SEL,
                          dialog_palette_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(set_dlg_btn_border_sel, 0,
                          ID2P(LANG_DIALOG_BTN_BORDER_SEL),
                          set_color_func, (void*)COLOR_DLG_BTN_BORDER_SEL,
                          btn_border_callback, Icon_NOICON);
#endif

MENUITEM_SETTING(dialog_colors, &global_settings.dialog_colors, NULL);
MENUITEM_SETTING(dialog_box_border_width,
                 &global_settings.dialog_box_border_width, NULL);
MENUITEM_SETTING(dialog_box_radius, &global_settings.dialog_box_radius, NULL);
MENUITEM_SETTING(dialog_box_margin, &global_settings.dialog_box_margin, NULL);
MENUITEM_SETTING(dialog_box_shadow, &global_settings.dialog_box_shadow, NULL);
/* Unlike the nine, this one applies in every dialog colour mode -- but only
   when there is a shadow to colour. Dialog Box Shadow is in Dialogs. */
#ifndef HAVE_LCD_SHADOW_GREY
static int shadow_color_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.dialog_box_shadow == 0)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION_W_PARAM(set_dlg_box_shadow_col, 0,
                          ID2P(LANG_DIALOG_BOX_SHADOW_COLOR),
                          set_color_func, (void*)COLOR_DLG_BOX_SHADOW,
                          shadow_color_callback, Icon_NOICON);
#endif
MENUITEM_SETTING(dialog_btn_border_width,
                 &global_settings.dialog_btn_border_width, NULL);
MENUITEM_SETTING(dialog_btn_border_radius,
                 &global_settings.dialog_btn_border_radius, NULL);

/* Shape first, then colour: the shadow's colour sits beside the shadow, and
   the nine follow the mode that reveals them. */
MAKE_MENU(dialog_settings, ID2P(LANG_DIALOGS_MENU), NULL, Icon_Display_menu,
            &dialog_box_border_width,
            &dialog_box_radius,
            &dialog_box_margin,
            &dialog_box_shadow,
#ifndef HAVE_LCD_SHADOW_GREY
            &set_dlg_box_shadow_col,
#endif
            &dialog_btn_border_width,
            &dialog_btn_border_radius,
            &dialog_colors                 /* Dialog Colour Mode */
#ifndef HAVE_LCD_SHADOW_GREY
            , &set_dlg_box_fg, &set_dlg_box_bg, &set_dlg_box_border,
            &set_dlg_btn_fg, &set_dlg_btn_bg, &set_dlg_btn_border,
            &set_dlg_btn_fg_sel, &set_dlg_btn_bg_sel, &set_dlg_btn_border_sel
#endif
            );



/** Bars menu **/
/*                                  */

static int statusbar_callback_ex(int action,const struct menu_item_ex *this_item,
                                enum screen_type screen)
{
    (void)this_item;
    /* we save the old statusbar value here, so the old statusbars can get
     * removed and cleared from the display properly on exiting
     * (in gui_statusbar_changed() ) */
    static enum statusbar_values old_bar[NB_SCREENS];
    switch (action)
    {
        case ACTION_ENTER_MENUITEM:
            old_bar[screen] = statusbar_position(screen);
            break;
        case ACTION_EXIT_MENUITEM:
            if (old_bar[screen] != statusbar_position(screen))
                settings_apply_skins();
            break;
    }
    return ACTION_REDRAW;
}

static int statusbar_callback(int action,
                             const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    (void)this_list;
    return statusbar_callback_ex(action, this_item, SCREEN_MAIN);
}

MENUITEM_SETTING(scrollbar_item, &global_settings.scrollbar, NULL);
MENUITEM_SETTING(scrollbar_width, &global_settings.scrollbar_width, NULL);
MENUITEM_SETTING(statusbar, &global_settings.statusbar, statusbar_callback);
MENUITEM_SETTING(volume_type, &global_settings.volume_type, NULL);
MENUITEM_SETTING(battery_display, &global_settings.battery_display, NULL);
MENUITEM_SETTING(show_disk_activity, &global_settings.show_disk_activity,
                 NULL);
MENUITEM_SETTING(show_background_tasks, &global_settings.show_background_tasks,
                 NULL);
MENUITEM_SETTING(show_working, &global_settings.show_working, NULL);
MAKE_MENU(activity_indicators_menu, ID2P(LANG_ACTIVITY_INDICATORS), NULL,
            Icon_NOICON,
            &show_disk_activity,
            &show_background_tasks,
            &show_working);

/*                                  */

static struct browse_folder_info fonts = {FONT_DIR, SHOW_FONT};
static struct browse_folder_info sbs   = {SBS_DIR, SHOW_SBS};
static struct browse_folder_info wps = {WPS_DIR, SHOW_WPS};
static struct browse_folder_info themes = {THEME_DIR, SHOW_CFG};

/* The two stock themes are fallbacks rather than looks anyone would pick, so
 * the theme list offers them only under Settings Mode: Everything. */
static bool theme_shown(char *name, int attr, struct browser_context *tc)
{
    (void)attr;
    (void)tc;
    return global_settings.settings_mode != SETTINGS_MODE_STANDARD
        || (strcasecmp(name, "rockbox_failsafe.cfg")
            && strcasecmp(name, "rockbox_default_icons.cfg"));
}

int browse_folder(void *param)
{
    const char *ext, *setting;
    int lang_id = -1;
    char selected[MAX_FILENAME+10];
    const struct browse_folder_info *info =
        (const struct browse_folder_info*)param;

    struct browse_context browse = {
        .dirfilter = info->show_options,
        .icon = Icon_NOICON,
        .root = info->dir,
        .callback_show_item = info == &themes ? theme_shown : NULL,
    };

    if (!dir_exists(info->dir)) {
        splash(HZ, ID2P(LANG_PLAYLIST_DIRECTORY_ACCESS_ERROR));
        return GO_TO_PREVIOUS;
    }

    /* if we are in a special settings folder, center the current setting */
    switch(info->show_options)
    {
        case SHOW_LNG:
            ext = "lng";
            if (global_settings.lang_file[0])
                setting = global_settings.lang_file;
            else
                setting = "english";
            lang_id = LANG_LANGUAGE;
            break;
        case SHOW_WPS:
            ext = "wps";
            setting = global_settings.wps_file;
            lang_id = LANG_WHILE_PLAYING;
            break;
        case SHOW_FONT:
            ext = "fnt";
            setting = global_settings.font_file;
            lang_id = LANG_CUSTOM_FONT;
            break;
        case SHOW_SBS:
            ext = "sbs";
            setting = global_settings.sbs_file;
            lang_id = LANG_BASE_SKIN;
            break;
        default:
            ext = setting = NULL;
            break;
    }

    /* If we've found a file to center on, do it */
    if (setting)
    {
        /* if setting != NULL, ext is initialized */
        snprintf(selected, sizeof(selected), "%s.%s", setting, ext);
        browse.selected = selected;
        browse.icon = Icon_Questionmark;
        browse.title = str(lang_id);
    }

    browser_get_context()->browse = NULL;  /*bugfix - force root dir reload */
    return rockbox_browse(&browse);
}

MENUITEM_FUNCTION_W_PARAM(browse_fonts, 0, ID2P(LANG_CUSTOM_FONT),
                          browse_folder, (void*)&fonts, NULL, Icon_Font);

MENUITEM_FUNCTION_W_PARAM(browse_sbs, 0, ID2P(LANG_BASE_SKIN),
                          browse_folder, (void*)&sbs, NULL, Icon_Wps);
MENUITEM_FUNCTION_W_PARAM(browse_wps, 0, ID2P(LANG_WHILE_PLAYING),
                          browse_folder, (void*)&wps, NULL, Icon_Wps);

static int showicons_callback(int action,
                             const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    static bool old_icons;
    switch (action)
    {
        case ACTION_ENTER_MENUITEM:
            old_icons = global_settings.show_icons;
            break;
        case ACTION_EXIT_MENUITEM:
            if (old_icons != global_settings.show_icons)
                icons_init();
            break;
    }
    return ACTION_REDRAW;
}

MENUITEM_SETTING(show_icons, &global_settings.show_icons, showicons_callback);
MENUITEM_FUNCTION_W_PARAM(browse_themes, 0, ID2P(LANG_CUSTOM_THEME),
                          browse_folder, (void*)&themes, NULL, Icon_Config);
MENUITEM_SETTING(cursor_style, &global_settings.cursor_style, NULL);
MENUITEM_SETTING(sep_menu, &global_settings.list_separator_height, NULL);
MENUITEM_SETTING(screen_transitions, &global_settings.screen_transitions,
                 NULL);
#ifndef HAVE_LCD_SHADOW_GREY
/* Background turns the cover's colours light or dark, so it goes with them */
static int dynamic_background_callback(int action,
                                       const struct menu_item_ex *this_item,
                                       struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !global_settings.dynamic_colors)
        return ACTION_EXIT_MENUITEM;
    return action;
}
MENUITEM_SETTING(dynamic_colors, &global_settings.dynamic_colors, NULL);
#ifdef HAVE_LCD_COLOUR_MODE
MENUITEM_SETTING_W_LABEL(screen_colour, &global_settings.screen_colour,
                         ID2P(LANG_SCREEN_COLOUR_MODE), NULL);
/* Warmth is Night's and Auto Night's; the hours, Auto Night's alone */
static int night_warmth_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.screen_colour != LCD_COLOUR_NIGHT &&
        global_settings.screen_colour != SCREEN_COLOUR_AUTO)
        return ACTION_EXIT_MENUITEM;
    return action;
}
static int night_hours_callback(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.screen_colour != SCREEN_COLOUR_AUTO)
        return ACTION_EXIT_MENUITEM;
    return action;
}
MENUITEM_SETTING(night_warmth, &global_settings.night_warmth,
                 night_warmth_callback);
MENUITEM_SETTING(night_from, &global_settings.night_from,
                 night_hours_callback);
MENUITEM_SETTING(night_until, &global_settings.night_until,
                 night_hours_callback);
/* Over every theme and kept across them, so apart from Interface Colours,
 * which a theme sets */
MAKE_MENU(screen_colour_menu, ID2P(LANG_SCREEN_COLOUR), NULL,
          Icon_Display_menu,
            &screen_colour,
            &night_warmth,
            &night_from,
            &night_until);
#endif
MENUITEM_SETTING(dynamic_colors_background,
                 &global_settings.dynamic_colors_background,
                 dynamic_background_callback);
#endif

/* Art beside the rows in the database browser. Both come from the shared
 * thumbnail cache, so turning them off only stops them being drawn. They are
 * a property of the look rather than of the database, and a theme that wants
 * them says so in its .cfg. */
MENUITEM_SETTING(db_albumart, &global_settings.db_albumart, NULL);
MENUITEM_SETTING(db_artistart, &global_settings.db_artistart, NULL);
MENUITEM_SETTING(db_artist_cover, &global_settings.db_artist_cover, NULL);
MENUITEM_SETTING(db_featuredart, &global_settings.db_featuredart, NULL);
MENUITEM_SETTING(db_bookart, &global_settings.db_bookart, NULL);
MENUITEM_SETTING(db_authorart, &global_settings.db_authorart, NULL);
MENUITEM_SETTING(db_author_cover, &global_settings.db_author_cover, NULL);
MENUITEM_SETTING(db_ebookart, &global_settings.db_ebookart, NULL);
MENUITEM_SETTING(db_ebookauthorart, &global_settings.db_ebookauthorart, NULL);
#ifdef HAVE_VIDEO_SHELF
MENUITEM_SETTING(db_videoart, &global_settings.db_videoart, NULL);
#define VIDEO_ART_ROWS_ITEM &db_videoart,
#else
#define VIDEO_ART_ROWS_ITEM
#endif
MENUITEM_SETTING(db_podcastart, &global_settings.db_podcastart, NULL);

/* One list under two names: Appearance > Interface Elements > Art Rows, and
 * Appearance inside Library > Music. */
#define ART_ROWS_ITEMS &db_albumart, &db_artistart, &db_artist_cover, \
                       &db_featuredart, &db_bookart, &db_authorart, &db_author_cover, \
                       &db_ebookart, &db_ebookauthorart, VIDEO_ART_ROWS_ITEM \
                       &db_podcastart
MAKE_MENU(art_rows_menu, ID2P(LANG_ART_ROWS), NULL, Icon_NOICON,
            ART_ROWS_ITEMS);
#ifdef HAVE_LCD_SHADOW_GREY
MENUITEM_SETTING(art_dithering, &global_settings.art_dithering, NULL);
#endif
MAKE_MENU(music_appearance_menu, ID2P(LANG_APPEARANCE), NULL, Icon_NOICON,
            ART_ROWS_ITEMS);

MAKE_MENU(scrollbar_menu, ID2P(LANG_SCROLL_BAR), NULL, Icon_NOICON,
            &scrollbar_item,
            &scrollbar_width);

/* Appearance is split by what a setting does, not by which layer implements
 * it: Skins picks the layouts, Colours picks the palette, Elements decides
 * which pieces of chrome are drawn at all. A new setting belongs under
 * whichever of the three questions it answers -- a theme sets all of them at
 * once anyway, so grouping by layer would only read as "the leftovers". The
 * exceptions are screens with a look of their own (Now Playing Screen,
 * Carousel, Dialogs), which keep all of it together. */
MAKE_MENU(skins_menu, ID2P(LANG_SKINS), NULL, Icon_Wps,
            &browse_wps,
            &browse_sbs,
            &clear_main_bd);

#ifdef HAVE_LCD_CONTRAST
/* Where a colour screen has its Colours: on a grey panel the drive voltage
 * is what changes how the theme looks. */
MENUITEM_SETTING(contrast_item, &global_settings.contrast, NULL);
#endif

/* The colours of the interface itself, most often changed first: the dynamic
 * colours, then the theme's palette. The carousel's and the dialogs' colours
 * are on their own screens. A grey panel has none of it. */
#ifndef HAVE_LCD_SHADOW_GREY
MAKE_MENU(colours_menu, ID2P(LANG_COLORS_MENU), NULL, Icon_Display_menu,
            &dynamic_colors,
            &dynamic_colors_background,
            &set_fg_col,
            &set_bg_col,
            &lss_settings,
            &set_sep_col,
            &reset_colors);
#endif

/* The bars sit here directly rather than in a Bars submenu: most are one-line
   choices, and only the scroll bar, with two settings, earns a submenu.
   Most often changed first -- the art, then the icons and bars, then the
   marks drawn between and around the rows, then how one screen gives way
   to the next. */
MAKE_MENU(elements_menu, ID2P(LANG_ELEMENTS), NULL, Icon_Display_menu,
            &art_rows_menu,
#ifdef HAVE_LCD_SHADOW_GREY
            &art_dithering,
#endif
            &show_icons,
            &statusbar,
            &scrollbar_menu,
            &battery_display,
            &volume_type,
            &activity_indicators_menu,
            &cursor_style,
            &sep_menu,
            &screen_transitions);

extern const struct menu_item_ex main_menu_config_item;   /* main_menu.c */
extern const struct menu_item_ex music_menu_config_item;  /* general_settings.c */

/* Menus: what each one shows. The rows a context menu can hide are listed by
   kind, a screen each, under Edit Menus with the other menus' editors. */
#define CONTEXT_MENU_ITEM(name, label, kind)                                \
    MENUITEM_FUNCTION_W_PARAM(name, MENU_FUNC_CHECK_RETVAL, ID2P(label),    \
                              context_menu_config, (void *)(kind),          \
                              NULL, Icon_NOICON)
CONTEXT_MENU_ITEM(ctxmenu_now_playing_item, LANG_NOW_PLAYING_MENU,
                  CONTEXT_KIND_NOW_PLAYING)
CONTEXT_MENU_ITEM(ctxmenu_track_item,  LANG_TRACK_MENU,  CONTEXT_KIND_TRACK)
CONTEXT_MENU_ITEM(ctxmenu_album_item,  LANG_ALBUM_MENU,  CONTEXT_KIND_ALBUM)
CONTEXT_MENU_ITEM(ctxmenu_artist_item, LANG_ARTIST_MENU, CONTEXT_KIND_ARTIST)
CONTEXT_MENU_ITEM(ctxmenu_folder_item, LANG_FOLDER_MENU, CONTEXT_KIND_FOLDER)
CONTEXT_MENU_ITEM(ctxmenu_audiobook_item, LANG_AUDIOBOOK_MENU,
                  CONTEXT_KIND_AUDIOBOOK)
CONTEXT_MENU_ITEM(ctxmenu_podcast_item, LANG_PODCAST_MENU,
                  CONTEXT_KIND_PODCAST)
CONTEXT_MENU_ITEM(ctxmenu_book_item,   LANG_BOOK_MENU,   CONTEXT_KIND_BOOK)
CONTEXT_MENU_ITEM(ctxmenu_radio_item,  LANG_RADIO_MENU,  CONTEXT_KIND_RADIO)
#undef CONTEXT_MENU_ITEM

MAKE_MENU(context_menus_menu, ID2P(LANG_CONTEXT_MENUS), NULL, Icon_NOICON,
            &ctxmenu_now_playing_item, &ctxmenu_track_item, &ctxmenu_album_item,
            &ctxmenu_artist_item, &ctxmenu_folder_item,
            &ctxmenu_audiobook_item, &ctxmenu_podcast_item, &ctxmenu_book_item,
            &ctxmenu_radio_item);

MENUITEM_FUNCTION(playlists_layout_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_PLAYLISTS), playlists_layout_editor, NULL,
                  Icon_NOICON);
MENUITEM_FUNCTION(books_layout_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_EBOOKS), ebook_shelf_layout_editor, NULL,
                  Icon_NOICON);
#ifdef HAVE_VIDEO_SHELF
MENUITEM_FUNCTION(videos_layout_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_VIDEOS), video_shelf_layout_editor, NULL,
                  Icon_NOICON);
#define VIDEOS_LAYOUT_ITEM &videos_layout_item,
#else
#define VIDEOS_LAYOUT_ITEM
#endif
MENUITEM_FUNCTION_W_PARAM(audiobooks_layout_item, MENU_FUNC_CHECK_RETVAL,
                          ID2P(LANG_AUDIOBOOKS), browser_db_layout_editor,
                          (void *)1, NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(podcasts_layout_item, MENU_FUNC_CHECK_RETVAL,
                          ID2P(LANG_PODCASTS), browser_db_layout_editor,
                          (void *)2, NULL, Icon_NOICON);
MENUITEM_FUNCTION(moods_layout_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_MOODS_MENU), moods_layout_editor, NULL,
                  Icon_NOICON);
MENUITEM_FUNCTION(journeys_layout_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_JOURNEYS), journeys_layout_editor, NULL,
                  Icon_NOICON);
MENUITEM_FUNCTION(system_layout_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_SYSTEM), system_layout_editor, NULL, Icon_NOICON);

/* Every menu whose rows can be hidden or moved, one editor each */
MAKE_MENU(edit_menus_menu, ID2P(LANG_EDIT_MENUS), NULL, Icon_NOICON,
            &main_menu_config_item,
            &music_menu_config_item,
            &audiobooks_layout_item,
            &podcasts_layout_item,
            &playlists_layout_item,
            &moods_layout_item,
            &journeys_layout_item,
            &books_layout_item,
            VIDEOS_LAYOUT_ITEM
            &system_layout_item,
            &context_menus_menu);

MENUITEM_SETTING(remember_list_positions,
                 &global_settings.remember_list_positions, NULL);
MENUITEM_SETTING(menu_returns_to_top,
                 &global_settings.menu_returns_to_top, NULL);

MAKE_MENU(menus_menu, ID2P(LANG_MENUS), NULL, Icon_NOICON,
            &edit_menus_menu,
            &remember_list_positions,
            &menu_returns_to_top);

/* Appearance: everything about how the player looks, filed by what a setting
   does rather than by the subsystem that implements it -- so the peak meter,
   the viewers and the root menu editor all sit here. */
MAKE_MENU(appearance_menu, ID2P(LANG_APPEARANCE),
            NULL, Icon_Wps,
            &browse_themes,
            &theme_options_item,
            &browse_fonts,
            &skins_menu,
#ifndef HAVE_LCD_SHADOW_GREY
            &colours_menu,
#endif
#ifdef HAVE_LCD_COLOUR_MODE
            &screen_colour_menu,
#endif
#ifdef HAVE_LCD_CONTRAST
            &contrast_item,
#endif
            &elements_menu,
            &wps_appearance_menu,     /* general_settings.c */
            &carousel_appearance_menu, /* album_covers_settings.c */
            &dialog_settings,
            &scroll_settings_menu,
            &viewers_menu,
            &peak_meter_menu,
            &menus_menu,
            /* At the foot of Appearance rather than inside Theme Settings.
               What it forgets is every appearance setting the user has changed
               by hand, and those reach well past this screen -- the carousel's
               geometry, the playlist viewer's chrome under Playback, the
               scrolling. A reset belongs at least as high as the
               things it resets. */
            &forget_tweaks_item,
);
