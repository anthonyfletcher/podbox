/***************************************************************************
 * Original code from RockBox
 * was: apps/playlist_viewer.c
 * Copyright (C) 2003 Hardeep Sidhu
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The playlist viewer screen: lists the current or a saved playlist, and
 * allows moving, removing and searching entries.
 ****************************************************************************/
/*
 * Kevin Ferrare 2005/10/16
 * multi-screen support, rewrote a lot of code
 */
#include "screens/playback/track_info.h"
#include <string.h>
#include "playlist.h"
#include "audio.h"
#include "kernel.h"
#include "widgets/text_box.h"
#include "settings/settings.h"
#include "draw/icon_bitmaps.h"
#include "widgets/menu.h"
#include "system/app_buffer.h"
#include "widgets/keyboard.h"
#include "files/filetypes.h"
#include "screens/context_menu.h"
#include "speech/talk.h"
#include "system/activity.h"
#include "system/app_util.h"
#include "system/shutdown.h"
#include "system/strutil.h"
#include "input/action.h"
#include "debug.h"
#include "backlight.h"

#include "lang.h"

#include "viewer.h"
#include "catalog.h"
#include "database/sound_mix.h"
#include "database/sound_index.h"
#include "draw/icon.h"
#include "widgets/list.h"
#include "widgets/list_select.h"
#include "widgets/splash.h"
#include "save_screen.h"
#include <stdlib.h>   /* qsort */
#include "dir.h"      /* ATTR_DIRECTORY, the ticked tracks' menu */
#include "file.h"     /* file_exists(), for Remove Missing Tracks */
#include "screens/settings/exported_settings.h"
#include "widgets/yesno.h"
#include "audio/playback.h"
#include "database/tagcache.h"
#include "root_menu.h"
#include "string-extra.h"

/* Maximum number of tracks we can have loaded at one time                   */
#define MAX_PLAYLIST_ENTRIES 200

/* Maximum amount of space required for the name buffer. For each
   entry, we store the file name as well as, possibly, metadata              */
#define MAX_NAME_BUFFER_SZ (MAX_PLAYLIST_ENTRIES * 2 * MAX_PATH)

/* The number of items between the selected one and the end/start of
 * the buffer under which the buffer must reload                             */
#define MIN_BUFFER_MARGIN (screens[0].getnblines()+1)

/* Information about a specific track */
struct playlist_entry {
    char *name;                 /* track path                                */
    int  index;                 /* Playlist index                            */
    int  display_index;         /* Display index                             */
    int  attr;                  /* Is track queued?; Is track marked as bad? */
};

enum direction
{
    FORWARD,
    BACKWARD
};

/* Describes possible outcomes from context (menu or hotkey) action          */
enum pv_context_result {
    PV_CONTEXT_USB,             /* USB-connection initiated                  */
    PV_CONTEXT_MODIFIED,        /* Playlist was modified in some way         */
    PV_CONTEXT_UNCHANGED,       /* No change to playlist, as far as we know  */
    PV_CONTEXT_PL_UPDATE,       /* Playlist buffer requires reloading        */
    PV_CONTEXT_GO_TO,           /* Leaving for the database browser          */
};

struct playlist_buffer
{
    struct playlist_entry tracks[MAX_PLAYLIST_ENTRIES];

    char *name_buffer;          /* Buffer used to store track names          */
    int buffer_size;            /* Size of name buffer                       */

    int first_index;            /* Real index of first track loaded inside
                                   the buffer                                */

    enum direction direction;   /* Direction of the buffer (if the buffer
                                   was loaded BACKWARD, the last track in
                                   the buffer has a real index < to the
                                   real index of the the first track)        */

    int num_loaded;             /* Number of track entries loaded in buffer  */
};

/* Global playlist viewer settings */
struct playlist_viewer {
    const char *title;          /* Playlist Viewer list title                */
    char title_buf[MAX_PATH];   /* A playlist file's name, without extension */
    struct playlist_info* playlist; /* Playlist being viewed                 */
    int num_tracks;             /* Number of tracks in playlist              */
    int *initial_selection;     /* The initially selected track              */
    int current_playing_track;  /* Index of current playing track            */
    int selected_track;         /* The selected track, relative (first is 0) */
    int moving_track;           /* The track to move, relative (first is 0)
                                   or -1 if nothing is currently being moved */
    int moving_playlist_index;  /* Playlist-relative index (as opposed to
                                   viewer-relative index) of moving track    */
    struct playlist_buffer buffer;
    struct mp3entry *id3;
    unsigned long loading_tick; /* when to next splash while entries load    */
    bool is_open;               /* false until the viewer is on screen       */
    /* The playlist the buffer was loaded from; see playlist_changed()       */
    unsigned int loaded_changes;
};

struct playlist_search_data
{
    struct playlist_track_info *track;
    int *found_indicies;
};

static struct playlist_viewer  viewer;

static void note_playlist(void)
{
    const struct playlist_info *pl = viewer.playlist ? viewer.playlist
                                                     : playlist_get_current();

    viewer.loaded_changes = pl->changes;
}

/* An index the viewer holds is good only for the playlist it was loaded from,
 * which another thread can move, shuffle or replace tracks in -- the car, or
 * an iAP Queue.
 * Checked before acting on one. A changed playlist cancels a move. */
static bool playlist_changed(void)
{
    const struct playlist_info *pl = viewer.playlist ? viewer.playlist
                                                     : playlist_get_current();

    if (pl->changes == viewer.loaded_changes)
        return false;
    viewer.moving_track = -1;
    viewer.moving_playlist_index = -1;
    return true;
}

static void playlist_buffer_init(struct playlist_buffer *pb, char *names_buffer,
                                 int names_buffer_size)
{
    pb->name_buffer = names_buffer;
    pb->buffer_size = names_buffer_size;
    pb->first_index = 0;
    pb->num_loaded = 0;
}

static int playlist_buffer_get_index(struct playlist_buffer *pb, int index)
{
    int buffer_index;
    if (pb->direction == FORWARD)
    {
        if (index >= pb->first_index)
            buffer_index = index-pb->first_index;
        else /* rotation : track0 in buffer + requested track */
            buffer_index = viewer.num_tracks-pb->first_index+index;
    }
    else
    {
        if (index <= pb->first_index)
            buffer_index = pb->first_index-index;
        else /* rotation : track0 in buffer + dist from the last track
                to the requested track (num_tracks-requested track) */
            buffer_index = pb->first_index+viewer.num_tracks-index;
    }
    return buffer_index;
}

static int playlist_entry_load(struct playlist_entry *entry, int index,
                               char* name_buffer, int remaining_size)
{
    struct playlist_track_info info;
    int len;

    /* Playlist viewer orders songs based on display index.  We need to
       convert to real playlist index to access track */
    index = (index + playlist_get_first_index(viewer.playlist)) %
        viewer.num_tracks;
    if (playlist_get_track_info(viewer.playlist, index, &info) < 0)
        return -1;

    len = strlcpy(name_buffer, info.filename, remaining_size) + 1;

    /* The tags' text goes in a slot after the filename, when it is shown */
    if (global_settings.playlist_viewer_track_display
        > PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH && len <= remaining_size)
        len += MAX_PATH + 1;

    if (len <= remaining_size)
    {
        entry->name = name_buffer;
        entry->index = info.index;
        entry->display_index = info.display_index;
        entry->attr = info.attr & (PLAYLIST_ATTR_SKIPPED | PLAYLIST_ATTR_QUEUED);
        return len;
    }
    return -1;
}

