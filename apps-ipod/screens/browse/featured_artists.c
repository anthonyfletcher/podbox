/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Featured artists: the guests the library credits, and their tracks.
 *
 * Two lists over the table in database/db_featured.c -- the names it holds,
 * and the tracks recorded against one of them. Nothing here reads a tag file
 * to find a credit; that is done once, and this is what looks at the result.
 *
 * The tracks do need the database: the table records a master-index id per
 * credit and nothing else, because a title and an album artist are strings
 * the table would otherwise have to hold a second copy of. So a track list
 * retrieves its rows when it opens, into the app buffer, and gives it back
 * whenever the list goes down, since a context menu can reach screens that
 * claim it.
 *
 * Parts, in order:
 *   - the guest list, in name order
 *   - one guest's tracks: retrieving the rows, and drawing them
 *   - playing what the list shows, and the context menus
 *   - the two ways in: every guest, and one artist's guest appearances
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "cpu.h"                     /* cpu_boost */
#include "file.h"                    /* MAX_PATH */
#include "lang.h"
#include "system/collate.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "input/action.h"
#include "settings/settings.h"
#include "system/activity.h"
#include "system/app_buffer.h"       /* where the track rows are read into */
#include "system/app_util.h"         /* warn_on_pl_erase */
#include "database/tagcache.h"
#include "database/db_featured.h"
#include "database/db_names.h"
#include "metadata/art_name.h"         /* a guest's picture, by name */
#include "screens/browse/browser.h"    /* art rows, as the browser's */
#include "screens/browse/browser_db.h"
#include "playlist/playlist.h"
#include "screens/context_menu.h"
#include "system/strutil.h"          /* open_utf8 */
#include "dir.h"                     /* ATTR_DIRECTORY */
#include "files/filetypes.h"         /* FILE_ATTR_AUDIO */
#include "root_menu.h"
#include "featured_artists.h"

/* Tracks one guest's list will show. The table holds at most
 * DB_FEATURED_PAIR_MAX credits in total, so this only bites on a guest who
 * has more of the library to themselves than anyone is likely to; the rest
 * are dropped from the list and from what it plays. */
#define TRACKS_MAX 256

/* ------------------------------------------------------------------ *
 * the guest list                                                     *
 * ------------------------------------------------------------------ */

/* The guests in name order. The table itself is in discovery order -- which
 * is the order the tag files happened to be crawled in -- and the pairs index
 * into it by position, so it is this that is sorted rather than the table. */
static uint16_t order[DB_FEATURED_GUEST_MAX];
static int order_ct;

static int compare_guests(const void *a, const void *b)
{
    const char *na = db_featured_name(*(const uint16_t *)a);
    const char *nb = db_featured_name(*(const uint16_t *)b);

    return global_settings.interpret_numbers ? collate_natcmp(na, nb)
                                             : collate_cmp(na, nb);
}

static void sort_guests(void)
{
    order_ct = MIN(db_featured_count(), DB_FEATURED_GUEST_MAX);

    for (int i = 0; i < order_ct; i++)
        order[i] = (uint16_t)i;

    qsort(order, order_ct, sizeof(*order), compare_guests);
}

static const char *guest_get_name(int n, void *data, char *buffer,
                                  size_t buffer_len)
{
    int g = order[n];

    (void)data;
    snprintf(buffer, buffer_len, "%s (%d)", db_featured_name(g),
             db_featured_track_count(g));
    return buffer;
}

/* A guest's picture is keyed by their name, as any artist's is */
static unsigned int guest_art_hash(int n, void *data)
{
    (void)data;
    return n >= 0 && n < order_ct ? art_name_hash(db_featured_name(order[n]))
                                  : 0;
}

static const struct bitmap *guest_get_albumart(int n, void *data,
                                               struct dim *size,
                                               const struct img_filter *filter,
                                               uint32_t filter_hash)
{
    return browser_art_row(n, data, guest_art_hash, size, filter,
                           filter_hash);
}

static enum list_row_kind guest_get_kind(int n, void *data)
{
    (void)n;
    (void)data;
    return LIST_ROW_CONTAINER;
}

static enum list_row_kind track_get_kind(int n, void *data)
{
    (void)n;
    (void)data;
    return LIST_ROW_TRACK;
}

/* The row a context press was on, or -1. A list callback can only end the
 * list, not say why, and the menu runs once the list is down. */
static int pending_row = -1;

static int context_action_cb(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_CONTEXT)
    {
        pending_row = gui_synclist_get_sel_pos(lists);
        return ACTION_STD_CANCEL;
    }
    return action;
}

