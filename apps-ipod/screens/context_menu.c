/***************************************************************************
 * Original code from RockBox
 * was: apps/onplay.c
 * Copyright (C) 2002 Björn Stenberg
 * GNU General Public License (version 2+)
 *
 * The long-press context menu. Builds the item list appropriate to what
 * was selected (file, directory, playlist entry) and runs the chosen
 * operation.
 *
 * Menus here are built from static MENUITEM_* macro declarations rather than
 * assembled at runtime. Each macro declares a struct at file scope, and which
 * items actually appear is decided by each item's callback returning
 * ACTION_EXIT_MENUITEM to hide itself -- so reading this file means reading
 * the callbacks, not looking for list-building code.
 *
 * The caller sets the target through selected_file_set() before showing the
 * menu; the operations below then act on that stored path rather than taking
 * it as a parameter.
 *
 * Parts, in order:
 *   - the selected-file target, and the cut/copy/paste clipboard
 *   - Now Playing's own rows, and the sound-engine rows
 *   - playlist operations: play, play next, later and last, play once, add to
 *     a named or new playlist
 *   - playback and rating items with their visibility callbacks
 *   - file operations: cut, copy, paste, delete, rename, properties
 *   - Show in Files, and Go to Album and Go to Artist
 *   - Now Playing's rows for the playing file
 *   - the menu declarations, More and Manage among them, and the radio's
 *   - the hotkey action table, the picker built from it, and the config.cfg
 *     handlers for the two hotkey settings
 *   - the menu a screen shows for one of its own items, with that screen's
 *     rows in slots of its own
 *   - context_menu_show(), which runs the browser's, Now Playing's and the
 *     radio's
 ****************************************************************************/
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>

#include "debug.h"
#include "lcd.h"
#include "audio.h"
#include "widgets/menu.h"
#include "lang.h"
#include "playlist/playlist.h"
#include "button.h"
#include "kernel.h"
#include "widgets/keyboard.h"
#include "mp3data.h"
#include "metadata.h"
#include "database/sound_mix.h"
#include "database/sound_index.h"
#include "screens/playback/sound_props.h"
#include "screens/playback/track_info.h"
#include "widgets/text_box.h"
#include "screens/browse/browser.h"
#include "screens/covers/album_covers.h"
#include "powermgmt.h"
#include "settings/settings.h"
#include "settings/settings_list.h"
#include "widgets/rating_dialog.h"
#include "widgets/choice_card.h"
#include "playlist/viewer.h"
#include "speech/talk.h"
#include "context_menu.h"
#include "files/filetypes.h"
#include "viewers/image_viewer/image_viewer_pub.h"
#include "viewers/lyric_viewer/lyric_viewer.h"
#include "viewers/notes_viewer/notes_viewer.h"
#include "viewers/notes_viewer/notes_files.h"
#include "metadata/name_index.h"
#include "metadata/art_name.h"
#include "viewers/properties.h"
#include "viewers/playing_time.h"
#include "files/file_ops.h"
#include "input/action.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "system/bg_task.h"         /* tagcache_task: Update after a delete */
#include "screens/settings/exported_settings.h"
#include "screens/settings/sound_profiles.h"
#include "draw/icon_bitmaps.h"
#include "playlist/save_screen.h"
#include "playlist/catalog.h"
#include "screens/browse/browser_db.h"
#include "screens/browse/book_shelf.h"
#include "metadata/book_resume.h"
#include "metadata/book_marks.h"
#include "audio/spoken_speed.h"    /* spoken_speed_playing */
#include "widgets/option_select.h" /* option_screen, a hotkey's speed */
#include "audio/playback.h"        /* audio_pause_at_chapter_end */
#include "screens/browse/listen_progress.h"
#include "database/tagcache.h"
#include "database/db_spoken.h"
#include "database/db_featured.h"  /* DB_FEATURED_MAX_GUESTS */
#include "database/db_names.h"
#include "screens/browse/featured_artists.h"
#include "widgets/list.h"          /* simplelist */
#include "metadata/cuesheet.h"
#include "skin/statusbar_skinned.h"
#include "draw/viewport.h"
#include "pathfuncs.h"
#include "shortcuts.h"
#include "root_menu.h"
#include "speech/language.h"
#include "system/activity.h"
#include "system/strutil.h"
#include "system/app_util.h"
#include "system/format_time.h"
#include "system/shutdown.h"
#include "storage.h"
#include "string-extra.h"
#include "dir.h"
#include "playlist/stations.h"
#include "playlist/builder.h"
#include "playlist/builder_screen.h"
#ifdef HAVE_IDLE_SLEEP
#include "idle_sleep.h"
#endif

static int context_menu_result = ONPLAY_OK;

/* Whether whoever opened the menu can leave for the database browser, which
 * Go to Album and Go to Artist leave for */
static bool ctx_go_to;
/* The menu is the radio's, which context_menu_show_radio() opens */
static bool ctx_radio;

/* An action that finished in place, Save or Add to Playlist, closes the menu
 * as a row that leaves does: see row_finished() */
static bool ctx_done;

/* Rows hidden from each kind of menu: see ctx_menu_begin() */
static bool row_hidden(const struct menu_item_ex *row);
static void ctx_menu_begin(void);
static void ctx_menu_end(void);

static bool (*ctx_current_playlist_insert)(int position, bool queue, bool create_new);
static int (*ctx_add_to_playlist)(const char* playlist, bool new_playlist);