/*
 * Loads the entries following 'index' in the playlist buffer
 */
static void playlist_buffer_load_entries(struct playlist_buffer *pb, int index,
                                         enum direction direction)
{
    int num_entries = viewer.num_tracks;
    char* p = pb->name_buffer;
    int remaining = pb->buffer_size;
    int i;

    pb->first_index = index;
    if (num_entries > MAX_PLAYLIST_ENTRIES)
        num_entries = MAX_PLAYLIST_ENTRIES;

    for (i = 0; i < num_entries; i++)
    {
        /* Only before the viewer is on screen: a big playlist can take long
         * enough to load that the player looks hung. */
        if (!viewer.is_open && TIME_AFTER(current_tick, viewer.loading_tick))
        {
            viewer.loading_tick += HZ*10;
            splash(0, ID2P(LANG_WAIT));
        }

        int len = playlist_entry_load(&(pb->tracks[i]), index, p, remaining);
        if (len < 0)
        {
            /* Out of name buffer space */
            num_entries = i;
            break;
        }

        p += len;
        remaining -= len;

        if(direction == FORWARD)
            index++;
        else
            index--;
        index += viewer.num_tracks;
        index %= viewer.num_tracks;
    }
    pb->direction = direction;
    pb->num_loaded = i;
}

/* playlist_buffer_load_entries_screen()
 *      This function is called when the currently selected item gets too close
 *      to the start or the end of the loaded part of the playlist, or when
 *      the list callback requests a playlist item that has not been loaded yet
 *
 *      reference_track is either the currently selected track, or the track that
 *      has been requested by the callback, and has not been loaded yet.
 */
static void playlist_buffer_load_entries_screen(struct playlist_buffer * pb,
                                                enum direction direction,
                                                int reference_track)
{
    int start;
    if (direction == FORWARD)
    {
        int min_start = reference_track-2*screens[0].getnblines();
        while (min_start < 0)
            min_start += viewer.num_tracks;
        start = min_start % viewer.num_tracks;
    }
    else
    {
        int max_start = reference_track+2*screens[0].getnblines();
        start = max_start % viewer.num_tracks;
    }

    playlist_buffer_load_entries(pb, start, direction);
}

static bool retrieve_id3_tags(const int index, const char* name, struct mp3entry *id3, int flags)
{
    bool id3_retrieval_successful = false;

    if (!viewer.playlist &&
        (audio_status() & AUDIO_STATUS_PLAY) &&
        (playlist_get_resume_info(&viewer.current_playing_track) == index))
    {
        copy_mp3entry(id3, audio_current_track()); /* retrieve id3 from RAM */
        id3_retrieval_successful = true;
    }
    else
    {
        /* Try tagcache first (in-RAM, no disk spinup) */
        id3_retrieval_successful = tagcache_fill_tags(id3, name);
        if (!id3_retrieval_successful)
        {
            /* Read from disk */
            id3_retrieval_successful = get_metadata_ex(id3, -1, name, flags);
        }
    }
    return id3_retrieval_successful;
}

#define distance(a, b) \
    a>b? (a) - (b) : (b) - (a)
static bool playlist_buffer_needs_reload(struct playlist_buffer* pb,
                                         int track_index)
{
    if (pb->num_loaded == viewer.num_tracks)
        return false;
    int selected_index = playlist_buffer_get_index(pb, track_index);
    int first_buffer_index = playlist_buffer_get_index(pb, pb->first_index);
    int distance_beginning = distance(selected_index, first_buffer_index);
    if (distance_beginning < MIN_BUFFER_MARGIN)
        return true;

    if (pb->num_loaded - distance_beginning < MIN_BUFFER_MARGIN)
       return true;
    return false;
}

static struct playlist_entry * playlist_buffer_get_track(struct playlist_buffer *pb,
                                                         int index)
{
    int buffer_index = playlist_buffer_get_index(pb, index);
    /* Make sure that we are not returning an invalid pointer.
       In some cases, when scrolling really fast, it could happen that a reqested track
       has not been pre-loaded */
    if (buffer_index < 0) {
        playlist_buffer_load_entries_screen(&viewer.buffer,
                    pb->direction == FORWARD ? BACKWARD : FORWARD,
                    index);

    } else if (buffer_index >= pb->num_loaded) {
        playlist_buffer_load_entries_screen(&viewer.buffer,
                    pb->direction,
                    index);
    }
    buffer_index = playlist_buffer_get_index(pb, index);
    if (buffer_index < 0 || buffer_index >= pb->num_loaded) {
        /* This really shouldn't happen. If this happens, then
           the name_buffer is probably too small to store enough
           titles to fill the screen, and preload data in the short
           direction.

           If this happens then scrolling performance will probably
           be quite low, but it's better then having Data Abort errors */
        playlist_buffer_load_entries(pb, index, FORWARD);
        buffer_index = playlist_buffer_get_index(pb, index);
    }
    return &(pb->tracks[buffer_index]);
}

/* Update playlist in case something has changed or forced */
static bool update_playlist(bool force)
{
    if (!viewer.playlist)
        playlist_get_resume_info(&viewer.current_playing_track);
    else
        viewer.current_playing_track = -1;
    int nb_tracks = playlist_amount_ex(viewer.playlist);

    if (force || nb_tracks != viewer.num_tracks)
    {
        /* Reload tracks */
        viewer.num_tracks = nb_tracks;
        note_playlist();
        if (viewer.num_tracks <= 0)
        {
            if (!viewer.playlist)
                playlist_update_resume_info(NULL);
            return false;
        }
        playlist_buffer_load_entries_screen(&viewer.buffer, FORWARD,
                          viewer.selected_track);
        if (viewer.buffer.num_loaded <= 0)
        {
            if (!viewer.playlist)
                playlist_update_resume_info(NULL);
            return false;
        }
    }
    return true;
}

