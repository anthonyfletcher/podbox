/***************************************************************************
 * Original code from RockBox
 * was: apps/playlist_catalog.c
 * Copyright (C) 2006 Sebastian Henriksen, Hardeep Sidhu
 * GNU General Public License (version 2+)
 *
 * The playlist catalogue: the directory of saved .m3u files, and adding
 * tracks or directories to them.
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "input/action.h"
#include "dir.h"
#include "file.h"
#include "screens/browse/browser_disk.h"
#include "kernel.h"
#include "widgets/keyboard.h"
#include "lang.h"
#include "widgets/list.h"
#include "system/strutil.h"
#include "pathfuncs.h"
#include "screens/context_menu.h"
#include "playlist.h"
#include "playlist/builder.h"
#include "settings/settings.h"
#include "rbpaths.h"
#include "widgets/splash.h"
#include "screens/browse/browser.h"
#include "widgets/yesno.h"
#include "files/filetypes.h"
#include "debug.h"
#include "catalog.h"
#include "speech/talk.h"
#include "viewer.h"
#include "screens/system/playlist_search.h"
#include "root_menu.h"
#include "general.h"

/* Use for recursive directory search */
struct add_track_context {
    int fd;
    int count;
};

enum catbrowse_status_flags{
    CATBROWSE_NOTHING = 0,
    CATBROWSE_CATVIEW,
    CATBROWSE_PLAYLIST
};

/* ---- the tracks a saved playlist already holds ---------------------------
 *
 * A hash of each path in the playlist being added to, so a track already in
 * it is not added again. The set is kept between adds to the same playlist
 * while the file is the size the last add left it; any other change reads
 * the file again. A hash match is taken as the same track. Past SEEN_MOST
 * paths nothing more is recorded, and what is unrecorded is let through. */
#define SEEN_SLOTS 8192                 /* a power of two */
#define SEEN_MOST  (SEEN_SLOTS * 3 / 4)

static uint32_t seen[SEEN_SLOTS];       /* 0 is a free slot */
static int seen_count;
static char seen_playlist[MAX_PATH];
static off_t seen_size = -1;            /* the file as the set left it */
static int seen_skipped;

static uint32_t seen_hash(const char *path)
{
    uint32_t h = 2166136261u;           /* FNV-1a, ASCII case folded */

    for (; *path; path++)
    {
        unsigned char c = *path;

        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        h = (h ^ c) * 16777619u;
    }
    return h ? h : 1;
}

/* Whether 'path' is new to the playlist; recorded if it is */
static bool seen_add(const char *path)
{
    uint32_t h = seen_hash(path);
    unsigned i = h & (SEEN_SLOTS - 1);

    while (seen[i])
    {
        if (seen[i] == h)
            return false;
        i = (i + 1) & (SEEN_SLOTS - 1);
    }
    if (seen_count < SEEN_MOST)
    {
        seen[i] = h;
        seen_count++;
    }
    return true;
}

void catalog_seen_begin(int fd, const char *playlist, bool new_playlist)
{
    static char line[MAX_PATH];         /* off the main stack */
    int rfd;

    if (!new_playlist && seen_size >= 0 && ffilesize(fd) == seen_size
        && !strcmp(playlist, seen_playlist))
        return;

    memset(seen, 0, sizeof(seen));
    seen_count = 0;
    seen_size = -1;
    strmemccpy(seen_playlist, playlist, sizeof(seen_playlist));
    if (new_playlist)
        return;

    rfd = open_utf8(playlist, O_RDONLY);
    if (rfd < 0)
        return;
    while (read_line(rfd, line, sizeof(line)) > 0)
        if (line[0] != '#' && line[0] != '\0')
            seen_add(line);
    close(rfd);
}

bool catalog_seen_new(const char *path)
{
    if (seen_add(path))
        return true;
    seen_skipped++;
    return false;
}

void catalog_seen_end(int fd)
{
    seen_size = ffilesize(fd);
}

/* The set is read from the file again by the next begin */
void catalog_seen_failed(void)
{
    seen_playlist[0] = '\0';
}

void catalog_seen_count_from_zero(void)
{
    seen_skipped = 0;
}

void catalog_seen_report(void)
{
    if (seen_skipped > 0)
        splashf(HZ * 2, str(LANG_PLAYLIST_REPEATS_LEFT_OUT), seen_skipped);
    seen_skipped = 0;
}

