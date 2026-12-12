/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Settings menu for the Album Covers screen.
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include "config.h"
#include "lang.h"
#include "input/action.h"
#include "settings/settings.h"
#include "widgets/menu.h"
#include "widgets/yesno.h"
#include "widgets/splash.h"
#include "draw/icon_bitmaps.h"
#include "screens/covers/album_covers.h"
#include "metadata/art_cache.h"
#include "screens/system/art_health.h"
#include "screens/system/art_check.h"
#include "root_menu.h"          /* MENU_ATTACHED_USB */
#include "widgets/color_picker.h"

/* The settings each view mode owns are named for it and grouped together under
 * View Mode, and each is hidden while the other mode is selected -- a row that
 * does nothing is worse than a missing one, and the prefix says which mode a
 * row belongs to without having to switch back to find out.
 *
 * Transition speed is in the 3D group and not the shared one: the flat view
 * replaces the whole speed expression it feeds (see update_scroll_animation()),
 * timing itself off the wheel instead. Scroll speed is genuinely shared -- flat
 * scales its own durations by it in flat_ticks(). */
static int tilt_only_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.album_covers_view_mode == CAROUSEL_VIEW_FLAT)
        return ACTION_EXIT_MENUITEM;
    return action;
}

static int flat_only_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.album_covers_view_mode != CAROUSEL_VIEW_FLAT)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_SETTING(album_covers_view_mode, &global_settings.album_covers_view_mode, NULL);
MENUITEM_SETTING(album_covers_pile_fade, &global_settings.album_covers_pile_fade, flat_only_callback);
MENUITEM_SETTING(album_covers_pile_offset, &global_settings.album_covers_pile_offset, flat_only_callback);
MENUITEM_SETTING(album_covers_center_margin, &global_settings.album_covers_center_margin, tilt_only_callback);
MENUITEM_SETTING(album_covers_slide_tuck, &global_settings.album_covers_slide_tuck, tilt_only_callback);
MENUITEM_SETTING(album_covers_parallel_slides, &global_settings.album_covers_parallel_slides, tilt_only_callback);
MENUITEM_SETTING(album_covers_reflection, &global_settings.album_covers_reflection, NULL);
MENUITEM_SETTING(album_covers_scroll_speed, &global_settings.album_covers_scroll_speed, NULL);
MENUITEM_SETTING(album_covers_random_spin, &global_settings.album_covers_random_spin, NULL);
/* Glide reads where a finger is on a touch wheel */
#ifdef HAVE_WHEEL_POSITION
MENUITEM_SETTING(album_covers_wheel_glide, &global_settings.album_covers_wheel_glide, NULL);
#endif
MENUITEM_SETTING(album_covers_transition_speed, &global_settings.album_covers_transition_speed, tilt_only_callback);
MENUITEM_SETTING(album_covers_show_album_name, &global_settings.album_covers_show_album_name, NULL);
MENUITEM_SETTING(album_covers_on_select, &global_settings.album_covers_on_select, NULL);
/* Under Sort Same as Music the carousel's own three sort rows do nothing, so
 * they are hidden while it is on. */
static int own_sort_callback(int action,
                             const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.album_covers_sort_same_as_music)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_SETTING_W_LABEL(album_covers_sort_same_as_music,
                         &global_settings.album_covers_sort_same_as_music,
                         ID2P(LANG_SORT_SAME_AS_MUSIC_SHORT), NULL);
MENUITEM_SETTING_W_LABEL(album_covers_sort_albums_by,
                         &global_settings.album_covers_sort_albums_by,
                         ID2P(LANG_SORT_ALBUMS_BY_SHORT), own_sort_callback);
MENUITEM_SETTING_W_LABEL(album_covers_sort_artists_by,
                         &global_settings.album_covers_sort_artists_by,
                         ID2P(LANG_SORT_ARTISTS_BY_SHORT), own_sort_callback);
MENUITEM_SETTING_W_LABEL(album_covers_sort_ignore_articles,
                         &global_settings.album_covers_sort_ignore_articles,
                         ID2P(LANG_SORT_IGNORE_ARTICLES_SHORT),
                         own_sort_callback);
MAKE_MENU(album_covers_sort_menu, ID2P(LANG_SORT_MENU), NULL, Icon_NOICON,
            &album_covers_sort_same_as_music,
            &album_covers_sort_albums_by,
            &album_covers_sort_artists_by,
            &album_covers_sort_ignore_articles);
/* The year is part of the caption, so it goes with it */
static int show_year_callback(int action, const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.album_covers_show_album_name == ALBUM_NAME_HIDE)
        return ACTION_EXIT_MENUITEM;
    return action;
}
MENUITEM_SETTING(album_covers_show_year, &global_settings.album_covers_show_year,
                 show_year_callback);
/* Custom needs a colour, so moving to it opens the picker, and the Custom
 * Colour row under it, shown only then, changes the colour afterwards. A grey
 * panel has no Custom. */
#ifndef HAVE_LCD_SHADOW_GREY
static int pick_custom_colour(void)
{
    int old = global_settings.album_covers_custom_color;

    if (set_color(str(LANG_CAROUSEL_CUSTOM_COLOR),
                  (unsigned *)&global_settings.album_covers_custom_color,
                  (unsigned)-1))
        return MENU_ATTACHED_USB;

    if (global_settings.album_covers_custom_color != old)
    {
        settings_mark_user_tweak(
            find_setting(&global_settings.album_covers_custom_color));
        settings_save();
    }
    return 0;
}

static int background_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    static int was;

    (void)this_item;
    (void)this_list;

    if (action == ACTION_ENTER_MENUITEM)
        was = global_settings.album_covers_background;
    else if (action == ACTION_EXIT_MENUITEM
             && global_settings.album_covers_background == CAROUSEL_BG_CUSTOM
             && was != CAROUSEL_BG_CUSTOM)
        pick_custom_colour();
    return action;
}