/* Initialize the playlist viewer. */
static bool playlist_viewer_init(struct playlist_viewer * viewer,
                                 const char* filename, bool reload,
                                 int *most_recent_selection)
{
    char *buffer, *index_buffer = NULL;
    size_t buffer_size, index_buffer_size = 0;
    bool is_playing = audio_status() & AUDIO_STATUS_PLAY; /* playing or paused */

    /* A playlist file gets an index buffer of its own: sharing the current
     * playlist's would let playback started from elsewhere overwrite it */
    bool require_index_buffer = filename != NULL;

    if (!filename && !is_playing)
    {
        /* Try to restore the list from control file */
        if (playlist_resume() == -1)
        {
            /* Nothing to view, exit */
            splash(HZ, ID2P(LANG_CATALOG_NO_PLAYLISTS));
            return false;
        }
    }

    size_t id3_size = ALIGN_UP(sizeof(*viewer->id3), 4);

    buffer = app_claim_buffer(&buffer_size, "playlist viewer");
    if (!buffer || buffer_size <= MAX_PATH + id3_size)
        goto fail;

    if (require_index_buffer)
        index_buffer_size = playlist_get_index_bufsz(buffer_size - id3_size - (MAX_PATH + 1));


    viewer->id3 = (void *) buffer;
    buffer += id3_size;
    buffer_size -= id3_size;

    if (!filename)
    {
        viewer->playlist = NULL;
        viewer->title = (char *) str(LANG_PLAYLIST);
    }
    else
    {
        /* Viewing playlist on disk */
        const char *dir, *file;
        char *temp_ptr, *ext;

        /* Separate directory from filename */
        temp_ptr = strrchr(filename+1,'/');
        if (temp_ptr)
        {
            *temp_ptr = 0;
            dir = filename;
            file = temp_ptr + 1;
        }
        else
        {
            dir = "/";
            file = filename+1;
        }
        /* Named as Now Playing names it: no ".m3u8" */
        strlcpy(viewer->title_buf, file, sizeof(viewer->title_buf));
        ext = strrchr(viewer->title_buf, '.');
        if (ext && ext != viewer->title_buf)
            *ext = '\0';
        viewer->title = viewer->title_buf;

        if (require_index_buffer)
        {
            index_buffer = buffer;
            buffer += index_buffer_size;
            buffer_size -= index_buffer_size;
        }

        viewer->playlist = playlist_load(dir, file,
                                         index_buffer, index_buffer_size,
                                         buffer, buffer_size);

        /* Merge separated dir and filename again */
        if (temp_ptr)
            *temp_ptr = '/';
    }
    playlist_buffer_init(&viewer->buffer, buffer, buffer_size);

    viewer->moving_track = -1;
    viewer->moving_playlist_index = -1;
    viewer->initial_selection = most_recent_selection;

    if (!reload)
    {
        if (viewer->playlist)
            viewer->selected_track = most_recent_selection ? *most_recent_selection : 0;
        else
            viewer->selected_track = playlist_get_display_index() - 1;
    }

    if (!update_playlist(true))
        goto fail;
    return true;

    /* All or nothing: a false return means the scratch buffer is not held, so
     * a caller that gives up here has nothing to hand back and every
     * successful init is paired with exactly one close_playlist_viewer().
     * Not the exit above it -- that one returns before the claim, and
     * releasing a buffer somebody else holds is what panics. */
fail:
    app_release_buffer("playlist viewer");
    return false;
}

/* Format trackname for display purposes */
static void format_name(char* dest, const char* src, size_t bufsz)
{
    switch (global_settings.playlist_viewer_track_display)
    {
        case PLAYLIST_VIEWER_ENTRY_SHOW_FILE_NAME:
        /* If loading from tags failed, only display the file name */
        case PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE_AND_ALBUM:
        case PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE:
        default:
        {
            /* Only display the filename */
            char* p = strrchr(src, '/');
            strlcpy(dest, p+1, bufsz);
            /* Remove the extension */
            strrsplt(dest, '.');
            break;
        }
        case PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH:
            /* Full path */
            strlcpy(dest, src, bufsz);
            break;
    }
}

/* Format display line */
static void format_line(struct playlist_entry* track, char* str,
                        int len)
{
    /* The title slot playlist_entry_load() reserves after the filename */
    char *id3viewc = track->name + strlen(track->name) + 1;
    char name[MAX_PATH];
    const char *display_name;
    /* Playing, moving and queued are all marked in the row text, in the same
     * order playlist_callback_icons() picks its glyph. The icon is not enough
     * on its own: `playlist viewer icons` off unhooks the callback entirely,
     * and a theme need never map the ids. Move mode in particular is unusable
     * blind -- you are dragging a track you cannot see. */
    char *skipped, *prefix, *suffix;
    int display = global_settings.playlist_viewer_track_display;
    skipped = prefix = suffix = "";
    if (track->index == viewer.current_playing_track)
    {
        prefix = "[";
        suffix = "]";
    }
    else if (track->index == viewer.moving_playlist_index)
        prefix = ">";
    else if (track->attr & PLAYLIST_ATTR_QUEUED)
        prefix = "+";
    if (track->attr & PLAYLIST_ATTR_SKIPPED)
        skipped = "(ERR) ";
    if (display > PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH
        && !(track->attr & PLAYLIST_ATTR_RETRIEVE_ID3_ATTEMPTED))
    {
        track->attr |= PLAYLIST_ATTR_RETRIEVE_ID3_ATTEMPTED;
        if (retrieve_id3_tags(track->index, track->name, viewer.id3,
                              METADATA_EXCLUDE_ID3_PATH))
        {
            struct mp3entry * pid3 = viewer.id3;
            int n = 0;

            if (pid3->title && pid3->title[0] != '\0')
            {
                if (display == PLAYLIST_VIEWER_ENTRY_SHOW_ID3_NUMBERED)
                {
                    if (pid3->discnum > 0 && pid3->tracknum > 0)
                        n = snprintf(id3viewc, MAX_PATH, "%d-%02d ",
                                     pid3->discnum, pid3->tracknum);
                    else if (pid3->tracknum > 0)
                        n = snprintf(id3viewc, MAX_PATH, "%02d ",
                                     pid3->tracknum);
                }
                if (display == PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE
                    || !pid3->album || pid3->album[0] == '\0')
                    snprintf(id3viewc + n, MAX_PATH - n, "%s", pid3->title);
                else
                    snprintf(id3viewc + n, MAX_PATH - n, "%s - %s",
                             pid3->title, pid3->album);
                track->attr |= PLAYLIST_ATTR_RETRIEVE_ID3_SUCCEEDED;
            }
            /* Yield to reduce as much as possible the perceived UI lag,
            because retrieving id3 tags is an expensive operation */
            yield();
        }
    }

    if (track->attr & PLAYLIST_ATTR_RETRIEVE_ID3_SUCCEEDED)
        display_name = id3viewc;
    else
    {
        /* Simply use a formatted file name */
        format_name(name, track->name, sizeof(name));
        display_name = name;
    }

    if (global_settings.playlist_viewer_indices)
        /* Display playlist index */
        snprintf(str, len, "%s%d. %s%s%s",
                 prefix, track->display_index, skipped, display_name, suffix);
    else
        snprintf(str, len, "%s%s%s%s", prefix, skipped, display_name, suffix);
}

static enum pv_context_result show_track_info(const struct playlist_entry *current_track)
{
    bool id3_retrieval_successful = retrieve_id3_tags(current_track->index,
                                                      current_track->name,
                                                      viewer.id3, 0);

    return (id3_retrieval_successful &&
            browse_id3_ex(viewer.id3, viewer.playlist, current_track->display_index,
                          viewer.num_tracks, NULL, 1, view_text)) ?
           PV_CONTEXT_USB : PV_CONTEXT_UNCHANGED;
}

/* Give back everything playlist_viewer_init() took, and nothing else. Silencing
 * the voice belongs to whoever was talking, which is not always this: the
 * search reports how many tracks it found on its way out. */
static void close_playlist_viewer(void)
{
    if (viewer.playlist)
    {
        if (viewer.initial_selection)
            *(viewer.initial_selection) = viewer.selected_track;

        if(playlist_modified(viewer.playlist))
        {
            if (viewer.num_tracks && yesno_pop(ID2P(LANG_SAVE_CHANGES)))
                save_playlist_screen(viewer.playlist);
            else if (!viewer.num_tracks &&
                     confirm_delete_yesno(viewer.playlist->filename,
                                          viewer.title) == YESNO_YES)
            {
                remove(viewer.playlist->filename);
                reload_directory();
            }
        }
        playlist_close(viewer.playlist);
    }

    /* viewer.id3 and the track name buffer both point into the shared app
     * buffer, claimed for this screen's lifetime. Hand it back here: the
     * buffer has one owner at a time and the next screen to want it -- album
     * covers, album charts -- panics rather than waiting. */
    viewer.id3 = NULL;
    app_release_buffer("playlist viewer");
    viewer.is_open = false;
}