/* keep track of most recently used playlist */
static char most_recent_playlist[MAX_PATH];
/* The screen the catalogue's browse was left for, for root_menu.c */
static int catalog_go_to;
/* we need playlist_dir_length for easy removal of playlist dir prefix */
static size_t playlist_dir_length;
/* keep track of what browser(s) are current to prevent reentry */
static int browser_status = CATBROWSE_NOTHING;

static size_t get_directory(char* dirbuf, size_t dirbuf_sz)
{
    const char *pl_dir = PLAYLIST_CATALOG_DEFAULT_DIR;

    /* directory config is of the format: "dir: /path/to/dir" */
    if (global_settings.playlist_catalog_dir[0] != '\0')
    {
        pl_dir = global_settings.playlist_catalog_dir;
    }

    return path_append(dirbuf, pl_dir, PA_SEP_SOFT, dirbuf_sz);
}

/* Retrieve playlist directory from config file and verify it exists
 * attempts to create directory
 * catalog dir is returned in dirbuf */
static int initialize_catalog_buf(char* dirbuf, size_t dirbuf_sz)
{
    playlist_dir_length = get_directory(dirbuf, dirbuf_sz);
    if (playlist_dir_length >= dirbuf_sz)
    {
        return -2;
    }

    if (!dir_exists(dirbuf))
    {
        if (mkdir(dirbuf) < 0) {
            if (global_settings.talk_menu) {
                talk_id(LANG_CATALOG_NO_DIRECTORY, true);
                talk_dir_or_spell(dirbuf, NULL, true);
                talk_force_enqueue_next();
            }
            /* (voiced above) */
            splashf(HZ*2, str(LANG_CATALOG_NO_DIRECTORY), dirbuf);
            return -1;
        }
        else {
            memset(most_recent_playlist, 0, sizeof(most_recent_playlist));
        }
    }

    return 0;
}

/* Retrieve playlist directory from config file and verify it exists
 * attempts to create directory
 * Don't inline as we want the stack to be freed ASAP */
static NO_INLINE int initialize_catalog(void)
{
    char playlist_dir[MAX_PATH];

    return initialize_catalog_buf(playlist_dir, sizeof(playlist_dir));
}

void catalog_set_directory(const char* directory)
{
    if (directory == NULL)
    {
        global_settings.playlist_catalog_dir[0] = '\0';
    }
    else
    {
        path_append(global_settings.playlist_catalog_dir, directory,
                    PA_SEP_SOFT, sizeof(global_settings.playlist_catalog_dir));
    }
    initialize_catalog();
}

void catalog_get_directory(char* dirbuf, size_t dirbuf_sz)
{
    if (initialize_catalog_buf(dirbuf, dirbuf_sz) < 0)
    {
        dirbuf[0] = '\0';
        return;
    }
}

/* Display all playlists in catalog.  Selected "playlist" is returned.
 * If status is CATBROWSE_CATVIEW then we're not adding anything into playlist */