static int custom_colour_callback(int action,
                                  const struct menu_item_ex *this_item,
                                  struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;

    if (action == ACTION_REQUEST_MENUITEM
        && global_settings.album_covers_background != CAROUSEL_BG_CUSTOM)
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_SETTING(album_covers_background,
                 &global_settings.album_covers_background, background_callback);
MENUITEM_FUNCTION(album_covers_custom_color_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_CAROUSEL_CUSTOM_COLOR), pick_custom_colour,
                  custom_colour_callback, Icon_NOICON);
#else
MENUITEM_SETTING(album_covers_background,
                 &global_settings.album_covers_background, NULL);
#endif
MENUITEM_SETTING(album_covers_statusbar, &global_settings.album_covers_statusbar, NULL);

/* Rebuilding and updating the cache are not here any more: they sit with every
 * other rebuild and update under Library > Maintenance, where the difference
 * between them can be read off the screen rather than remembered. This screen
 * keeps what is genuinely about the artwork cache -- how it builds, and what it
 * could not find. */

/* Off decodes the source image once per thumbnail size; on decodes it once for
 * the largest and derives the rest from that. Only affects thumbnails generated
 * from now on -- rebuild the cache to apply it to what is already there. */
MENUITEM_SETTING(art_cache_fast_build, &global_settings.art_cache_fast_build,
                 NULL);
MENUITEM_SETTING(art_cache_album_source,
                 &global_settings.art_cache_album_source, NULL);


/* What the last completed pass could find no artwork for. The counts have
 * always been in Background Tasks; these are the folders behind them. */
static int art_health_albums(void)
{
    return art_health_screen(false) ? MENU_ATTACHED_USB : 0;
}
MENUITEM_FUNCTION(art_health_albums_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_ART_HEALTH_ALBUMS),
                  art_health_albums, NULL, Icon_NOICON);

static int art_health_artists(void)
{
    return art_health_screen(true) ? MENU_ATTACHED_USB : 0;
}
MENUITEM_FUNCTION(art_health_artists_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_ART_HEALTH_ARTISTS),
                  art_health_artists, NULL, Icon_NOICON);

static int art_check(void)
{
    return art_check_screen() ? MENU_ATTACHED_USB : 0;
}
MENUITEM_FUNCTION(art_check_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_ART_CHECK), art_check, NULL, Icon_NOICON);

MAKE_MENU(art_cache_menu, ID2P(LANG_ART_CACHE_MENU), NULL, Icon_NOICON,
            &art_cache_album_source,
            &art_cache_fast_build,
            &art_health_albums_item,
            &art_health_artists_item,
            &art_check_item);

/* The chain the slides are drawn through, one slot at a time in the order
 * listed. Cover Flow's own rather than shared with the browser rows: it is not
 * a skinned screen, so a setting is the only way it can be told. */
MENUITEM_SETTING(album_covers_filter_1, &global_settings.album_covers_filter[0], NULL);
MENUITEM_SETTING(album_covers_filter_2, &global_settings.album_covers_filter[1], NULL);
MENUITEM_SETTING(album_covers_filter_3, &global_settings.album_covers_filter[2], NULL);
/* A theme's own chain replaces the three slots, so they are hidden with it */
static int filter_menu_callback(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM &&
        global_settings.album_covers_filter_chain[0])
        return ACTION_EXIT_MENUITEM;
    return action;
}
MAKE_MENU(album_covers_filter_menu, ID2P(LANG_ARTWORK_FILTER),
          filter_menu_callback, Icon_NOICON,
            &album_covers_filter_1,
            &album_covers_filter_2,
            &album_covers_filter_3);

#ifdef HAVE_LCD_SHADOW_GREY
#define CAROUSEL_CUSTOM_COLOUR_ITEM
#else
#define CAROUSEL_CUSTOM_COLOUR_ITEM &album_covers_custom_color_item,
#endif

/* How the carousel looks: one list under two names, Appearance > Carousel and
 * Appearance inside Library > Carousel. */
#define CAROUSEL_APPEARANCE_ITEMS                                         \
            &album_covers_show_album_name,                              \
            &album_covers_show_year,                                    \
            &album_covers_background,                                   \
            CAROUSEL_CUSTOM_COLOUR_ITEM                                 \
            &album_covers_statusbar,                                    \
            &album_covers_reflection,                                   \
            &album_covers_view_mode,                                    \
            /* Whichever mode is selected, its own settings follow it. */ \
            &album_covers_center_margin,                                \
            &album_covers_slide_tuck,                                   \
            &album_covers_parallel_slides,                              \
            &album_covers_transition_speed,                             \
            &album_covers_pile_fade,                                    \
            &album_covers_pile_offset,                                  \
            &album_covers_filter_menu
MAKE_MENU(carousel_appearance_menu, ID2P(LANG_CAROUSEL_SETTINGS), NULL,
            Icon_NOICON, CAROUSEL_APPEARANCE_ITEMS);
MAKE_MENU(carousel_appearance_link, ID2P(LANG_APPEARANCE), NULL, Icon_NOICON,
            CAROUSEL_APPEARANCE_ITEMS);

MAKE_MENU(album_covers_menu, ID2P(LANG_CAROUSEL_SETTINGS), NULL, Icon_NOICON,
            &album_covers_sort_menu,
            &album_covers_on_select,
            &album_covers_scroll_speed,
#ifdef HAVE_WHEEL_POSITION
            &album_covers_wheel_glide,
#endif
            &album_covers_random_spin,
            &carousel_appearance_link);
