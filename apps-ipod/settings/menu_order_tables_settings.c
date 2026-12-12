/***************************************************************************
 * Every Settings menu's order descriptor, one per MAKE_MENU of the tree.
 *
 * Pure data: no firmware symbol. The key lists follow the menus' own
 * #ifdefs, so they need the target defines config.h carries. The
 * firmware binds each descriptor to its menu's live row array and gives
 * it its cfg line; this file only names the rows and holds each order.
 *
 * Keys are on-disk format: append-only, never renamed, never reused, and
 * never derived from a display position. One key per row, in the menu's
 * source order; a conditional row keeps its key under the same #if.
 ****************************************************************************/

#ifndef MENU_ORDER_HOST
#include "config.h"
#include "sound.h"
#include "system/output_sound.h"
#endif

#include "menu_order_tables.h"

/* album_covers_settings: album_covers_filter_menu */
static const char *const album_covers_filter_menu_keys[] = {
    "filter-1",
    "filter-2",
    "filter-3",
    NULL
};
_Static_assert(44 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings album-covers-filter-menu line bound");
static unsigned char album_covers_filter_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char album_covers_filter_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_album_covers_filter_menu = {
    album_covers_filter_menu_keys, NULL,
    album_covers_filter_menu_order, 0,
    "menu order settings album-covers-filter-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    album_covers_filter_menu_applied, false
};

/* album_covers_settings: album_covers_menu */
static const char *const album_covers_menu_keys[] = {
    "sort",
    "album-select",
    "scroll-speed",
    "wheel-glide",
    "spin-length",
    "appearance",
    NULL
};
_Static_assert(37 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings album-covers-menu line bound");
static unsigned char album_covers_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char album_covers_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_album_covers_menu = {
    album_covers_menu_keys, NULL,
    album_covers_menu_order, 0,
    "menu order settings album-covers-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    album_covers_menu_applied, false
};

/* album_covers_settings: album_covers_sort_menu */
static const char *const album_covers_sort_menu_keys[] = {
    "as-music",
    "albums-by",
    "artists-by",
    "the-a-an",
    NULL
};
_Static_assert(42 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings album-covers-sort-menu line bound");
static unsigned char album_covers_sort_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char album_covers_sort_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_album_covers_sort_menu = {
    album_covers_sort_menu_keys, NULL,
    album_covers_sort_menu_order, 0,
    "menu order settings album-covers-sort-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    album_covers_sort_menu_applied, false
};

/* album_covers_settings: art_cache_menu */
static const char *const art_cache_menu_keys[] = {
    "art-source",
    "fast-build",
    "artwork",
    "portraits",
    "a-file-s-art",
    NULL
};
_Static_assert(34 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings art-cache-menu line bound");
static unsigned char art_cache_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char art_cache_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_art_cache_menu = {
    art_cache_menu_keys, NULL,
    art_cache_menu_order, 0,
    "menu order settings art-cache-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    art_cache_menu_applied, false
};

/* album_covers_settings: carousel_appearance_link */
static const char *const carousel_appearance_link_keys[] = {
    "album-title",
    "title",
    "background",
#ifdef HAVE_LCD_SHADOW_GREY
#else
    "colour",
#endif
    "status-bar",
    "reflection",
    "view-mode",
    "margin",
    "slide-tuck",
    "slides",
    "speed",
    "pile-fade",
    "pile-offset",
    "filter",
    NULL
};
_Static_assert(44 + 2 + 14 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings carousel-appearance-link line bound");
static unsigned char carousel_appearance_link_order[MENU_ORDER_ROWS_MAX];
static unsigned char carousel_appearance_link_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_carousel_appearance_link = {
    carousel_appearance_link_keys, NULL,
    carousel_appearance_link_order, 0,
    "menu order settings carousel-appearance-link",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    carousel_appearance_link_applied, false
};

/* album_covers_settings: carousel_appearance_menu */
static const char *const carousel_appearance_menu_keys[] = {
    "album-title",
    "title",
    "background",
#ifdef HAVE_LCD_SHADOW_GREY
#else
    "colour",
#endif
    "status-bar",
    "reflection",
    "view-mode",
    "margin",
    "slide-tuck",
    "slides",
    "speed",
    "pile-fade",
    "pile-offset",
    "filter",
    NULL
};
_Static_assert(44 + 2 + 14 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings carousel-appearance-menu line bound");
static unsigned char carousel_appearance_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char carousel_appearance_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_carousel_appearance_menu = {
    carousel_appearance_menu_keys, NULL,
    carousel_appearance_menu_order, 0,
    "menu order settings carousel-appearance-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    carousel_appearance_menu_applied, false
};

/* display_settings: backlight_menu */
static const char *const backlight_menu_keys[] = {
    "on-battery",
    "plugged-in",
    "when-locked",
    "track-change",
#if defined(HAVE_BACKLIGHT_FADING_INT_SETTING)
    "fade-in",
    "fade-out",
#endif
#ifdef HAVE_LCD_SLEEP_SETTING
    "off-after",
#endif
    "button-press",
    "exemptions",
    NULL
};
_Static_assert(34 + 2 + 9 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings backlight-menu line bound");
static unsigned char backlight_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char backlight_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_backlight_menu = {
    backlight_menu_keys, NULL,
    backlight_menu_order, 0,
    "menu order settings backlight-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    backlight_menu_applied, false
};

/* display_settings: peak_meter_menu */
static const char *const peak_meter_menu_keys[] = {
    "peak-release",
    "hold-time",
    "hold-time-2",
    "scale",
    "of-range",
    "of-range-2",
    NULL
};
_Static_assert(35 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings peak-meter-menu line bound");
static unsigned char peak_meter_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char peak_meter_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_peak_meter_menu = {
    peak_meter_menu_keys, NULL,
    peak_meter_menu_order, 0,
    "menu order settings peak-meter-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    peak_meter_menu_applied, false
};

/* display_settings: scroll_settings_menu */
static const char *const scroll_settings_menu_keys[] = {
    "enabled",
    "example",
    "scroll-speed",
    "start-delay",
    "text",
    "scroll-limit",
    "view",
    "scrolling",
    "size",
    "scrolling-2",
    "wraparound",
    "list-order",
    NULL
};
_Static_assert(40 + 2 + 12 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings scroll-settings-menu line bound");
static unsigned char scroll_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char scroll_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_scroll_settings_menu = {
    scroll_settings_menu_keys, NULL,
    scroll_settings_menu_order, 0,
    "menu order settings scroll-settings-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    scroll_settings_menu_applied, false
};

/* display_settings: sel_backlight */
static const char *const sel_backlight_keys[] = {
    "enabled",
    "settings",
    NULL
};
_Static_assert(33 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings sel-backlight line bound");
static unsigned char sel_backlight_order[MENU_ORDER_ROWS_MAX];
static unsigned char sel_backlight_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_sel_backlight = {
    sel_backlight_keys, NULL,
    sel_backlight_order, 0,
    "menu order settings sel-backlight",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    sel_backlight_applied, false
};

/* eq_settings: equalizer_menu */
static const char *const equalizer_menu_keys[] = {
    "enable-eq",
    "correction",
    "bands",
    "edit-eq",
    "eq-presets",
    "headroom",
    "eq-precut",
    NULL
};
_Static_assert(34 + 2 + 7 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings equalizer-menu line bound");
static unsigned char equalizer_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char equalizer_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_equalizer_menu = {
    equalizer_menu_keys, NULL,
    equalizer_menu_order, 0,
    "menu order settings equalizer-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    equalizer_menu_applied, false
};

/* general_settings: accessories_menu */
static const char *const accessories_menu_keys[] = {
    "line-out",
#ifdef HAVE_COMPOSITE_VIDEO_OUT
    "tv-out",
#endif
    "protocol",
#ifdef USB_ENABLE_IAP
    "accessories",
    "identify-as",
#endif
    "power-supply",
    "browsing",
    "artwork",
    "bitrate",
#ifdef HAVE_MIKEY_REMOTE
    "track-skip",
#endif
    NULL
};
_Static_assert(36 + 2 + 10 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings accessories-menu line bound");
static unsigned char accessories_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char accessories_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_accessories_menu = {
    accessories_menu_keys, NULL,
    accessories_menu_order, 0,
    "menu order settings accessories-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    accessories_menu_applied, false
};

/* general_settings: album_sort_menu */
static const char *const album_sort_menu_keys[] = {
    "all-albums",
    "artist",
    "album-artist",
    "composer",
    "by",
    NULL
};
_Static_assert(35 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings album-sort-menu line bound");
static unsigned char album_sort_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char album_sort_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_album_sort_menu = {
    album_sort_menu_keys, NULL,
    album_sort_menu_order, 0,
    "menu order settings album-sort-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    album_sort_menu_applied, false
};

/* general_settings: autoresume_menu */
static const char *const autoresume_menu_keys[] = {
    "resume",
    "change",
    NULL
};
_Static_assert(35 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings autoresume-menu line bound");
static unsigned char autoresume_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char autoresume_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_autoresume_menu = {
    autoresume_menu_keys, NULL,
    autoresume_menu_order, 0,
    "menu order settings autoresume-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    autoresume_menu_applied, false
};

/* general_settings: car_adapter_mode_menu */
static const char *const car_adapter_mode_menu_keys[] = {
    "adapter-mode",
    "delay",
    NULL
};
_Static_assert(41 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings car-adapter-mode-menu line bound");
static unsigned char car_adapter_mode_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char car_adapter_mode_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_car_adapter_mode_menu = {
    car_adapter_mode_menu_keys, NULL,
    car_adapter_mode_menu_order, 0,
    "menu order settings car-adapter-mode-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    car_adapter_mode_menu_applied, false
};

/* general_settings: debug_logs_menu */
static const char *const debug_logs_menu_keys[] = {
    "database-log",
    "art-log",
#ifdef HAVE_USBSTACK
    "log",
#endif
    "battery-log",
    "error-log",
    "theme-log",
    "task-log",
    "off-after",
    "log-left",
    "log-files",
    "turn-all-off",
    NULL
};
_Static_assert(35 + 2 + 11 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings debug-logs-menu line bound");
static unsigned char debug_logs_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char debug_logs_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_debug_logs_menu = {
    debug_logs_menu_keys, NULL,
    debug_logs_menu_order, 0,
    "menu order settings debug-logs-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    debug_logs_menu_applied, false
};

/* general_settings: extra_rows_menu */
static const char *const extra_rows_menu_keys[] = {
    "all-tracks",
    "random",
    "albums",
    NULL
};
_Static_assert(35 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings extra-rows-menu line bound");
static unsigned char extra_rows_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char extra_rows_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_extra_rows_menu = {
    extra_rows_menu_keys, NULL,
    extra_rows_menu_order, 0,
    "menu order settings extra-rows-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    extra_rows_menu_applied, false
};

/* general_settings: file_menu */
static const char *const file_menu_keys[] = {
    "sort",
    "show-files",
    "extensions",
    "playlist",
    "show-path",
    "cache",
    "at",
    "tree-item",
    NULL
};
_Static_assert(29 + 2 + 8 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings file-menu line bound");
static unsigned char file_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char file_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_file_menu = {
    file_menu_keys, NULL,
    file_menu_order, 0,
    "menu order settings file-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    file_menu_applied, false
};

/* general_settings: file_sort_menu */
static const char *const file_sort_menu_keys[] = {
    "sensitive",
    "directories",
    "files",
    "books",
    "documents",
    "images",
    "numbers",
    NULL
};
_Static_assert(34 + 2 + 7 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings file-sort-menu line bound");
static unsigned char file_sort_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char file_sort_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_file_sort_menu = {
    file_sort_menu_keys, NULL,
    file_sort_menu_order, 0,
    "menu order settings file-sort-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    file_sort_menu_applied, false
};

/* general_settings: keyclick_menu */
static const char *const keyclick_menu_keys[] = {
    "keyclick",
    "keyclick-2",
    "repeats",
    NULL
};
_Static_assert(33 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings keyclick-menu line bound");
static unsigned char keyclick_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char keyclick_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_keyclick_menu = {
    keyclick_menu_keys, NULL,
    keyclick_menu_order, 0,
    "menu order settings keyclick-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    keyclick_menu_applied, false
};

/* general_settings: language_menu */
static const char *const language_menu_keys[] = {
    "language",
    "voice",
    "codepage",
    NULL
};
_Static_assert(33 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings language-menu line bound");
static unsigned char language_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char language_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_language_menu = {
    language_menu_keys, NULL,
    language_menu_order, 0,
    "menu order settings language-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    language_menu_applied, false
};

/* general_settings: library_menu */
static const char *const library_menu_keys[] = {
    "browser",
    "files",
    "music",
    "search",
    "carousel",
    "database",
    "art-cache",
    "engine",
    "viewers",
    "maintenance",
    NULL
};
_Static_assert(32 + 2 + 10 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings library-menu line bound");
static unsigned char library_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char library_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_library_menu = {
    library_menu_keys, NULL,
    library_menu_order, 0,
    "menu order settings library-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    library_menu_applied, false
};

/* general_settings: limits_menu */
static const char *const limits_menu_keys[] = {
    "browser",
    "size",
    "to-cache",
    NULL
};
_Static_assert(31 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings limits-menu line bound");
static unsigned char limits_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char limits_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_limits_menu = {
    limits_menu_keys, NULL,
    limits_menu_order, 0,
    "menu order settings limits-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    limits_menu_applied, false
};

/* general_settings: liner_notes_menu */
static const char *const liner_notes_menu_keys[] = {
    "enabled",
    "colours",
    "text-colour",
    "link-colour",
    "page-colour",
    "text-colou-2",
    "colour",
    "line-colour",
#ifndef HAVE_LCD_SHADOW_GREY
    "banners",
#endif
    "line",
    "subheadings",
    "open-at",
    "when-playing",
    NULL
};
_Static_assert(36 + 2 + 13 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings liner-notes-menu line bound");
static unsigned char liner_notes_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char liner_notes_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_liner_notes_menu = {
    liner_notes_menu_keys, NULL,
    liner_notes_menu_order, 0,
    "menu order settings liner-notes-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    liner_notes_menu_applied, false
};

/* general_settings: maintenance_menu */
static const char *const maintenance_menu_keys[] = {
    "update-db",
    "update-index",
    "update-cache",
    "rescan-files",
    "analysis",
    "report",
    "rebuild-db",
    "cache",
    "analysis-2",
    NULL
};
_Static_assert(36 + 2 + 9 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings maintenance-menu line bound");
static unsigned char maintenance_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char maintenance_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_maintenance_menu = {
    maintenance_menu_keys, NULL,
    maintenance_menu_order, 0,
    "menu order settings maintenance-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    maintenance_menu_applied, false
};

/* general_settings: music_menu */
static const char *const music_menu_keys[] = {
    "sort",
    "lists",
    "extra-rows",
    "artists",
    "artists-2",
    "biographies",
    "audiobooks",
    "podcasts",
    "appearance",
    NULL
};
_Static_assert(30 + 2 + 9 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings music-menu line bound");
static unsigned char music_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char music_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_music_menu = {
    music_menu_keys, NULL,
    music_menu_order, 0,
    "menu order settings music-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    music_menu_applied, false
};

/* general_settings: music_sort_menu */
static const char *const music_sort_menu_keys[] = {
    "albums-by",
    "by-standard",
    "artists-by",
    "by",
    "shows-by",
    "the-a-an",
    NULL
};
_Static_assert(35 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings music-sort-menu line bound");
static unsigned char music_sort_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char music_sort_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_music_sort_menu = {
    music_sort_menu_keys, NULL,
    music_sort_menu_order, 0,
    "menu order settings music-sort-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    music_sort_menu_applied, false
};

/* general_settings: playlist_engine_menu */
static const char *const playlist_engine_menu_keys[] = {
    "enabled",
    "depth",
    "length",
    "playlist",
    "playlist-2",
    "first",
    "playing",
    "sound",
    NULL
};
_Static_assert(40 + 2 + 8 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings playlist-engine-menu line bound");
static unsigned char playlist_engine_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char playlist_engine_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_playlist_engine_menu = {
    playlist_engine_menu_keys, NULL,
    playlist_engine_menu_order, 0,
    "menu order settings playlist-engine-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    playlist_engine_menu_applied, false
};

/* general_settings: power_menu */
static const char *const power_menu_keys[] = {
    "brightness",
    "backlight",
    "sleep-after",
    "sleep-timer",
    "storage",
#if BATTERY_CAPACITY_INC > 0
    "capacity",
#endif
#ifdef HAVE_IDLE_SLEEP
    "sleep",
#endif
    "adapter-mode",
    "connection",
    NULL
};
_Static_assert(30 + 2 + 9 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings power-menu line bound");
static unsigned char power_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char power_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_power_menu = {
    power_menu_keys, NULL,
    power_menu_order, 0,
    "menu order settings power-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    power_menu_applied, false
};

/* general_settings: search_menu */
static const char *const search_menu_keys[] = {
    "results",
    "letters",
    "music-order",
    "order",
    "order-2",
    "book-order",
    NULL
};
_Static_assert(31 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings search-menu line bound");
static unsigned char search_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char search_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_search_menu = {
    search_menu_keys, NULL,
    search_menu_order, 0,
    "menu order settings search-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    search_menu_applied, false
};

/* general_settings: sleep_timer_menu */
static const char *const sleep_timer_menu_keys[] = {
    "toggle",
    "duration",
    "boot",
    "keypress",
    NULL
};
_Static_assert(36 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings sleep-timer-menu line bound");
static unsigned char sleep_timer_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char sleep_timer_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_sleep_timer_menu = {
    sleep_timer_menu_keys, NULL,
    sleep_timer_menu_order, 0,
    "menu order settings sleep-timer-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    sleep_timer_menu_applied, false
};

/* general_settings: startup_shutdown_menu */
static const char *const startup_shutdown_menu_keys[] = {
    "message",
    "start-screen",
    "shut-down",
    "reboot",
    NULL
};
_Static_assert(41 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings startup-shutdown-menu line bound");
static unsigned char startup_shutdown_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char startup_shutdown_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_startup_shutdown_menu = {
    startup_shutdown_menu_keys, NULL,
    startup_shutdown_menu_order, 0,
    "menu order settings startup-shutdown-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    startup_shutdown_menu_applied, false
};

/* general_settings: storage_menu */
static const char *const storage_menu_keys[] = {
    "spindown",
    "mode",
    NULL
};
_Static_assert(32 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings storage-menu line bound");
static unsigned char storage_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char storage_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_storage_menu = {
    storage_menu_keys, NULL,
    storage_menu_order, 0,
    "menu order settings storage-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    storage_menu_applied, false
};

/* general_settings: system_menu */
static const char *const system_menu_keys[] = {
    "usb",
    "accessories",
    "quick-screen",
    "keyclick",
    "limits",
    "mode",
    "steps",
    "settings",
    "shutdown",
    "text",
    "settings-2",
    "debug-logs",
    "debug-menu",
    NULL
};
_Static_assert(31 + 2 + 13 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings system-menu line bound");
static unsigned char system_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char system_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_system_menu = {
    system_menu_keys, NULL,
    system_menu_order, 0,
    "menu order settings system-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    system_menu_applied, false
};

/* general_settings: tagcache_menu */
static const char *const tagcache_menu_keys[] = {
    "on-startup",
    "on-eject",
    "scan",
    "name",
    "ipod-games",
    "export",
    "import",
    NULL
};
_Static_assert(33 + 2 + 7 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings tagcache-menu line bound");
static unsigned char tagcache_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char tagcache_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_tagcache_menu = {
    tagcache_menu_keys, NULL,
    tagcache_menu_order, 0,
    "menu order settings tagcache-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    tagcache_menu_applied, false
};

/* general_settings: tv_out_menu */
static const char *const tv_out_menu_keys[] = {
    "item",
    "size",
#ifdef HAVE_VIDEOOUT_STANDARD
    "standard",
#endif
    NULL
};
_Static_assert(31 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings tv-out-menu line bound");
static unsigned char tv_out_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char tv_out_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_tv_out_menu = {
    tv_out_menu_keys, NULL,
    tv_out_menu_order, 0,
    "menu order settings tv-out-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    tv_out_menu_applied, false
};

/* general_settings: usb_dac_menu */
static const char *const usb_dac_menu_keys[] = {
    "start",
    "item",
    NULL
};
_Static_assert(32 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings usb-dac-menu line bound");
static unsigned char usb_dac_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char usb_dac_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_usb_dac_menu = {
    usb_dac_menu_keys, NULL,
    usb_dac_menu_order, 0,
    "menu order settings usb-dac-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    usb_dac_menu_applied, false
};

/* general_settings: usb_menu */
static const char *const usb_menu_keys[] = {
    "usb-mode",
    "usb-hid",
    "keypad-mode",
#ifdef USB_ENABLE_AUDIO
    "sound-card",
#endif
#ifdef HAVE_USB_HOST_AUDIO
    "dac-output",
#endif
    NULL
};
_Static_assert(28 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings usb-menu line bound");
static unsigned char usb_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char usb_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_usb_menu = {
    usb_menu_keys, NULL,
    usb_menu_order, 0,
    "menu order settings usb-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    usb_menu_applied, false
};

/* general_settings: viewers_menu */
static const char *const viewers_menu_keys[] = {
    "text-viewer",
    "viewer",
    "report",
    NULL
};
_Static_assert(32 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings viewers-menu line bound");
static unsigned char viewers_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char viewers_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_viewers_menu = {
    viewers_menu_keys, NULL,
    viewers_menu_order, 0,
    "menu order settings viewers-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    viewers_menu_applied, false
};

/* general_settings: voice_settings_menu */
static const char *const voice_settings_menu_keys[] = {
    "speak-aloud",
    "voice",
    "speech-rate",
    "directories",
    "clips",
    "filenames",
    "clips-2",
    "file-type",
    "list-titles",
    "track-change",
    "level",
    "volume",
    NULL
};
_Static_assert(39 + 2 + 12 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings voice-settings-menu line bound");
static unsigned char voice_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char voice_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_voice_settings_menu = {
    voice_settings_menu_keys, NULL,
    voice_settings_menu_order, 0,
    "menu order settings voice-settings-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    voice_settings_menu_applied, false
};

/* general_settings: wps_appearance_link */
static const char *const wps_appearance_link_keys[] = {
    "source",
    "artwork",
    "trim-titles",
    NULL
};
_Static_assert(39 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings wps-appearance-link line bound");
static unsigned char wps_appearance_link_order[MENU_ORDER_ROWS_MAX];
static unsigned char wps_appearance_link_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_wps_appearance_link = {
    wps_appearance_link_keys, NULL,
    wps_appearance_link_order, 0,
    "menu order settings wps-appearance-link",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    wps_appearance_link_applied, false
};

/* general_settings: wps_appearance_menu */
static const char *const wps_appearance_menu_keys[] = {
    "source",
    "artwork",
    "trim-titles",
    NULL
};
_Static_assert(39 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings wps-appearance-menu line bound");
static unsigned char wps_appearance_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char wps_appearance_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_wps_appearance_menu = {
    wps_appearance_menu_keys, NULL,
    wps_appearance_menu_order, 0,
    "menu order settings wps-appearance-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    wps_appearance_menu_applied, false
};

/* general_settings: wps_settings */
static const char *const wps_settings_keys[] = {
    "action",
    "play-action",
    "menu-action",
    "action-2",
    "to-album-via",
    "appearance",
    NULL
};
_Static_assert(32 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings wps-settings line bound");
static unsigned char wps_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char wps_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_wps_settings = {
    wps_settings_keys, NULL,
    wps_settings_order, 0,
    "menu order settings wps-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    wps_settings_applied, false
};

/* lyric_viewer_settings: lyric_viewer_menu */
static const char *const lyric_viewer_menu_keys[] = {
    "colour-mode",
    "alignment",
    "line-spacing",
    "line",
    "next-line",
    "animation",
    "sung-words",
    "backlight-on",
    "font",
    "use-ui-font",
    NULL
};
_Static_assert(37 + 2 + 10 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings lyric-viewer-menu line bound");
static unsigned char lyric_viewer_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char lyric_viewer_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_lyric_viewer_menu = {
    lyric_viewer_menu_keys, NULL,
    lyric_viewer_menu_order, 0,
    "menu order settings lyric-viewer-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    lyric_viewer_menu_applied, false
};

/* main_menu: manage_settings */
static const char *const manage_settings_keys[] = {
    "mode",
    "cfg-files",
    "settings",
    "cfg-file",
    "settings-2",
    "settings-3",
    NULL
};
_Static_assert(35 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings manage-settings line bound");
static unsigned char manage_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char manage_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_manage_settings = {
    manage_settings_keys, NULL,
    manage_settings_order, 0,
    "menu order settings manage-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    manage_settings_applied, false
};

/* playback_settings: crossfade_settings_menu */
static const char *const crossfade_settings_menu_keys[] = {
    "crossfade",
    "in-delay",
    "in-duration",
    "out-delay",
    "out-duration",
    "out-mode",
    NULL
};
_Static_assert(43 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings crossfade-settings-menu line bound");
static unsigned char crossfade_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char crossfade_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_crossfade_settings_menu = {
    crossfade_settings_menu_keys, NULL,
    crossfade_settings_menu_order, 0,
    "menu order settings crossfade-settings-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    crossfade_settings_menu_applied, false
};

/* playback_settings: ff_rewind_settings_menu */
static const char *const ff_rewind_settings_menu_keys[] = {
    "minimum-step",
    "acceleration",
    "tracks",
    "resume",
    "resume-2",
    "on-pause",
    "pause",
    NULL
};
_Static_assert(43 + 2 + 7 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings ff-rewind-settings-menu line bound");
static unsigned char ff_rewind_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char ff_rewind_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_ff_rewind_settings_menu = {
    ff_rewind_settings_menu_keys, NULL,
    ff_rewind_settings_menu_order, 0,
    "menu order settings ff-rewind-settings-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    ff_rewind_settings_menu_applied, false
};

/* playback_settings: playback_settings */
static const char *const playback_settings_keys[] = {
    "shuffle",
    "repeat",
    "first",
    "rewind",
    "skip-buffer",
    "pause",
    "single-mode",
    "crossfade",
    "replaygain",
    "skip-beep",
    "directory",
    "support",
    "marks",
    "on-unplug",
    "skip-length",
    "length",
    "word-speed",
    "skipping",
#ifdef HAVE_PLAY_FREQ
    "sample-rate",
#endif
    "logging",
    "playlists",
    "resume",
    "screen",
    NULL
};
_Static_assert(37 + 2 + 23 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings playback-settings line bound");
static unsigned char playback_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char playback_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_playback_settings = {
    playback_settings_keys, NULL,
    playback_settings_order, 0,
    "menu order settings playback-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    playback_settings_applied, false
};

/* playback_settings: replaygain_settings_menu */
static const char *const replaygain_settings_menu_keys[] = {
    "type",
    "clipping",
    "preamp",
    NULL
};
_Static_assert(44 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings replaygain-settings-menu line bound");
static unsigned char replaygain_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char replaygain_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_replaygain_settings_menu = {
    replaygain_settings_menu_keys, NULL,
    replaygain_settings_menu_order, 0,
    "menu order settings replaygain-settings-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    replaygain_settings_menu_applied, false
};

/* playback_settings: unplug_menu */
static const char *const unplug_menu_keys[] = {
    "on-unplug",
    "headphones",
    NULL
};
_Static_assert(31 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings unplug-menu line bound");
static unsigned char unplug_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char unplug_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_unplug_menu = {
    unplug_menu_keys, NULL,
    unplug_menu_order, 0,
    "menu order settings unplug-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    unplug_menu_applied, false
};

/* playlist_settings: currentplaylist_settings_menu */
static const char *const currentplaylist_settings_menu_keys[] = {
    "queue",
    "party-mode",
    "playlist",
    "options",
    NULL
};
_Static_assert(47 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings currentplaylist-settings-me line bound");
static unsigned char currentplaylist_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char currentplaylist_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_currentplaylist_settings_menu = {
    currentplaylist_settings_menu_keys, NULL,
    currentplaylist_settings_menu_order, 0,
    "menu order settings currentplaylist-settings-me",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    currentplaylist_settings_menu_applied, false
};

/* playlist_settings: playlist_options */
static const char *const playlist_options_keys[] = {
    "view-queue",
    "playlist",
    "playlist-2",
    "directory",
    NULL
};
_Static_assert(36 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings playlist-options line bound");
static unsigned char playlist_options_order[MENU_ORDER_ROWS_MAX];
static unsigned char playlist_options_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_playlist_options = {
    playlist_options_keys, NULL,
    playlist_options_order, 0,
    "menu order settings playlist-options",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    playlist_options_applied, false
};

/* playlist_settings: playlist_settings */
static const char *const playlist_settings_keys[] = {
    "playlists",
    "settings",
    "subfolders",
    "on-repeat",
    "length",
    "queue",
    NULL
};
_Static_assert(37 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings playlist-settings line bound");
static unsigned char playlist_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char playlist_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_playlist_settings = {
    playlist_settings_keys, NULL,
    playlist_settings_order, 0,
    "menu order settings playlist-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    playlist_settings_applied, false
};

/* playlist_settings: viewer_settings_menu */
static const char *const viewer_settings_menu_keys[] = {
    "show-icons",
    "show-indices",
    "display",
    NULL
};
_Static_assert(40 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings viewer-settings-menu line bound");
static unsigned char viewer_settings_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char viewer_settings_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_viewer_settings_menu = {
    viewer_settings_menu_keys, NULL,
    viewer_settings_menu_order, 0,
    "menu order settings viewer-settings-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    viewer_settings_menu_applied, false
};

/* sound_library: lib_menu */
static const char *const lib_menu_keys[] = {
    "item",
    "moods-item",
    "pace-item",
    "keys-item",
    "decades-item",
    NULL
};
_Static_assert(28 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings lib-menu line bound");
static unsigned char lib_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char lib_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_lib_menu = {
    lib_menu_keys, NULL,
    lib_menu_order, 0,
    "menu order settings lib-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    lib_menu_applied, false
};

/* sound_settings: compressor_menu */
static const char *const compressor_menu_keys[] = {
    "strength",
    "threshold",
    "makeup-gain",
    "ratio",
    "knee",
    "time",
    "time-2",
    NULL
};
_Static_assert(35 + 2 + 7 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings compressor-menu line bound");
static unsigned char compressor_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char compressor_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_compressor_menu = {
    compressor_menu_keys, NULL,
    compressor_menu_order, 0,
    "menu order settings compressor-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    compressor_menu_applied, false
};

/* sound_settings: crossfeed_menu */
static const char *const crossfeed_menu_keys[] = {
    "type",
    "angle",
    "direct-gain",
    "cross-gain",
    "attenuation",
    "hf-cutoff",
    NULL
};
_Static_assert(34 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings crossfeed-menu line bound");
static unsigned char crossfeed_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char crossfeed_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_crossfeed_menu = {
    crossfeed_menu_keys, NULL,
    crossfeed_menu_order, 0,
    "menu order settings crossfeed-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    crossfeed_menu_applied, false
};

/* sound_settings: dock_sound_menu */
static const char *const dock_sound_menu_keys[] = {
    "sound",
    "sound-2",
    NULL
};
_Static_assert(35 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings dock-sound-menu line bound");
static unsigned char dock_sound_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char dock_sound_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_dock_sound_menu = {
    dock_sound_menu_keys, NULL,
    dock_sound_menu_order, 0,
    "menu order settings dock-sound-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    dock_sound_menu_applied, false
};

/* sound_settings: edit_dock_menu */
static const char *const edit_dock_menu_keys[] = {
    "equalizer",
    "pbe",
    "pbe-precut",
    "harshness",
    "channels",
    "stereo-width",
    "spatial",
    "vinyl",
    "noise",
    "and-flutter",
    "compressor",
    "standard",
    NULL
};
_Static_assert(34 + 2 + 12 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings edit-dock-menu line bound");
static unsigned char edit_dock_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char edit_dock_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_edit_dock_menu = {
    edit_dock_menu_keys, NULL,
    edit_dock_menu_order, 0,
    "menu order settings edit-dock-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    edit_dock_menu_applied, false
};

/* sound_settings: edit_usb_dac_menu */
static const char *const edit_usb_dac_menu_keys[] = {
    "equalizer",
    "pbe",
    "pbe-precut",
    "harshness",
    "channels",
    "stereo-width",
    "spatial",
    "vinyl",
    "noise",
    "and-flutter",
    "compressor",
    "standard",
    NULL
};
_Static_assert(37 + 2 + 12 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings edit-usb-dac-menu line bound");
static unsigned char edit_usb_dac_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char edit_usb_dac_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_edit_usb_dac_menu = {
    edit_usb_dac_menu_keys, NULL,
    edit_usb_dac_menu_order, 0,
    "menu order settings edit-usb-dac-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    edit_usb_dac_menu_applied, false
};

/* sound_settings: effects_menu */
static const char *const effects_menu_keys[] = {
    "pbe",
    "pbe-precut",
    "harshness",
    "channels",
    "stereo-width",
    "spatial",
    "vinyl",
    "noise",
    "and-flutter",
    "compressor",
    "standard",
    NULL
};
_Static_assert(32 + 2 + 11 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings effects-menu line bound");
static unsigned char effects_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char effects_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_effects_menu = {
    effects_menu_keys, NULL,
    effects_menu_order, 0,
    "menu order settings effects-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    effects_menu_applied, false
};

/* sound_settings: output_quality_menu */
static const char *const output_quality_menu_keys[] = {
    "dithering",
#ifdef HAVE_CODEC_SUPPLY_LEVEL
    "voltage",
#endif
#ifdef HAVE_WM8758
    "reference",
#endif
#ifdef HAVE_CS42L55
    "amp-supply",
#endif
    NULL
};
_Static_assert(39 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings output-quality-menu line bound");
static unsigned char output_quality_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char output_quality_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_output_quality_menu = {
    output_quality_menu_keys, NULL,
    output_quality_menu_order, 0,
    "menu order settings output-quality-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    output_quality_menu_applied, false
};

/* sound_settings: outputs_menu */
static const char *const outputs_menu_keys[] = {
#ifdef HAVE_OUTPUT_SOUND_DAC
    "dac-sound",
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
    "sound",
#endif
    NULL
};
_Static_assert(32 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings outputs-menu line bound");
static unsigned char outputs_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char outputs_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_outputs_menu = {
    outputs_menu_keys, NULL,
    outputs_menu_order, 0,
    "menu order settings outputs-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    outputs_menu_applied, false
};

/* sound_settings: room_menu */
static const char *const room_menu_keys[] = {
    "room-size",
    "room-level",
    "room-tail",
    "reflections",
    NULL
};
_Static_assert(29 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings room-menu line bound");
static unsigned char room_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char room_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_room_menu = {
    room_menu_keys, NULL,
    room_menu_order, 0,
    "menu order settings room-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    room_menu_applied, false
};

/* sound_settings: sound_settings */
static const char *const sound_settings_keys[] = {
#ifdef HAVE_OUTPUT_SOUND
    "to-item",
#endif
    "volume",
    "volume-limit",
    "profiles",
    "equalizer",
    "bass",
#ifdef AUDIOHW_HAVE_BASS_CUTOFF
    "bass-cutoff",
#endif
    "treble",
#ifdef AUDIOHW_HAVE_TREBLE_CUTOFF
    "cutoff",
#endif
    "balance",
    "compensation",
    "reference",
    "effects",
#if defined(HAVE_OUTPUT_SOUND_DAC) || defined(HAVE_OUTPUT_SOUND_DOCK)
    "outputs",
#endif
    "quality",
    NULL
};
_Static_assert(34 + 2 + 15 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings sound-settings line bound");
static unsigned char sound_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char sound_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_sound_settings = {
    sound_settings_keys, NULL,
    sound_settings_order, 0,
    "menu order settings sound-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    sound_settings_applied, false
};

/* sound_settings: spatial_menu */
static const char *const spatial_menu_keys[] = {
    "crossfeed",
    "room",
    "surround",
    NULL
};
_Static_assert(32 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings spatial-menu line bound");
static unsigned char spatial_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char spatial_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_spatial_menu = {
    spatial_menu_keys, NULL,
    spatial_menu_order, 0,
    "menu order settings spatial-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    spatial_menu_applied, false
};

/* sound_settings: surround_menu */
static const char *const surround_menu_keys[] = {
    "delay",
    "balance",
    "surround-fx1",
    "surround-fx2",
    "side-only",
    "surround-mix",
    NULL
};
_Static_assert(33 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings surround-menu line bound");
static unsigned char surround_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char surround_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_surround_menu = {
    surround_menu_keys, NULL,
    surround_menu_order, 0,
    "menu order settings surround-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    surround_menu_applied, false
};

/* sound_settings: usb_dac_sound_menu */
static const char *const usb_dac_sound_menu_keys[] = {
    "dac-sound",
    "sound",
    NULL
};
_Static_assert(38 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings usb-dac-sound-menu line bound");
static unsigned char usb_dac_sound_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char usb_dac_sound_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_usb_dac_sound_menu = {
    usb_dac_sound_menu_keys, NULL,
    usb_dac_sound_menu_order, 0,
    "menu order settings usb-dac-sound-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    usb_dac_sound_menu_applied, false
};

/* spun_settings: spun_menu */
static const char *const spun_menu_keys[] = {
    "artwork",
    "top-rows",
    "order",
    "ranked-by",
    NULL
};
_Static_assert(29 + 2 + 4 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings spun-menu line bound");
static unsigned char spun_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char spun_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_spun_menu = {
    spun_menu_keys, NULL,
    spun_menu_order, 0,
    "menu order settings spun-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    spun_menu_applied, false
};

/* text_viewer_settings: text_viewer_menu */
static const char *const text_viewer_menu_keys[] = {
    "chapters",
    "find",
    "find-next",
    "bookmark",
    "bookmarks",
    "larger-text",
    "smaller-text",
    "font",
    "line-spacing",
    "alignment",
    "indent",
    "margin",
    "footer",
    "pictures",
    "colour-mode",
#ifndef HAVE_LCD_SHADOW_GREY
    "text-colour",
    "page-colour",
#endif
    "brightness",
    "backlight",
    "orientation",
    "wheel-scrubs",
    "read-aloud",
    NULL
};
_Static_assert(36 + 2 + 22 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings text-viewer-menu line bound");
static unsigned char text_viewer_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char text_viewer_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_text_viewer_menu = {
    text_viewer_menu_keys, NULL,
    text_viewer_menu_order, 0,
    "menu order settings text-viewer-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    text_viewer_menu_applied, false
};

/* theme_settings: activity_indicators_menu */
static const char *const activity_indicators_menu_keys[] = {
    "activity",
    "tasks",
    "show-working",
    NULL
};
_Static_assert(44 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings activity-indicators-menu line bound");
static unsigned char activity_indicators_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char activity_indicators_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_activity_indicators_menu = {
    activity_indicators_menu_keys, NULL,
    activity_indicators_menu_order, 0,
    "menu order settings activity-indicators-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    activity_indicators_menu_applied, false
};

/* theme_settings: appearance_menu */
static const char *const appearance_menu_keys[] = {
    "load-theme",
    "options",
    "font",
    "skins",
#ifndef HAVE_LCD_SHADOW_GREY
    "colours",
#endif
#ifdef HAVE_LCD_CONTRAST
    "contrast",
#endif
    "elements",
    "screen",
    "carousel",
    "dialogs",
    "scrolling",
    "viewers",
    "peak-meter",
    "menus",
    "my-changes",
    NULL
};
_Static_assert(35 + 2 + 15 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings appearance-menu line bound");
static unsigned char appearance_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char appearance_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_appearance_menu = {
    appearance_menu_keys, NULL,
    appearance_menu_order, 0,
    "menu order settings appearance-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    appearance_menu_applied, false
};

/* theme_settings: art_rows_menu */
static const char *const art_rows_menu_keys[] = {
    "art-rows",
    "art-rows-2",
    "photo",
    "rows",
    "art-rows-3",
    "rows-2",
    "photo-2",
    "art-rows-4",
    "rows-3",
    "art-rows-5",
    NULL
};
_Static_assert(33 + 2 + 10 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings art-rows-menu line bound");
static unsigned char art_rows_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char art_rows_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_art_rows_menu = {
    art_rows_menu_keys, NULL,
    art_rows_menu_order, 0,
    "menu order settings art-rows-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    art_rows_menu_applied, false
};

/* theme_settings: colours_menu */
static const char *const colours_menu_keys[] = {
    "colours",
    "background",
    "colour",
    "colour-2",
    "colours-2",
    "colour-3",
    "colours-3",
    NULL
};
_Static_assert(32 + 2 + 7 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings colours-menu line bound");
static unsigned char colours_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char colours_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_colours_menu = {
    colours_menu_keys, NULL,
    colours_menu_order, 0,
    "menu order settings colours-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    colours_menu_applied, false
};

/* theme_settings: context_menus_menu */
static const char *const context_menus_menu_keys[] = {
    "item",
    "track-item",
    "album-item",
    "artist-item",
    "folder-item",
    "item-2",
    "podcast-item",
    "book-item",
    NULL
};
_Static_assert(38 + 2 + 8 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings context-menus-menu line bound");
static unsigned char context_menus_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char context_menus_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_context_menus_menu = {
    context_menus_menu_keys, NULL,
    context_menus_menu_order, 0,
    "menu order settings context-menus-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    context_menus_menu_applied, false
};

/* theme_settings: edit_context_menus_menu -- the 8 entries of the Edit
 * Context Menus picker, in the order theme_settings.c defines them: the
 * eight kinds. The keys only name the list rows; no order inside any of
 * those menus passes through here. */
static const char *const edit_context_menus_menu_keys[] = {
    "now-playing",  /* Now Playing Menu */
    "track",        /* Track Menu */
    "album",        /* Album Menu */
    "artist",       /* Artist Menu */
    "folder",       /* Folder Menu */
    "audiobook",    /* Audiobook Menu */
    "podcast",      /* Podcast Menu */
    "book",         /* Book Menu */
    NULL
};
_Static_assert(43 + 2 + 8 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings edit-context-menus-menu line bound");
static unsigned char edit_context_menus_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char edit_context_menus_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_edit_context_menus_menu = {
    edit_context_menus_menu_keys, NULL,
    edit_context_menus_menu_order, 0,
    "menu order settings edit-context-menus-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    edit_context_menus_menu_applied, false
};

/* theme_settings: dialog_settings */
static const char *const dialog_settings_keys[] = {
    "border-width",
    "box-margin",
    "box-shadow",
#ifndef HAVE_LCD_SHADOW_GREY
    "colour",
#endif
    "border-wid-2",
    "radius",
    "colour-mode",
#ifndef HAVE_LCD_SHADOW_GREY
    "box-text",
    "background",
    "box-border",
    "button-text",
    "background-2",
    "border",
    "button-tex-2",
    "background-3",
    "border-2",
#endif
    NULL
};
_Static_assert(35 + 2 + 16 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings dialog-settings line bound");
static unsigned char dialog_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char dialog_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_dialog_settings = {
    dialog_settings_keys, NULL,
    dialog_settings_order, 0,
    "menu order settings dialog-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    dialog_settings_applied, false
};

/* theme_settings: elements_menu */
static const char *const elements_menu_keys[] = {
    "art-rows",
#ifdef HAVE_LCD_SHADOW_GREY
    "dithering",
#endif
    "show-icons",
    "status-bar",
    "scroll-bar",
    "display",
    "display-2",
    "indicators",
    "type",
    "separator",
    "transitions",
    NULL
};
_Static_assert(33 + 2 + 11 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings elements-menu line bound");
static unsigned char elements_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char elements_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_elements_menu = {
    elements_menu_keys, NULL,
    elements_menu_order, 0,
    "menu order settings elements-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    elements_menu_applied, false
};

/* theme_settings: lss_settings */
static const char *const lss_settings_keys[] = {
    "colour",
    "colour-2",
    "text-colour",
    NULL
};
_Static_assert(32 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings lss-settings line bound");
static unsigned char lss_settings_order[MENU_ORDER_ROWS_MAX];
static unsigned char lss_settings_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_lss_settings = {
    lss_settings_keys, NULL,
    lss_settings_order, 0,
    "menu order settings lss-settings",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    lss_settings_applied, false
};

/* theme_settings: menus_menu */
static const char *const menus_menu_keys[] = {
    "main-menu",
    "music-menu",
    "menu",
    "menus",
    "positions",
    "top",
    NULL
};
_Static_assert(30 + 2 + 6 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings menus-menu line bound");
static unsigned char menus_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char menus_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_menus_menu = {
    menus_menu_keys, NULL,
    menus_menu_order, 0,
    "menu order settings menus-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    menus_menu_applied, false
};

/* theme_settings: music_appearance_menu */
static const char *const music_appearance_menu_keys[] = {
    "art-rows",
    "art-rows-2",
    "photo",
    "rows",
    "art-rows-3",
    "rows-2",
    "photo-2",
    "art-rows-4",
    "rows-3",
    "art-rows-5",
    NULL
};
_Static_assert(41 + 2 + 10 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings music-appearance-menu line bound");
static unsigned char music_appearance_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char music_appearance_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_music_appearance_menu = {
    music_appearance_menu_keys, NULL,
    music_appearance_menu_order, 0,
    "menu order settings music-appearance-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    music_appearance_menu_applied, false
};

/* theme_settings: scrollbar_menu */
static const char *const scrollbar_menu_keys[] = {
    "scroll-bar",
    "bar-width",
    NULL
};
_Static_assert(34 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings scrollbar-menu line bound");
static unsigned char scrollbar_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char scrollbar_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_scrollbar_menu = {
    scrollbar_menu_keys, NULL,
    scrollbar_menu_order, 0,
    "menu order settings scrollbar-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    scrollbar_menu_applied, false
};

/* theme_settings: skins_menu */
static const char *const skins_menu_keys[] = {
    "screen",
    "base-skin",
    "backdrop",
    NULL
};
_Static_assert(30 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings skins-menu line bound");
static unsigned char skins_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char skins_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_skins_menu = {
    skins_menu_keys, NULL,
    skins_menu_order, 0,
    "menu order settings skins-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    skins_menu_applied, false
};

/* time_settings: time_menu */
static const char *const time_menu_keys[] = {
    "time-date",
    "time-format",
    NULL
};
_Static_assert(29 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order settings time-menu line bound");
static unsigned char time_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char time_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_settings_time_menu = {
    time_menu_keys, NULL,
    time_menu_order, 0,
    "menu order settings time-menu",
    MENU_ORDER_F_DEFAULT, NULL, 0,
    time_menu_applied, false
};

/* Every descriptor, for the harness: it walks the real tables. */
const struct menu_order *const menu_order_tables_settings[] = {
    &menu_order_settings_album_covers_filter_menu,
    &menu_order_settings_album_covers_menu,
    &menu_order_settings_album_covers_sort_menu,
    &menu_order_settings_art_cache_menu,
    &menu_order_settings_carousel_appearance_link,
    &menu_order_settings_carousel_appearance_menu,
    &menu_order_settings_backlight_menu,
    &menu_order_settings_peak_meter_menu,
    &menu_order_settings_scroll_settings_menu,
    &menu_order_settings_sel_backlight,
    &menu_order_settings_equalizer_menu,
    &menu_order_settings_accessories_menu,
    &menu_order_settings_album_sort_menu,
    &menu_order_settings_autoresume_menu,
    &menu_order_settings_car_adapter_mode_menu,
    &menu_order_settings_debug_logs_menu,
    &menu_order_settings_extra_rows_menu,
    &menu_order_settings_file_menu,
    &menu_order_settings_file_sort_menu,
    &menu_order_settings_keyclick_menu,
    &menu_order_settings_language_menu,
    &menu_order_settings_library_menu,
    &menu_order_settings_limits_menu,
    &menu_order_settings_liner_notes_menu,
    &menu_order_settings_maintenance_menu,
    &menu_order_settings_music_menu,
    &menu_order_settings_music_sort_menu,
    &menu_order_settings_playlist_engine_menu,
    &menu_order_settings_power_menu,
    &menu_order_settings_search_menu,
    &menu_order_settings_sleep_timer_menu,
    &menu_order_settings_startup_shutdown_menu,
    &menu_order_settings_storage_menu,
    &menu_order_settings_system_menu,
    &menu_order_settings_tagcache_menu,
    &menu_order_settings_tv_out_menu,
    &menu_order_settings_usb_dac_menu,
    &menu_order_settings_usb_menu,
    &menu_order_settings_viewers_menu,
    &menu_order_settings_voice_settings_menu,
    &menu_order_settings_wps_appearance_link,
    &menu_order_settings_wps_appearance_menu,
    &menu_order_settings_wps_settings,
    &menu_order_settings_lyric_viewer_menu,
    &menu_order_settings_manage_settings,
    &menu_order_settings_crossfade_settings_menu,
    &menu_order_settings_ff_rewind_settings_menu,
    &menu_order_settings_playback_settings,
    &menu_order_settings_replaygain_settings_menu,
    &menu_order_settings_unplug_menu,
    &menu_order_settings_currentplaylist_settings_menu,
    &menu_order_settings_playlist_options,
    &menu_order_settings_playlist_settings,
    &menu_order_settings_viewer_settings_menu,
    &menu_order_settings_lib_menu,
    &menu_order_settings_compressor_menu,
    &menu_order_settings_crossfeed_menu,
    &menu_order_settings_dock_sound_menu,
    &menu_order_settings_edit_dock_menu,
    &menu_order_settings_edit_usb_dac_menu,
    &menu_order_settings_effects_menu,
    &menu_order_settings_output_quality_menu,
    &menu_order_settings_outputs_menu,
    &menu_order_settings_room_menu,
    &menu_order_settings_sound_settings,
    &menu_order_settings_spatial_menu,
    &menu_order_settings_surround_menu,
    &menu_order_settings_usb_dac_sound_menu,
    &menu_order_settings_spun_menu,
    &menu_order_settings_text_viewer_menu,
    &menu_order_settings_activity_indicators_menu,
    &menu_order_settings_appearance_menu,
    &menu_order_settings_art_rows_menu,
    &menu_order_settings_colours_menu,
    &menu_order_settings_context_menus_menu,
    &menu_order_settings_dialog_settings,
    &menu_order_settings_elements_menu,
    &menu_order_settings_lss_settings,
    &menu_order_settings_menus_menu,
    &menu_order_settings_music_appearance_menu,
    &menu_order_settings_scrollbar_menu,
    &menu_order_settings_skins_menu,
    &menu_order_settings_time_menu,
    &menu_order_settings_edit_context_menus_menu,
};
const unsigned menu_order_tables_settings_count =
    sizeof(menu_order_tables_settings) / sizeof(menu_order_tables_settings[0]);

_Static_assert(sizeof(menu_order_tables_settings)
               / sizeof(menu_order_tables_settings[0])
               <= MENU_ORDER_MAX_DESCRIPTORS,
               "more descriptors than the registry holds");
