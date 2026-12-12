/***************************************************************************
 * Every context menu's order descriptor: the ten fixed menus and the
 * eight per-kind item row tables.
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

/* context_menu: wps_playlist_menu */
static const char *const wps_playlist_menu_keys[] = {
    "view-queue",
    "playlist",
    "in-playlist",
    "reshuffle",
    "playing-time",
    NULL
};
_Static_assert(36 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context wps-playlist-menu line bound");
static unsigned char wps_playlist_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char wps_playlist_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_wps_playlist_menu = {
    wps_playlist_menu_keys, NULL,
    wps_playlist_menu_order, 0,
    "menu order context wps-playlist-menu",
    0, NULL, 0,
    wps_playlist_menu_applied, false
};

/* context_menu: queue_menu */
static const char *const queue_menu_keys[] = {
    "once-next",
    "once-later",
    "once-last",
    NULL
};
_Static_assert(29 + 2 + 3 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context queue-menu line bound");
static unsigned char queue_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char queue_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_queue_menu = {
    queue_menu_keys, NULL,
    queue_menu_order, 0,
    "menu order context queue-menu",
    0, NULL, 0,
    queue_menu_applied, false
};

/* context_menu: browser_playlist_menu */
static const char *const browser_playlist_menu_keys[] = {
    "play",
    "shuffle",
    "play-later",
    "play-next",
    "play-last",
    "shuffled",
    "shuffled-2",
    "play-once",
    "play-2",
    "shuffle-2",
    NULL
};
_Static_assert(40 + 2 + 10 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context browser-playlist-menu line bound");
static unsigned char browser_playlist_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char browser_playlist_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_browser_playlist_menu = {
    browser_playlist_menu_keys, NULL,
    browser_playlist_menu_order, 0,
    "menu order context browser-playlist-menu",
    0, NULL, 0,
    browser_playlist_menu_applied, false
};

/* context_menu: cat_playlist_menu */
static const char *const cat_playlist_menu_keys[] = {
    "playlist",
    "playlist-2",
    NULL
};
_Static_assert(36 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context cat-playlist-menu line bound");
static unsigned char cat_playlist_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char cat_playlist_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_cat_playlist_menu = {
    cat_playlist_menu_keys, NULL,
    cat_playlist_menu_order, 0,
    "menu order context cat-playlist-menu",
    0, NULL, 0,
    cat_playlist_menu_applied, false
};

/* context_menu: book_cat_menu */
static const char *const book_cat_menu_keys[] = {
    "playlist",
    "playlist-2",
    NULL
};
_Static_assert(32 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context book-cat-menu line bound");
static unsigned char book_cat_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char book_cat_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_book_cat_menu = {
    book_cat_menu_keys, NULL,
    book_cat_menu_order, 0,
    "menu order context book-cat-menu",
    0, NULL, 0,
    book_cat_menu_applied, false
};

/* context_menu: set_as_dir_menu */
static const char *const set_as_dir_menu_keys[] = {
    "directory",
    "directory-2",
    NULL
};
_Static_assert(34 + 2 + 2 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context set-as-dir-menu line bound");
static unsigned char set_as_dir_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char set_as_dir_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_set_as_dir_menu = {
    set_as_dir_menu_keys, NULL,
    set_as_dir_menu_order, 0,
    "menu order context set-as-dir-menu",
    0, NULL, 0,
    set_as_dir_menu_applied, false
};

/* context_menu: more_menu */
static const char *const more_menu_keys[] = {
    "play",
    "play-later",
    "play-next",
    "play-last",
    "to-playlist",
    "play-2",
    "shuffle",
    "shuffled",
    "shuffled-2",
    "play-once",
    "album-sound",
    "progress",
    "in-files",
    "to-shortcuts",
    NULL
};
_Static_assert(28 + 2 + 14 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context more-menu line bound");
static unsigned char more_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char more_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_more_menu = {
    more_menu_keys, NULL,
    more_menu_order, 0,
    "menu order context more-menu",
    0, NULL, 0,
    more_menu_applied, false
};

/* context_menu: manage_menu */
static const char *const manage_menu_keys[] = {
    "rename",
    "cut",
    "copy",
    "delete",
    "directory",
    "directory-2",
    "as-backdrop",
    "set-as",
    NULL
};
_Static_assert(30 + 2 + 8 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context manage-menu line bound");
static unsigned char manage_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char manage_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_manage_menu = {
    manage_menu_keys, NULL,
    manage_menu_order, 0,
    "menu order context manage-menu",
    0, NULL, 0,
    manage_menu_applied, false
};

/* context_menu: wps_more_menu */
static const char *const wps_more_menu_keys[] = {
    "in-files",
    "album-art",
    "wind-down",
    "bookmark",
    "bookmarks",
    "cuesheet",
    "chapters",
    "equalizer",
    "settings",
    "settings-2",
    "delete",
    NULL
};
_Static_assert(32 + 2 + 11 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context wps-more-menu line bound");
static unsigned char wps_more_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char wps_more_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_wps_more_menu = {
    wps_more_menu_keys, NULL,
    wps_more_menu_order, 0,
    "menu order context wps-more-menu",
    0, NULL, 0,
    wps_more_menu_applied, false
};

/* context_menu: browser_context_menu */
static const char *const browser_context_menu_keys[] = {
    "mark-as",
    "mark-as-2",
    "finished",
    "finished-2",
    "episodes",
    "episodes-2",
    "bookmarks",
    "stats",
    "view",
    "play",
    "shuffle",
    "play-later",
    "play-next",
    "play-last",
    "select",
    "to-playlist",
    "play-similar",
    "wind-down",
    "song-rating",
    "album-rating",
    "go-to-album",
    "go-to-artist",
    "to-podcast",
    "to-audiobook",
    "go-to-author",
    "properties",
    "info-item",
    "notes-item",
    "biography",
    "mentions",
    "paste",
    "more",
    "manage",
    NULL
};
_Static_assert(39 + 2 + 33 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context browser-context-menu line bound");
static unsigned char browser_context_menu_order[MENU_ORDER_ROWS_MAX];
static unsigned char browser_context_menu_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_browser_context_menu = {
    browser_context_menu_keys, NULL,
    browser_context_menu_order, 0,
    "menu order context browser-context-menu",
    0, NULL, 0,
    browser_context_menu_applied, false
};

/* context_menu: now_playing_rows */
static const char *const now_playing_rows_keys[] = {
    "shuffle",
    "repeat",
    "song-rating",
    "go-to-album",
    "go-to-artist",
    "to-podcast",
    "to-audiobook",
    "go-to-author",
    "lyrics",
    "liner-notes",
    "biography",
    "sleep-timer",
    "play-similar",
    "queue",
    "to-playlist",
    "options",
    "in-files",
    "album-art",
    "wind-down",
    "bookmarks",
    "cuesheet",
    "chapters",
    "equalizer",
    "settings",
    "settings-2",
    "delete",
    NULL
};
_Static_assert(35 + 2 + 26 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context now-playing-rows line bound");
static unsigned char now_playing_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char now_playing_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_now_playing_rows = {
    now_playing_rows_keys, NULL,
    now_playing_rows_order, 0,
    "menu order context now-playing-rows",
    0, NULL, 0,
    now_playing_rows_applied, false
};

/* context_menu: track_rows */
static const char *const track_rows_keys[] = {
    "to-playlist",
    "play-similar",
    "wind-down",
    "song-rating",
    "go-to-album",
    "go-to-artist",
    "to-podcast",
    "to-audiobook",
    "go-to-author",
    "paste",
    "play-once",
    "in-files",
    "to-shortcuts",
    "rename",
    "cut",
    "copy",
    "delete",
    "directory",
    "select",
    NULL
};
_Static_assert(29 + 2 + 19 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context track-rows line bound");
static unsigned char track_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char track_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_track_rows = {
    track_rows_keys, NULL,
    track_rows_order, 0,
    "menu order context track-rows",
    0, NULL, 0,
    track_rows_applied, false
};

/* context_menu: album_rows */
static const char *const album_rows_keys[] = {
    "to-playlist",
    "play-similar",
    "album-rating",
    "go-to-artist",
    "liner-notes",
    "biography",
    "mentions",
    "shuffled",
    "shuffled-2",
    "play-once",
    "album-sound",
    "progress",
    "in-files",
    NULL
};
_Static_assert(29 + 2 + 13 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context album-rows line bound");
static unsigned char album_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char album_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_album_rows = {
    album_rows_keys, NULL,
    album_rows_order, 0,
    "menu order context album-rows",
    0, NULL, 0,
    album_rows_applied, false
};

/* context_menu: artist_rows */
static const char *const artist_rows_keys[] = {
    "to-playlist",
    "biography",
    "mentions",
    "shuffled",
    "shuffled-2",
    "play-once",
    "progress",
    "in-files",
    NULL
};
_Static_assert(30 + 2 + 8 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context artist-rows line bound");
static unsigned char artist_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char artist_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_artist_rows = {
    artist_rows_keys, NULL,
    artist_rows_order, 0,
    "menu order context artist-rows",
    0, NULL, 0,
    artist_rows_applied, false
};

/* context_menu: folder_rows */
static const char *const folder_rows_keys[] = {
    "view",
    "to-playlist",
    "play-similar",
    "album-sound",
    "paste",
    "shuffled",
    "shuffled-2",
    "play-once",
    "to-shortcuts",
    "rename",
    "cut",
    "copy",
    "delete",
    "directory",
    "directory-2",
    "as-backdrop",
    "set-as",
    "select",
    NULL
};
_Static_assert(30 + 2 + 18 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context folder-rows line bound");
static unsigned char folder_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char folder_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_folder_rows = {
    folder_rows_keys, NULL,
    folder_rows_order, 0,
    "menu order context folder-rows",
    0, NULL, 0,
    folder_rows_applied, false
};

/* context_menu: audiobook_rows */
static const char *const audiobook_rows_keys[] = {
    "mark-as",
    "stats",
    "to-playlist",
    "play-once",
    "in-files",
    NULL
};
_Static_assert(33 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context audiobook-rows line bound");
static unsigned char audiobook_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char audiobook_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_audiobook_rows = {
    audiobook_rows_keys, NULL,
    audiobook_rows_order, 0,
    "menu order context audiobook-rows",
    0, NULL, 0,
    audiobook_rows_applied, false
};

/* context_menu: podcast_rows */
static const char *const podcast_rows_keys[] = {
    "mark-as",
    "finished",
    "finished-2",
    "episodes",
    "stats",
    "to-playlist",
    "play-once",
    "in-files",
    "episodes-2",
    NULL
};
_Static_assert(31 + 2 + 9 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context podcast-rows line bound");
static unsigned char podcast_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char podcast_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_podcast_rows = {
    podcast_rows_keys, NULL,
    podcast_rows_order, 0,
    "menu order context podcast-rows",
    0, NULL, 0,
    podcast_rows_applied, false
};

/* context_menu: book_rows */
static const char *const book_rows_keys[] = {
    "mark-as",
    "chapters",
    "stats",
    "in-files",
    "bookmarks",
    NULL
};
_Static_assert(28 + 2 + 5 * (13 - 1 + 2) <= MENU_ORDER_LINE_MAX,
               "menu order context book-rows line bound");
static unsigned char book_rows_order[MENU_ORDER_ROWS_MAX];
static unsigned char book_rows_applied[MENU_ORDER_ROWS_MAX];
struct menu_order menu_order_context_book_rows = {
    book_rows_keys, NULL,
    book_rows_order, 0,
    "menu order context book-rows",
    0, NULL, 0,
    book_rows_applied, false
};

/* Every descriptor, for the harness: it walks the real tables. */
const struct menu_order *const menu_order_tables_context[] = {
    &menu_order_context_wps_playlist_menu,
    &menu_order_context_queue_menu,
    &menu_order_context_browser_playlist_menu,
    &menu_order_context_cat_playlist_menu,
    &menu_order_context_book_cat_menu,
    &menu_order_context_set_as_dir_menu,
    &menu_order_context_more_menu,
    &menu_order_context_manage_menu,
    &menu_order_context_wps_more_menu,
    &menu_order_context_browser_context_menu,
    &menu_order_context_now_playing_rows,
    &menu_order_context_track_rows,
    &menu_order_context_album_rows,
    &menu_order_context_artist_rows,
    &menu_order_context_folder_rows,
    &menu_order_context_audiobook_rows,
    &menu_order_context_podcast_rows,
    &menu_order_context_book_rows,
};
const unsigned menu_order_tables_context_count =
    sizeof(menu_order_tables_context) / sizeof(menu_order_tables_context[0]);

_Static_assert(sizeof(menu_order_tables_context)
               / sizeof(menu_order_tables_context[0])
               <= MENU_ORDER_MAX_DESCRIPTORS,
               "more descriptors than the registry holds");