static enum pv_context_result delete_track(int current_track_index,
                                          int index, bool current_was_playing)
{
    playlist_delete(viewer.playlist, current_track_index);
    if (current_was_playing)
    {
        if (playlist_amount_ex(viewer.playlist) <= 0)
            audio_stop();
        else
        {
           /* Start playing new track except if it's the lasttrack
              track in the playlist and repeat mode is disabled */
            struct playlist_entry *current_track =
                playlist_buffer_get_track(&viewer.buffer, index);
            if (current_track->display_index != viewer.num_tracks ||
                global_settings.repeat_mode == REPEAT_ALL)
            {
                audio_play(0, 0);
                viewer.current_playing_track = -1;
            }
        }
    }
    return PV_CONTEXT_MODIFIED;
}

/* The row the context menu is open on, for its rows to act on, and what they
 * did to the playlist */
static struct playlist_entry *menu_track;
static int menu_index;
static bool menu_track_was_playing;
static enum pv_context_result menu_result;

/* Set while the viewer was opened by someone who can leave for the database
 * browser, which Go to Album and Go to Artist leave for */
static bool viewer_go_to;

/* Every row ends a move in progress */
static void menu_abort_move(void)
{
    viewer.moving_track = -1;
    viewer.moving_playlist_index = -1;
}

/* Remove and Move act on the row's index, which the menu may have outlived */
static bool menu_track_stale(void)
{
    if (!playlist_changed())
        return false;
    splash(HZ, ID2P(LANG_FAILED));
    menu_result = PV_CONTEXT_PL_UPDATE;
    return true;
}

static int menu_remove(void)
{
    menu_abort_move();
    if (!menu_track_stale())
        menu_result = delete_track(menu_track->index, menu_index,
                                   menu_track_was_playing);
    return ONPLAY_OK;
}

static int menu_move(void)
{
    menu_abort_move();
    if (!menu_track_stale())
    {
        viewer.moving_track = menu_index;
        viewer.moving_playlist_index = menu_track->index;
    }
    return ONPLAY_OK;
}

static int menu_info(void)
{
    menu_abort_move();
    menu_result = show_track_info(menu_track);
    return menu_result == PV_CONTEXT_USB ? ONPLAY_MAINMENU : ONPLAY_OK;
}

static int menu_shuffle(void)
{
    menu_abort_move();
    if (!yesno_pop_confirm(ID2P(LANG_SHUFFLE)))
        return ONPLAY_OK;
    playlist_sort(viewer.playlist, !viewer.playlist);
    playlist_randomise(viewer.playlist, 0, !viewer.playlist);
    viewer.selected_track = 0;
    menu_result = PV_CONTEXT_MODIFIED;
    return ONPLAY_OK;
}

/* Not offered a confirmation the way Shuffle is: the tracks are the same
 * tracks afterwards, and the one playing is still playing. */
static int menu_reorder(void)
{
    int miss;

    menu_abort_move();
    miss = sound_mix_reorder(viewer.playlist);
    if (miss < 0)
    {
        /* Chosen into a variable first: ID2P() does not parenthesise what
         * it is given, so a conditional handed to it binds to the addition
         * inside instead. */
        int id;

        switch (miss)
        {
            case SOUND_MIX_TOO_LONG:
                id = LANG_SOUND_REORDER_LONG;
                break;
            case SOUND_MIX_NO_RECORD:
                id = LANG_SOUND_REORDER_NONE;
                break;
            case SOUND_MIX_NO_PLAYLIST:
                id = LANG_SOUND_REORDER_FAILED;
                break;
            default:
                id = LANG_SOUND_MIX_NO_INDEX;
                break;
        }

        splash(HZ * 2, ID2P(id));
    }
    else if (miss > 0)
        splashf(HZ * 2, (const char *)str(LANG_SOUND_REORDER_SOME), miss);

    viewer.selected_track = 0;
    menu_result = PV_CONTEXT_MODIFIED;
    return ONPLAY_OK;
}

static int menu_save(void)
{
    menu_abort_move();
    save_playlist_screen(viewer.playlist);
    /* playlist indices of current playlist may have changed */
    if (!viewer.playlist)
        menu_result = PV_CONTEXT_PL_UPDATE;
    return ONPLAY_OK;
}

/* Reported as a context menu, as the menu it is reached from is: left as
 * ACTIVITY_PLAYLISTVIEWER it gets dressed as playlist rows. */
static int menu_settings(void)
{
    int display = global_settings.playlist_viewer_track_display;
    bool usb;

    menu_abort_move();
    push_current_activity(ACTIVITY_CONTEXTMENU);
    usb = MENU_ATTACHED_USB == do_menu(&viewer_settings_menu, NULL, NULL, false);
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();
    if (usb)
        return ONPLAY_MAINMENU;
    if (display != global_settings.playlist_viewer_track_display)
        menu_result = PV_CONTEXT_PL_UPDATE;
    return ONPLAY_OK;
}

/* Select...: the loop starts selecting once the menu has closed */
static bool menu_select_wanted;

static int menu_select(void)
{
    menu_abort_move();
    menu_select_wanted = true;
    return ONPLAY_OK;
}

/** The ticked tracks **/

/* Tracks the ticked tracks' menu moves or removes at once: more would want a
 * buffer the viewer does not have, and are refused */
#define SELECT_TRACKS_MAX 512
static int select_index[SELECT_TRACKS_MAX];

/* Row 'row''s playlist index, as playlist_entry_load() works it out */
static int row_index(int row)
{
    return (row + playlist_get_first_index(viewer.playlist))
           % viewer.num_tracks;
}

/* The ticked tracks' rows, in list order, or -1 for too many */
static int select_rows(void)
{
    int n = 0;

    for (int row = list_select_next(-1); row >= 0;
         row = list_select_next(row))
    {
        if (n == SELECT_TRACKS_MAX)
        {
            splash(HZ, ID2P(LANG_FAILED));
            return -1;
        }
        select_index[n++] = row;
    }
    return n;
}

static int compare_desc(const void *a, const void *b)
{
    return *(const int *)b - *(const int *)a;
}

static bool select_acted;

/* From the highest index down, so each index is still the track it named.
 * The playing track's going restarts playback, unless nothing that stays
 * comes after it and Repeat is not All, as for one track. */
static int select_remove(void)
{
    int n = select_rows();
    int playing_row = -1;

    select_acted = true;
    if (n <= 0 || menu_track_stale())
        return ONPLAY_OK;
    for (int i = 0; i < n; i++)
    {
        int index = row_index(select_index[i]);

        if (index == viewer.current_playing_track
            && (audio_status() & AUDIO_STATUS_PLAY))
            playing_row = select_index[i];
        select_index[i] = index;
    }
    qsort(select_index, n, sizeof(*select_index), compare_desc);
    playlist_delete_tracks(viewer.playlist, select_index, n);
    if (playing_row >= 0)
    {
        /* The ticked rows after the playing one */
        int after = 0;

        for (int row = list_select_next(playing_row); row >= 0;
             row = list_select_next(row))
            after++;
        if (playlist_amount_ex(viewer.playlist) <= 0)
            audio_stop();
        else if (after < viewer.num_tracks - 1 - playing_row
                 || global_settings.repeat_mode == REPEAT_ALL)
        {
            audio_play(0, 0);
            viewer.current_playing_track = -1;
        }
    }
    menu_result = PV_CONTEXT_MODIFIED;
    return ONPLAY_OK;
}