static int display_playlists(char* playlist, enum catbrowse_status_flags status)
{
    static bool reopen_last_playlist = false;
    static int most_recent_selection = 0;
    int result = -1;
    char selected_playlist[MAX_PATH];
    selected_playlist[0] = '\0';

    browser_status |= status;
    bool view = (status == CATBROWSE_CATVIEW);

    struct browse_context browse = {
        .dirfilter = SHOW_M3U,
        /* The Search row only when this is the catalogue being browsed. The
         * other caller is the "add to which playlist?" picker, where the
         * question is which of these to write to and a box that opens one for
         * reading answers something else. */
        .flags = BROWSE_SELECTONLY
                 | (view ? BROWSE_SEARCH_ROW : BROWSE_NO_CONTEXT_MENU),
        .title = str(LANG_PLAYLISTS),
        .icon = Icon_Playlist,
        .root = selected_playlist,
        .selected = &most_recent_playlist[playlist_dir_length + 1],
        .buf = selected_playlist,
        .bufsize = sizeof(selected_playlist),
    };

restart:
    /* set / restore the root directory for the browser */
    catalog_get_directory(selected_playlist, sizeof(selected_playlist));
    browse.flags &= ~BROWSE_SELECTED;

    if (view && reopen_last_playlist)
    {
        switch (playlist_viewer_ex(most_recent_playlist, &most_recent_selection))
        {
            case PLAYLIST_VIEWER_OK:
            {
                result = 0;
                break;
            }
            case PLAYLIST_VIEWER_CANCEL:
            {
                reopen_last_playlist = false;
                goto restart;
            }
            case PLAYLIST_VIEWER_USB:
            case PLAYLIST_VIEWER_MAINMENU:
            /* Fall through */
            default:
                break;
        }
    }
    else /* browse playlist dir */
    {
        int browse_ret = rockbox_browse(&browse);

        /* The catalogue's Search row. Run here rather than handed up to
         * root_menu.c: leaving the box belongs back in the catalogue, which is
         * where the search started, and the restart below is already how this
         * screen returns from the playlist viewer. */
        if (browse_ret == GO_TO_PLAYLIST_SEARCH)
        {
            browse_ret = playlist_search_run();
            if (browse_ret == GO_TO_PREVIOUS)
                goto restart;
        }

        if (browse_ret == GO_TO_WPS
            || (view && browse_ret == GO_TO_PREVIOUS_MUSIC))
            result = 0;
        else if (browse_ret >= 0 || browse_ret == GO_TO_PREVIOUS_BROWSER)
            catalog_go_to = browse_ret;
    }

    if (browse.flags & BROWSE_SELECTED) /* User picked a playlist */
    {
        if (strcmp(most_recent_playlist, selected_playlist)) /* isn't most recent one */
        {
            path_append(most_recent_playlist, selected_playlist,
                        PA_SEP_SOFT, sizeof(most_recent_playlist));
            most_recent_selection = 0;
            reopen_last_playlist = false;
        }

        if (view) /* display playlist contents */
        {
            switch (playlist_viewer_ex(selected_playlist, &most_recent_selection)) {
                case PLAYLIST_VIEWER_OK:
                {
                    reopen_last_playlist = true;
                    result = 0;
                    break;
                }
                case PLAYLIST_VIEWER_CANCEL:
                {
                    goto restart;
                }
                case PLAYLIST_VIEWER_USB:
                case PLAYLIST_VIEWER_MAINMENU:
                /* Fall through */
                default:
                    reopen_last_playlist = true;
                    break;
            }
        }
        else /* we're just adding something to a playlist */
        {
            result = 0;
            strmemccpy(playlist, selected_playlist, MAX_PATH);
        }
    }
    browser_status &= ~status;
    return result;
}

/* display number of tracks inserted into playlists.  Used for directory
   insert */
static void display_insert_count(int count)
{
    static long talked_tick = 0;
    if(global_settings.talk_menu && count &&
        (talked_tick == 0 || TIME_AFTER(current_tick, talked_tick+5*HZ)))
    {
        talked_tick = current_tick;
        talk_number(count, false);
        talk_id(LANG_PLAYLIST_INSERT_COUNT, true);
    }
    /* (voiced above) */
    splashf(0, str(LANG_PLAYLIST_INSERT_COUNT), count, str(LANG_OFF_ABORT));
}

/* Add specified track into playlist.  Callback from directory insert */
static int add_track_to_playlist(char* filename, void* context)
{
    struct add_track_context* c = (struct add_track_context*) context;

    if (!catalog_seen_new(filename))
        return 0;
    if (fdprintf(c->fd, "%s\n", filename) <= 0)
    {
        catalog_seen_failed();
        return -1;
    }

    (c->count)++;

    if (((c->count)%PLAYLIST_DISPLAY_COUNT) == 0)
        display_insert_count(c->count);

    return 0;
}

/* Add "sel" file into specified "playlist".  How to insert depends on type
   of file. A track already in the playlist is left out; with 'ask', a single
   one is added again if the user says so. */