/* ------------------------------------------------------------------ *
 * one guest's tracks                                                 *
 * ------------------------------------------------------------------ */

static int32_t track_id[TRACKS_MAX];
/* Offsets into the borrowed arena, which is the whole app buffer and far
 * larger than 64K -- so these are not uint16_t as the table's own are. */
static uint32_t track_off[TRACKS_MAX];
static int track_ct;
static const char *track_rows;

/* Fill the arena with "Title - Album Artist" per track, and track_off with
 * where each landed. Returns how many fitted, which is the length of the list
 * from here on -- a row with no text is worse than a shorter list. */
static int read_track_rows(char *arena, size_t arena_sz)
{
    struct tagcache_search tcs;
    char title[TAGCACHE_BUFSZ];
    char artist[TAGCACHE_BUFSZ];
    static char joint[TAGCACHE_BUFSZ];  /* off the stack */
    size_t used = 0;
    int ct = 0;

    if (!tagcache_search(&tcs, tag_title))
        return 0;

    for (int i = 0; i < track_ct; i++)
    {
        size_t avail = arena_sz - used;
        int len;

        if (!tagcache_retrieve(&tcs, track_id[i], tag_title,
                               title, sizeof(title)))
            continue;
        if (!tagcache_retrieve(&tcs, track_id[i], tag_albumartist,
                               artist, sizeof(artist)))
            artist[0] = '\0';

        if (artist[0])
            len = snprintf(arena + used, avail, "%s - %s", title,
                           db_names_display(artist, joint, sizeof(joint)));
        else
            len = snprintf(arena + used, avail, "%s", title);

        /* snprintf reports what it would have written, so this is the test
         * for the row having fitted whole rather than for an error. */
        if (len < 0 || (size_t)len >= avail)
            break;

        track_off[ct] = (uint32_t)used;
        track_id[ct] = track_id[i];      /* close the gaps left by a failed
                                          * retrieve, so the ids still line up
                                          * with the rows */
        used += (size_t)len + 1;
        ct++;
    }

    tagcache_search_finish(&tcs);
    return ct;
}

static const char *track_get_name(int n, void *data, char *buffer,
                                  size_t buffer_len)
{
    (void)data;
    (void)buffer;
    (void)buffer_len;
    return track_rows + track_off[n];
}

/* ------------------------------------------------------------------ *
 * playing it                                                         *
 * ------------------------------------------------------------------ */

/* Everything the list showed, starting at the row chosen -- so a guest's
 * appearances play on through one another rather than stopping after one.
 *
 * The paths are not in the table: the filename is the one tag the ramcache
 * does not hold as a string, so each is retrieved here, needing no buffer
 * beyond the one path. */
static int play_from(int start)
{
    struct tagcache_search tcs;
    struct playlist_insert_context context;
    char path[MAX_PATH];
    int added = 0, start_index = 0;

    if (!warn_on_pl_erase())
        return GO_TO_PREVIOUS;
    if (playlist_create(NULL, NULL) < 0)
        return GO_TO_PREVIOUS;

    cpu_boost(true);

    if (!tagcache_search(&tcs, tag_filename))
    {
        cpu_boost(false);
        splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
        return GO_TO_PREVIOUS;
    }
    if (playlist_insert_context_create(NULL, &context, PLAYLIST_INSERT_LAST,
                                       false, false) < 0)
    {
        /* create() keeps the playlist lock even when it fails;
         * release() is the only thing that gives it back. */
        playlist_insert_context_release(&context);
        tagcache_search_finish(&tcs);
        cpu_boost(false);
        return GO_TO_PREVIOUS;
    }

    for (int i = 0; i < track_ct; i++)
    {
        if (!tagcache_retrieve(&tcs, track_id[i], tag_filename,
                               path, sizeof(path)))
            continue;
        if (playlist_insert_context_add(&context, path) < 0)
            break;
        /* Where the chosen row ended up, which is not i once a track has
         * failed to resolve. */
        if (i == start)
            start_index = added;
        added++;
    }

    playlist_insert_context_release(&context);
    tagcache_search_finish(&tcs);
    cpu_boost(false);

    if (added <= 0)
        return GO_TO_PREVIOUS;

    playlist_start(start_index, 0, 0);
    return GO_TO_WPS;
}