/* Every track whose file is gone, from the highest index down so each still
 * names its track, in batches the size of the ticked tracks' array. The scan
 * yields, and another thread can change the playlist meanwhile (the audio
 * thread drops a played queued track): a batch whose playlist changed is
 * thrown away and the scan starts again from the top. */
static int menu_remove_missing(void)
{
    static struct playlist_track_info info;
    const struct playlist_info *pl = viewer.playlist ? viewer.playlist
                                                     : playlist_get_current();
    int index = playlist_amount_ex(viewer.playlist) - 1;
    int removed = 0;

    menu_abort_move();
    splash(0, ID2P(LANG_WAIT));
    while (index >= 0)
    {
        unsigned int changes = pl->changes;
        int n = 0;

        for (; index >= 0 && n < SELECT_TRACKS_MAX; index--)
        {
            if (playlist_get_track_info(viewer.playlist, index, &info) == 0
                && !file_exists(info.filename))
                select_index[n++] = index;
            yield();
        }
        if (pl->changes != changes)
        {
            index = playlist_amount_ex(viewer.playlist) - 1;
            continue;
        }
        if (n > 0)
        {
            n = playlist_delete_tracks(viewer.playlist, select_index, n);
            if (n > 0)
                removed += n;
        }
    }
    splashf(HZ * 2, (const char *)str(LANG_MISSING_TRACKS_REMOVED_N), removed);
    if (removed > 0)
        menu_result = PV_CONTEXT_MODIFIED;
    return ONPLAY_OK;
}

static int select_dest[SELECT_TRACKS_MAX];

/* The cursor's track stays where it is, ticked or not, and the other ticked
 * tracks follow it in list order: each goes in after the one placed before
 * it, the first after the cursor's. Worked out in rows, which is what a
 * move's destination means, and made as one batch of moves. A move leaves a
 * track at the row it is given and shifts the ones between, so the rows
 * still to move are shifted the same way after each. */
static int select_move_here(void)
{
    int n = select_rows();
    int prev = viewer.selected_track;
    int cursor = -1;    /* the cursor's track in select_index[], if ticked */
    int moves = 0;

    select_acted = true;
    if (n <= 0 || menu_track_stale())
        return ONPLAY_OK;
    for (int i = 0; i < n; i++)
        if (select_index[i] == prev)
            cursor = i;
    for (int i = 0; i < n; i++)
    {
        int from = select_index[i];
        int to = from < prev ? prev : prev + 1;

        if (i == cursor)
            continue;
        /* Already where it goes: the next goes in after it */
        if (from == to)
        {
            prev = from;
            continue;
        }
        /* Entries before i are spent, so the moves are packed over them */
        select_index[moves] = from;
        select_dest[moves++] = to;
        for (int j = i + 1; j < n; j++)
        {
            int *x = &select_index[j];

            if (from < to && *x > from && *x <= to)
                (*x)--;
            else if (from > to && *x >= to && *x < from)
                (*x)++;
        }
        prev = to;
    }
    if (moves > 0 && playlist_move_tracks(viewer.playlist, select_index,
                                          select_dest, moves) < moves)
        splash(HZ, ID2P(LANG_FAILED));
    menu_result = PV_CONTEXT_MODIFIED;
    return ONPLAY_OK;
}

/* A ticked row's filename, for list_select_save() */
static bool row_path(int row, char *buf, size_t size, int *attr, void *data)
{
    struct playlist_track_info info;

    (void)data;
    if (playlist_get_track_info(viewer.playlist, row_index(row), &info) < 0)
        return false;
    strlcpy(buf, info.filename, size);
    *attr = FILE_ATTR_AUDIO;
    return true;
}

static bool insert_one(const char *path, int attr, void *data)
{
    (void)attr;
    return playlist_insert_context_add(data, path) >= 0;
}

/* Play Next and the like, as they would act on each ticked track */
static bool select_insert(int position, bool queue, bool create_new)
{
    struct playlist_insert_context context;
    int added;

    (void)create_new;
    select_acted = true;
    if (playlist_insert_context_create(NULL, &context, position, queue,
                                       false) < 0)
    {
        playlist_insert_context_release(&context);
        return false;
    }
    added = list_select_saved_each(insert_one, &context);
    playlist_insert_context_release(&context);
    return added > 0;
}

struct write_state {
    const char *playlist;
    bool new_playlist;
};

static bool write_one(const char *path, int attr, void *data)
{
    struct write_state *w = data;
    bool ok = catalog_insert_quietly(w->playlist, w->new_playlist, path,
                                     attr) >= 0;

    w->new_playlist = false;    /* the first truncates; the rest append */
    return ok;
}

static int select_write(const char *playlist, bool new_playlist)
{
    struct write_state w = { playlist, new_playlist };
    int ret;

    select_acted = true;
    catalog_seen_count_from_zero();
    ret = list_select_saved_each(write_one, &w) > 0 ? 0 : -1;
    catalog_seen_report();
    return ret;
}

static enum pv_context_result select_menu(void)
{
    static const struct context_menu_row rows[] = {
        { LANG_REMOVE,    select_remove,    false, false },
        { LANG_MOVE_HERE, select_move_here, false, false },
    };
    char name[48];
    int ret;

    menu_result = PV_CONTEXT_UNCHANGED;
    /* Before the menu: its Play empties the Queue before inserting */
    if (!list_select_save(row_path, NULL))
    {
        splash(HZ, ID2P(LANG_FAILED));
        return menu_result;
    }
    list_select_menu_name(name, sizeof(name), true);
    select_acted = false;
    ret = context_menu_show_item(name, ATTR_DIRECTORY, false, false,
                                 select_insert, select_write,
                                 rows, ARRAYLEN(rows));
    remove(LIST_SELECT_SAVED);
    if (select_acted)
        list_select_end();
    if (ret == ONPLAY_MAINMENU)
        return PV_CONTEXT_USB;
    return menu_result;
}

static enum pv_context_result context_menu(int index)
{
    static const struct context_menu_row rows[] = {
        { LANG_REMOVE,                  menu_remove,   false, false },
        { LANG_MOVE,                    menu_move,     false, false },
        { LANG_TRACK_INFO,              menu_info,     false, true },
        { LANG_SELECT_MANY,             menu_select,   false, false },
        { LANG_SHUFFLE,                 menu_shuffle,  true, false },
        { LANG_REMOVE_MISSING_TRACKS,   menu_remove_missing, true, false },
        { LANG_SAVE,                    menu_save,     true, false },
        { LANG_PLAYLISTVIEWER_SETTINGS, menu_settings, true, true },
        { LANG_SOUND_REORDER,           menu_reorder,  true, false },
    };
    /* Order by Sound last, so leaving it out where it could only fail is a
     * shorter count */
    bool reorder = global_settings.playlist_engine && tagcache_is_usable()
                   && sound_index_exists();
    int ret;