/* redefine MAKE_MENU so the MENU_EXITAFTERTHISMENU flag can be added easily */
#define MAKE_ONPLAYMENU( name, str, callback, icon, ... )               \
    static const struct menu_item_ex *name##_[]  = {__VA_ARGS__};       \
    static const struct menu_callback_with_desc name##__ = {callback,str,icon};\
    static const struct menu_item_ex name =                             \
        {MT_MENU|MENU_HAS_DESC|MENU_EXITAFTERTHISMENU|                  \
         MENU_ITEM_COUNT(sizeof( name##_)/sizeof(*name##_)),            \
            { (void*)name##_},{.callback_and_desc = & name##__}};

static struct selected_file
{
    char buf[MAX_PATH];
    const char *path;
    int attr;
    int context;
} selected_file;

static struct clipboard
{
    char path[MAX_PATH];    /* Clipped file's path, or the folder of several */
    unsigned int attr;      /* Clipped file's attributes */
    unsigned int flags;     /* Operation type flags */
    bool many;              /* the names are in CLIPBOARD_LIST */
} clipboard;

/* Each selection made, and the count when this menu opened: a context menu
 * opened from inside one of its rows, the playlist viewer's, replaces it */
static unsigned int ctx_selections, ctx_seen;

/* set selected file (doesn't touch buffer) */
static void selected_file_set(int context, const char *path, int attr)
{
    ctx_selections++;
    selected_file.path     = path;
    selected_file.attr     = attr;
    selected_file.context  = context;
}

/* Empty the clipboard */
static void clipboard_clear_selection(struct clipboard *clip)
{
    if (clip->many)
        remove(CLIPBOARD_LIST);
    clip->path[0] = '\0';
    clip->attr    = 0;
    clip->flags   = 0;
    clip->many    = false;
}

/* Store the selection in the clipboard */
static bool clipboard_clip(struct clipboard *clip, const char *path,
                           unsigned int attr, unsigned int flags)
{
    /* if it fits it clips */
    if (clip->many)
        remove(CLIPBOARD_LIST);
    clip->many = false;
    if (strmemccpy(clip->path, path, sizeof (clip->path)) != NULL)
    {
        clip->attr = attr;
        clip->flags = flags;
        return true;
    }
    else {
        clipboard_clear_selection(clip);
        return false;
    }
}

/* CONTEXT_WPS playlist options */
static bool shuffle_playlist(void)
{
    if (!yesno_pop_confirm(ID2P(LANG_SHUFFLE)))
        return false;
    playlist_sort(NULL, true);
    playlist_randomise(NULL, current_tick, true);
    playlist_set_modified(NULL, true);
    ctx_done = true;

    return false;
}

static bool save_playlist(void)
{
    /* save_playlist_screen should load the newly saved playlist and resume */
    ctx_done = save_playlist_screen(NULL) == 0;
    return false;
}

static int wps_view_cur_playlist(void)
{
    switch (playlist_viewer())
    {
        case PLAYLIST_VIEWER_GO_TO_LIBRARY:
            context_menu_result = ONPLAY_GO_TO_LIBRARY;
            break;
        case PLAYLIST_VIEWER_USB:
        case PLAYLIST_VIEWER_MAINMENU:
            context_menu_result = ONPLAY_MAINMENU;
            break;
        default:
            break;
    }
    return 0;
}

/* A track chosen from what was found plays, and Now Playing shows it */
static int search_playlist_run(void)
{
    switch (search_playlist())
    {
        case PLAYLIST_VIEWER_OK:
            context_menu_result = ONPLAY_START_PLAY;
            break;
        case PLAYLIST_VIEWER_USB:
            context_menu_result = ONPLAY_MAINMENU;
            break;
        default:
            break;
    }
    return 0;
}

static void playing_time(void)
{
    if (playing_time_screen())
        context_menu_result = ONPLAY_MAINMENU;
}

static void view_album_art(void)
{
    if (image_viewer(NULL) == GO_TO_ROOT)
        context_menu_result = ONPLAY_MAINMENU;
}

/* Returns its own result rather than a fixed one, so that leaving the lyrics
 * because USB was plugged in lands at the root and not back in the WPS. */
static int view_lyrics(void)
{
    if (lyric_viewer() == GO_TO_ROOT)
        return ONPLAY_MAINMENU;
    return ONPLAY_OK;
}

static int lyrics_run(void)
{
    if (lyric_viewer() == GO_TO_ROOT)
        context_menu_result = ONPLAY_MAINMENU;
    return 0;
}

MENUITEM_FUNCTION(lyrics_item, 0, ID2P(LANG_LYRICS),
                  lyrics_run, NULL, Icon_NOICON);

/* The playing track's bio and liner notes: the row is there only when it
 * has one, and is named for what it has. Found when the menu asks whether
 * to show the row, and remembered for its name, which is asked on every
 * draw. */
static int notes_have;

/* The screen's GO_TO_* as the menu's ONPLAY_* */
int context_menu_notes_result(int ret)
{
    if (ret == GO_TO_ROOT)
        return ONPLAY_MAINMENU;
    if (ret == GO_TO_DBBROWSER)             /* a person's albums */
        return ONPLAY_GO_TO_LIBRARY;
    if (ret == GO_TO_WPS)                   /* an album from Related */
        return ONPLAY_START_PLAY;
    return ONPLAY_OK;
}

/* A notes screen's GO_TO_* code passed on to the menu's caller, and the
 * menu row's 0 */
static int notes_go(int ret)
{
    ret = context_menu_notes_result(ret);
    if (ret != ONPLAY_OK)
        context_menu_result = ret;
    return 0;
}

static int notes_run(void)
{
    return notes_go(notes_viewer());
}

/* Now Playing's button action */
static int hotkey_notes(void)
{
    return context_menu_notes_result(notes_viewer());
}

int context_menu_notes_label(int have)
{
    return have & NOTES_ALBUM ? LANG_NOTES_LINER_NOTES
                              : LANG_NOTES_BIOGRAPHY;
}

static char *notes_name(int selected_item, void *data, char *buffer,
                        size_t buffer_len)
{
    (void)selected_item;
    (void)data;
    (void)buffer;
    (void)buffer_len;
    return (char *)str(context_menu_notes_label(notes_have));
}

static bool notes_label_hidden(int lang_id);

/* Every album has a page, written or made up: the row is there whenever a
 * track is */
static int notes_callback(int action, const struct menu_item_ex *this_item,
                          struct gui_synclist *this_list)
{
    struct mp3entry *id3 = audio_current_track();

    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM)
    {
        notes_have = global_settings.liner_notes && id3 && id3->path[0]
                     ? NOTES_ALBUM : 0;
        if (!notes_have
            || notes_label_hidden(context_menu_notes_label(notes_have)))
            return ACTION_EXIT_MENUITEM;
    }
    return action;
}

MENUITEM_FUNCTION_DYNTEXT(notes_item, 0, notes_run, notes_name, NULL, NULL,
                          notes_callback, Icon_NOICON);

/* An album row's notes, there for every album as Now Playing's row is. The
 * album is read from the row when the menu asks whether to show it, before
 * the screen claims the buffer a fresh page of the list would borrow. */
static struct notes_album notes_row_album;

static int album_notes_run(void)
{
    return notes_go(notes_album(&notes_row_album));
}

static int album_notes_callback(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list)
{
    struct browser_db_filters f;
    struct tagcache_search tcs;
    bool found = false;

    (void)this_item;
    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;
    if (!global_settings.liner_notes
        || selected_file.context != CONTEXT_ID3DB
        || browser_db_current_scope() != BROWSER_DB_SCOPE_ALBUM
        || !browser_db_current_filters(&f) || !tagcache_is_usable()
        || !tagcache_search(&tcs, tag_filename))
        return ACTION_EXIT_MENUITEM;
    if (browser_db_add_filters(&tcs, &f))
        found = notes_album_read(&tcs, &notes_row_album);
    tagcache_search_finish(&tcs);
    notes_have = found ? NOTES_ALBUM : 0;
    return notes_have
           && !notes_label_hidden(context_menu_notes_label(notes_have))
           ? action : ACTION_EXIT_MENUITEM;
}

MENUITEM_FUNCTION_DYNTEXT(album_notes_item, 0, album_notes_run,
                          notes_name, NULL, NULL, album_notes_callback,
                          Icon_NOICON);

/* An artist row's Biography, for an artist with a bio, and Mentions: the
 * person's list from the bios and notes -- their albums, where they are
 * named -- for an artist the notes name. */
/* The artist row's name: the browser hands it over as a path, "/Name" */
static const char *mentions_name(void)
{
    const char *name = selected_file.path;

    return name && name[0] == '/' ? name + 1 : name;
}

static int mentions_run(void)
{
    return notes_go(notes_person(mentions_name()));
}

static int biography_run(void)
{
    return notes_go(notes_bio(mentions_name()));
}

/* Visible on an artist list's row only */
static bool artist_row(void)
{
    const char *name = mentions_name();

    return selected_file.context == CONTEXT_ID3DB && name && name[0]
           && browser_db_is_artist_list(browser_get_context());
}

static int biography_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && !(artist_row() && notes_has_bio(mentions_name())))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(biography_item, 0, ID2P(LANG_NOTES_BIOGRAPHY), biography_run,
                  biography_callback, Icon_NOICON);

static int mentions_callback(int action, const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    const char *name = mentions_name();

    (void)this_item;
    (void)this_list;
    /* The same page as Biography's: one row or the other */
    if (action == ACTION_REQUEST_MENUITEM
        && !(artist_row() && !notes_has_bio(name)
             && name_index_named(art_name_hash(name),
                                 art_name_alt_hash(name))))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(mentions_item, 0, ID2P(LANG_NOTES_MENTIONS), mentions_run,
                  mentions_callback, Icon_NOICON);

MENUITEM_FUNCTION(wps_view_cur_playlist_item, 0, ID2P(LANG_VIEW_DYNAMIC_PLAYLIST),
                  wps_view_cur_playlist, NULL, Icon_NOICON);
MENUITEM_FUNCTION(search_playlist_item, 0, ID2P(LANG_SEARCH_IN_PLAYLIST),
                  search_playlist_run, NULL, Icon_NOICON);
MENUITEM_FUNCTION(playlist_save_item, 0, ID2P(LANG_SAVE_DYNAMIC_PLAYLIST),
                  save_playlist, NULL, Icon_NOICON);
MENUITEM_FUNCTION(reshuffle_item, 0, ID2P(LANG_SHUFFLE_PLAYLIST),
                  shuffle_playlist, NULL, Icon_NOICON);
MENUITEM_FUNCTION(playing_time_item, 0, ID2P(LANG_PLAYING_TIME),
                  playing_time, NULL, Icon_NOICON);

/* Shuffle and Repeat as the Playback settings have them, at the top of
 * Now Playing's menu where they are wanted most */
MENUITEM_SETTING(wps_shuffle_item, &global_settings.playlist_shuffle, NULL);
MENUITEM_SETTING(wps_repeat_item, &global_settings.repeat_mode, NULL);

/* Whether a mix could be built from what is selected. Deliberately stops
 * short of looking the track up: a database row carries no path, and reading
 * one spins the disk -- which this must not do, because it runs every time the
 * menu is drawn. */
static bool sound_album_selectable(void);

static bool mix_seed_available(void)
{
    struct mp3entry *id3;

    if (selected_file.context == CONTEXT_WPS)
    {
        id3 = audio_current_track();
        return id3 != NULL && id3->path[0] != '\0';
    }

    /* An album's mean is a goal like any other -- see sound_mix_from_album().
     * Read on the same terms the read-out reads it, artist rows included:
     * sound_album_selectable() says why they are not offered. */
    if (selected_file.attr & ATTR_DIRECTORY)
        return sound_album_selectable();

    if ((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return false;

    return selected_file.context == CONTEXT_ID3DB ||
           selected_file.path != NULL;
}

/* The track a mix is built around, copied into the caller's buffer. Copied
 * rather than pointed at: the mix creates a playlist, and the playing track's
 * id3 is the live entry rather than a copy of one. */
static const char *mix_seed_path(char *buf, size_t bufsize)
{
    struct mp3entry *id3;

    if (selected_file.context == CONTEXT_WPS)
    {
        id3 = audio_current_track();
        if (id3 == NULL || id3->path[0] == '\0')
            return NULL;

        strmemccpy(buf, id3->path, bufsize);
        return buf;
    }

    if ((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return NULL;

    /* A database row names an entry, not a file. The filename behind it is
     * read here rather than in the callback above, so the disk wakes only for
     * somebody who has actually chosen this. */
    if (selected_file.context == CONTEXT_ID3DB)
    {
        return browser_db_get_filename(browser_get_context(), buf,
                                       (int)bufsize) < 0 ? NULL : buf;
    }

    if (selected_file.path == NULL)
        return NULL;

    strmemccpy(buf, selected_file.path, bufsize);

    return buf;
}

static int sound_mix_report(int added);

/* Whether the selection is an album whose tracks can be read.
 *
 * In the database, album rows only. browser_db_subentries_do_action() reaches
 * a row's tracks by descending to them, and it enumerates the one level it
 * lands on -- which from an artist row is that artist's first album, reported
 * as though it were the artist. A genre row is wrong the same way. Both would
 * answer confidently about music they had not read. */
static bool sound_album_selectable(void)
{
    if (!(selected_file.attr & ATTR_DIRECTORY))
        return false;

    if (selected_file.context == CONTEXT_ID3DB)
        return browser_db_is_album_list(browser_get_context());

    return selected_file.path != NULL;
}

/* Every track of the selected album, handed to the read-out's accumulator.
 *
 * True carries the enumeration on. There is no failure this can have -- a
 * track the index holds nothing for is simply not counted, and one whose
 * name cannot be read arrives as NULL and is ignored -- and returning false
 * would abandon the rest of the album over one of them. */
static bool sound_album_add_cb(const char *file_name)
{
    sound_props_album_add(file_name);
    return true;
}

/* begin() and an add() per track, from whichever browser the selection came
 * from, leaving the run open for the finishing calls. */
static void sound_album_collect(void)
{
    if (selected_file.context == CONTEXT_ID3DB)
    {
        /* Static, as properties.c's are: this sits under Play Similar's own
         * frame, and browser_db_subentries_do_action() is deep enough below
         * it already. The buffer is the caller's because that function sits
         * underneath splash_progress() and the callback. */
        static struct tagcache_search tcs;
        static char buf[MAX_PATH];

        sound_props_album_begin();
        browser_db_subentries_do_action(&tcs, sound_album_add_cb,
                                        buf, sizeof (buf));
    }
    else
        sound_props_album_walk(selected_file.path);
}

/* Gather the album the selection names and hand back its mean. The walk is
 * the read-out's; this only takes the answer out rather than showing it. */
static bool sound_album_gather(struct sound_axes *mean, char *one, size_t len)
{
    sound_album_collect();

    return sound_props_album_result(mean, one, len);
}

static int sound_mix_run(void)
{
    char seed[MAX_PATH];
    int added;

    splash(0, ID2P(LANG_WAIT));

    if (selected_file.attr & ATTR_DIRECTORY)
    {
        struct sound_axes mean;

        if (!sound_album_gather(&mean, seed, sizeof (seed)))
        {
            splash(HZ * 2, ID2P(LANG_SOUND_ALBUM_NONE));
            return ONPLAY_OK;
        }

        added = sound_mix_from_album(&mean, seed,
                                     global_settings.mix_length);
        return sound_mix_report(added);
    }

    if (mix_seed_path(seed, sizeof (seed)) == NULL)
    {
        splash(HZ * 2, ID2P(LANG_SOUND_MIX_NO_TRACK));
        return ONPLAY_OK;
    }

    added = sound_mix_from_track(seed, global_settings.mix_length);

    return sound_mix_report(added);
}

/* What came of a build, said once for all three seeds.
 *
 * Each of these sends the reader somewhere different -- to the analysis
 * screen, to a wider library, or to nothing they can act on -- so they do not
 * collapse into one message. */
static int sound_mix_report(int added)
{
    if (added > 0)
    {
        context_menu_result = ONPLAY_START_PLAY;
        return ONPLAY_OK;
    }

    switch (added)
    {
        case SOUND_MIX_NO_INDEX:
            splash(HZ * 2, ID2P(LANG_SOUND_MIX_NO_INDEX));
            break;
        case SOUND_MIX_NO_RECORD:
            splash(HZ * 2, ID2P(LANG_SOUND_MIX_NO_RECORD));
            break;
        case SOUND_MIX_NO_DB:
            splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
            break;
        case SOUND_MIX_NO_PLAYLIST:
            splash(HZ * 2, ID2P(LANG_SOUND_MIX_FAILED));
            break;
        case SOUND_MIX_CANCELLED:
            break;
        default:
            splash(HZ, ID2P(LANG_SOUND_MIX_NONE));
            break;
    }

    return ONPLAY_OK;
}

/* A row of the Audiobooks browse, or a book in any other: the sound items,
 * which build music, are not offered for it, and Mark as is. */
static bool in_book_list(void)
{
    struct browser_context *c = browser_get_context();
    long album_seek, artist_seek;

    return selected_file.context == CONTEXT_ID3DB
           && (browser_db_is_spoken_list(c)
               || browser_db_get_book_album(c, c->selected_item, &album_seek,
                                            &artist_seek));
}

/* The menu is for a book, which is heard in order: the shuffled rows are left
 * out, and the rest sit under More behind the book's own rows */
static bool ctx_in_order;

/* Hidden rather than shown failing. The setting comes first: somebody who has
 * turned the engine off has said they do not want this, and an index left on
 * disk from before is not consent to keep offering it. */
static int sound_mix_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;

    if (action == ACTION_REQUEST_MENUITEM)
    {
        if (in_book_list() ||
            !global_settings.playlist_engine || !mix_seed_available() ||
            !tagcache_is_usable() || !sound_index_exists())
            return ACTION_EXIT_MENUITEM;
    }

    return action;
}

MENUITEM_FUNCTION(sound_mix_item, 0, ID2P(LANG_SOUND_MIX),
                  sound_mix_run, sound_mix_callback, Icon_Audio);

/* How long a wind-down runs, in minutes: 0 is Default, first. */
static const int winddown_minutes[] = { 0, 15, 30, 45, 60, 90, 120 };

static const char *winddown_choice_name(int selected_item, void *data,
                                        char *buffer, size_t buffer_len)
{
    (void)data;

    if (winddown_minutes[selected_item] == 0)
        return str(LANG_WINDDOWN_DEFAULT);
    return format_sleeptimer(buffer, buffer_len,
                             winddown_minutes[selected_item], NULL);
}

/* A wind-down is seeded, which is why it is here beside Play Similar and not
 * on the Playlists screen with the Moods and Journeys. Those pick both ends
 * for you and start from nothing; this one starts from the track chosen, so
 * it wants a track to have been chosen. */
static int winddown_run(void)
{
    char seed[MAX_PATH];
    struct simplelist_info info;
    long target_ms = 0;

    simplelist_info_init(&info, str(LANG_WINDDOWN),
                         ARRAYLEN(winddown_minutes), NULL);
    info.get_name = winddown_choice_name;
    if (simplelist_show_list(&info))
    {
        context_menu_result = ONPLAY_MAINMENU;
        return ONPLAY_MAINMENU;
    }
    if (info.selection < 0)
        return ONPLAY_OK;

    /* Default fills to the time left on a running sleep timer, which
     * Playlist Length does not cap: a wind-down that stops before the player
     * does has not wound anything down. With no timer it is Playlist Length's
     * count, since there is nothing counting down to fit. */
    if (winddown_minutes[info.selection] > 0)
        target_ms = winddown_minutes[info.selection] * 60 * 1000L;
    else if (get_sleep_timer() > 0)
        target_ms = get_sleep_timer() * 1000L;

    splash(0, ID2P(LANG_WAIT));

    if (mix_seed_path(seed, sizeof (seed)) == NULL)
    {
        splash(HZ * 2, ID2P(LANG_SOUND_MIX_NO_TRACK));
        return ONPLAY_OK;
    }

    return sound_mix_report(sound_mix_winddown(seed, global_settings.mix_length,
                                               target_ms));
}

/* Tracks only. An album's mean is a point rather than a track, and the near
 * end of a journey has to be a mood -- see sound_mix_winddown(). */
static int winddown_callback(int action,
                             const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;

    if (action == ACTION_REQUEST_MENUITEM)
    {
        if (in_book_list() ||
            !global_settings.playlist_engine || !sound_index_exists() ||
            !tagcache_is_usable() ||
            (selected_file.attr & ATTR_DIRECTORY) || !mix_seed_available())
            return ACTION_EXIT_MENUITEM;
    }

    return action;
}

MENUITEM_FUNCTION(winddown_item, 0, ID2P(LANG_WINDDOWN),
                  winddown_run, winddown_callback, Icon_Audio);

/* Sleep Timer from the now-playing screen: a length to start it with, Sleep
 * Timer Duration's own preselected, and Cancel first while one is running.
 * While spoken word plays, End of Chapter comes next: it pauses where the
 * chapter ends instead of counting minutes. Choosing either replaces the
 * other, and leaves the setting as it was. */
#define SLEEP_CHOICES_MAX 9     /* Cancel, End of Chapter, the lengths, and
                                   the setting's */
#define SLEEP_CHAPTER     (-1)

static int sleep_minutes[SLEEP_CHOICES_MAX];    /* 0 is Cancel */

static const char *sleep_choice_name(int selected_item, void *data,
                                     char *buffer, size_t buffer_len)
{
    (void)data;

    if (sleep_minutes[selected_item] == 0)
        return str(LANG_SLEEP_TIMER_CANCEL_CURRENT);
    if (sleep_minutes[selected_item] == SLEEP_CHAPTER)
        return str(LANG_SLEEP_END_OF_CHAPTER);
    return format_sleeptimer(buffer, buffer_len, sleep_minutes[selected_item],
                             NULL);
}

static int sleep_timer_run(void)
{
    static const int lengths[] = { 15, 30, 45, 60, 90, 120 };
    int preferred = global_settings.sleeptimer_duration;
    struct simplelist_info info;
    bool placed = false;
    int count = 0, choice = 0;

    if (get_sleep_timer() > 0 || audio_pausing_at_chapter_end())
        sleep_minutes[count++] = 0;
    if (spoken_speed_playing())
        sleep_minutes[count++] = SLEEP_CHAPTER;

    for (size_t i = 0; i < ARRAYLEN(lengths); i++)
    {
        if (!placed && preferred <= lengths[i])
        {
            choice = count;
            if (preferred < lengths[i])
                sleep_minutes[count++] = preferred;
            placed = true;
        }
        sleep_minutes[count++] = lengths[i];
    }
    if (!placed)
    {
        choice = count;
        sleep_minutes[count++] = preferred;
    }

    simplelist_info_init(&info, str(LANG_SLEEP_TIMER), count, NULL);
    info.get_name = sleep_choice_name;
    info.selection = choice;
    if (simplelist_show_list(&info))
        return ONPLAY_MAINMENU;

    if (info.selection >= 0)
    {
        int minutes = sleep_minutes[info.selection];

        audio_pause_at_chapter_end(minutes == SLEEP_CHAPTER);
        set_sleeptimer_duration(minutes == SLEEP_CHAPTER ? 0 : minutes);
        ctx_done = true;
    }
    return ONPLAY_OK;
}

/* "Sleep Timer", or with one running, the time it has left or End of
 * Chapter. */
static char *sleep_timer_name(int selected_item, void *data,
                              char *buffer, size_t buffer_len)
{
    int left = get_sleep_timer();
    char time[10];

    (void)selected_item;
    (void)data;

    if (audio_pausing_at_chapter_end())
    {
        snprintf(buffer, buffer_len, "%s (%s)", str(LANG_SLEEP_TIMER),
                 str(LANG_SLEEP_END_OF_CHAPTER));
        return buffer;
    }

    if (left <= 0)
        return (char *)str(LANG_SLEEP_TIMER);
    snprintf(buffer, buffer_len, "%s (%s)", str(LANG_SLEEP_TIMER),
             format_sleeptimer(time, sizeof(time), (left + 59) / 60, NULL));
    return buffer;
}

/* MENU_FUNC_CHECK_RETVAL, or MENU in the list stops at this row */
MENUITEM_FUNCTION_DYNTEXT(sleep_timer_item, MENU_FUNC_CHECK_RETVAL,
                          sleep_timer_run, sleep_timer_name, NULL, NULL, NULL,
                          Icon_NOICON);

/* The read-out over a set of tracks: a folder in the file browser, a row's
 * subentries in the database. The gathering is sound_album_gather()'s, which
 * Play Similar uses too; this one shows the answer rather than aiming at it. */
static int sound_album_run(void)
{
    splash(0, ID2P(LANG_WAIT));

    sound_album_collect();

    if (!sound_props_album_ready())
    {
        splash(HZ * 2, ID2P(LANG_SOUND_ALBUM_NONE));
        return ONPLAY_OK;
    }

    /* The read-out can be left for the root menu, and this menu goes with it
     * rather than redrawing underneath. */
    return sound_props_album_screen() ? ONPLAY_MAINMENU : ONPLAY_OK;
}

/* Trap: ATTR_DIRECTORY does not mean "a folder on disk". The database browser
 * sets it on every row that is not a track -- artist, album and genre alike
 * -- and under CONTEXT_ID3DB the path beside it is that
 * row's display name with a slash put in front, which opendir() cannot open.
 * So the two contexts are told apart and read their tracks differently,
 * rather than one path being made to serve both. */
static int sound_album_callback(int action,
                                const struct menu_item_ex *this_item,
                                struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;

    if (action == ACTION_REQUEST_MENUITEM)
    {
        if (in_book_list() ||
            !global_settings.playlist_engine || !sound_index_exists() ||
            !sound_album_selectable())
            return ACTION_EXIT_MENUITEM;
    }

    return action;
}

/* MENU_FUNC_CHECK_RETVAL, or do_menu() discards what the row returns and the
 * read-out being left for the root menu goes no further than this row. */
MENUITEM_FUNCTION(sound_album_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_SOUND_ALBUM),
                  sound_album_run, sound_album_callback, Icon_Audio);
/* In a list's menu too, while there is music playing or paused */
static int current_playlist_callback(int action,
                                     const struct menu_item_ex *this_item,
                                     struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && !(audio_status() & AUDIO_STATUS_PLAY))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MAKE_ONPLAYMENU( wps_playlist_menu, ID2P(LANG_CURRENT_PLAYLIST),
                 current_playlist_callback, Icon_Playlist,
                 &wps_view_cur_playlist_item, &playlist_save_item,
                 &search_playlist_item, &reshuffle_item, &playing_time_item
               );

/* argument for add_to_playlist (for use by menu callbacks) */
#define PL_NONE    0x00
#define PL_QUEUE   0x01
#define PL_REPLACE 0x02
/* starts its own selection at once, whatever Keep Current Track says */
#define PL_START_NEW 0x04
struct add_to_pl_param
{
    int8_t position;
    uint8_t flags;
};

static struct add_to_pl_param addtopl_insert           = {PLAYLIST_INSERT, PL_NONE};
static struct add_to_pl_param addtopl_insert_first     = {PLAYLIST_INSERT_FIRST, PL_NONE};
static struct add_to_pl_param addtopl_insert_last      = {PLAYLIST_INSERT_LAST, PL_NONE};
static struct add_to_pl_param addtopl_insert_shuf      = {PLAYLIST_INSERT_SHUFFLED, PL_NONE};
static struct add_to_pl_param addtopl_insert_last_shuf = {PLAYLIST_INSERT_LAST_SHUFFLED, PL_NONE};

static struct add_to_pl_param addtopl_queue            = {PLAYLIST_INSERT, PL_QUEUE};
static struct add_to_pl_param addtopl_queue_first      = {PLAYLIST_INSERT_FIRST, PL_QUEUE};
static struct add_to_pl_param addtopl_queue_last       = {PLAYLIST_INSERT_LAST, PL_QUEUE};

static struct add_to_pl_param addtopl_replace          = {PLAYLIST_INSERT, PL_REPLACE};
static struct add_to_pl_param addtopl_replace_shuffled = {PLAYLIST_INSERT_LAST_SHUFFLED, PL_REPLACE};
static struct add_to_pl_param addtopl_shuffle_songs =
    {PLAYLIST_INSERT_LAST_SHUFFLED, PL_REPLACE | PL_START_NEW};

static void op_playlist_insert_selected(int position, bool queue)
{
    if (selected_file.context == CONTEXT_STD && ctx_current_playlist_insert != NULL)
    {
        ctx_current_playlist_insert(position, queue, false);
        return;
    }
    else if (selected_file.context == CONTEXT_ID3DB)
    {
        browser_db_current_playlist_insert(position, queue);
        return;
    }
    if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO)
        playlist_insert_track(NULL, selected_file.path, position, queue, true);
    else if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_M3U)
        playlist_insert_playlist(NULL, selected_file.path, position, queue);
    else if (selected_file.attr & ATTR_DIRECTORY)
    {
        bool recurse = (global_settings.recursive_dir_insert == RECURSE_ON);
        if (global_settings.recursive_dir_insert == RECURSE_ASK)
        {

            const char *lines[] = {
                ID2P(LANG_RECURSE_DIRECTORY_QUESTION),
                selected_file.path
            };
            const struct text_message message={lines, 2};
            /* Ask if user wants to recurse directory */
            recurse = (gui_syncyesno_run(&message, NULL, NULL)==YESNO_YES);
        }

        playlist_insert_directory(NULL, selected_file.path, position, queue,
                                  recurse == RECURSE_ON, NULL);
    }
}

/* CONTEXT_[TREE|ID3DB|STD] playlist options */
static int add_to_playlist(void* arg)
{
    struct add_to_pl_param* param = arg;
    int position = param->position;
    bool new_playlist = (param->flags & PL_REPLACE) == PL_REPLACE;
    bool queue = (param->flags & PL_QUEUE) == PL_QUEUE;

    /* warn if replacing the playlist */
    if (new_playlist && !warn_on_pl_erase())
        return 1;

    splash(0, ID2P(LANG_WAIT));

    if (new_playlist && !(param->flags & PL_START_NEW)
        && global_settings.keep_current_track_on_replace_playlist)
    {
        if (audio_status() & AUDIO_STATUS_PLAY)
        {
            playlist_remove_all_tracks(NULL);
            new_playlist = false;
        }
    }

    if (new_playlist)
        playlist_create(NULL, NULL);

    /* always set seed before inserting shuffled */
    if (position == PLAYLIST_INSERT_SHUFFLED ||
        position == PLAYLIST_INSERT_LAST_SHUFFLED)
    {
        srand(current_tick);
        if (position == PLAYLIST_INSERT_LAST_SHUFFLED)
            playlist_set_last_shuffled_start();
    }

    op_playlist_insert_selected(position, queue);

    /* With the playing track kept, what was put in around it is the music
     * now, not a queue: the next Add to Queue goes straight after that track. */
    if ((param->flags & PL_REPLACE) == PL_REPLACE && !new_playlist)
        playlist_forget_inserts();

    /* Replacing the playlist re-decides the artwork under the "auto" WPS art
     * source; queueing onto the one already playing deliberately does not.
     * Set unconditionally on a replace rather than only for a database browse:
     * the keep-current-track path above skips playlist_create(), so nothing
     * else clears what a previous artist browse left behind. */
    if ((param->flags & PL_REPLACE) == PL_REPLACE)
        playlist_set_from_artist(selected_file.context == CONTEXT_ID3DB &&
                                 browser_db_current_under_artist_level());

    if (new_playlist && (playlist_amount() > 0))
    {
        /* nothing is currently playing so begin playing what we just
           inserted; a book plays in order whatever Shuffle says */
        if (global_settings.playlist_shuffle && !ctx_in_order)
            playlist_shuffle(0, -1);
        playlist_start(0, 0, 0);
        context_menu_result = ONPLAY_START_PLAY;
    }

    playlist_set_modified(NULL, true);
    ctx_done = true;
    return 0;
}

static bool view_playlist(void)
{
    enum playlist_viewer_result result;

    result = playlist_viewer_ex(selected_file.path, NULL);

    if (result == PLAYLIST_VIEWER_OK &&
        context_menu_result == ONPLAY_OK)
        /* playlist was started from viewer */
        context_menu_result = ONPLAY_START_PLAY;
    else if (result == PLAYLIST_VIEWER_USB
             || result == PLAYLIST_VIEWER_MAINMENU)
        context_menu_result = ONPLAY_MAINMENU;

    return result;
}

static int treeplaylist_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list);

/* These rows are actions, so they take the generic function-call icon rather
 * than naming one: Icon_Playlist on all of them filled whole menus with a
 * single glyph that distinguished nothing. The Play Once rows are the one
 * exception -- Icon_Queued is what the playlist viewer already draws on a
 * queued track, so it says something the row text does not have to. */
/* insert items */
MENUITEM_FUNCTION_W_PARAM(i_pl_item, 0, ID2P(LANG_ADD),
                  add_to_playlist, &addtopl_insert,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(i_first_pl_item, 0, ID2P(LANG_PLAY_NEXT),
                  add_to_playlist, &addtopl_insert_first,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(i_last_pl_item, 0, ID2P(LANG_PLAY_LAST),
                  add_to_playlist, &addtopl_insert_last,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(i_shuf_pl_item, 0, ID2P(LANG_ADD_SHUFFLED),
                  add_to_playlist, &addtopl_insert_shuf,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(i_last_shuf_pl_item, 0, ID2P(LANG_PLAY_LAST_SHUFFLED),
                  add_to_playlist, &addtopl_insert_last_shuf,
                  treeplaylist_callback, Icon_NOICON);
/* queue items */
MENUITEM_FUNCTION_W_PARAM(q_pl_item, 0, ID2P(LANG_QUEUE),
                  add_to_playlist, &addtopl_queue,
                  treeplaylist_callback, Icon_Queued);
MENUITEM_FUNCTION_W_PARAM(q_first_pl_item, 0, ID2P(LANG_QUEUE_FIRST),
                  add_to_playlist, &addtopl_queue_first,
                  treeplaylist_callback, Icon_Queued);
MENUITEM_FUNCTION_W_PARAM(q_last_pl_item, 0, ID2P(LANG_QUEUE_LAST),
                  add_to_playlist, &addtopl_queue_last,
                  treeplaylist_callback, Icon_Queued);

/* Play Once submenu */
MAKE_ONPLAYMENU(queue_menu, ID2P(LANG_QUEUE_MENU),
                treeplaylist_callback, Icon_Playlist,
                &q_first_pl_item,
                &q_pl_item,
                &q_last_pl_item);

/* replace playlist */
MENUITEM_FUNCTION_W_PARAM(replace_pl_item, 0, ID2P(LANG_PLAY),
                  add_to_playlist, &addtopl_replace,
                  treeplaylist_callback, Icon_NOICON);

MENUITEM_FUNCTION_W_PARAM(replace_shuf_pl_item, 0, ID2P(LANG_SHUFFLE),
                  add_to_playlist, &addtopl_replace_shuffled,
                  treeplaylist_callback, Icon_NOICON);

/* The same two while something is playing, where they are rarer: shown in
 * More rather than above the rows that add to the queue */
MENUITEM_FUNCTION_W_PARAM(replace_more_pl_item, 0, ID2P(LANG_PLAY),
                  add_to_playlist, &addtopl_replace,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(replace_shuf_more_pl_item, 0, ID2P(LANG_SHUFFLE),
                  add_to_playlist, &addtopl_replace_shuffled,
                  treeplaylist_callback, Icon_NOICON);

/* A book's queue rows, which sit under More: a book is mostly resumed, and
 * rarely queued or added to anything */
MENUITEM_FUNCTION_W_PARAM(bk_play_item, 0, ID2P(LANG_PLAY),
                  add_to_playlist, &addtopl_replace,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(bk_first_item, 0, ID2P(LANG_PLAY_NEXT),
                  add_to_playlist, &addtopl_insert_first,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(bk_later_item, 0, ID2P(LANG_ADD),
                  add_to_playlist, &addtopl_insert,
                  treeplaylist_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(bk_last_item, 0, ID2P(LANG_PLAY_LAST),
                  add_to_playlist, &addtopl_insert_last,
                  treeplaylist_callback, Icon_NOICON);

static bool is_book_row(const struct menu_item_ex *item)
{
    return item == &bk_play_item || item == &bk_first_item ||
           item == &bk_later_item || item == &bk_last_item;
}

/* Every way of playing the selection, for a screen that offers them as one
 * row of its own (the playlist viewer, the book shelf, a shortcut). The
 * browser's own menu has these rows at its top level instead. */
MAKE_ONPLAYMENU(browser_playlist_menu, ID2P(LANG_PLAYING_NEXT),
                treeplaylist_callback, Icon_Playlist,
                &replace_pl_item,
                &replace_shuf_pl_item,
                &i_pl_item,
                &i_first_pl_item,
                &i_last_pl_item,
                &i_shuf_pl_item,
                &i_last_shuf_pl_item,
                &queue_menu,
                &replace_more_pl_item,
                &replace_shuf_more_pl_item
               );

static bool sel_is_playable(void)
{
    int attr = selected_file.attr & FILE_ATTR_MASK;

    return attr == FILE_ATTR_AUDIO || attr == FILE_ATTR_M3U ||
           (selected_file.attr & ATTR_DIRECTORY);
}

/* A folder, an album or a playlist: something with tracks to shuffle */
static bool sel_is_container(void)
{
    return (selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_M3U ||
           (selected_file.attr & ATTR_DIRECTORY);
}

/* Stopped, the rows on offer start something; playing, they add to it, and
 * the ones that start something move to More. Paused counts as playing. */
static int treeplaylist_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_list;
    bool playing = audio_status() & AUDIO_STATUS_PLAY;

    if (action != ACTION_REQUEST_MENUITEM)
        return action;

    if (!sel_is_playable())
        return ACTION_EXIT_MENUITEM;

    if (this_item == &browser_playlist_menu)
        return action;

    if (this_item == &queue_menu)
        return playing ? action : ACTION_EXIT_MENUITEM;

    /* A book has its own copies of the top rows, under More */
    if (is_book_row(this_item) != ctx_in_order &&
        (is_book_row(this_item) || this_item == &replace_pl_item ||
         this_item == &replace_shuf_pl_item || this_item == &i_first_pl_item ||
         this_item == &i_pl_item || this_item == &i_last_pl_item))
        return ACTION_EXIT_MENUITEM;

    struct add_to_pl_param *param = this_item->function_param->param;

    if ((param->flags & PL_REPLACE) == PL_REPLACE)
    {
        if (playing != (this_item == &replace_more_pl_item ||
                        this_item == &replace_shuf_more_pl_item))
            return ACTION_EXIT_MENUITEM;
        if (param->position == PLAYLIST_INSERT_LAST_SHUFFLED)
            return (sel_is_container() && !ctx_in_order)
                   ? action : ACTION_EXIT_MENUITEM;
        /* OK already plays a track in the browser */
        if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO &&
            selected_file.context != CONTEXT_STD)
            return ACTION_EXIT_MENUITEM;
        return action;
    }

    if (!playing)
        return ACTION_EXIT_MENUITEM;

    if (param->position == PLAYLIST_INSERT_SHUFFLED ||
        param->position == PLAYLIST_INSERT_LAST_SHUFFLED)
    {
        if (ctx_in_order || !global_settings.show_shuffled_adding_options ||
            !sel_is_container())
            return ACTION_EXIT_MENUITEM;
    }

    return action;
}

/* These two open a context submenu of their own, so they report as one whatever
 * called them. context_menu_show() pushes for the menu it opens directly, but
 * these are reached from a row of that menu -- or straight from the playlist
 * viewer, which has already restored its own activity by then. Left unpushed,
 * the menu runs as whatever screen is underneath and a theme switching on %cs
 * dresses it as that screen's rows. Popped conditionally, like the other sites:
 * an item may have exited elsewhere and popped it already. */
int context_menu_show_playlist(const char* path, int attr, void (*playlist_insert_cb),
                               bool in_order)
{
    context_menu_result = ONPLAY_OK;
    ctx_current_playlist_insert = playlist_insert_cb;
    selected_file_set(CONTEXT_STD, path, attr);
    ctx_in_order = in_order;
    ctx_go_to = false;
    push_current_activity(ACTIVITY_CONTEXTMENU);
    ctx_menu_begin();
    if (do_menu(&browser_playlist_menu, NULL, NULL, false)
        == MENU_ATTACHED_USB)
        context_menu_result = ONPLAY_MAINMENU;
    ctx_menu_end();
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();
    return context_menu_result;
}

/* playlist catalog options */
static bool cat_add_to_a_playlist(void)
{
    ctx_done = catalog_add_to_a_playlist(selected_file.path, selected_file.attr,
                                         false, NULL, ctx_add_to_playlist);
    return ctx_done;
}

static bool cat_add_to_a_new_playlist(void)
{
    ctx_done = catalog_add_to_a_playlist(selected_file.path, selected_file.attr,
                                         true, NULL, ctx_add_to_playlist);
    return ctx_done;
}

static int cat_playlist_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list);

MENUITEM_FUNCTION(cat_add_to_list, 0, ID2P(LANG_ADD_TO_EXISTING_PL),
                  cat_add_to_a_playlist, NULL, Icon_NOICON);
MENUITEM_FUNCTION(cat_add_to_new, 0, ID2P(LANG_CATALOG_ADD_TO_NEW),
                  cat_add_to_a_new_playlist, NULL, Icon_NOICON);
MAKE_ONPLAYMENU(cat_playlist_menu, ID2P(LANG_ADD_TO_PL),
                cat_playlist_callback, Icon_Playlist,
                &cat_add_to_list, &cat_add_to_new);
/* A book's, under More */
MAKE_ONPLAYMENU(book_cat_menu, ID2P(LANG_ADD_TO_PL),
                cat_playlist_callback, Icon_Playlist,
                &cat_add_to_list, &cat_add_to_new);

static int cat_playlist_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    (void)this_list;
    if (!selected_file.path ||
        (((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO) &&
         ((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_M3U) &&
         ((selected_file.attr & ATTR_DIRECTORY) == 0)))
    {
        return ACTION_EXIT_MENUITEM;
    }

    if (action == ACTION_REQUEST_MENUITEM)
    {
        if ((this_item == &book_cat_menu) != ctx_in_order)
            return ACTION_EXIT_MENUITEM;
        if ((audio_status() & AUDIO_STATUS_PLAY)
           || selected_file.context != CONTEXT_WPS)
        {
            return action;
        }
        return ACTION_EXIT_MENUITEM;
    }
    return action;
}

static void splash_cancelled(void)
{
    clear_screen_buffer(true);
    splash(HZ, ID2P(LANG_CANCEL));
}

static void splash_failed(int lang_what, int err)
{
    cond_talk_ids_fq(lang_what, LANG_FAILED);
    clear_screen_buffer(true);
    splashf(HZ*2, "%s %s (%d)", str(lang_what), str(LANG_FAILED), err);
}

static bool clipboard_cut(void)
{
    ctx_done = clipboard_clip(&clipboard, selected_file.path,
                              selected_file.attr, PASTE_CUT);
    return ctx_done;
}

static bool clipboard_copy(void)
{
    ctx_done = clipboard_clip(&clipboard, selected_file.path,
                              selected_file.attr, PASTE_COPY);
    return ctx_done;
}

void context_menu_clip_many(const char *dir, bool copy)
{
    clipboard.many = false;     /* the list on disk is this one's already */
    clipboard_clip(&clipboard, dir, ATTR_DIRECTORY,
                   copy ? PASTE_COPY : PASTE_CUT);
    clipboard.many = true;
}

/* Several items: each name in CLIPBOARD_LIST pasted as one item is. A cancel
 * keeps the names not yet done, so Paste again carries on from there. */
static int clipboard_paste_many(void)
{
    /* UI thread only, and off its stack */
    static char dst[MAX_PATH], src[MAX_PATH], name[MAX_PATH];
    int fd = open(CLIPBOARD_LIST, O_RDONLY);
    int done = 0;           /* lines ahead of the one a cancel stopped at */
    bool stopped = false;

    strmemccpy(dst, getcwd(NULL, 0), sizeof(dst));
    if (fd < 0)
    {
        clipboard_clear_selection(&clipboard);
        return 1;
    }
    while (read_line(fd, name, sizeof(name)) > 0)
    {
        if (name[0])
        {
            int rc;

            path_append(src, clipboard.path, name, sizeof(src));
            rc = copy_move_fileobject(src, dst, clipboard.flags);
            if (rc == FORC_CANCELLED)
            {
                stopped = true;
                break;
            }
            if (rc < FORC_SUCCESS)
                splashf(HZ, "%s: %s", str(LANG_FAILED), name);
        }
        done++;
    }
    close(fd);
    context_menu_result = ONPLAY_RELOAD_DIR;

    if (!stopped)
        clipboard_clear_selection(&clipboard);
    else
    {
        /* The list is opened again for the names left: a cancel can be a
         * USB session, which closes every file open before it. */
        int rest = -1, i = 0;

        splash_cancelled();
        fd = open(CLIPBOARD_LIST, O_RDONLY);
        if (fd >= 0)
            rest = open(CLIPBOARD_LIST ".tmp",
                        O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (rest >= 0)
        {
            /* A short write keeps the whole list rather than part of it */
            bool ok = true;

            while (ok && read_line(fd, name, sizeof(name)) > 0)
                if (i++ >= done && name[0]
                    && fdprintf(rest, "%s\n", name) != (int)strlen(name) + 1)
                    ok = false;
            if (close(rest) < 0)
                ok = false;
            if (ok)
            {
                remove(CLIPBOARD_LIST);
                rename(CLIPBOARD_LIST ".tmp", CLIPBOARD_LIST);
            }
            else
                remove(CLIPBOARD_LIST ".tmp");
        }
        if (fd >= 0)
            close(fd);
    }
    return 1;
}

/* Paste the clipboard to the current directory */
static int clipboard_paste(void)
{
    if (!clipboard.path[0])
        return 1;
    if (clipboard.many)
        return clipboard_paste_many();

    int rc = copy_move_fileobject(clipboard.path, getcwd(NULL, 0), clipboard.flags);

    switch (rc)
    {
    case FORC_CANCELLED:
        splash_cancelled();
        /* Fallthrough */
    case FORC_SUCCESS:
        context_menu_result = ONPLAY_RELOAD_DIR;
        /* Fallthrough */
    case FORC_NOOP:
        clipboard_clear_selection(&clipboard);
        /* Fallthrough */
    case FORC_NOOVERWRT:
        break;
    default:
        if (rc < FORC_SUCCESS) {
            splash_failed(LANG_PASTE, rc);
            context_menu_result = ONPLAY_RELOAD_DIR;
        }
    }

    return 1;
}

static long selected_track_idx(void);

/* An entry number is only good for the generation it was read in: a Rebuild
 * finishing while the picker is up renumbers the tracks, and the rating would
 * land on someone else's. The picker is false only on Cancel: an album's
 * rating overwrites every track, so Cancel has to be told apart from keeping
 * the rating it opened on. */
static int set_rating(bool album)
{
    long idx = album ? -1 : selected_track_idx();
    int rating = album ? 0 : browser_db_get_rating(idx);
    uint32_t generation = tagcache_generation();

    if (!rating_dialog(str(album ? LANG_MENU_SET_ALBUM_RATING
                                 : LANG_MENU_SET_RATING), &rating))
        return 0;

    if (!tagcache_is_usable() || tagcache_generation() != generation)
        splash(HZ*2, ID2P(LANG_TAGCACHE_BUSY));
    else if (!album)
        browser_db_set_rating(idx, rating);
    else if (browser_db_subentries_set_rating(rating) < 0)
        splash(HZ*2, ID2P(LANG_FAILED));

    /* A User Rating list shows the number it was sorted by. */
    if (selected_file.context == CONTEXT_ID3DB)
        context_menu_result = ONPLAY_RELOAD_DIR;
    return 0;
}

static int set_track_rating(void)
{
    return set_rating(false);
}

static int set_album_rating(void)
{
    return set_rating(true);
}

/* A track's rating from anywhere the database knows the track. An album's
 * from album rows only, as for Album Sound: from an artist or genre row the
 * tracks reached are that row's first album's -- see sound_album_selectable(). */
static int rating_callback(int action,
                           const struct menu_item_ex *this_item,
                           struct gui_synclist *this_list);
MENUITEM_FUNCTION(rating_item, 0, ID2P(LANG_MENU_SET_RATING),
                  set_track_rating, rating_callback, Icon_Questionmark);
MENUITEM_FUNCTION(album_rating_item, 0, ID2P(LANG_MENU_SET_ALBUM_RATING),
                  set_album_rating, rating_callback, Icon_Questionmark);

static int rating_callback(int action,
                           const struct menu_item_ex *this_item,
                           struct gui_synclist *this_list)
{
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM)
    {
        if (!tagcache_is_usable() || ctx_in_order)
            return ACTION_EXIT_MENUITEM;
        if (this_item == &rating_item)
            return selected_track_idx() >= 0 ? action : ACTION_EXIT_MENUITEM;
        return selected_file.context == CONTEXT_ID3DB &&
               browser_db_current_scope() == BROWSER_DB_SCOPE_ALBUM
               ? action : ACTION_EXIT_MENUITEM;
    }
    return action;
}

static bool view_cue(void)
{
    struct mp3entry* id3 = audio_current_track();
    if (id3 && id3->cuesheet)
    {
        /* True is passed on as the menu's result by the chapter row alone,
           which carries MENU_FUNC_CHECK_RETVAL; the cuesheet row does not. */
        enum cue_browse_result res = browse_cuesheet(id3->cuesheet);

        if (res == CUE_BROWSE_USB)
            context_menu_result = ONPLAY_MAINMENU;
        ctx_done = res != CUE_BROWSE_NONE;
        return ctx_done;
    }
    return false;
}
static int view_cue_item_callback(int action,
                                  const struct menu_item_ex *this_item,
                                  struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    struct mp3entry* id3 = audio_current_track();
    if (action == ACTION_REQUEST_MENUITEM)
    {
        if (!selected_file.path || !id3 || !id3->cuesheet
            || id3->cuesheet->chapters)
            return ACTION_EXIT_MENUITEM;
    }
    return action;
}
MENUITEM_FUNCTION(view_cue_item, 0, ID2P(LANG_BROWSE_CUESHEET),
                  view_cue, view_cue_item_callback, Icon_NOICON);

/* The same screen under the name it earns when the entries came from the
   file's own chapter marks. The two rows are mutually exclusive. */
static int view_chapters_item_callback(int action,
                                       const struct menu_item_ex *this_item,
                                       struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    struct mp3entry* id3 = audio_current_track();
    if (action == ACTION_REQUEST_MENUITEM)
    {
        if (!selected_file.path || !id3 || !id3->cuesheet
            || !id3->cuesheet->chapters)
            return ACTION_EXIT_MENUITEM;
    }
    return action;
}
MENUITEM_FUNCTION(view_chapters_item, MENU_FUNC_CHECK_RETVAL,
                  ID2P(LANG_BROWSE_CHAPTERS),
                  view_cue, view_chapters_item_callback, Icon_NOICON);


static int browse_id3_wrapper(void)
{
    if (browse_id3(audio_current_track(),
            playlist_get_display_index(),
            playlist_amount(), NULL, 1, view_text))
        return GO_TO_ROOT;
    return GO_TO_PREVIOUS;
}

static int clipboard_delete_selected_fileobject(void)
{
    int rc = delete_fileobject(selected_file.path);
    if (rc < FORC_SUCCESS) {
        splash_failed(LANG_DELETE, rc);
    } else if (rc == FORC_CANCELLED) {
        splash_cancelled();
    }
    if (rc != FORC_NOOP) {
        /* Could have failed after some but not all needed changes; reload */
        context_menu_result = ONPLAY_RELOAD_DIR;
    }
    return 1;
}

static void show_result(int rc, int lang_what)
{
    if (rc < FORC_SUCCESS) {
        splash_failed(lang_what, rc);
    } else if (rc == FORC_CANCELLED) {
        /* splash_cancelled(); dialog_input() splashes it */
    } else if (rc == FORC_SUCCESS) {
        context_menu_result = ONPLAY_RELOAD_DIR;
    }
}

static int clipboard_create_dir(void)
{
    int rc = create_dir();

    show_result(rc, LANG_CREATE_DIR);

    return 1;
}

static int clipboard_rename_selected_file(void)
{
    int rc = rename_file(selected_file.path);

    show_result(rc, LANG_RENAME);

    return 1;
}

/* CONTEXT_[TREE|ID3DB] items */
static int clipboard_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list);

MENUITEM_FUNCTION(rename_file_item, 0, ID2P(LANG_RENAME),
                  clipboard_rename_selected_file, clipboard_callback, Icon_NOICON);
MENUITEM_FUNCTION(clipboard_cut_item, 0, ID2P(LANG_CUT),
                  clipboard_cut, clipboard_callback, Icon_NOICON);
MENUITEM_FUNCTION(clipboard_copy_item, 0, ID2P(LANG_COPY),
                  clipboard_copy, clipboard_callback, Icon_NOICON);
MENUITEM_FUNCTION(clipboard_paste_item, 0, ID2P(LANG_PASTE),
                  clipboard_paste, clipboard_callback, Icon_NOICON);
MENUITEM_FUNCTION(delete_file_item, 0, ID2P(LANG_DELETE),
                  clipboard_delete_selected_fileobject, clipboard_callback, Icon_NOICON);
MENUITEM_FUNCTION(delete_dir_item, 0, ID2P(LANG_DELETE_DIR),
                 clipboard_delete_selected_fileobject, clipboard_callback, Icon_NOICON);
MENUITEM_FUNCTION(create_dir_item, 0, ID2P(LANG_CREATE_DIR),
                  clipboard_create_dir, clipboard_callback, Icon_NOICON);

/* Spoken Word Speed, offered only while spoken word plays: music is not
 * affected by it */
static int wps_speed_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !spoken_speed_playing())
        return ACTION_EXIT_MENUITEM;
    return action;
}
MENUITEM_SETTING(wps_speed_item, &global_settings.spoken_speed,
                 wps_speed_callback);

static bool prepare_database_sel(void *param);

/* Leave for the file browser, opened on the selected file. From the database
   the selection is resolved to a real path first; a table resolves to its
   first entry. */
static int reveal(void)
{
    if (!prepare_database_sel(NULL))
        return 0;

    if (!file_exists(selected_file.path))
    {
        splash(HZ*2, ID2P(LANG_FILE_NOT_FOUND));
        return 0;
    }

    browser_reveal_on_next_load(selected_file.path);
    context_menu_result = ONPLAY_REVEAL_FILE;
    return 0;
}

MENUITEM_FUNCTION(reveal_item, 0, ID2P(LANG_SHOW_IN_FILES),
                  reveal, clipboard_callback, Icon_file_view_menu);

/* The selected track's database entry, or -1. From RAM alone, since the
 * menu asks each time it is drawn and must not wake the disk for it. */
static long selected_track_idx(void)
{
    struct mp3entry *id3;
    long idx;

    if (selected_file.context == CONTEXT_WPS)
    {
        id3 = audio_current_track();
        idx = browser_db_track_idx(id3);
        if (idx < 0 && id3 != NULL)
            idx = tagcache_find_path(id3->path);
        return idx;
    }

    if ((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return -1;
    if (selected_file.context == CONTEXT_ID3DB)
        return browser_db_selected_track_idx();
    return selected_file.path ? tagcache_find_path(selected_file.path) : -1;
}

/* The album row of the selected track, from the RAM copy's album table */
static bool selected_track_album(struct tagcache_album *album)
{
    int row = tagcache_album_of(selected_track_idx());

    return row >= 0 && tagcache_album_get(row, album);
}

static int go_to_callback(int action,
                          const struct menu_item_ex *this_item,
                          struct gui_synclist *this_list);

static int leave(long go_to);

/* The Music row Go to Album Via names, by its first tag */
static const int album_via_tag[] = {
    [ALBUM_VIA_ALBUM]       = tag_album,
    [ALBUM_VIA_ALBUMARTIST] = tag_albumartist,
    [ALBUM_VIA_ARTIST]      = tag_virt_canonicalartist,
    [ALBUM_VIA_GENRE]       = tag_genre,
};

/* Both leave for the database browser, opened on the album or the album
 * artist, as a cover chosen in Album Covers does. From Now Playing, Go to
 * Album Via can open the album under a Music list instead, for Left to climb
 * it. */
static int go_to_album(void)
{
    struct tagcache_album album;
    char name[MAX_PATH];
    int via = global_settings.go_to_album_via;

    if (!selected_track_album(&album))
        return 0;
    if (!tagcache_seek_string(tag_album, album.album_seek, name, sizeof(name)))
        name[0] = '\0';

    if (selected_file.context == CONTEXT_WPS && via != ALBUM_VIA_DIRECT
        && via < (int)ARRAYLEN(album_via_tag))
    {
        browser_db_walk_to_album_on_next_load(album_via_tag[via],
                                              selected_track_idx(),
                                              album.album_seek,
                                              album.artist_seek, name);
        context_menu_result = leave(GO_TO_DBBROWSER);
        return 0;
    }
    browser_db_enter_artist_album_tracks_on_next_load(album.album_seek,
                                                      album.artist_seek, name);
    browser_db_select_playing_on_next_album_load();
    context_menu_result = ONPLAY_GO_TO_LIBRARY;
    return 0;
}

/* Go to Artist's rows: the album artist, or the artists of a split one
 * (db_names.h), then the guests the track credits (db_featured.h) */
static int split_parts[DB_FEATURED_MAX_GUESTS];
static int picker_artists;
static char solo_name[MAX_PATH];
static int guest_rows[DB_FEATURED_MAX_GUESTS];

/* The album's artist 'i': a split one's part, or the solo string */
static const char *album_artist_row(int i, int split_ct)
{
    return split_ct ? db_names_name(split_parts[i]) : solo_name;
}

static const char *artist_row_name(int selected_item, void *data,
                                   char *buffer, size_t buffer_len)
{
    int split_ct = (intptr_t)data;

    /* A guest's name is read from the table, which a rebuild rewrites */
    if (selected_item >= picker_artists)
        snprintf(buffer, buffer_len, str(LANG_GO_TO_FEATURED_GUEST),
                 db_featured_active() ? db_featured_name(
                     guest_rows[selected_item - picker_artists]) : "");
    else
        strmemccpy(buffer, album_artist_row(selected_item, split_ct),
                   buffer_len);
    return buffer;
}

/* Drops the guests already listed as one of the album's artists */
static int drop_listed_guests(int split_ct, int guest_ct)
{
    int kept = 0;

    for (int g = 0; g < guest_ct; g++)
    {
        const char *name = db_featured_name(guest_rows[g]);
        bool listed = false;

        for (int i = 0; i < picker_artists && !listed; i++)
        {
            const char *a = album_artist_row(i, split_ct);
            listed = db_featured_name_eq(a, (int)strlen(a), name,
                                          (int)strlen(name));
        }
        if (!listed)
            guest_rows[kept++] = guest_rows[g];
    }
    return kept;
}

/* context_menu_pick_artist(), offering 'guest_ct' guests from guest_rows[]
 * after the album's artists. A guest chosen comes back in *guest, a table
 * index, with *seek untouched; otherwise *guest is -1. */
static bool pick_artist(long *seek, int guest_ct, int *guest, bool *to_root)
{
    struct simplelist_info info;
    struct tagcache_marks before, after;
    int check[DB_FEATURED_MAX_GUESTS];
    bool names;
    int n, pick = 0;

    *to_root = false;
    *guest = -1;
    names = db_names_ensure();
    n = names ? db_names_joint_parts(*seek, split_parts,
                                     ARRAYLEN(split_parts)) : 0;
    picker_artists = n > 0 ? n : 1;
    if (guest_ct > 0)
    {
        if (n == 0 && !tagcache_seek_string(tag_albumartist, *seek, solo_name,
                                            sizeof(solo_name)))
            solo_name[0] = '\0';
        guest_ct = drop_listed_guests(n, guest_ct);
    }

    if (picker_artists + guest_ct > 1)
    {
        simplelist_info_init(&info, str(LANG_GO_TO_WHICH_ARTIST),
                             picker_artists + guest_ct, (void *)(intptr_t)n);
        info.get_name = artist_row_name;
        tagcache_get_marks(&before);
        *to_root = simplelist_show_list(&info);
        if (*to_root || info.selection < 0)
            return false;
        pick = info.selection;
        if (pick >= picker_artists)
        {
            /* A database change while the list is up rebuilds the table and
             * renumbers the guests, so the row chosen may name another */
            tagcache_get_marks(&after);
            if (!db_featured_active() || after.commitid != before.commitid
                || after.generation != before.generation)
                return false;
            *guest = guest_rows[pick - picker_artists];
            return true;
        }
        if (n > 0 && (db_names_joint_parts(*seek, check, ARRAYLEN(check)) != n
                      || check[pick] != split_parts[pick]))
            return false;
    }

    if (n == 0)
    {
        /* A solo string brings its artist's joint albums too */
        if (names)
            *seek = db_names_browse_seek(*seek);
        return true;
    }
    *seek = db_names_handle(split_parts[pick]);
    return true;
}

bool context_menu_pick_artist(long *seek, bool *to_root)
{
    int guest;

    return pick_artist(seek, 0, &guest, to_root);
}

/* The selected track's guests into guest_rows[]. Read only: a table the
 * library has outgrown waits for its background rebuild, as a build here
 * would run on the UI thread, and the track then offers no guests. */
static int selected_track_guests(void)
{
    long idx = selected_track_idx();

    if (!global_settings.featured_artists || idx < 0
        || !db_featured_active())
        return 0;
    return db_featured_track_guests(idx, guest_rows, ARRAYLEN(guest_rows));
}

static int go_to_artist(void)
{
    struct tagcache_album album;
    char name[MAX_PATH];
    long seek;
    bool to_root;
    int guest;

    if (!selected_track_album(&album))
        return 0;
    seek = album.artist_seek;
    if (!pick_artist(&seek, selected_track_guests(), &guest, &to_root))
    {
        if (to_root)
            context_menu_result = ONPLAY_MAINMENU;
        return 0;
    }

    if (guest >= 0)
    {
        /* Most guests have no albums of their own: their tracks instead */
        seek = db_featured_artist_seek(guest);
        if (seek != -1)
            browser_db_enter_artist_albums_on_next_load(
                seek, db_featured_name(guest));
        else
            featured_artists_arm_instead(db_featured_name(guest));
        context_menu_result = ONPLAY_GO_TO_LIBRARY;
        return 0;
    }

    if (!tagcache_seek_string(tag_albumartist, seek, name, sizeof(name)))
        name[0] = '\0';

    browser_db_enter_artist_albums_on_next_load(seek, name);
    context_menu_result = ONPLAY_GO_TO_LIBRARY;
    return 0;
}

/* Spoken word kept apart has a menu of its own, which a Go to opens in place
 * of Music's: a podcast's show in Podcasts, a book or its author in
 * Audiobooks. */
static int go_to_spoken(const char *menu_id, int row_lang, bool author)
{
    struct tagcache_album album;
    char name[MAX_PATH];
    long seek;

    if (!selected_track_album(&album))
        return 0;
    seek = author ? album.artist_seek : album.album_seek;
    if (!tagcache_seek_string(author ? tag_albumartist : tag_album, seek,
                              name, sizeof(name)))
        name[0] = '\0';

    browser_db_enter_menu_row_value_on_next_load(menu_id, str(row_lang),
                                                 seek, name);
    context_menu_result = ONPLAY_GO_TO_LIBRARY;
    return 0;
}

static int go_to_podcast(void)
{
    return go_to_spoken(BROWSER_DB_MENU_PODCASTS, LANG_PODCAST_BY_SHOW, false);
}

static int go_to_audiobook(void)
{
    return go_to_spoken(BROWSER_DB_MENU_AUDIOBOOKS, LANG_BY_TITLE, false);
}

static int go_to_author(void)
{
    return go_to_spoken(BROWSER_DB_MENU_AUDIOBOOKS, LANG_BY_AUTHOR, true);
}

MENUITEM_FUNCTION(go_to_album_item, 0, ID2P(LANG_GO_TO_ALBUM),
                  go_to_album, go_to_callback, Icon_NOICON);
MENUITEM_FUNCTION(go_to_artist_item, 0, ID2P(LANG_GO_TO_ARTIST),
                  go_to_artist, go_to_callback, Icon_NOICON);
MENUITEM_FUNCTION(go_to_podcast_item, 0, ID2P(LANG_GO_TO_PODCAST),
                  go_to_podcast, go_to_callback, Icon_NOICON);
MENUITEM_FUNCTION(go_to_audiobook_item, 0, ID2P(LANG_GO_TO_AUDIOBOOK),
                  go_to_audiobook, go_to_callback, Icon_NOICON);
MENUITEM_FUNCTION(go_to_author_item, 0, ID2P(LANG_GO_TO_AUTHOR),
                  go_to_author, go_to_callback, Icon_NOICON);

/* An artist row in the album table has an untagged album artist as a seek
 * like any other; its name read back is what says it is untagged. Which of
 * the rows show is the album's kind: spoken word kept apart, 1 a book and 2 a
 * podcast, or 0 for music and spoken word browsed with it. */
static int go_to_callback(int action,
                          const struct menu_item_ex *this_item,
                          struct gui_synclist *this_list)
{
    struct tagcache_album album;
    char name[2];
    int kind;

    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;

    if (!ctx_go_to || ctx_in_order || !selected_track_album(&album))
        return ACTION_EXIT_MENUITEM;
    kind = db_spoken_album_kind(&album);
    if (!db_spoken_kind_apart(kind))
        kind = 0;
    if (this_item == &go_to_podcast_item)
        return kind == 2 ? action : ACTION_EXIT_MENUITEM;
    if (this_item == &go_to_audiobook_item)
        return kind == 1 ? action : ACTION_EXIT_MENUITEM;
    if (kind != (this_item == &go_to_author_item ? 1 : 0))
        return ACTION_EXIT_MENUITEM;
    if ((this_item == &go_to_artist_item || this_item == &go_to_author_item)
        && !tagcache_seek_string(tag_albumartist, album.artist_seek,
                                 name, sizeof(name)))
        return ACTION_EXIT_MENUITEM;
    return action;
}

static char mark_book[BOOK_ID_MAX];

static int mark_book_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    struct browser_context *c = browser_get_context();
    long album_seek, artist_seek;

    (void)this_item;
    (void)this_list;
    /* Not a podcast, which the shelves leave out: a show is never finished */
    if (action == ACTION_REQUEST_MENUITEM
        && !(in_book_list()
             && browser_db_get_book_album(c, c->selected_item, &album_seek,
                                          &artist_seek)
             && !db_spoken_album_is_podcast(album_seek, artist_seek)
             && browser_db_get_book(c, c->selected_item,
                                    mark_book, sizeof(mark_book))))
        return ACTION_EXIT_MENUITEM;
    return action;
}

static int mark_book_run(void)
{
    bool to_root;

    if (book_shelf_mark_menu(mark_book, -1, &to_root))
        context_menu_result = ONPLAY_RELOAD_DIR;
    else if (to_root)
        context_menu_result = ONPLAY_MAINMENU;
    return 0;
}

MENUITEM_FUNCTION(mark_book_item, 0, ID2P(LANG_BOOK_MARK_AS),
                  mark_book_run, mark_book_callback, Icon_NOICON);

/* A podcast's episodes: one marked Finished or Not Started, as a book is
 * marked, those older finished, or a show's all finished. An episode has no
 * In Progress mark: its place is what puts it there. */
static int episode_mark_run(void *param)
{
    struct browser_context *c = browser_get_context();
    enum browser_db_mark how = (intptr_t)param;

    if (how == BROWSER_DB_MARK_PLAYED)
    {
        /* A book's rows, opening on the episode's state; In Progress only
         * while it is, since only then has it a place to go on from. 'was'
         * and 'choice' count the three rows. */
        int state = browser_db_episode_state(c, c->selected_item);
        bool partway = state == BROWSER_DB_EPISODE_IN_PROGRESS;
        int first = partway ? 0 : 1;    /* the two rows start at Not Started */
        int was = partway ? 0 : state == BROWSER_DB_EPISODE_FINISHED ? 2 : 1;
        int choice = was - first;

        MENUITEM_STRINGLIST(three, ID2P(LANG_BOOK_MARK_AS), NULL,
                            ID2P(LANG_BOOKS_IN_PROGRESS),
                            ID2P(LANG_BOOKS_NOT_STARTED),
                            ID2P(LANG_BOOKS_FINISHED));
        MENUITEM_STRINGLIST(two, ID2P(LANG_BOOK_MARK_AS), NULL,
                            ID2P(LANG_BOOKS_NOT_STARTED),
                            ID2P(LANG_BOOKS_FINISHED));
        push_current_activity(ACTIVITY_CONTEXTMENU);
        choice = do_menu(partway ? &three : &two, &choice, NULL, false);
        if (get_current_activity() == ACTIVITY_CONTEXTMENU)
            pop_current_activity();
        if (choice == MENU_ATTACHED_USB)
            context_menu_result = ONPLAY_MAINMENU;
        if (choice < 0)
            return 0;
        choice += first;
        if (choice > 2 || choice == was)
            return 0;
        how = choice == 2 ? BROWSER_DB_MARK_PLAYED : BROWSER_DB_MARK_UNPLAYED;
    }
    if (browser_db_mark_episodes(c, c->selected_item, how))
        context_menu_result = ONPLAY_RELOAD_DIR;
    return 0;
}

static int episode_mark_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list);

MENUITEM_FUNCTION_W_PARAM(episode_mark_item, 0, ID2P(LANG_BOOK_MARK_AS),
                  episode_mark_run, (void *)BROWSER_DB_MARK_PLAYED,
                  episode_mark_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(episode_older_item, 0,
                  ID2P(LANG_PODCAST_MARK_OLDER), episode_mark_run,
                  (void *)BROWSER_DB_MARK_OLDER,
                  episode_mark_callback, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(show_mark_item, 0, ID2P(LANG_PODCAST_MARK_ALL),
                  episode_mark_run, (void *)BROWSER_DB_MARK_SHOW,
                  episode_mark_callback, Icon_NOICON);

/* Asks the question 'what', saying how many episodes it deletes */
static bool delete_played_ask(int what, int count)
{
    char line[32];
    const char *lines[] = { ID2P(what), line };
    const struct text_message message = { lines, 2 };
    bool yes;

    snprintf(line, sizeof(line), str(LANG_PODCAST_EPISODES_N), count);
    yes = gui_syncyesno_run(&message, NULL, NULL) == YESNO_YES;
    FOR_NB_SCREENS(i)
        screens[i].clear_viewport();
    return yes;
}

/* A show's finished episodes, their files deleted after asking. The
 * database lets them go at the Update that follows. */
static int delete_played_run(void)
{
    struct browser_context *c = browser_get_context();
    int gone;

    if (!delete_played_ask(LANG_PODCAST_DELETE_PLAYED,
                           browser_db_played_episodes(c, c->selected_item)))
        return 0;
    gone = browser_db_delete_played(c, c->selected_item);
    splashf(HZ * 2, str(LANG_PODCAST_DELETED_N), gone);
    if (gone > 0)
    {
        bg_task_update(&tagcache_task);
        context_menu_result = ONPLAY_RELOAD_DIR;
    }
    return 0;
}

static int delete_played_callback(int action,
                                  const struct menu_item_ex *this_item,
                                  struct gui_synclist *this_list)
{
    struct browser_context *c = browser_get_context();

    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && (selected_file.context != CONTEXT_ID3DB
            || browser_db_played_episodes(c, c->selected_item) == 0))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(delete_played_item, 0, ID2P(LANG_PODCAST_DELETE_PLAYED),
                  delete_played_run, delete_played_callback, Icon_NOICON);

/* Every show's finished episodes, from any show's menu */
static int delete_all_played_run(void)
{
    int gone;

    if (!delete_played_ask(LANG_PODCAST_DELETE_ALL_PLAYED,
                           browser_db_played_episodes_all()))
        return 0;
    gone = browser_db_delete_played_all();
    splashf(HZ * 2, str(LANG_PODCAST_DELETED_N), gone);
    if (gone > 0)
    {
        bg_task_update(&tagcache_task);
        context_menu_result = ONPLAY_RELOAD_DIR;
    }
    return 0;
}

static int delete_all_played_callback(int action,
                                      const struct menu_item_ex *this_item,
                                      struct gui_synclist *this_list)
{
    struct browser_context *c = browser_get_context();

    (void)this_item;
    (void)this_list;
    /* On a show's row, and only when other shows have some too */
    if (action == ACTION_REQUEST_MENUITEM
        && (selected_file.context != CONTEXT_ID3DB
            || browser_db_list_spoken_kind(c) != 2
            || browser_db_episode_state(c, c->selected_item) >= 0
            || browser_db_played_episodes_all()
               <= browser_db_played_episodes(c, c->selected_item)))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(delete_all_played_item, 0,
                  ID2P(LANG_PODCAST_DELETE_ALL_PLAYED),
                  delete_all_played_run, delete_all_played_callback,
                  Icon_NOICON);

static int episode_mark_callback(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list)
{
    struct browser_context *c = browser_get_context();
    long album_seek, artist_seek;
    bool episode;

    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;
    if (selected_file.context != CONTEXT_ID3DB)
        return ACTION_EXIT_MENUITEM;

    episode = browser_db_episode_state(c, c->selected_item) >= 0;
    if (this_item == &episode_mark_item)
        return episode ? action : ACTION_EXIT_MENUITEM;
    /* Only in a show's own list, with an episode on its older side: the
     * state lists run by when each was heard, across shows */
    if (this_item == &episode_older_item)
        return episode
               && ((browser_db_counts_down(c)
                    && c->selected_item + 1 < c->filesindir)
                   || (browser_db_oldest_first(c)
                       && c->selected_item > c->special_entry_count))
               ? action : ACTION_EXIT_MENUITEM;
    return !episode && browser_db_list_spoken_kind(c) == 2
           && browser_db_get_book_album(c, c->selected_item, &album_seek,
                                        &artist_seek)
           && db_spoken_album_is_podcast(album_seek, artist_seek)
           ? action : ACTION_EXIT_MENUITEM;
}

/* A book's bookmarks, from the browser or Now Playing; choosing one plays it */
static char marks_book[BOOK_ID_MAX];

static int book_marks_run(void)
{
    bool to_root;

    if (book_shelf_pick_mark(marks_book, &to_root))
    {
        if (book_shelf_play_mark() == GO_TO_WPS)
            context_menu_result = ONPLAY_START_PLAY;
    }
    else if (to_root)
        context_menu_result = ONPLAY_MAINMENU;
    return 0;
}

static int book_marks_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    struct browser_context *c = browser_get_context();

    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && !(in_book_list()
             && browser_db_get_book(c, c->selected_item,
                                    marks_book, sizeof(marks_book))
             && book_marks_any(marks_book)))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(book_marks_item, 0, ID2P(LANG_BOOKMARK_MENU),
                  book_marks_run, book_marks_callback, Icon_Bookmark);

/* The playing book's: Create Bookmark, and its list once it has marks */
static int wps_mark_create(void)
{
    book_shelf_create_mark();
    ctx_done = true;
    return 0;
}

/* The bookmark hotkey's list: the playing book's marks */
static int hotkey_book_marks(void)
{
    switch (book_shelf_playing_marks())
    {
        case GO_TO_WPS:  return ONPLAY_START_PLAY;
        case GO_TO_ROOT: return ONPLAY_MAINMENU;
    }
    return ONPLAY_OK;
}

static int wps_marks_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list);

MENUITEM_FUNCTION(wps_mark_create_item, 0, ID2P(LANG_BOOKMARK_MENU_CREATE),
                  wps_mark_create, wps_marks_callback, Icon_Bookmark);
MENUITEM_FUNCTION(wps_marks_item, 0, ID2P(LANG_BOOKMARK_MENU),
                  book_marks_run, wps_marks_callback, Icon_Bookmark);

static int wps_marks_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;
    if (book_resume_loaded(marks_book, sizeof(marks_book)) == NULL)
        return ACTION_EXIT_MENUITEM;
    if (this_item != &wps_mark_create_item && !book_marks_any(marks_book))
        return ACTION_EXIT_MENUITEM;
    return action;
}

static bool prepare_database_sel(void *param)
{
    if (selected_file.context == CONTEXT_ID3DB)
    {
        if (param && !strcmp(param, "properties")
            && (selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        {
            strmemccpy(selected_file.buf, MAKE_ACT_STR(ACTIVITY_DATABASEBROWSER),
                       sizeof(selected_file.buf));
        }
        else
        {
            /* The filename is read from disk */
            if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO
                && !storage_disk_is_active())
                splash(0, ID2P(LANG_WAIT));
             if (!browser_db_get_subentry_filename(selected_file.buf, MAX_PATH))
            {
                context_menu_result = ONPLAY_RELOAD_DIR;
                return false;
            }
        }

        selected_file.path = selected_file.buf;
    }
    return true;
}

/* Two indirections, both forced by the menu machinery. prepare_database_sel()
 * resolves selected_file.path, which is not otherwise set in a database browse
 * context; and properties()'s GO_TO_* comes back through the
 * context_menu_result side-channel, because do_menu() discards this function's
 * own return value unless the item carries MENU_FUNC_CHECK_RETVAL. */
static bool context_menu_properties(void *param)
{
    const char *path = MAKE_ACT_STR(ACTIVITY_DATABASEBROWSER);

    (void)param;
    /* A library row other than a track is handed over without touching
     * selected_file, which the menu's later rows still read */
    if (selected_file.context != CONTEXT_ID3DB
        || (selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO)
    {
        if (!prepare_database_sel(NULL))
            return false;
        path = selected_file.path;
    }

    int ret = properties(path);
    if (ret == GO_TO_ROOT)
        context_menu_result = ONPLAY_MAINMENU;
    return false;
}

MENUITEM_FUNCTION_W_PARAM(properties_item, 0, ID2P(LANG_PROPERTIES),
                  context_menu_properties, NULL,
                  clipboard_callback, Icon_NOICON);

/* Named for what it describes: from the database a row that is not a track
 * shows that row's own details, not a track's. */
static int info_lang_id(void)
{
    if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO)
        return LANG_TRACK_INFO;
    if (ctx_in_order)
        return browser_db_list_spoken_kind(browser_get_context()) == 2
               ? LANG_SHOW_INFO : LANG_BOOK_INFO;

    switch (browser_db_current_scope())
    {
        case BROWSER_DB_SCOPE_ALBUM:
            return LANG_ALBUM_INFO;
        case BROWSER_DB_SCOPE_ARTIST:
            return LANG_ARTIST_INFO;
        default:
            return LANG_INFO;
    }
}

static char *info_item_name(int selected_item, void *data,
                            char *buffer, size_t buffer_len)
{
    (void)selected_item; (void)data; (void)buffer; (void)buffer_len;
    return str(info_lang_id());
}

static int info_item_speak(int selected_item, void *data)
{
    (void)selected_item; (void)data;
    talk_id(info_lang_id(), false);
    return 0;
}

MENUITEM_FUNCTION_DYNTEXT_W_PARAM(track_info_item, 0,
                  context_menu_properties, NULL,
                  info_item_name, info_item_speak, NULL,
                  clipboard_callback, Icon_NOICON);

/* The side-channel is context_menu_properties()'s, and for its reason:
 * do_menu() discards this function's own return value. There is no
 * prepare_database_sel() because nothing here works from a path -- the screen
 * asks the browser which row is selected. */
static bool context_menu_listen_progress(void)
{
    struct browser_context *c = browser_get_context();
    char title[MAX_PATH];
    long album_seek, artist_seek;
    int ret;

    /* A book, track rows included, is that author's book alone */
    if (browser_db_get_book_album(c, c->selected_item, &album_seek,
                                  &artist_seek)
        && tagcache_seek_string(tag_album, album_seek, title, sizeof(title)))
        ret = listen_progress_show_book(album_seek, artist_seek, title);
    else
        ret = listen_progress_show();
    if (ret == GO_TO_ROOT)
        context_menu_result = ONPLAY_MAINMENU;
    return false;
}
static int listen_progress_callback(int action,
                                    const struct menu_item_ex *this_item,
                                    struct gui_synclist *this_list);
/* A book's or a show's Listening Stats sit at the top of its menu; an
 * album's or an artist's Listening Progress, under More. */
MENUITEM_FUNCTION(listen_book_item, 0, ID2P(LANG_LISTENING_STATS),
                  context_menu_listen_progress,
                  listen_progress_callback, Icon_NOICON);
MENUITEM_FUNCTION(listen_progress_item, 0, ID2P(LANG_LISTEN_PROGRESS),
                  context_menu_listen_progress,
                  listen_progress_callback, Icon_NOICON);

static int listen_progress_callback(int action,
                                    const struct menu_item_ex *this_item,
                                    struct gui_synclist *this_list)
{
    struct browser_context *c = browser_get_context();
    long album_seek, artist_seek;

    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;

    if (selected_file.context != CONTEXT_ID3DB ||
        (this_item == &listen_book_item) != in_book_list())
        return ACTION_EXIT_MENUITEM;

    return browser_db_current_scope() != BROWSER_DB_SCOPE_NONE
           || browser_db_get_book_album(c, c->selected_item,
                                        &album_seek, &artist_seek)
         ? action : ACTION_EXIT_MENUITEM;
}
static bool context_menu_add_to_shortcuts(void)
{
    /* A directory shortcut browses into it; a file shortcut runs the file
     * (SHORTCUT_FILE sets BROWSE_RUNFILE), rather than just opening its folder.
     * A file of no known type has nothing to run it, so it browses to it. */
    bool browse = (selected_file.attr & ATTR_DIRECTORY) ||
                  !filetype_supported(selected_file.attr);
    shortcuts_add(browse ? SHORTCUT_BROWSER : SHORTCUT_FILE,
                  selected_file.path);
    ctx_done = true;
    return false;
}
MENUITEM_FUNCTION(add_to_faves_item, 0, ID2P(LANG_ADD_TO_FAVES),
                  context_menu_add_to_shortcuts,
                  clipboard_callback, Icon_NOICON);

static void set_dir_helper(char* dirnamebuf, size_t bufsz)
{
    path_append(dirnamebuf, selected_file.path, PA_SEP_HARD, bufsz);
    settings_save();
}


static void show_updated_backdrop(void)
{
    skin_backdrop_load_setting();
    viewportmanager_theme_changed(THEME_STATUSBAR);
    skin_backdrop_show(sb_get_backdrop(SCREEN_MAIN));
}

static bool set_backdrop(void)
{
    char previous_backdrop[sizeof global_settings.backdrop_file];
    strcpy(previous_backdrop, global_settings.backdrop_file);

    path_append(global_settings.backdrop_file, selected_file.path,
                PA_SEP_HARD, sizeof(global_settings.backdrop_file));

    show_updated_backdrop();

    if (!yesno_pop(ID2P(LANG_SET_AS_BACKDROP))) {
        strcpy(global_settings.backdrop_file, previous_backdrop);
        show_updated_backdrop();
    }
    else
    {
        settings_save();
        ctx_done = true;
    }

    return true;
}
MENUITEM_FUNCTION(set_backdrop_item, 0, ID2P(LANG_SET_AS_BACKDROP),
                  set_backdrop, clipboard_callback, Icon_NOICON);
static bool set_startdir(void)
{
    set_dir_helper(global_settings.start_directory,
                   sizeof(global_settings.start_directory));
    ctx_done = true;
    return false;
}
MENUITEM_FUNCTION(set_startdir_item, 0, ID2P(LANG_START_DIR),
                  set_startdir, clipboard_callback, Icon_file_view_menu);

static bool set_catalogdir(void)
{
    catalog_set_directory(selected_file.path);
    settings_save();
    ctx_done = true;
    return false;
}
MENUITEM_FUNCTION(set_catalogdir_item, 0, ID2P(LANG_PLAYLIST_DIR),
                  set_catalogdir, clipboard_callback, Icon_NOICON);

MAKE_ONPLAYMENU(set_as_dir_menu, ID2P(LANG_SET_AS),
                clipboard_callback, Icon_NOICON,
                &set_catalogdir_item,
                &set_startdir_item);

static int clipboard_callback(int action,
                              const struct menu_item_ex *this_item,
                              struct gui_synclist *this_list)
{
    (void)this_list;
    switch (action)
    {
        case ACTION_REQUEST_MENUITEM:
            /* no rename+delete for volumes */
            if ((selected_file.attr & ATTR_VOLUME) &&
                (this_item == &rename_file_item ||
                 this_item == &delete_dir_item ||
                 this_item == &clipboard_cut_item))
                return ACTION_EXIT_MENUITEM;
            if (selected_file.context == CONTEXT_ID3DB)
            {
                if (this_item == &track_info_item ||
                    this_item == &reveal_item)
                    return action;
                return ACTION_EXIT_MENUITEM;
            }
            if (this_item == &clipboard_paste_item)
            {  /* visible if there is something to paste */
                return (clipboard.path[0] != 0) ?
                                    action : ACTION_EXIT_MENUITEM;
            }
            else if (this_item == &create_dir_item &&
                     *browser_get_context()->dirfilter <= NUM_FILTER_MODES)
            {
                return action;
            }
            else if (selected_file.path)
            {
                /* requires an actual file */
                if (this_item == &clipboard_cut_item ||
                    this_item == &clipboard_copy_item)
                {
                    if (*browser_get_context()->dirfilter != SHOW_M3U)
                        return action;
                }
                else if (this_item == &rename_file_item ||
                    (this_item == &track_info_item &&
                        (selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO) ||
                    (this_item == &properties_item &&
                        (selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO) ||
                    this_item == &add_to_faves_item)
                {
                    return action;
                }
                else if ((selected_file.attr & ATTR_DIRECTORY))
                {
                    /* only for directories */
                    if (this_item == &delete_dir_item ||
                        this_item == &set_startdir_item ||
                        this_item == &set_catalogdir_item ||
                        this_item == &set_as_dir_menu
                        )
                        return action;
                }
                else if (this_item == &delete_file_item)
                    return action;
                else if (this_item == &set_backdrop_item)
                {
                    char *suffix = strrchr(selected_file.path, '.');
                    if (suffix)
                    {
                        if (strcasecmp(suffix, ".bmp") == 0)
                        {
                            return action;
                        }
                    }
                }
            }
            return ACTION_EXIT_MENUITEM;
            break;
    }
    return action;
}

static int context_menu_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list);

/* Now Playing's rows for the playing file itself */
static bool hotkey_delete_item(void);

static int wps_track_info(void)
{
    if (browse_id3_wrapper() == GO_TO_ROOT)
        context_menu_result = ONPLAY_MAINMENU;
    return 0;
}

static int wps_file_callback(int action,
                             const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM &&
        (selected_file.path == NULL || selected_file.path[0] == '\0'))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(wps_track_info_item, 0, ID2P(LANG_TRACK_INFO),
                  wps_track_info, wps_file_callback, Icon_NOICON);
MENUITEM_FUNCTION(wps_reveal_item, 0, ID2P(LANG_SHOW_IN_FILES),
                  reveal, wps_file_callback, Icon_file_view_menu);
MENUITEM_FUNCTION(wps_album_art_item, 0, ID2P(LANG_VIEW_ALBUMART),
                  view_album_art, wps_file_callback, Icon_NOICON);
MENUITEM_FUNCTION(wps_delete_item, 0, ID2P(LANG_DELETE),
                  hotkey_delete_item, wps_file_callback, Icon_NOICON);

/* The title is what the menu acts on: the playing track's title, or the
 * selected row's name. Copied, because the playing track's id3 is the live
 * entry and not a copy of one. A track's title comes from the database in
 * RAM, since this runs on every redraw; a track it lacks shows its filename. */
static char *context_menu_title(int selected_item, void *data,
                                char *buffer, size_t buffer_len)
{
    struct mp3entry *id3;
    const char *name;
    long idx;

    (void)selected_item;
    (void)data;

    if (selected_file.context == CONTEXT_WPS
        && (id3 = audio_current_track()) != NULL
        && id3->title != NULL && id3->title[0] != '\0')
    {
        strmemccpy(buffer, id3->title, buffer_len);
        return buffer;
    }

    if (selected_file.context == CONTEXT_ID3DB)
    {
        browser_db_current_entry_name(buffer, buffer_len);
        if (buffer[0] != '\0')
            return buffer;
    }
    else if (selected_file.path != NULL)
    {
        idx = selected_track_idx();
        if (idx >= 0 && tagcache_entry_string(idx, tag_title, buffer,
                                              buffer_len)
            && buffer[0] != '\0')
            return buffer;

        name = strrchr(selected_file.path, PATH_SEPCH);
        name = name ? name + 1 : selected_file.path;
        if (*name != '\0')
        {
            strmemccpy(buffer, name, buffer_len);
            return buffer;
        }
    }

    return str(LANG_ONPLAY_MENU_TITLE);
}

/* As MAKE_ONPLAYMENU, titled by context_menu_title() */
#define MAKE_ONPLAYMENU_TITLED( name, callback, icon, ... )             \
    static const struct menu_item_ex *name##_[]  = {__VA_ARGS__};       \
    static const struct menu_get_name_and_icon name##__ =               \
        {callback, context_menu_title, NULL, NULL, icon};               \
    static const struct menu_item_ex name =                             \
        {MT_MENU|MENU_DYNAMIC_DESC|MENU_EXITAFTERTHISMENU|              \
         MENU_ITEM_COUNT(sizeof( name##_)/sizeof(*name##_)),            \
            { (void*)name##_},{.menu_get_name_and_icon = & name##__}};

MENUITEM_FUNCTION(view_playlist_item, 0, ID2P(LANG_VIEW),
                  view_playlist,
                  context_menu_callback, Icon_NOICON);

/* A playlist in the catalogue as a radio station: added, or taken off the
 * band, as a decade's hold menu does it. The station is named by the file,
 * so playlists elsewhere are not offered. */
static int station_on;

static const char *station_file(void)
{
    const char *name;

    path_basename(selected_file.path, &name);
    return name;
}

static int playlist_station_run(void)
{
    const char *file = station_file();
    int add;

    stations_load();
    station_on = stations_find_playlist(file);
    if (station_on >= 0)
    {
        if (yesno_pop(str(LANG_REMOVE_STATION)))
        {
            stations_remove(station_on);
            ctx_done = true;
        }
        return 0;
    }
    add = stations_addable_find(STATION_PLAYLIST, stations_playlist_id(file));
    if (add == -2)
        splash(HZ, ID2P(LANG_STATIONS_FULL));
    else if (add < 0 || !stations_add(add))
        splash(HZ, ID2P(LANG_FAILED));
    else
        ctx_done = true;
    return 0;
}

static char *playlist_station_name(int selected_item, void *data,
                                   char *buffer, size_t buffer_len)
{
    (void)selected_item;
    (void)data;
    (void)buffer;
    (void)buffer_len;
    return (char *)str(station_on >= 0 ? LANG_REMOVE_AS_STATION
                                       : LANG_ADD_AS_STATION);
}

static int playlist_station_callback(int action,
                                     const struct menu_item_ex *this_item,
                                     struct gui_synclist *this_list)
{
    static char dir[MAX_PATH];         /* off the main stack */
    const char *in;
    size_t len;

    (void)this_item;
    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;
    if ((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_M3U
        || selected_file.context != CONTEXT_TREE || !stations_offered())
        return ACTION_EXIT_MENUITEM;
    catalog_get_directory(dir, sizeof(dir));
    len = path_dirname(selected_file.path, &in);
    if (len != strlen(dir) || strncasecmp(in, dir, len))
        return ACTION_EXIT_MENUITEM;
    station_on = stations_find_playlist(station_file());
    return action;
}

MENUITEM_FUNCTION_DYNTEXT(playlist_station_item, 0, playlist_station_run,
                          playlist_station_name, NULL, NULL,
                          playlist_station_callback, Icon_NOICON);

/* Edit Rules: a built playlist of the catalogue, opened in the builder */
static int edit_rules_run(void)
{
    static char file[MAX_PATH];

    strlcpy(file, selected_file.path, sizeof(file));
    switch (builder_screen_edit(file))
    {
    case GO_TO_WPS:
        context_menu_result = ONPLAY_START_PLAY;
        break;
    case GO_TO_ROOT:
        context_menu_result = ONPLAY_MAINMENU;
        break;
    default:
        context_menu_result = ONPLAY_RELOAD_DIR;
        break;
    }
    ctx_done = true;
    return 0;
}

static int edit_rules_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    static struct builder_playlist pl;

    (void)this_item;
    (void)this_list;
    if (action != ACTION_REQUEST_MENUITEM)
        return action;
    if ((selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_M3U
        || selected_file.context != CONTEXT_TREE
        || !builder_offered() || !builder_load(&pl, selected_file.path))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(edit_rules_item, 0, ID2P(LANG_BUILDER_EDIT_RULES),
                  edit_rules_run, edit_rules_callback, Icon_NOICON);

/* Select...: the browser turns the list into a selecting one, starting from
 * the row the menu was opened on */
static int start_select(void)
{
    context_menu_result = ONPLAY_SELECT;
    return 0;
}

static int select_callback(int action, const struct menu_item_ex *this_item,
                           struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM
        && (selected_file.context == CONTEXT_WPS || !browser_select_offered()))
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_FUNCTION(select_item, 0, ID2P(LANG_SELECT_MANY),
                  start_select, select_callback, Icon_NOICON);

/* Whether any of a submenu's rows would show. A submenu with none is hidden
 * rather than opened onto an empty list. */
static int submenu_callback(int action,
                            const struct menu_item_ex *this_item,
                            struct gui_synclist *this_list)
{
    if (action != ACTION_REQUEST_MENUITEM)
        return action;

    for (unsigned i = 0; i < MENU_GET_COUNT(this_item->flags); i++)
    {
        const struct menu_item_ex *row = this_item->submenus[i];
        /* A setting row holds its callback directly, as get_menu_callback()
         * in menu.c reads it */
        menu_callback_type cb =
            (row->flags & (MENU_HAS_DESC|MENU_DYNAMIC_DESC))
                ? row->callback_and_desc->menu_callback : row->menu_callback;

        if (row_hidden(row))
            continue;
        if (cb == NULL || cb(action, row, this_list) != ACTION_EXIT_MENUITEM)
            return action;
    }
    return ACTION_EXIT_MENUITEM;
}

/* The rarer ways of playing the selection, and the places it can be taken */
MAKE_ONPLAYMENU( more_menu, ID2P(LANG_MORE),
           submenu_callback, Icon_NOICON,
           &bk_play_item, &bk_later_item, &bk_first_item, &bk_last_item,
           &book_cat_menu,
           &replace_more_pl_item, &replace_shuf_more_pl_item,
           &i_shuf_pl_item, &i_last_shuf_pl_item, &queue_menu,
           &sound_album_item,
           &listen_progress_item,
           &reveal_item,
           &add_to_faves_item,
         );

/* File management, for the file browser */
MAKE_ONPLAYMENU( manage_menu, ID2P(LANG_MANAGE),
           submenu_callback, Icon_NOICON,
           &rename_file_item, &clipboard_cut_item, &clipboard_copy_item,
           &delete_file_item, &delete_dir_item, &create_dir_item,
           &set_backdrop_item, &set_as_dir_menu,
         );

/* Now Playing's rarer rows */
MAKE_ONPLAYMENU( wps_more_menu, ID2P(LANG_MORE),
           submenu_callback, Icon_NOICON,
           &wps_reveal_item,
           &wps_album_art_item,
           &winddown_item,
           &wps_mark_create_item,
           &wps_marks_item,
           &view_cue_item,
           &view_chapters_item,
           &equalizer_menu,
           &sound_settings, &playback_settings,
           &wps_delete_item,
         );

#ifdef HAVE_IDLE_SLEEP
/* As a held Play. The menu closes, so a press wakes it on Now Playing. */
static int ctx_sleep_run(void)
{
    sys_sleep();
    ctx_done = true;
    return 0;
}

MENUITEM_FUNCTION(ctx_sleep_item, 0, ID2P(LANG_SLEEP_NOW), ctx_sleep_run,
                  NULL, Icon_NOICON);
#endif

/* Now Playing's and the radio's ways to stop the player, now or later */
MAKE_ONPLAYMENU( wps_power_menu, ID2P(LANG_POWER),
           submenu_callback, Icon_NOICON,
           &sleep_timer_item,
#ifdef HAVE_IDLE_SLEEP
           &ctx_sleep_item,
#endif
           &shutdown_item,
         );

/* used when context_menu_show() is called in the CONTEXT_WPS context */
MAKE_ONPLAYMENU_TITLED( wps_context_menu,
           context_menu_callback, Icon_Audio,
           &wps_shuffle_item, &wps_repeat_item,
           &rating_item,
           &wps_track_info_item,
           &go_to_album_item, &go_to_artist_item,
           &go_to_podcast_item, &go_to_audiobook_item, &go_to_author_item,
           &lyrics_item,
           &notes_item,
           &wps_speed_item,
           &sound_mix_item,
           &wps_playlist_menu, &cat_playlist_menu,
           &theme_options_item,
#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
           &change_connection_item,
#endif
           &wps_power_menu,
           &wps_more_menu,
         );

/* The radio's Stations row: the tuner opens its presets once the menu is
 * gone */
static int stations_run(void)
{
    context_menu_result = ONPLAY_STATIONS;
    return 0;
}

MENUITEM_FUNCTION(stations_item, 0, ID2P(LANG_STATIONS),
                  stations_run, NULL, Icon_NOICON);

/* The radio's rarer rows. Playback is left out, as it holds Shuffle and
 * Repeat, and the station keeps its own order. */
MAKE_ONPLAYMENU( radio_more_menu, ID2P(LANG_MORE),
           submenu_callback, Icon_NOICON,
           &wps_album_art_item,
           &equalizer_menu,
           &sound_settings,
         );

/* Now Playing's rows that leave a station playing as it was: none that
 * changes the playlist or its order */
MAKE_ONPLAYMENU_TITLED( radio_context_menu,
           context_menu_callback, Icon_Audio,
           &stations_item,
           &rating_item,
           &wps_track_info_item,
           &go_to_album_item, &go_to_artist_item,
           &lyrics_item,
           &notes_item,
#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
           &change_connection_item,
#endif
           &wps_power_menu,
           &cat_playlist_menu,
           &theme_options_item,
           &radio_more_menu,
         );

/* used when context_menu_show() is not called in the CONTEXT_WPS context */
MAKE_ONPLAYMENU_TITLED( browser_context_menu,
           context_menu_callback, Icon_file_view_menu,
           &mark_book_item,
           &episode_mark_item, &episode_older_item, &show_mark_item,
           &delete_played_item, &delete_all_played_item,
           &book_marks_item,
           &listen_book_item,
           &view_playlist_item,
           &edit_rules_item,
           &playlist_station_item,
           &replace_pl_item, &replace_shuf_pl_item,
           &i_pl_item, &i_first_pl_item, &i_last_pl_item,
           &select_item,
           &cat_playlist_menu,
           &wps_playlist_menu,
           &sound_mix_item, &winddown_item,
           &rating_item, &album_rating_item,
           &go_to_album_item, &go_to_artist_item,
           &go_to_podcast_item, &go_to_audiobook_item, &go_to_author_item,
           &properties_item, &track_info_item,
           &album_notes_item, &biography_item, &mentions_item,
           &clipboard_paste_item,
           &more_menu,
           &manage_menu,
         );
static int context_menu_callback(int action,
                               const struct menu_item_ex *this_item,
                               struct gui_synclist *this_list)
{
    (void)this_list;
    switch (action)
    {
        case ACTION_STD_MENU:
            if (this_item == &wps_context_menu
                || this_item == &radio_context_menu)
                return ACTION_STD_CANCEL;
            break;
        case ACTION_TREE_STOP:
            if (this_item == &wps_context_menu)
            {
                list_stop_handler();
                return ACTION_STD_CANCEL;
            }
            break;
        case ACTION_REQUEST_MENUITEM:
            if (this_item == &view_playlist_item)
            {
                if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_M3U &&
                        selected_file.context == CONTEXT_TREE)
                    return action;
            }
            return ACTION_EXIT_MENUITEM;
            break;
        case ACTION_EXIT_MENUITEM:
            return ACTION_EXIT_AFTER_THIS_MENUITEM;
            break;
        default:
            break;
    }
    return action;
}

/* direct function calls, no need for menu callbacks */
static bool hotkey_delete_item(void)
{
    /* no delete for volumes */
    if (selected_file.attr & ATTR_VOLUME)
        return false;

    if (selected_file.context == CONTEXT_ID3DB &&
        (selected_file.attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return false;

     if (!prepare_database_sel(NULL))
        return false;

    return clipboard_delete_selected_fileobject();
}


static int hotkey_tree_pl_insert_shuffled(void)
{
    if ((audio_status() & AUDIO_STATUS_PLAY) ||
        (selected_file.attr & ATTR_DIRECTORY) ||
        ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_M3U))
    {
        add_to_playlist(ctx_in_order ? &addtopl_insert : &addtopl_insert_shuf);
    }
    return ONPLAY_RELOAD_DIR;
}

/* See context_menu_properties()'s comment for why this can't share a generic
 * screen-launching helper. */
static int hotkey_properties(void *param)
{
    (void)param;
    if (!prepare_database_sel((void *)"properties"))
        return ONPLAY_RELOAD_DIR;
    if (properties(selected_file.path) == GO_TO_ROOT)
        return ONPLAY_MAINMENU;

    return ONPLAY_RELOAD_DIR;
}

/* Now Playing's ways out to another screen. Each answers ONPLAY_LEAVE, and
   the WPS reads the screen back with context_menu_leave_for(). */
static long leave_for;

static int leave(long go_to)
{
    leave_for = go_to;
    return ONPLAY_LEAVE;
}

long context_menu_leave_for(void)
{
    return leave_for;
}

static int hotkey_previous_browser(void)
{
    return leave(GO_TO_PREVIOUS_BROWSER);
}

/* Back the way Menu Action's Previous Screen goes */
static int hotkey_previous_screen(void)
{
    return leave(GO_TO_PREVIOUS);
}

/* The now-playing menu's Go to Album, or for a podcast or book kept apart
   from Music the Go to Podcast or Go to Audiobook it shows in its place. A
   track the database does not hold goes back to the browser it was started
   from. */
static int hotkey_go_to_album(void)
{
    struct tagcache_album album;
    int kind;

    if (!selected_track_album(&album))
        return leave(GO_TO_PREVIOUS_BROWSER);

    context_menu_result = ONPLAY_OK;
    kind = db_spoken_album_kind(&album);
    if (!db_spoken_kind_apart(kind))
        go_to_album();
    else if (kind == 2)
        go_to_podcast();
    else
        go_to_audiobook();
    return context_menu_result;
}

/* Now Playing stops through its own exit, which saves a book's place and the
   resume point */
static int hotkey_stop(void)
{
    return ONPLAY_STOP;
}

/* The now-playing menu's Add to Playlist... submenu, for the playing track */
static int hotkey_add_to_playlist(void)
{
    push_current_activity(ACTIVITY_CONTEXTMENU);
    ctx_menu_begin();
    int ret = do_menu(&cat_playlist_menu, NULL, NULL, false);
    ctx_menu_end();
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();
    return ret == GO_TO_ROOT || ret == GO_TO_MAINMENU
           || ret == MENU_ATTACHED_USB ? ONPLAY_MAINMENU : ONPLAY_RELOAD_DIR;
}

static int hotkey_main_menu(void)
{
    return leave(GO_TO_ROOT);
}

static int hotkey_music(void)
{
    return leave(GO_TO_DBBROWSER);
}

static int hotkey_files(void)
{
    return leave(GO_TO_FILEBROWSER);
}

/* Playback stopped in Album Covers goes back to Now Playing, which resumes
   the playlist */
static int hotkey_album_covers(void)
{
    int ret = album_covers(NULL);

    if (ret == GO_TO_ALBUM_COVERS_TRACKS || ret == GO_TO_ROOT)
        return leave(ret);
    if (!(audio_status() & AUDIO_STATUS_PLAY))
        return leave(GO_TO_WPS);
    return ONPLAY_OK;
}

static int hotkey_theme_options(void)
{
    if (theme_options_from_wps() == MENU_ATTACHED_USB)
        return ONPLAY_MAINMENU;
    return ONPLAY_OK;
}

/* Spoken Word Speed's choice, for a button: offered whatever plays, as a
 * change made during music applies from the next spoken track */
static int hotkey_spoken_speed(void)
{
    if (option_screen(find_setting(&global_settings.spoken_speed), NULL,
                      false, ID2P(LANG_SPOKEN_WORD_SPEED)))
        return ONPLAY_MAINMENU;
    return ONPLAY_OK;
}

#define HOTKEY_FUNC(func, param) {{(void *)func}, param}

/* The playing track's rating, where its menu row would show */
static int hotkey_rating(void)
{
    if (!tagcache_is_usable())
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
    else if (selected_track_idx() < 0)
        splash(HZ * 2, ID2P(LANG_NOT_IN_LIBRARY));
    else
        set_track_rating();
    return ONPLAY_OK;
}

/* HOTKEY_CONTEXT_MENU: rather than run one action, offer all of the ones
   valid where we are. */
static int hotkey_execute_menu(void)
{
    intptr_t flag = HOTKEY_FLAG_WPS;
    if (selected_file.context != CONTEXT_WPS)
        flag = HOTKEY_FLAG_TREE;
    return hotkey_run_menu(flag, true, 0);
}

/* Any desired hotkey functions go here, in the enum in context_menu.h,
   and in the settings menu in settings_list.c.  The order here
   is not important. */
static const struct hotkey_assignment hotkey_items[] = {
 [0]{ .action = HOTKEY_OFF,
      .lang_id = LANG_OFF,
      .func = HOTKEY_FUNC(NULL,NULL),
      .return_code = ONPLAY_RELOAD_DIR,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_TREE,
      .icon = Icon_NOICON },
    { .action = HOTKEY_VIEW_PLAYLIST,
      .lang_id = LANG_VIEW_DYNAMIC_PLAYLIST,
      .func = HOTKEY_FUNC(NULL, NULL),
      .return_code = ONPLAY_PLAYLIST,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_Playlist },
    { .action = HOTKEY_SHOW_TRACK_INFO,
      .lang_id = LANG_MENU_SHOW_ID3_INFO,
      .func = HOTKEY_FUNC(browse_id3_wrapper, NULL),
      .return_code = ONPLAY_RELOAD_DIR,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_DELETE,
      .lang_id = LANG_DELETE,
      .func = HOTKEY_FUNC(hotkey_delete_item, NULL),
      .return_code = ONPLAY_RELOAD_DIR,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_TREE,
      .icon = Icon_NOICON },
    { .action = HOTKEY_INSERT,
      .lang_id = LANG_ADD,
      .func = HOTKEY_FUNC(add_to_playlist, (intptr_t*)&addtopl_insert),
      .return_code = ONPLAY_RELOAD_DIR,
      .flags = HOTKEY_FLAG_TREE,
      .icon = Icon_Queued },
    { .action = HOTKEY_INSERT_SHUFFLED,
      .lang_id = LANG_ADD_SHUFFLED,
      .func = HOTKEY_FUNC(hotkey_tree_pl_insert_shuffled, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_TREE,
      .icon = Icon_Queued },
    { .action = HOTKEY_BOOKMARK,
      .lang_id = LANG_BOOKMARK_MENU_CREATE,
      .func = HOTKEY_FUNC(wps_mark_create, NULL),
      .return_code = ONPLAY_OK,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_NOSBS,
      .icon = Icon_Bookmark },
    { .action = HOTKEY_BOOKMARK_LIST,
      .lang_id = LANG_BOOKMARK_MENU,
      .func = HOTKEY_FUNC(hotkey_book_marks, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_Bookmark },
    { .action = HOTKEY_PROPERTIES,
      .lang_id = LANG_PROPERTIES,
      .func = HOTKEY_FUNC(hotkey_properties, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_TREE,
      .icon = Icon_NOICON },
    { .action = HOTKEY_ALBUMART,
      .lang_id = LANG_VIEW_ALBUMART,
      .func = HOTKEY_FUNC(view_album_art, NULL),
      .return_code = ONPLAY_OK,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_NOSBS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_SHOW_IN_FILES,
      .lang_id = LANG_SHOW_IN_FILES,
      .func = HOTKEY_FUNC(reveal, NULL),
      .return_code = ONPLAY_REVEAL_FILE,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_file_view_menu },
    { .action = HOTKEY_LYRICS,
      .lang_id = LANG_LYRICS,
      .func = HOTKEY_FUNC(view_lyrics, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_NOSBS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_PREVIOUS_SCREEN,
      .lang_id = LANG_BACK_PREVIOUS_SCREEN,
      .func = HOTKEY_FUNC(hotkey_previous_screen, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_NOICON },
    { .action = HOTKEY_PREVIOUS_BROWSER,
      .lang_id = LANG_PREVIOUS_BROWSER,
      .func = HOTKEY_FUNC(hotkey_previous_browser, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_NOICON },
    { .action = HOTKEY_GO_TO_ALBUM,
      .lang_id = LANG_GO_TO_ALBUM,
      .func = HOTKEY_FUNC(hotkey_go_to_album, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_NOICON },
    { .action = HOTKEY_STOP,
      .lang_id = LANG_STOP_PLAYBACK,
      .func = HOTKEY_FUNC(hotkey_stop, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_NOICON },
    { .action = HOTKEY_ADD_TO_PLAYLIST,
      .lang_id = LANG_ADD_TO_PL,
      .func = HOTKEY_FUNC(hotkey_add_to_playlist, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_Playlist },
    { .action = HOTKEY_MAIN_MENU,
      .lang_id = LANG_MAIN_MENU,
      .func = HOTKEY_FUNC(hotkey_main_menu, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_NOICON },
    { .action = HOTKEY_MUSIC,
      .lang_id = LANG_MUSIC_BROWSER,
      .func = HOTKEY_FUNC(hotkey_music, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_NOICON },
    { .action = HOTKEY_ALBUM_COVERS,
      .lang_id = LANG_ALBUM_COVERS,
      .func = HOTKEY_FUNC(hotkey_album_covers, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_NOSBS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_FILES,
      .lang_id = LANG_DIR_BROWSER,
      .func = HOTKEY_FUNC(hotkey_files, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
      .icon = Icon_file_view_menu },
    { .action = HOTKEY_THEME_OPTIONS,
      .lang_id = LANG_THEME_OPTIONS,
      .func = HOTKEY_FUNC(hotkey_theme_options, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_THEME_TOGGLE,
      .lang_id = LANG_THEME_TOGGLE,
      .func = HOTKEY_FUNC(theme_toggle_press, NULL),
      .return_code = ONPLAY_OK,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_NOTES,
      .lang_id = LANG_NOTES_LINER_NOTES,
      .func = HOTKEY_FUNC(hotkey_notes, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_NOSBS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_SPOKEN_SPEED,
      .lang_id = LANG_SPOKEN_WORD_SPEED,
      .func = HOTKEY_FUNC(hotkey_spoken_speed, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    /* Named here for the pickers; Now Playing runs it, as it stays there */
    { .action = HOTKEY_SCRUB,
      .lang_id = LANG_HOTKEY_SCRUB,
      .func = HOTKEY_FUNC(NULL, NULL),
      .return_code = ONPLAY_OK,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_NEXT_SOUND_PROFILE,
      .lang_id = LANG_SOUND_PROFILE_NEXT,
      .func = HOTKEY_FUNC(sound_profile_next, NULL),
      .return_code = ONPLAY_OK,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_RATING,
      .lang_id = LANG_MENU_SET_RATING,
      .func = HOTKEY_FUNC(hotkey_rating, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS,
      .icon = Icon_NOICON },
    { .action = HOTKEY_CONTEXT_MENU,
      .lang_id = LANG_ONPLAY_MENU_TITLE,
      .func = HOTKEY_FUNC(hotkey_execute_menu, NULL),
      .return_code = ONPLAY_FUNC_RETURN,
      .flags = HOTKEY_FLAG_WPS | HOTKEY_FLAG_TREE,
      .icon = Icon_Submenu },
};

const struct hotkey_assignment *get_hotkey(int action)
{
    for (size_t i = ARRAYLEN(hotkey_items) - 1; i < ARRAYLEN(hotkey_items); i--)
    {
        if (hotkey_items[i].action == action)
            return &hotkey_items[i];
    }
    return &hotkey_items[0]; /* no valid hotkey set, return HOTKEY_OFF*/
}

/* Execute the hotkey function, if listed */
static int execute_hotkey(int action)
{
    /* search assignment struct for a match for the hotkey setting */
    const struct hotkey_assignment *this_item = get_hotkey(action);

    /* run the associated function (with optional param), if any */
    const struct menu_func_param func = this_item->func;

    int func_return = ONPLAY_RELOAD_DIR;
    if (func.function != NULL)
    {
        if (func.param != NULL)
            func_return = (*func.function_w_param)(func.param);
        else
            func_return = (*func.function)();
    }
    const int return_code = this_item->return_code;

    if (return_code == ONPLAY_FUNC_RETURN)
        return func_return;  /* Use value returned by function */
    return return_code;      /* or return the associated value */
}

/* Theme Toggle's row, named for its option while it has one */
static const char *toggle_label;

static const char *hotkey_get_name(int selected_item, void *data,
                                   char *buffer, size_t buffer_len)
{
    (void)buffer; (void)buffer_len;
    const struct hotkey_assignment **hk_menu =
                (const struct hotkey_assignment**)data;
    if (hk_menu[selected_item]->action == HOTKEY_THEME_TOGGLE && toggle_label)
        return toggle_label;
    return ID2P(hk_menu[selected_item]->lang_id);
}

static int hotkey_get_talk(int selected_item, void *data)
{
    const struct hotkey_assignment **hk_menu =
                (const struct hotkey_assignment**)data;
    talk_id(hk_menu[selected_item]->lang_id, false);
    return 0;
}

static enum themable_icons hotkey_get_icon(int selected_item, void *data)
{
    const struct hotkey_assignment **hk_menu =
                (const struct hotkey_assignment**)data;
    return hk_menu[selected_item]->icon;
}

static const char *hotkey_choice_name(int item, void *data, char *buf,
                                      int len)
{
    return P2STR((const unsigned char *)
                 hotkey_get_name(item, data, buf, len));
}

static void hotkey_choice_speak(int item, void *data)
{
    hotkey_get_talk(item, data);
}

/* hotkey_run_menu(), with the title and whether Off is offered set apart */
static int hotkey_list(intptr_t flag, bool execute, int current_action,
                       int title_id, bool offer_off)
{
    const struct hotkey_assignment *hk_menu[ARRAYLEN(hotkey_items)];
    char *title = str(title_id);
    struct simplelist_info info;
    int selected = 0;
    int count = 0;

    toggle_label = flag & HOTKEY_FLAG_WPS ? theme_toggle_label() : NULL;
    for (size_t i = 0; i < ARRAYLEN(hotkey_items); i++)
    {
        hk_menu[i] = NULL; /*clear all the hk_menu entries prior to setting them */
        if (hotkey_items[i].action == HOTKEY_OFF && !offer_off)
            continue;
        /* Offered only with an option to change, or to show a button that
         * still has it */
        if (hotkey_items[i].action == HOTKEY_THEME_TOGGLE && !toggle_label
            && current_action != HOTKEY_THEME_TOGGLE)
            continue;
        if (hotkey_items[i].action == HOTKEY_NOTES
            && !global_settings.liner_notes && current_action != HOTKEY_NOTES)
            continue;
        /* A button's action only: from a menu there is no screen to scrub */
        if (hotkey_items[i].action == HOTKEY_SCRUB && execute)
            continue;
        if ((hotkey_items[i].flags & flag) == flag)
        {
            /* the menu cannot offer itself as one of its own entries */
            if (!execute || hotkey_items[i].action != HOTKEY_CONTEXT_MENU)
            {
                if (hotkey_items[i].action == current_action)
                    selected = count;
                hk_menu[count++] = &hotkey_items[i];
            }
        }
    }

    /* Choosing the button's action looks as every setting's choice does */
    if (!execute)
    {
        static const struct choice_card_ops ops = {
            .name  = hotkey_choice_name,
            .speak = hotkey_choice_speak,
        };
        int chosen = choice_card_run(title, count, selected,
                                     global_settings.list_wraparound, false,
                                     &ops, (void *)hk_menu);

        return chosen >= 0 ? hk_menu[chosen]->action : -1;
    }

    simplelist_info_init(&info, title, count, (void*)&hk_menu);
    info.get_name = hotkey_get_name;
    info.get_talk = hotkey_get_talk;
    info.selection = selected;
    info.get_icon = hotkey_get_icon;
    bool to_root = simplelist_show_list(&info);

    if (to_root)
        return ONPLAY_MAINMENU;
    if (info.selection < 0) /* canceled */
        return ONPLAY_RELOAD_DIR;
    return execute_hotkey(hk_menu[info.selection]->action);
}

int hotkey_run_menu(intptr_t flag, bool execute, int current_action)
{
    int title_id = LANG_ONPLAY_MENU_TITLE;

    if (flag & HOTKEY_FLAG_TREE)
        title_id = LANG_HOTKEY_FILE_BROWSER;
    else if (!execute)
        title_id = LANG_HOTKEY_WPS;
    return hotkey_list(flag, execute, current_action, title_id, !execute);
}

/* Assign a hotkey's action from the settings screens */
static int hotkey_menu_do_setting(int *setting, int flag, int title_id,
                                  bool offer_off)
{
    int sel = hotkey_list(flag, false, HK_CTX_GET(0, *setting), title_id,
                          offer_off);

    if (sel >= 0)
        *setting = HK_CTX_SET(0, sel);
    return sel;
}

/* Select is not offered Off, so the button always does something */
int wps_select_do_setting(void *param)
{
    (void)param;
    return hotkey_menu_do_setting(&global_settings.wps_select_action,
                                  HOTKEY_FLAG_WPS, LANG_WPS_SELECT_ACTION,
                                  false);
}

/* Only the actions that leave Now Playing, as Menu does everywhere else */
int wps_menu_do_setting(void *param)
{
    (void)param;
    return hotkey_menu_do_setting(&global_settings.wps_menu_action,
                                  HOTKEY_FLAG_WPS | HOTKEY_FLAG_LEAVES,
                                  LANG_WPS_MENU_ACTION, false);
}

/* Not offered Off: a long press that did nothing would look like a fault */
int wps_long_press_play_do_setting(void *param)
{
    (void)param;
    return hotkey_menu_do_setting(&global_settings.wps_long_press_play_action,
                                  HOTKEY_FLAG_WPS,
                                  LANG_WPS_LONG_PRESS_PLAY_ACTION, false);
}

int wps_context_menu_do_setting(void *param)
{
    (void)param;
    return hotkey_menu_do_setting(&global_settings.context_wps,
                                  HOTKEY_FLAG_WPS, LANG_HOTKEY_WPS, true);
}

int tree_context_menu_do_setting(void *param)
{
    (void)param;
    return hotkey_menu_do_setting(&global_settings.hotkey_tree,
                                  HOTKEY_FLAG_TREE, LANG_HOTKEY_FILE_BROWSER,
                                  true);
}

/* config.cfg stores each item by its english name -- see lang_id_to_english().
   Storing the numeric action instead would break as soon as the enum moved,
   and storing the translated name breaks on a language change. */

/* Names actions were saved under before they were renamed, so a config.cfg
   written then keeps its assignment. The last four are wps select action's
   choice words, found in older config.cfg files; its "files" and "lyrics"
   match the actions' own names. */
static const struct
{
    const char *name;
    int action;
} hotkey_old_names[] = {
    { "Add to Queue",       HOTKEY_INSERT },
    { "Shuffle into Queue", HOTKEY_INSERT_SHUFFLED },
    { "default",            HOTKEY_PREVIOUS_BROWSER },
    { "database",           HOTKEY_MUSIC },
    { "coverflow",          HOTKEY_ALBUM_COVERS },
    { "queue",              HOTKEY_VIEW_PLAYLIST },
    { "previous",           HOTKEY_PREVIOUS_SCREEN }, /* wps menu action */
    { "root",               HOTKEY_MAIN_MENU },       /* wps menu action */
};

/* Whole names only: "Play Later" is also the start of "Play Later Shuffled" */
static bool cfg_name_is(const char *st, size_t len, const char *name)
{
    return strlen(name) == len && strncasecmp(st, name, len) == 0;
}

void wps_context_menu_load_from_cfg(void *setting, char *value)
{
    int item = 0;
    int var = 0;
    char *st = value;
    char *end = value;
    while (*end != '\0' && item < 1)
    {
        end++;
        if (*end == ',' || *end == '\0')
        {
            st = skip_whitespace(st);
            if (end - st > 1)
            {
                for (size_t i = ARRAYLEN(hotkey_items) - 1;
                     i < ARRAYLEN(hotkey_items); i--)
                {
                    const char *this = lang_id_to_english(hotkey_items[i].lang_id);
                    if (cfg_name_is(st, end - st, this))
                    {
                        var |= HK_CTX_SET(item, hotkey_items[i].action);
                    }
                }
                for (size_t i = 0; i < ARRAYLEN(hotkey_old_names); i++)
                {
                    if (cfg_name_is(st, end - st, hotkey_old_names[i].name))
                        var |= HK_CTX_SET(item, hotkey_old_names[i].action);
                }
            }
            st = end + 1;
            item++;
        }
    }
    *(int*)setting = var;
}

char *wps_context_menu_write_to_cfg(void *setting, char *buf, int buf_len)
{
    int var = *(int*)setting;

    if (buf_len > 0)
        snprintf(buf, buf_len, "%s, ",
                 lang_id_to_english(get_hotkey(HK_CTX_GET(0, var))->lang_id));
    return buf;
}

void wps_context_menu_set_default(void *setting, void *defaultval)
{
    *(int*)setting = *(int*)defaultval;
}

bool wps_context_menu_is_changed(void *setting, void *defaultval)
{
    return *(int*)setting != *(int*)defaultval;
}

/* The menu a screen of its own shows for one of its items: the browser's
 * ways of playing it, with that screen's own rows among them. The rows are
 * the caller's, held only while the menu is up. */
static const struct context_menu_row *item_rows;
static int item_row_count;

/* data is the row's index into item_rows, plus CONTEXT_ROWS_MAX for a slot
 * under More */
static int item_row_index(const void *data)
{
    return (intptr_t)data % CONTEXT_ROWS_MAX;
}

static char *item_row_name(int selected_item, void *data,
                           char *buffer, size_t buffer_len)
{
    (void)selected_item; (void)buffer; (void)buffer_len;
    return str(item_rows[item_row_index(data)].lang_id);
}

static int item_row_speak(int selected_item, void *data)
{
    (void)selected_item;
    talk_id(item_rows[item_row_index(data)].lang_id, false);
    return 0;
}

static int item_row_run(void *data)
{
    /* read first: the row may open a menu of its own, with its own rows */
    const struct context_menu_row *row = &item_rows[item_row_index(data)];
    bool stays = row->stays;

    context_menu_result = row->run();
    if (!stays)
        ctx_done = true;
    return 0;
}

static int item_row_callback(int action,
                             const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    void *data = this_item->menu_get_name_and_icon->list_get_name_data;
    int i = item_row_index(data);

    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM &&
        (i >= item_row_count ||
         item_rows[i].more != ((intptr_t)data >= CONTEXT_ROWS_MAX)))
        return ACTION_EXIT_MENUITEM;
    return action;
}

#define ITEM_ROW(name, data)                                                \
    MENUITEM_FUNCTION_DYNTEXT_W_PARAM(name, 0, item_row_run, (void *)(data), \
                                      item_row_name, item_row_speak,        \
                                      (void *)(data), item_row_callback,    \
                                      Icon_NOICON)

ITEM_ROW(item_row_0, 0)
ITEM_ROW(item_row_1, 1)
ITEM_ROW(item_row_2, 2)
ITEM_ROW(item_row_3, 3)
ITEM_ROW(item_row_4, 4)
ITEM_ROW(item_row_5, 5)
ITEM_ROW(item_row_6, 6)
ITEM_ROW(item_row_7, 7)
ITEM_ROW(item_more_0, CONTEXT_ROWS_MAX + 0)
ITEM_ROW(item_more_1, CONTEXT_ROWS_MAX + 1)
ITEM_ROW(item_more_2, CONTEXT_ROWS_MAX + 2)
ITEM_ROW(item_more_3, CONTEXT_ROWS_MAX + 3)
ITEM_ROW(item_more_4, CONTEXT_ROWS_MAX + 4)
ITEM_ROW(item_more_5, CONTEXT_ROWS_MAX + 5)
ITEM_ROW(item_more_6, CONTEXT_ROWS_MAX + 6)
ITEM_ROW(item_more_7, CONTEXT_ROWS_MAX + 7)

MAKE_ONPLAYMENU( item_more_menu, ID2P(LANG_MORE),
           submenu_callback, Icon_NOICON,
           &bk_play_item, &bk_later_item, &bk_first_item, &bk_last_item,
           &book_cat_menu,
           &replace_more_pl_item, &replace_shuf_more_pl_item,
           &i_shuf_pl_item, &i_last_shuf_pl_item, &queue_menu,
           &item_more_0, &item_more_1, &item_more_2, &item_more_3,
           &item_more_4, &item_more_5, &item_more_6, &item_more_7,
         );

MAKE_ONPLAYMENU_TITLED( item_menu,
           context_menu_callback, Icon_NOICON,
           &replace_pl_item, &replace_shuf_pl_item,
           &i_pl_item, &i_first_pl_item, &i_last_pl_item,
           &item_row_0, &item_row_1, &item_row_2, &item_row_3,
           &item_row_4, &item_row_5, &item_row_6, &item_row_7,
           &cat_playlist_menu,
           &rating_item,
           &go_to_album_item, &go_to_artist_item,
           &go_to_podcast_item, &go_to_audiobook_item, &go_to_author_item,
           &item_more_menu,
         );

/* ---- rows hidden from each kind of menu ----------------------------------
 *
 * Each kind is a layout (settings/menu_layout.c), hide only. A row is named by
 * its key, so the same row can be hidden from an album's menu and left on a
 * track's, and a screen's own rows can be hidden as the browser's are. What
 * cannot be hidden is what keeps a menu from emptying -- the Info row and the
 * rows that play -- so those are not listed. Each kind's rows are in the order
 * its editor shows them. A row is found in the menu by its label. */

#define ROW(key, lang) { LAYOUT_KEY(key), lang, 0 }

static const struct layout_row now_playing_rows[] = {
    ROW("shuffle", LANG_SHUFFLE), ROW("repeat", LANG_REPEAT),
    ROW("rating", LANG_MENU_SET_RATING), ROW("gotoalbum", LANG_GO_TO_ALBUM),
    ROW("gotoartist", LANG_GO_TO_ARTIST),
    ROW("gotopodcast", LANG_GO_TO_PODCAST),
    ROW("gotobook", LANG_GO_TO_AUDIOBOOK), ROW("gotoauthor", LANG_GO_TO_AUTHOR),
    ROW("lyrics", LANG_LYRICS), ROW("linernotes", LANG_NOTES_LINER_NOTES),
    ROW("biography", LANG_NOTES_BIOGRAPHY),
    ROW("soundmix", LANG_SOUND_MIX), ROW("curplaylist", LANG_CURRENT_PLAYLIST),
    ROW("addtolist", LANG_ADD_TO_PL),
    /* Shown only while the theme has options that change without a reload */
    { LAYOUT_KEY("themeoptions"), LANG_THEME_OPTIONS, LAYOUT_OFF },
#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
    ROW("connection", LANG_CHANGE_CONNECTION),
#endif
    ROW("power", LANG_POWER),
    ROW("showinfiles", LANG_SHOW_IN_FILES), ROW("viewart", LANG_VIEW_ALBUMART),
    ROW("winddown", LANG_WINDDOWN), ROW("bookmarks", LANG_BOOKMARK_MENU),
    ROW("cuesheet", LANG_BROWSE_CUESHEET), ROW("chapters", LANG_BROWSE_CHAPTERS),
    ROW("equalizer", LANG_EQUALIZER), ROW("sound", LANG_SOUND_SETTINGS),
    ROW("playback", LANG_PLAYBACK), ROW("delete", LANG_DELETE),
};
static const struct layout_row track_rows[] = {
    ROW("addtolist", LANG_ADD_TO_PL), ROW("curplaylist", LANG_CURRENT_PLAYLIST),
    ROW("soundmix", LANG_SOUND_MIX), ROW("winddown", LANG_WINDDOWN),
    ROW("rating", LANG_MENU_SET_RATING), ROW("gotoalbum", LANG_GO_TO_ALBUM),
    ROW("gotoartist", LANG_GO_TO_ARTIST),
    ROW("gotopodcast", LANG_GO_TO_PODCAST),
    ROW("gotobook", LANG_GO_TO_AUDIOBOOK), ROW("gotoauthor", LANG_GO_TO_AUTHOR),
    ROW("paste", LANG_PASTE), ROW("queue", LANG_QUEUE_MENU),
    ROW("showinfiles", LANG_SHOW_IN_FILES), ROW("shortcut", LANG_ADD_TO_FAVES),
    ROW("rename", LANG_RENAME), ROW("cut", LANG_CUT), ROW("copy", LANG_COPY),
    ROW("delete", LANG_DELETE), ROW("newfolder", LANG_CREATE_DIR),
    ROW("selectmany", LANG_SELECT_MANY),
};
static const struct layout_row album_rows[] = {
    ROW("addtolist", LANG_ADD_TO_PL), ROW("curplaylist", LANG_CURRENT_PLAYLIST),
    ROW("soundmix", LANG_SOUND_MIX), ROW("rating", LANG_MENU_SET_ALBUM_RATING),
    ROW("gotoartist", LANG_GO_TO_ARTIST),
    ROW("linernotes", LANG_NOTES_LINER_NOTES),
    ROW("biography", LANG_NOTES_BIOGRAPHY), ROW("mentions", LANG_NOTES_MENTIONS),
    ROW("addshuffled", LANG_ADD_SHUFFLED),
    ROW("lastshuffled", LANG_PLAY_LAST_SHUFFLED), ROW("queue", LANG_QUEUE_MENU),
    ROW("soundalbum", LANG_SOUND_ALBUM), ROW("progress", LANG_LISTEN_PROGRESS),
    ROW("showinfiles", LANG_SHOW_IN_FILES),
};
static const struct layout_row artist_rows[] = {
    ROW("addtolist", LANG_ADD_TO_PL), ROW("curplaylist", LANG_CURRENT_PLAYLIST),
    ROW("biography", LANG_NOTES_BIOGRAPHY), ROW("mentions", LANG_NOTES_MENTIONS),
    ROW("addshuffled", LANG_ADD_SHUFFLED),
    ROW("lastshuffled", LANG_PLAY_LAST_SHUFFLED), ROW("queue", LANG_QUEUE_MENU),
    ROW("progress", LANG_LISTEN_PROGRESS), ROW("showinfiles", LANG_SHOW_IN_FILES),
};
static const struct layout_row folder_rows[] = {
    ROW("view", LANG_VIEW), ROW("addtolist", LANG_ADD_TO_PL),
    ROW("curplaylist", LANG_CURRENT_PLAYLIST), ROW("soundmix", LANG_SOUND_MIX),
    ROW("soundalbum", LANG_SOUND_ALBUM), ROW("paste", LANG_PASTE),
    ROW("addshuffled", LANG_ADD_SHUFFLED),
    ROW("lastshuffled", LANG_PLAY_LAST_SHUFFLED), ROW("queue", LANG_QUEUE_MENU),
    ROW("shortcut", LANG_ADD_TO_FAVES), ROW("rename", LANG_RENAME),
    ROW("cut", LANG_CUT), ROW("copy", LANG_COPY), ROW("delete", LANG_DELETE),
    ROW("deletedir", LANG_DELETE_DIR), ROW("newfolder", LANG_CREATE_DIR),
    ROW("backdrop", LANG_SET_AS_BACKDROP), ROW("setas", LANG_SET_AS),
    ROW("selectmany", LANG_SELECT_MANY),
};
static const struct layout_row audiobook_rows[] = {
    ROW("markas", LANG_BOOK_MARK_AS), ROW("liststats", LANG_LISTENING_STATS),
    ROW("addtolist", LANG_ADD_TO_PL), ROW("curplaylist", LANG_CURRENT_PLAYLIST),
    ROW("queue", LANG_QUEUE_MENU), ROW("showinfiles", LANG_SHOW_IN_FILES),
};
static const struct layout_row podcast_rows[] = {
    ROW("markas", LANG_BOOK_MARK_AS), ROW("markolder", LANG_PODCAST_MARK_OLDER),
    ROW("markall", LANG_PODCAST_MARK_ALL),
    ROW("delplayed", LANG_PODCAST_DELETE_PLAYED),
    ROW("liststats", LANG_LISTENING_STATS), ROW("addtolist", LANG_ADD_TO_PL),
    ROW("curplaylist", LANG_CURRENT_PLAYLIST), ROW("queue", LANG_QUEUE_MENU),
    ROW("showinfiles", LANG_SHOW_IN_FILES),
    ROW("delallplayed", LANG_PODCAST_DELETE_ALL_PLAYED),
};
/* Books' own menu, in ebook_shelf.c: Book Info is the row that stays */
static const struct layout_row book_rows[] = {
    ROW("markas", LANG_BOOK_MARK_AS), ROW("chapters", LANG_BROWSE_CHAPTERS),
    ROW("readstats", LANG_READING_STATS),
    ROW("showinfiles", LANG_SHOW_IN_FILES), ROW("bookmarks", LANG_BOOKMARK_MENU),
};
/* The radio's: Stations and Track Info stay */
static const struct layout_row radio_rows[] = {
    ROW("rating", LANG_MENU_SET_RATING), ROW("gotoalbum", LANG_GO_TO_ALBUM),
    ROW("gotoartist", LANG_GO_TO_ARTIST), ROW("lyrics", LANG_LYRICS),
    ROW("linernotes", LANG_NOTES_LINER_NOTES),
    ROW("biography", LANG_NOTES_BIOGRAPHY),
#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
    ROW("connection", LANG_CHANGE_CONNECTION),
#endif
    ROW("power", LANG_POWER),
    ROW("addtolist", LANG_ADD_TO_PL),
    { LAYOUT_KEY("themeoptions"), LANG_THEME_OPTIONS, LAYOUT_OFF },
    ROW("viewart", LANG_VIEW_ALBUMART), ROW("equalizer", LANG_EQUALIZER),
    ROW("sound", LANG_SOUND_SETTINGS),
};
#undef ROW

#define KIND(k, label, rows)                                                 \
    [k] = { label, { rows, ARRAYLEN(rows), false,                            \
                     &global_settings.context_layout[k], NULL, 0 } }

static const struct {
    int lang_id;
    struct menu_layout layout;
} kinds[CONTEXT_KINDS] = {
    KIND(CONTEXT_KIND_NOW_PLAYING, LANG_NOW_PLAYING_MENU, now_playing_rows),
    KIND(CONTEXT_KIND_TRACK, LANG_TRACK_MENU, track_rows),
    KIND(CONTEXT_KIND_ALBUM, LANG_ALBUM_MENU, album_rows),
    KIND(CONTEXT_KIND_ARTIST, LANG_ARTIST_MENU, artist_rows),
    KIND(CONTEXT_KIND_FOLDER, LANG_FOLDER_MENU, folder_rows),
    KIND(CONTEXT_KIND_AUDIOBOOK, LANG_AUDIOBOOK_MENU, audiobook_rows),
    KIND(CONTEXT_KIND_PODCAST, LANG_PODCAST_MENU, podcast_rows),
    KIND(CONTEXT_KIND_BOOK, LANG_BOOK_MENU, book_rows),
    KIND(CONTEXT_KIND_RADIO, LANG_RADIO_MENU, radio_rows),
};
#undef KIND

_Static_assert(CONTEXT_KINDS == CONTEXT_MENU_KINDS,
               "one layout per kind of context menu");
_Static_assert(ARRAYLEN(now_playing_rows) <= LAYOUT_MAX_ROWS
               && ARRAYLEN(track_rows) <= LAYOUT_MAX_ROWS
               && ARRAYLEN(folder_rows) <= LAYOUT_MAX_ROWS,
               "a kind's rows must fit a layout");

int context_menu_kind_label(int kind)
{
    return kinds[kind].lang_id;
}

const struct menu_layout *context_menu_kind_layout(int kind)
{
    return &kinds[kind].layout;
}

/* The kind of the menu that is up, or -1 */
static int ctx_kind = -1;

/* What the selection is, as far as hiding goes. A screen's own item that is
 * not a track or a book is taken for an album: covers, guests and the like
 * all play a set of tracks, as an album's menu does. */
static int selected_kind(void)
{
    if (ctx_radio)
        return CONTEXT_KIND_RADIO;
    if (selected_file.context == CONTEXT_WPS)
        return CONTEXT_KIND_NOW_PLAYING;
    if (selected_file.context == CONTEXT_ID3DB
        && browser_db_list_spoken_kind(browser_get_context()) == 2)
        return CONTEXT_KIND_PODCAST;
    if (ctx_in_order)
        return CONTEXT_KIND_AUDIOBOOK;
    if ((selected_file.attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO)
        return CONTEXT_KIND_TRACK;
    if (selected_file.context == CONTEXT_ID3DB)
        return browser_db_current_scope() == BROWSER_DB_SCOPE_ALBUM
               ? CONTEXT_KIND_ALBUM : CONTEXT_KIND_ARTIST;
    if (selected_file.context == CONTEXT_STD)
        return CONTEXT_KIND_ALBUM;
    return CONTEXT_KIND_FOLDER;
}

/* The label a row is known by: a setting's name, a fixed label, or for the
 * two kinds of dynamic row that can be hidden, the label behind them */
static int row_lang_id(const struct menu_item_ex *row)
{
    int type = row->flags & MENU_TYPE_MASK;

    if (type == MT_SETTING || type == MT_SETTING_W_TEXT)
    {
        const struct settings_list *s = find_setting(row->variable);
        return s ? s->lang_id : -1;
    }
    if (row->flags & MENU_HAS_DESC)
        return P2ID(row->callback_and_desc->desc);
    if (row->flags & MENU_DYNAMIC_DESC)
    {
        const struct menu_get_name_and_icon *d = row->menu_get_name_and_icon;

        if (row == &notes_item || row == &album_notes_item)
            return context_menu_notes_label(notes_have);
        if (d->list_get_name == item_row_name)
        {
            int i = item_row_index(d->list_get_name_data);
            return i < item_row_count ? item_rows[i].lang_id : -1;
        }
    }
    return -1;
}

/* The row's bit in its kind's mask, or -1 for a row that cannot be hidden */
static int row_bit(int kind, const struct menu_item_ex *row)
{
    int lang_id;

    if (kind < 0)
        return -1;
    lang_id = row_lang_id(row);
    for (int i = 0; i < kinds[kind].layout.count; i++)
    {
        if (kinds[kind].layout.rows[i].lang_id == lang_id)
            return i;
    }
    return -1;
}

bool context_menu_row_hidden(int kind, int lang_id)
{
    const struct menu_layout *l = &kinds[kind].layout;

    for (int i = 0; i < l->count; i++)
        if (l->rows[i].lang_id == lang_id)
            return layout_hidden(l, i);
    return false;
}

/* A notes row is named for what the selection has, which its own callback
 * finds out: it asks notes_label_hidden() then, and is let through here */
static bool notes_label_hidden(int lang_id)
{
    return ctx_kind >= 0 && context_menu_row_hidden(ctx_kind, lang_id);
}

static bool row_hidden(const struct menu_item_ex *row)
{
    if (row == &notes_item || row == &album_notes_item)
        return false;
    return notes_label_hidden(row_lang_id(row));
}

static bool row_hideable(const struct menu_item_ex *row)
{
    return row_bit(ctx_kind, row) >= 0;
}

/* Only ever called for a row row_hideable() has passed */
static void row_hide(const struct menu_item_ex *row)
{
    layout_set_hidden(&kinds[ctx_kind].layout, row_bit(ctx_kind, row), true);
    settings_save();
}

static const struct menu_row_hiding row_hiding = {
    .hidden = row_hidden,
    .hideable = row_hideable,
    .hide = row_hide,
};

/* Whether the row just run has finished the menu: one that leaves sets a
 * result, an action done in place sets ctx_done, and a menu opened inside
 * the row has replaced the selection. Back from anything else returns to
 * the menu, Now Playing's acting on the track playing by then. */
static bool row_finished(void)
{
    struct mp3entry *id3;

    if (context_menu_result != ONPLAY_OK || ctx_done
        || ctx_selections != ctx_seen)
        return true;
    if (selected_file.context == CONTEXT_WPS
        && (id3 = audio_current_track()) != NULL)
    {
        strmemccpy(selected_file.buf, id3->path, MAX_PATH);
        selected_file.path = selected_file.buf;
    }
    return false;
}

/* Around every do_menu() of a context menu, once the selection is known */
static void ctx_menu_begin(void)
{
    ctx_kind = selected_kind();
    ctx_done = false;
    ctx_seen = ctx_selections;
    menu_set_row_hiding(&row_hiding);
    menu_set_row_finished(row_finished);
}

/* Uninstalled outright: a menu open beneath this one, whose selection this
 * one replaced, closes after the row that opened it */
static void ctx_menu_end(void)
{
    menu_set_row_hiding(NULL);
    menu_set_row_finished(NULL);
    ctx_kind = -1;
}

/* config.cfg: one line per kind, a layout (settings/menu_layout.c). A line
 * with a capital letter or a '+' names rows by their English labels instead
 * of keys: a label hides its row, '+label' shows one hidden by default. It is
 * written back with keys. */
static const struct menu_layout *setting_layout(void *setting)
{
    return &kinds[(struct layout_state *)setting
                  - global_settings.context_layout].layout;
}

static void load_labels(const struct menu_layout *l, char *value)
{
    char *save, *name;

    for (name = strtok_r(value, ",", &save); name;
         name = strtok_r(NULL, ",", &save))
    {
        bool shown;

        name = skip_whitespace(name);
        shown = (*name == '+');
        if (shown)
            name++;
        for (int i = 0; i < l->count; i++)
            if (!strcasecmp(name, lang_id_to_english(l->rows[i].lang_id)))
                layout_set_hidden(l, i, !shown);
    }
}

void context_hidden_load_from_cfg(void *setting, char *value)
{
    const struct menu_layout *l = setting_layout(setting);

    for (const char *c = value; *c; c++)
    {
        if (*c == '+' || isupper((unsigned char)*c))
        {
            layout_reset(l);
            load_labels(l, value);
            return;
        }
    }
    layout_parse(l, value);
}

char *context_hidden_write_to_cfg(void *setting, char *buf, int buf_len)
{
    return layout_format(setting_layout(setting), buf, buf_len);
}

bool context_hidden_is_changed(void *setting, void *defaultval)
{
    (void)defaultval;
    return !layout_is_default(setting_layout(setting));
}

void context_hidden_set_default(void *setting, void *defaultval)
{
    (void)defaultval;
    layout_reset(setting_layout(setting));
}


int context_menu_show_item(const char *path, int attr, bool in_order,
                           bool go_to,
                           bool (*playlist_insert_cb)(int position, bool queue,
                                                      bool create_new),
                           int (*add_to_pl_cb)(const char *playlist,
                                               bool new_playlist),
                           const struct context_menu_row *rows, int count)
{
    context_menu_result = ONPLAY_OK;
    selected_file_set(CONTEXT_STD, path, attr);
    ctx_in_order = in_order;
    ctx_go_to = go_to;
    ctx_current_playlist_insert = playlist_insert_cb;
    ctx_add_to_playlist = add_to_pl_cb;
    item_rows = rows;
    item_row_count = MIN(count, CONTEXT_ROWS_MAX);

    push_current_activity(ACTIVITY_CONTEXTMENU);
    ctx_menu_begin();
    if (do_menu(&item_menu, NULL, NULL, false) == MENU_ATTACHED_USB)
        context_menu_result = ONPLAY_MAINMENU;
    ctx_menu_end();
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();

    item_row_count = 0;
    return context_menu_result;
}

/* The item a context menu or hotkey acts on */
static void context_menu_select(char *file, int attr, int from_context)
{
    context_menu_result = ONPLAY_OK;
    ctx_current_playlist_insert = NULL;
    ctx_go_to = true;
    selected_file_set(from_context, NULL, attr);
    ctx_in_order = from_context == CONTEXT_ID3DB && in_book_list();

    if (from_context == CONTEXT_ID3DB)
    {
        ctx_add_to_playlist = browser_db_add_to_playlist;
        if (file != NULL)
        {
            /* add a leading slash so that catalog_add_to_a_playlist
               later prefills the name when creating a new playlist */
            snprintf(selected_file.buf, MAX_PATH, "/%s", file);
            selected_file.path = selected_file.buf;
        }
    }
   else
    {
        ctx_add_to_playlist = NULL;
        if (file != NULL)
        {
            strmemccpy(selected_file.buf, file, MAX_PATH);
            selected_file.path = selected_file.buf;
        }

    }
}

int context_menu_wps_hotkey(char *file, int act)
{
    context_menu_select(file, FILE_ATTR_AUDIO, CONTEXT_WPS);
    return execute_hotkey(act);
}

int context_menu_show_radio(char *file)
{
    int ret;

    ctx_radio = true;
    ret = context_menu_show(file, FILE_ATTR_AUDIO, CONTEXT_WPS, false,
                            ONPLAY_NO_CUSTOMACTION);
    ctx_radio = false;
    return ret;
}

int context_menu_show(char* file, int attr, int from_context, bool hotkey, int customaction)
{
    const struct menu_item_ex *menu;
    int menu_selection;

    context_menu_select(file, attr, from_context);
    /* Now Playing's buttons run through context_menu_wps_hotkey() */
    if (hotkey)
        return execute_hotkey(global_settings.hotkey_tree & HK_CTX_MASK);
    if (customaction == ONPLAY_CUSTOMACTION_SHUFFLE_SONGS)
    {
        /* starts now, rather than behind the track playing (an audiobook
         * chapter can be an hour) as the Replace actions keep it */
        int returnCode = add_to_playlist(&addtopl_shuffle_songs);
        if (returnCode == 1)
            /* User did not want to erase his current playlist, so let's show again the database main menu */
            return ONPLAY_RELOAD_DIR;
        return ONPLAY_START_PLAY;
    }

    push_current_activity(ACTIVITY_CONTEXTMENU);
    if (ctx_radio)
        menu = &radio_context_menu;
    else if (from_context == CONTEXT_WPS)
        menu = &wps_context_menu;
    else
        menu = &browser_context_menu;
    ctx_menu_begin();
    menu_selection = do_menu(menu, NULL, NULL, false);
    ctx_menu_end();

    if (get_current_activity() == ACTIVITY_CONTEXTMENU) /* Activity may have been      */
        pop_current_activity();                         /* popped already by menu item */


    if (menu_selection == GO_TO_WPS)
        return ONPLAY_START_PLAY;
    if (menu_selection == GO_TO_ROOT)
        return ONPLAY_MAINMENU;
    if (menu_selection == GO_TO_MAINMENU)
        return ONPLAY_MAINMENU;
    if (menu_selection == MENU_ATTACHED_USB)
        return ONPLAY_MAINMENU;
    if (menu_selection == GO_TO_PLAYLIST_VIEWER)
        return ONPLAY_PLAYLIST;
    if (menu_selection == GO_TO_PLUGIN)
        return ONPLAY_PLUGIN;

    return context_menu_result;
}