/* Every track in track_id[], to the insert context's position */
static bool insert_tracks(int position, bool queue, bool create_new)
{
    struct tagcache_search tcs;
    struct playlist_insert_context context;
    char path[MAX_PATH];
    int added = 0;

    (void)create_new;
    if (!tagcache_search(&tcs, tag_filename))
        return false;
    if (playlist_insert_context_create(NULL, &context, position, queue,
                                       false) < 0)
    {
        playlist_insert_context_release(&context);
        tagcache_search_finish(&tcs);
        return false;
    }

    cpu_boost(true);
    for (int i = 0; i < track_ct; i++)
    {
        if (tagcache_retrieve(&tcs, track_id[i], tag_filename,
                              path, sizeof(path))
            && playlist_insert_context_add(&context, path) >= 0)
            added++;
    }
    cpu_boost(false);

    playlist_insert_context_release(&context);
    tagcache_search_finish(&tcs);
    return added > 0;
}

/* Every track in track_id[], written to a playlist file. A failed write
 * removes a new playlist and cuts an existing one back to where this began. */
static int write_tracks(const char *playlist, bool new_playlist)
{
    struct tagcache_search tcs;
    char path[MAX_PATH];
    int fd, written = 0;
    off_t start = 0;
    bool failed = false;

    if (!tagcache_search(&tcs, tag_filename))
        return -1;
    fd = new_playlist ? open_utf8(playlist, O_CREAT | O_WRONLY | O_TRUNC)
                      : open(playlist, O_CREAT | O_WRONLY | O_APPEND, 0666);
    if (fd < 0)
    {
        tagcache_search_finish(&tcs);
        return -1;
    }
    if (!new_playlist)
        start = lseek(fd, 0, SEEK_END);
    for (int i = 0; i < track_ct; i++)
    {
        if (!tagcache_retrieve(&tcs, track_id[i], tag_filename,
                               path, sizeof(path)))
            continue;
        if (fdprintf(fd, "%s\n", path) != (int)strlen(path) + 1)
        {
            failed = true;
            break;
        }
        written++;
    }
    if (failed && !new_playlist)
        ftruncate(fd, start);
    if (close(fd) < 0)
        failed = true;
    if (failed && new_playlist)
        remove(playlist);
    tagcache_search_finish(&tcs);
    return written > 0 && !failed ? 0 : -1;
}

/* Where a context menu sent us, as the screen code the shelf leaves for, or
 * GO_TO_PREVIOUS to stay */
static int menu_go_to(int ret)
{
    switch (ret)
    {
        case ONPLAY_START_PLAY:
            return GO_TO_WPS;
        case ONPLAY_MAINMENU:
            return GO_TO_ROOT;
        case ONPLAY_GO_TO_LIBRARY:
            return GO_TO_ALBUM_COVERS_TRACKS;
        case ONPLAY_REVEAL_FILE:
            return GO_TO_FILEBROWSER;
        default:
            return GO_TO_PREVIOUS;
    }
}

/* One track's menu, the browser's for any track */
static int track_menu(int row)
{
    struct tagcache_search tcs;
    char path[MAX_PATH];
    bool got = false;

    if (tagcache_search(&tcs, tag_filename))
    {
        got = tagcache_retrieve(&tcs, track_id[row], tag_filename,
                                path, sizeof(path));
        tagcache_search_finish(&tcs);
    }
    if (!got)
    {
        splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
        return GO_TO_PREVIOUS;
    }

    return menu_go_to(context_menu_show_item(path, FILE_ATTR_AUDIO, false,
                                             true, NULL, NULL, NULL, 0));
}

/* The guest the open menu is about */
static int menu_guest;

/* A guest who is also an album artist has somewhere else to be: their own
 * albums. Most guests have none, which is the reason this feature exists. */
static int guest_go_to_artist(void)
{
    browser_db_enter_artist_albums_on_next_load(
        db_featured_artist_seek(menu_guest), db_featured_name(menu_guest));
    return ONPLAY_GO_TO_LIBRARY;
}

/* A guest's menu: their appearances to play or queue, as an album's tracks
 * are */
static int guest_menu(int g)
{
    static const struct context_menu_row rows[] = {
        { LANG_GO_TO_ARTIST, guest_go_to_artist, false, false },
    };
    char name[MAX_PATH];

    menu_guest = g;
    track_ct = db_featured_track_ids(g, track_id, TRACKS_MAX);
    if (track_ct == 0)
        return GO_TO_PREVIOUS;

    /* Led by a slash, as the browser does, so a new playlist is offered the
     * guest's name */
    snprintf(name, sizeof(name), "/%s", db_featured_name(g));
    return menu_go_to(context_menu_show_item(name, ATTR_DIRECTORY, false,
                                             false, insert_tracks,
                                             write_tracks, rows,
                                             db_featured_artist_seek(g) != -1
                                             ? 1 : 0));
}

/* ------------------------------------------------------------------ *
 * the two levels                                                     *
 * ------------------------------------------------------------------ */