    menu_track = playlist_buffer_get_track(&viewer.buffer, index);
    menu_index = index;
    menu_track_was_playing = (audio_status() & AUDIO_STATUS_PLAY) && /* or paused */
                             menu_track->index == viewer.current_playing_track;
    menu_result = PV_CONTEXT_UNCHANGED;

    ret = context_menu_show_item(menu_track->name, FILE_ATTR_AUDIO, false,
                                 viewer_go_to, NULL, NULL, rows,
                                 ARRAYLEN(rows) - (reorder ? 0 : 1));

    if (ret == ONPLAY_MAINMENU)
        return PV_CONTEXT_USB;
    if (ret == ONPLAY_GO_TO_LIBRARY)
        return PV_CONTEXT_GO_TO;
    return menu_result;
}

static int get_track_num(struct playlist_viewer *local_viewer,
                         int selected_item)
{
    if (local_viewer->moving_track >= 0)
    {
        if (local_viewer->selected_track == selected_item)
        {
            return local_viewer->moving_track;
        }
        else if (local_viewer->selected_track > selected_item
            && selected_item >= local_viewer->moving_track)
        {
            return selected_item+1; /* move down */
        }
        else if (local_viewer->selected_track < selected_item
            && selected_item <= local_viewer->moving_track)
        {
            return selected_item-1; /* move up */
        }
    }
    return selected_item;
}

static struct playlist_entry* pv_get_track(struct playlist_viewer *local_viewer, int selected_item)
{
    int track_num = get_track_num(local_viewer, selected_item);
    return playlist_buffer_get_track(&(local_viewer->buffer), track_num);
}

static const char* playlist_callback_name(int selected_item,
                                          void *data,
                                          char *buffer,
                                          size_t buffer_len)
{
    struct playlist_entry *track = pv_get_track(data, selected_item);

    format_line(track, buffer, buffer_len);

    return(buffer);
}


static enum themable_icons playlist_callback_icons(int selected_item,
                                                   void *data)
{
    struct playlist_viewer *local_viewer = (struct playlist_viewer *)data;
    struct playlist_entry *track = pv_get_track(local_viewer, selected_item);

    if (track->index == local_viewer->current_playing_track)
    {
        /* Current playing track */
        return Icon_Audio;
    }
    else if (track->index == local_viewer->moving_playlist_index)
    {
        /* Track we are moving */
        return Icon_Moving;
    }
    else if (track->attr & PLAYLIST_ATTR_QUEUED)
    {
        /* Queued track */
        return Icon_Queued;
    }
    else
        return Icon_NOICON;
}

static enum list_row_kind playlist_callback_kind(int selected_item,
                                                 void *data)
{
    (void)selected_item;
    (void)data;
    return LIST_ROW_TRACK;
}

static bool playlist_callback_playing(int selected_item, void *data)
{
    struct playlist_viewer *local_viewer = (struct playlist_viewer *)data;
    struct playlist_entry *track = pv_get_track(local_viewer, selected_item);

    return track->index == local_viewer->current_playing_track;
}

static int playlist_callback_voice(int selected_item, void *data)
{
    struct playlist_viewer *local_viewer = (struct playlist_viewer *)data;
    struct playlist_entry *track = pv_get_track(local_viewer, selected_item);
    char name[MAX_PATH];

    if(global_settings.playlist_viewer_icons) {
        if (track->index == local_viewer->current_playing_track)
            talk_id(LANG_NOW_PLAYING, true);
        if (track->index == local_viewer->moving_track)
            talk_id(VOICE_TRACK_TO_MOVE, true);
        if (track->attr & PLAYLIST_ATTR_QUEUED)
            talk_id(VOICE_QUEUED, true);
    }
    if (track->attr & PLAYLIST_ATTR_SKIPPED)
        talk_id(VOICE_BAD_TRACK, true);
    if (global_settings.playlist_viewer_indices)
        talk_number(track->display_index, true);

    switch(global_settings.playlist_viewer_track_display)
    {
        case PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH:
            /*full path*/
            talk_fullpath(track->name, true);
            break;
        default:
        case PLAYLIST_VIEWER_ENTRY_SHOW_FILE_NAME:
            /*filename only*/
        case PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE_AND_ALBUM:
            /* If loading from tags failed, only talk the file name */
        case PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE:
            /* If loading from tags failed, only talk the file name */
            if (talk_text(playlist_callback_name(selected_item, data,
                                                 name, sizeof(name)),
                          true) < 0)
                talk_file_or_spell(NULL, track->name, NULL, true);
            break;
    }
    if (viewer.moving_track != -1)
        talk_ids(true,VOICE_PAUSE, VOICE_MOVING_TRACK);

    return 0;
}

static void update_gui(struct gui_synclist * playlist_lists, bool init)
{
    if (init)
        gui_synclist_init(playlist_lists, playlist_callback_name,
                          &viewer, false, 1, NULL);
    gui_synclist_set_nb_items(playlist_lists, viewer.num_tracks);
    gui_synclist_set_voice_callback(playlist_lists,
                                    global_settings.talk_file?
                                    &playlist_callback_voice:NULL);
    gui_synclist_set_icon_callback(playlist_lists,
                  global_settings.playlist_viewer_icons?
                  &playlist_callback_icons:NULL);
    gui_synclist_set_row_callbacks(playlist_lists, playlist_callback_kind,
                                   NULL, playlist_callback_playing);
    gui_synclist_set_title(playlist_lists, viewer.title, Icon_Playlist);
    gui_synclist_select_item(playlist_lists, viewer.selected_track);
    /* init marks the passes that open the screen; the rest are redraws of a
       list already on screen, which need no settling. */
    if (init)
        gui_synclist_draw_settled(playlist_lists);
    else
        gui_synclist_draw(playlist_lists);
    gui_synclist_speak_item(playlist_lists);
}

/* A saved playlist keeps each change as it is made, written back under its
 * own name, so leaving asks nothing. An emptied one is left for leaving to
 * offer to delete, and one that could not be written is read back from its
 * file. One whose file holds what a save drops -- tracks past Max Files in
 * Playlist, or '#' lines such as #EXTINF -- stays marked, for leaving to ask
 * about. So does the file the current playlist came from: its resume reads
 * that file through the control file's offsets. Static:
 * playlist_save() takes the name it writes to while the playlist's own copy
 * of it may change under it. */
static void write_back(void)
{
    static char path[MAX_PATH], current[MAX_PATH];

    if (!viewer.playlist || playlist_amount_ex(viewer.playlist) <= 0
        || viewer.playlist->load_cut_short
        || viewer.playlist->load_had_comments)
        return;
    strlcpy(path, viewer.playlist->filename, sizeof(path));
    if (playlist_get_name(NULL, current, sizeof(current))
        && !strcasecmp(current, path))
        return;
    if (playlist_save(viewer.playlist, path) == 0)
        playlist_set_modified(viewer.playlist, false);
}

static bool update_viewer(struct gui_synclist *playlist_lists, enum pv_context_result res)
{
    bool exit = false;
    if (res == PV_CONTEXT_MODIFIED)
    {
        playlist_set_modified(viewer.playlist, true);
        write_back();
    }

    if (res == PV_CONTEXT_MODIFIED || res == PV_CONTEXT_PL_UPDATE)
    {
        update_playlist(true);
        if (viewer.num_tracks <= 0)
            exit = true;

        if (viewer.selected_track >= viewer.num_tracks)
            viewer.selected_track = viewer.num_tracks-1;
    }
    update_gui(playlist_lists, false);
    return exit;
}