static int insert_into(const char* playlist, bool new_playlist,
                       const char* sel, int sel_attr, bool ask)
{
    int fd;
    int result = -1;

    /* Added to by hand, a built playlist stops being kept up to date, or
     * the next update would take the additions back out */
    if (!new_playlist && !builder_ask_hand_edit(playlist))
        return result;

    if (new_playlist)
        fd = open_utf8(playlist, O_CREAT|O_WRONLY|O_TRUNC);
    else
        fd = open(playlist, O_CREAT|O_WRONLY|O_APPEND, 0666);

    if(fd < 0)
    {
        splash(HZ*2, ID2P(LANG_FAILED));
        return result;
    }
    /* In case we're in the playlist directory */
    reload_directory();
    if (ask)
        catalog_seen_count_from_zero();
    catalog_seen_begin(fd, playlist, new_playlist);

    if ((sel_attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO)
    {
        const char *lines[] = { ID2P(LANG_PLAYLIST_ADD_AGAIN) };
        const struct text_message message = { lines, 1 };

        /* append the selected file */
        if (!catalog_seen_new(sel)
            && (!ask || gui_syncyesno_run_no_first(&message) != YESNO_YES))
            result = 0;
        else if (fdprintf(fd, "%s\n", sel) > 0)
            result = 0;
        else
            catalog_seen_failed();
    }
    else if ((sel_attr & FILE_ATTR_MASK) == FILE_ATTR_M3U)
    {
        /* append playlist, a track at a time */
        int f;
        static char line[MAX_PATH];     /* off the main stack */

        if(strcasecmp(playlist, sel) == 0)
            goto exit;

        f = open_utf8(sel, O_RDONLY);
        if (f < 0)
            goto exit;

        result = 0;
        while (read_line(f, line, sizeof(line)) > 0)
        {
            if (line[0] == '#' || line[0] == '\0' || !catalog_seen_new(line))
                continue;
            if (fdprintf(fd, "%s\n", line) <= 0)
            {
                catalog_seen_failed();
                result = -1;
                break;
            }
        }

        close(f);
        if (ask)
            catalog_seen_report();
    }
    else if (sel_attr & ATTR_DIRECTORY)
    {
        /* search directory for tracks and append to playlist */
        bool recurse;
        const char *lines[] = {
            ID2P(LANG_RECURSE_DIRECTORY_QUESTION), sel};
        const struct text_message message={lines, 2};
        struct add_track_context context;


        if (sel[1] == '\0' && sel[0] == PATH_ROOTCHR)
            recurse = true;
        else if (global_settings.recursive_dir_insert != RECURSE_ASK)
            recurse = (bool)global_settings.recursive_dir_insert;
        else
        {
            /* Ask if user wants to recurse directory */
            recurse = (gui_syncyesno_run(&message, NULL, NULL)==YESNO_YES);
        }

        context.fd = fd;
        context.count = 0;

        display_insert_count(0);

        result = playlist_directory_tracksearch(sel, recurse,
            add_track_to_playlist, &context);

        display_insert_count(context.count);
        if (ask)
            catalog_seen_report();
    }

exit:
    catalog_seen_end(fd);
    close(fd);
    return result;
}

int catalog_insert_into(const char* playlist, bool new_playlist,
                        const char* sel, int sel_attr)
{
    return insert_into(playlist, new_playlist, sel, sel_attr, true);
}

int catalog_insert_quietly(const char* playlist, bool new_playlist,
                           const char* sel, int sel_attr)
{
    return insert_into(playlist, new_playlist, sel, sel_attr, false);
}

int catalog_view_playlists(void)
{
    if ((browser_status & CATBROWSE_CATVIEW) == CATBROWSE_CATVIEW)
        return GO_TO_ROOT;

    if (initialize_catalog() < 0)
        return GO_TO_ROOT;

    catalog_go_to = GO_TO_ROOT;
    if (display_playlists(NULL, CATBROWSE_CATVIEW) >= 0)
        return GO_TO_WPS;
    return catalog_go_to;
}

static void apply_playlist_extension(char* buf, size_t buf_size)
{
    size_t len = strlen(buf);
    if(len > 4 && !strcasecmp(&buf[len-4], ".m3u"))
        strlcat(buf, "8", buf_size);
    else if(len <= 5 || strcasecmp(&buf[len-5], ".m3u8"))
        strlcat(buf, ".m3u8", buf_size);
}

static int remove_extension(char* path)
{
    char *dot = strrchr(path, '.');
    if (dot)
       *dot = '\0';

    return 0;
}


/* Prompt for a playlist name; pl_name carries a full path in and out, but only
 * the bare filename is shown in the box. Loops until accepted or cancelled. */
bool catalog_pick_new_playlist_name(const char *title, char *pl_name,
                                    size_t buf_size,
                                    const char* curr_pl_name)
{
    char dir[MAX_PATH];
    char name[MAX_PATH];
    size_t dirlen, max_name;
    bool do_save = false;
    char *sep = strrchr(pl_name, PATH_SEPCH);

    if (sep)
    {
        dirlen = sep - pl_name;         /* the separator itself is not kept */
        if (dirlen >= sizeof(dir))
            return false;
        memcpy(dir, pl_name, dirlen);
        dir[dirlen] = '\0';
        strmemccpy(name, sep + 1, sizeof(name));
    }
    else
    {
        dirlen = 0;
        dir[0] = '\0';
        strmemccpy(name, pl_name, sizeof(name));
    }
    remove_extension(name);

    /* Leave room for the separator, ".m3u8" and the terminator. Guarded: the
     * subtraction is on size_t. */
    if (dirlen + 7 >= buf_size)
        return false;
    max_name = buf_size - dirlen - 7;
    if (max_name > sizeof(name))
        max_name = sizeof(name);

    while (!do_save && !dialog_input(title, name, max_name))
    {
        do_save = name[0] != '\0';  /* disallow an empty filename */

        /* prevent illegal characters */
        fix_path_part(name, 0, strlen(name));

        /* Create dir if necessary */
        if (do_save && dirlen)
        {
            do_save = dir_exists(dir) || mkdir(dir) == 0;
            if (!do_save)
                splashf(HZ*2, ID2P(LANG_CATALOG_NO_DIRECTORY), dir);
        }

        /* put the caller's directory back on; a playlist in the root has an
         * empty one, and still needs its separator */
        if (sep)
            snprintf(pl_name, buf_size, "%s%c%s", dir, PATH_SEPCH, name);
        else
            strmemccpy(pl_name, name, buf_size);
        apply_playlist_extension(pl_name, buf_size);

        /* warn before overwriting existing (different) playlist */
        if (do_save && (!curr_pl_name || strcasecmp(curr_pl_name, pl_name))
            && file_exists(pl_name))
            do_save = yesno_pop(ID2P(LANG_REALLY_OVERWRITE));
    }
    return do_save;
}

static int (*ctx_add_to_playlist)(const char* playlist, bool new_playlist);
bool catalog_add_to_a_playlist(const char* sel, int sel_attr,
                               bool new_playlist, char *m3u8name,
                               void (*add_to_pl_cb))
{
    int result;
    char playlist[MAX_PATH + 7]; /* room for /.m3u8\0*/
    size_t basename_start;
    if ((browser_status & CATBROWSE_PLAYLIST) == CATBROWSE_PLAYLIST)
        return false;

    if (initialize_catalog_buf(playlist, sizeof(playlist)) < 0)
        return false;

    if (new_playlist)
    {
        if (m3u8name == NULL)
        {
            const char *name;
            /* If sel is empty, root, or playlist directory  we use 'all' */
            if (!sel || !strcmp(sel, "/") || !strcmp(sel, playlist))
            {
                sel = "/";
                name = "/all";
            }
            else /*If sel is a folder, we prefill the text field with its name*/
                name = strrchr(sel, '/');

            if (name == NULL || ((sel_attr & ATTR_DIRECTORY) != ATTR_DIRECTORY))
                create_numbered_filename(playlist, playlist, PLAYLIST_UNTITLED_PREFIX,
                                         ".m3u8", 1 IF_CNFN_NUM_(, NULL));
            else
            {
                basename_start = strlen(playlist) + 1;
                strlcat(playlist, name, sizeof(playlist));
                fix_path_part(playlist, basename_start,
                              sizeof(playlist) - 1 - basename_start) ;
                apply_playlist_extension(playlist, sizeof(playlist));
            }
        }
        else
            strmemccpy(playlist, m3u8name, sizeof(playlist));

        if (!catalog_pick_new_playlist_name(str(LANG_CATALOG_ADD_TO_NEW),
                                            playlist, sizeof(playlist), NULL))
            return false;
    }
    else
    {
        if (display_playlists(playlist, CATBROWSE_PLAYLIST) < 0)
            return false;
    }

    if (add_to_pl_cb != NULL)
    {
        ctx_add_to_playlist = add_to_pl_cb;
        result = ctx_add_to_playlist(playlist, new_playlist);
    }
    else
        result = catalog_insert_into(playlist, new_playlist, sel, sel_attr);

    return (result == 0);
}