/* Whatever track_id/track_ct already hold, under 'title'. GO_TO_WPS if
 * something was played, GO_TO_PREVIOUS otherwise. */
static int run_track_list(const char *title)
{
    struct simplelist_info info;
    char *arena;
    size_t arena_sz = 0;
    int ret = GO_TO_PREVIOUS;
    int selection = 0;

    while (1)
    {
        arena = app_claim_buffer(&arena_sz, "featured tracks");
        track_ct = read_track_rows(arena, arena_sz);
        track_rows = arena;

        if (track_ct == 0)
        {
            app_release_buffer("featured tracks");
            splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
            return GO_TO_PREVIOUS;
        }

        pending_row = -1;
        simplelist_info_init(&info, (char *)title, track_ct, NULL);
        info.get_name = track_get_name;
        info.get_kind = track_get_kind;
        info.action_callback = context_action_cb;
        info.selection = MIN(selection, track_ct - 1);
        info.wps_on_play = true;
        if (simplelist_show_list(&info))
            ret = GO_TO_ROOT;
        else if (info.selection == -2)
            ret = GO_TO_WPS;

        /* Given back before the track's menu opens: what it reaches may
         * claim the app buffer itself. */
        app_release_buffer("featured tracks");
        track_rows = NULL;

        if (ret != GO_TO_PREVIOUS || pending_row < 0)
            break;

        selection = pending_row;
        ret = track_menu(pending_row);
        if (ret != GO_TO_PREVIOUS)
            return ret;
    }

    if (ret == GO_TO_PREVIOUS && info.selection >= 0)
        ret = play_from(info.selection);

    return ret;
}

/* Guest 'g' of the table, from the guest list above. */
static int show_tracks(int g)
{
    track_ct = db_featured_track_ids(g, track_id, TRACKS_MAX);
    if (track_ct == 0)
        return GO_TO_PREVIOUS;

    return run_track_list(db_featured_name(g));
}

/* The artist the browser's [Featured In] row was drawn against. Held here
 * because a browse level hands back a bare screen code with nowhere to carry
 * a name, and copied because current_title[] is the browser's own. */
static char armed_artist[128];

void featured_artists_arm(const char *artist)
{
    strmemccpy(armed_artist, artist, sizeof(armed_artist));
}

static bool armed_instead;

void featured_artists_arm_instead(const char *artist)
{
    featured_artists_arm(artist);
    armed_instead = true;
}

bool featured_artists_take_instead(void)
{
    bool was = armed_instead;

    armed_instead = false;
    return was;
}

int featured_artists_run(void)
{
    int ret;

    track_ct = db_featured_guest_tracks(armed_artist, track_id, TRACKS_MAX);
    if (track_ct == 0)
        return GO_TO_PREVIOUS;

    push_current_activity(ACTIVITY_FEATUREDARTISTS);
    ret = run_track_list(armed_artist);
    pop_current_activity();

    return ret;
}

int featured_artists_show(void)
{
    struct simplelist_info info;
    int ret = GO_TO_PREVIOUS;
    int selection = 0;

    if (db_featured_count() == 0)
        return GO_TO_PREVIOUS;

    push_current_activity(ACTIVITY_FEATUREDARTISTS);
    sort_guests();

    while (1)
    {
        pending_row = -1;
        simplelist_info_init(&info, str(LANG_FEATURED_ARTISTS), order_ct, NULL);
        info.get_name = guest_get_name;
        info.get_kind = guest_get_kind;
        info.action_callback = context_action_cb;
        info.selection = selection;
        info.wps_on_play = true;
        /* The thumbnails are cached by row, and these rows are not the
         * browser's */
        browser_albumart_invalidate();
        browser_set_showing_art(global_settings.db_featuredart);
        if (global_settings.db_featuredart)
        {
            info.get_albumart = guest_get_albumart;
            info.row_height = global_settings.db_art_row_height;
        }
        bool to_root = simplelist_show_list(&info);

        browser_set_showing_art(false);
        browser_albumart_invalidate();
        if (to_root)
        {
            ret = GO_TO_ROOT;
            break;
        }
        if (info.selection == -2)
        {
            ret = GO_TO_WPS;
            break;
        }

        if (pending_row >= 0)
        {
            selection = pending_row;
            ret = guest_menu(order[selection]);
            if (ret != GO_TO_PREVIOUS)
                break;
            continue;
        }
        if (info.selection < 0)
            break;

        /* Come back to the guest that was chosen, not to the top. */
        selection = info.selection;

        ret = show_tracks(order[selection]);
        if (ret != GO_TO_PREVIOUS)
            break;
    }

    pop_current_activity();
    return ret;
}