static bool open_playlist_viewer(const char* filename,
                                  struct gui_synclist *playlist_lists,
                                  bool reload, int *most_recent_selection)
{
    viewer.loading_tick = current_tick + HZ/3;
    push_current_activity(ACTIVITY_PLAYLISTVIEWER);

    if (playlist_viewer_init(&viewer, filename, reload, most_recent_selection))
        viewer.is_open = true;
    else
        return false;

    update_gui(playlist_lists, true);

    return true;
}

/* Main viewer function.  Filename identifies playlist to be viewed.  If NULL,
   view current playlist. */
enum playlist_viewer_result playlist_viewer_ex(const char* filename,
                                               int* most_recent_selection)
{
    enum playlist_viewer_result ret = PLAYLIST_VIEWER_OK;
    bool exit = false;        /* exit viewer */
    int button;
    struct gui_synclist playlist_lists;

    if (!open_playlist_viewer(filename, &playlist_lists, false, most_recent_selection))
    {
        ret = PLAYLIST_VIEWER_CANCEL;
        goto exit;
    }

    while (!exit)
    {
        int track;

        if (global_status.resume_index != -1 && !viewer.playlist)
            playlist_get_resume_info(&track);
        else
            track = -1;

        bool moving = viewer.moving_track >= 0;
        bool changed = playlist_changed();

        /* The marks name rows of a playlist that is no longer this one */
        if (changed && list_select_active())
            list_select_end();

        /* Said, and the keys pressed meanwhile dropped: the OK that would
         * have placed the cancelled move otherwise plays the track. */
        if (changed && moving)
        {
            cond_talk_ids_fq(LANG_MOVE, LANG_FAILED);
            splashf(HZ, (unsigned char *)"%s %s", str(LANG_MOVE),
                                                  str(LANG_FAILED));
            button_clear_queue();
        }

        if (track != viewer.current_playing_track ||
            playlist_amount_ex(viewer.playlist) != viewer.num_tracks ||
            changed)
        {
            /* Playlist has changed (new track started?) */
            if (!update_playlist(changed))
                goto exit;
            /*Needed because update_playlist gives wrong value when
                                                            playing is stopped*/
            viewer.current_playing_track = track;
            gui_synclist_set_nb_items(&playlist_lists, viewer.num_tracks);

            gui_synclist_draw(&playlist_lists);
            gui_synclist_speak_item(&playlist_lists);
        }

        /* Timeout so we can determine if play status has changed */
        bool res = list_do_action(list_select_context(CONTEXT_TREE), HZ/2,
                                  &playlist_lists, &button);
        /* during moving, another redraw is going to be needed,
         * since viewer.selected_track is updated too late (after the first draw)
         * drawing the moving item needs it */
        viewer.selected_track=gui_synclist_get_sel_pos(&playlist_lists);
        if (res)
        {
            bool reload = playlist_buffer_needs_reload(&viewer.buffer,
                    viewer.selected_track);
            if (reload)
                playlist_buffer_load_entries_screen(&viewer.buffer,
                    button == ACTION_STD_NEXT ? FORWARD : BACKWARD,
                    viewer.selected_track);
            if (reload || viewer.moving_track >= 0)
                gui_synclist_draw(&playlist_lists);
        }

        switch (list_select_action(button))
        {
            case LIST_SELECT_PASS:
                break;
            case LIST_SELECT_MENU:
            {
                enum pv_context_result r = select_menu();

                if (r == PV_CONTEXT_USB)
                {
                    ret = PLAYLIST_VIEWER_USB;
                    goto exit;
                }
                if (update_viewer(&playlist_lists, r))
                {
                    list_select_end();
                    exit = true;
                    ret = PLAYLIST_VIEWER_CANCEL;
                }
                list_select_retitle();
                continue;
            }
            default:
                continue;
        }

        switch (button)
        {
            case ACTION_TREE_WPS:
            case ACTION_STD_CANCEL:
            {
                if (viewer.moving_track >= 0)
                {
                    viewer.selected_track = viewer.moving_track;
                    gui_synclist_select_item(&playlist_lists, viewer.moving_track);
                    viewer.moving_track = -1;
                    viewer.moving_playlist_index = -1;
                    gui_synclist_draw(&playlist_lists);
                    gui_synclist_speak_item(&playlist_lists);
                }
                else
                {
                    exit = true;
                    ret = button == ACTION_TREE_WPS ?
                                    PLAYLIST_VIEWER_OK : PLAYLIST_VIEWER_CANCEL;
                }
                break;
            }
            case ACTION_STD_OK:
            {
                struct playlist_entry * current_track =
                            playlist_buffer_get_track(&viewer.buffer,
                                                      viewer.selected_track);
                int ret_val, start_index = current_track->index;
                if (viewer.moving_track >= 0)
                {
                    /* Move track */
                    if (playlist_changed())
                        ret_val = -1;
                    else
                        ret_val = playlist_move(viewer.playlist,
                                                viewer.moving_playlist_index,
                                                current_track->index);
                    if (ret_val < 0)
                    {
                         cond_talk_ids_fq(LANG_MOVE, LANG_FAILED);
                         splashf(HZ, (unsigned char *)"%s %s", str(LANG_MOVE),
                                                               str(LANG_FAILED));
                    }

                    playlist_set_modified(viewer.playlist, true);
                    write_back();

                    update_playlist(true);
                    viewer.moving_track = -1;
                    viewer.moving_playlist_index = -1;
                }
                else if (global_settings.party_mode)
                {
                    /* Nothing to do */
                }
                else if (!viewer.playlist)
                {
                    /* play new track */
                    playlist_start(current_track->index, 0, 0);
                    update_playlist(false);
                }
                else if (warn_on_pl_erase())
                {
                    /* Turn it into the current playlist */
                    ret_val = playlist_set_current(viewer.playlist);

                    /* Previously loaded playlist is now effectively closed */
                    viewer.playlist = NULL;

                    if (!ret_val)
                    {
                        if (global_settings.playlist_shuffle)
                            start_index = playlist_shuffle(0, start_index);
                        playlist_start(start_index, 0, 0);

                        if (viewer.initial_selection)
                            *(viewer.initial_selection) = viewer.selected_track;
                    }
                    goto exit;
                }
                else
                    gui_synclist_set_title(&playlist_lists, playlist_lists.title,
                                           playlist_lists.title_icon);
                gui_synclist_draw(&playlist_lists);
                gui_synclist_speak_item(&playlist_lists);

                break;
            }
            case ACTION_STD_CONTEXT:
            {
                int pv_context_result = context_menu(viewer.selected_track);

                if (pv_context_result == PV_CONTEXT_USB)
                {
                    ret = PLAYLIST_VIEWER_USB;
                    goto exit;
                }
                if (pv_context_result == PV_CONTEXT_GO_TO)
                {
                    ret = PLAYLIST_VIEWER_GO_TO_LIBRARY;
                    goto exit;
                }
                if (update_viewer(&playlist_lists, pv_context_result))
                {
                    exit = true;
                    ret = PLAYLIST_VIEWER_CANCEL;
                }
                else if (menu_select_wanted)
                    list_select_begin(&playlist_lists, viewer.selected_track,
                                      NULL, NULL);
                menu_select_wanted = false;
                break;
            }
            case ACTION_STD_MENU:
                ret = PLAYLIST_VIEWER_MAINMENU;
                goto exit;
            case ACTION_STD_QUICKSCREEN:
                    /* Shortcuts are not offered from here, so a request for
                       them from the quickscreen is ignored */
                    if (!global_settings.shortcuts_replaces_qs)
                    {
                        quick_screen_quick(button);
                        update_playlist(true);
                        update_gui(&playlist_lists, true);
                    }
                    break;
            case ACTION_TREE_HOTKEY:
            {
                struct playlist_entry *current_track = playlist_buffer_get_track(
                                                            &viewer.buffer,
                                                            viewer.selected_track);
                int hk_act = HK_CTX_GET(0, global_settings.hotkey_tree);
                if (hk_act == HOTKEY_PROPERTIES)
                {
                    if (show_track_info(current_track) == PV_CONTEXT_USB)
                    {
                        ret = PLAYLIST_VIEWER_USB;
                        goto exit;
                    }
                    update_gui(&playlist_lists, false);
                }
                else if (hk_act == HOTKEY_DELETE)
                {
                    enum pv_context_result act = PV_CONTEXT_PL_UPDATE;

                    if (playlist_changed())
                        splash(HZ, ID2P(LANG_FAILED));
                    else
                        act = delete_track(current_track->index,
                            viewer.selected_track,
                            (current_track->index == viewer.current_playing_track));
                    if (update_viewer(&playlist_lists, act))
                    {
                        ret = PLAYLIST_VIEWER_CANCEL;
                        exit = true;
                    }
                }
                else
                    context_menu_show(current_track->name, FILE_ATTR_AUDIO, CONTEXT_STD, true, ONPLAY_NO_CUSTOMACTION);
                break;
            }
            default:
                if(default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    ret = PLAYLIST_VIEWER_USB;
                    goto exit;
                }
                break;
        }
    }

exit:
    list_select_end();      /* the list it holds is on this stack */
    pop_current_activity_without_refresh();
    talk_shutup();
    close_playlist_viewer();
    return ret;
}

/* View current playlist, for a caller that can follow
 * PLAYLIST_VIEWER_GO_TO_LIBRARY */
enum playlist_viewer_result playlist_viewer(void)
{
    enum playlist_viewer_result ret;

    viewer_go_to = true;
    ret = playlist_viewer_ex(NULL, NULL);
    viewer_go_to = false;
    return ret;
}

static const char* playlist_search_callback_name(int selected_item, void * data,
                                                 char *buffer, size_t buffer_len)
{
    struct playlist_search_data *s_data = data;
    playlist_get_track_info(viewer.playlist, s_data->found_indicies[selected_item], s_data->track);
    format_name(buffer, s_data->track->filename, buffer_len);
    return buffer;
}

static int say_search_item(int selected_item, void *data)
{
    struct playlist_search_data *s_data = data;
    playlist_get_track_info(viewer.playlist, s_data->found_indicies[selected_item], s_data->track);
    if(global_settings.playlist_viewer_track_display == PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH)
        /* full path*/
        talk_fullpath(s_data->track->filename, false);
    else talk_file_or_spell(NULL, s_data->track->filename, NULL, false);
    return 0;
}

enum playlist_viewer_result search_playlist(void)
{
    char search_str[32] = "";
    enum playlist_viewer_result ret = PLAYLIST_VIEWER_CANCEL;
    bool exit = false;
    int i, playlist_count;
    int found_indicies[MAX_PLAYLIST_ENTRIES];
    int found_indicies_count = 0, last_found_count = -1;
    int button;
    int track_display = global_settings.playlist_viewer_track_display;
    long talked_tick = 0;
    struct gui_synclist playlist_lists;
    struct playlist_track_info track;
    /* Up here with the rest, so the exits below jump over no initialiser. */
    struct playlist_search_data s_data = {.track = &track,
                                          .found_indicies = found_indicies};

    /* The scratch buffer is claimed from here on, so every exit below leaves
     * through close_playlist_viewer() -- it is what hands it back, and a
     * screen that keeps it panics the next one to ask (system/app_buffer.c).
     * This path opens no playlist file, so that is all it has left to do. */
    if (!playlist_viewer_init(&viewer, NULL, false, NULL))
        return ret;
    if (dialog_input(str(LANG_SEARCH_IN_PLAYLIST), search_str,
                     sizeof(search_str)) < 0)
        goto exit;
    lcd_clear_display();
    playlist_count = playlist_amount_ex(viewer.playlist);
    cond_talk_ids_fq(LANG_WAIT);

    cpu_boost(true);

    for (i = 0; i < playlist_count &&
        found_indicies_count < MAX_PLAYLIST_ENTRIES; i++)
    {
        if (found_indicies_count != last_found_count)
        {
            if (global_settings.talk_menu &&
                TIME_AFTER(current_tick, talked_tick + (HZ * 5)))
            {
                talked_tick = current_tick;
                talk_number(found_indicies_count, false);
                talk_id(LANG_PLAYLIST_SEARCH_MSG, true);
            }
            /* (voiced above) */
            splashf(0, str(LANG_PLAYLIST_SEARCH_MSG), found_indicies_count,
                       str(LANG_OFF_ABORT));
            last_found_count = found_indicies_count;
        }

        if (action_userabort(TIMEOUT_NOBLOCK))
            break;

        playlist_get_track_info(viewer.playlist, i, &track);
        const char *trackname = track.filename;
        if (track_display != PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH)
            /* if we only display filename only search filename */
            trackname = strrchr(track.filename, '/');

        if (trackname && strcasestr(trackname, search_str))
            found_indicies[found_indicies_count++] = track.index;

        yield();
    }

    cpu_boost(false);

    cond_talk_ids_fq(LANG_ALL, TALK_ID(found_indicies_count, UNIT_INT),
                     LANG_PLAYLIST_SEARCH_MSG);
    if (!found_indicies_count)
        goto exit;

    backlight_on();
    gui_synclist_init(&playlist_lists, playlist_search_callback_name,
                      &s_data, false, 1, NULL);
    gui_synclist_set_title(&playlist_lists, str(LANG_SEARCH_RESULTS), NOICON);
    gui_synclist_set_row_callbacks(&playlist_lists, playlist_callback_kind,
                                   NULL, NULL);
    if(global_settings.talk_file)
        gui_synclist_set_voice_callback(&playlist_lists,
                                        global_settings.talk_file?
                                        &say_search_item:NULL);
    gui_synclist_set_nb_items(&playlist_lists, found_indicies_count);
    gui_synclist_select_item(&playlist_lists, 0);
    gui_synclist_draw_settled(&playlist_lists);
    gui_synclist_speak_item(&playlist_lists);
    while (!exit)
    {
        if (list_do_action(CONTEXT_LIST, HZ/4, &playlist_lists, &button))
            continue;
        switch (button)
        {
            case ACTION_STD_CANCEL:
                exit = true;
                break;

            case ACTION_STD_OK:
            {
                int sel = gui_synclist_get_sel_pos(&playlist_lists);
                playlist_start(found_indicies[sel], 0, 0);
                ret = PLAYLIST_VIEWER_OK;
                exit = 1;
            }
                break;

            default:
                if (default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    ret = PLAYLIST_VIEWER_USB;
                    exit = true;
                }
                break;
        }
    }
    talk_shutup();          /* the list's own announcements, not the count */

exit:
    close_playlist_viewer();
    return ret;
}
