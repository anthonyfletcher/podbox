/***************************************************************************
 * Original code from RockBox
 * was: apps/root_menu.c
 * Copyright (C) 2007 Jonathan Gordon
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The top-level menu and the navigation loop behind it: dispatches to each
 * screen, remembers where the user came from, and owns the start-up screen
 * setting.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include "string-extra.h"
#include "config.h"
#include "system/appevents.h"
#include "widgets/menu.h"
#include "root_menu.h"
#include "lang.h"
#include "rbpaths.h"
#include "settings/settings.h"
#include "kernel.h"
#include "debug.h"
#include "system/activity.h"
#include "system/strutil.h"
#include "system/debug_log.h"
#include "rolo.h"
#include "powermgmt.h"
#include "power.h"
#include "speech/talk.h"
#include "audio.h"
#include "screens/shortcuts.h"
#ifdef HAVE_HOTSWAP
#include "storage.h"
#include "mv.h"
#include "pathfuncs.h"
#endif

/* gui api */
#include "widgets/list.h"
#include "widgets/splash.h"
#include "input/action.h"
#include "widgets/yesno.h"
#include "draw/viewport.h"
#include "draw/transition.h"

#include "screens/browse/browser.h"
#include "screens/browse/browser_db.h"
#include "screens/browse/ebook_shelf.h"
#include "files/videos.h"
#ifdef HAVE_VIDEO_SHELF
#include "screens/browse/video_shelf.h"
#include "files/video_index.h"
#endif
#include "input/pad.h"
#ifdef HAVE_ARCADE
#include "games/arcade/shelf.h"
#endif
#include "files/file_index.h"
#include "files/book_index.h"
#include "screens/playback/wps.h"
#include "playlist/playlist.h"
#include "playlist/stations.h"
#include "screens/playback/radio_tuner.h"
#include "database/sound_mix.h"
#include "playlist/viewer.h"
#include "playlist/catalog.h"
#include "screens/settings/exported_settings.h"
#include "database/tagcache.h"
#include "database/db_spoken.h"    /* whether the library holds any */
#include "screens/covers/album_covers.h"
#include "screens/system/db_search.h"
#include "screens/system/file_search.h"
#include "dircache.h"                 /* whether the file search has a source */
#include "screens/browse/album_charts.h"
#include "screens/browse/book_shelf.h"
#include "screens/browse/listen_progress.h"   /* every book's stats */
#include "screens/browse/featured_artists.h"
#include "screens/browse/browser_flat.h"
#include "speech/language.h"
#include "files/filetypes.h"
#include "viewers/text_viewer/text_viewer.h"
#include "viewers/playback_viewer/pv_row.h"
#include "disk.h"
#include "sound.h"
#ifdef USB_ENABLE_AUDIO
#include "usbstack/usb_audio.h"
#endif

struct root_items {
    int (*function)(void* param);
    void* param;
    const struct menu_item_ex *context_menu;
};
static int next_screen = GO_TO_ROOT; /* holding info about the upcoming screen
                                        * which is the current screen for the
                                        * rest of the code after load_screen
                                        * is called */
static int last_screen = GO_TO_ROOT; /* unfortunatly needed so we can resume
                                        or goto current track based on previous
                                        screen */

/* Set while the screen being loaded was reached by BACK */
static bool came_back;

/* Set when Now Playing left by going back, for root_menu() to choose a screen
 * that can be reopened: see wps_back_to() */
static bool back_from_wps;

/* The screen that opened Album covers' track list, Album covers or Artist
 * portraits, or GO_TO_ROOT when it was neither */
static int album_tracks_from = GO_TO_ROOT;

static int previous_music = GO_TO_WPS; /* Toggles behavior of the return-to
                                        * playback-button. Upstream this also
                                        * tracked the FM screen; this fork has
                                        * no tuner, so it only ever holds
                                        * GO_TO_WPS. */

static char current_track_path[MAX_PATH];
static void rootmenu_track_changed_callback(unsigned short id, void* param)
{
    (void)id;
    struct mp3entry *id3 = ((struct track_event *)param)->id3;
    strmemccpy(current_track_path, id3->path, MAX_PATH);
}

/* One file the browser opens on next entry instead of resuming where it was,
 * armed by the context menu's "Show in Files". Consumed once: the browser
 * goes back to its own position afterwards. */
static char reveal_path[MAX_PATH];

void browser_reveal_on_next_load(const char *path)
{
    strmemccpy(reveal_path, path, MAX_PATH);
}
/* Can a database screen be opened right now?
 *
 * Stricter than tagcache_is_usable(), which only asks whether a database
 * exists and says yes while one is being committed. Every tagcache_search()
 * is refused for the whole of a commit, so a screen opened then would come up
 * empty; waiting below instead shows progress and offers a way out. */
static bool tagcache_reachable(void)
{
    return tagcache_is_usable() && tagcache_search_ready();
}

/* The database browser's menus come from tagnavi.config, and without them it
 * opens a list that takes no buttons. */
static bool db_browser_ready(void)
{
    if (browser_db_ready())
        return true;
    splashf(HZ*3, "%s\n%s", str(LANG_FILE_NOT_FOUND),
            ROCKBOX_DIR "/tagnavi.config");
    return false;
}

/* Waits for the tagcache to become usable, showing build/init progress as
 * needed. Returns false if the user aborted (caller should bail out). */
static bool wait_for_tagcache_ready(void)
{
    if (!tagcache_reachable())
    {
        bool reinit_attempted = false;
        int idle_passes = 0;

        /* The commit meter below is drawn with its own voice held, because
         * the block inside the loop says the same thing at more length and
         * two announcements of one commit talk over each other. */
        splash_progress_set_silent(true);

        /* Now display progress until it's ready or the user exits */
        while(!tagcache_reachable())
        {
            struct tagcache_stat *stat = tagcache_get_stat();

            /* Allow user to exit */
            if (action_userabort(HZ/2))
                break;

            /* Maybe just needs to reboot due to delayed commit */
            if (stat->commit_delayed)
            {
                splash(HZ*2, ID2P(LANG_PLEASE_REBOOT));
                break;
            }

            /* The database isn't usable yet (missing, or a previous build
             * never finished). The background tagcache thread builds a
             * missing database on its own now, but if we've landed here with
             * nothing in progress, kick a rebuild automatically.
             *
             * readyvalid gates this and nothing else: a rebuild must not be
             * decided from a ready status nobody has ascertained. It is set
             * only by tagcache_commit_finalize(), so a commit that began
             * before this boot's first finalize leaves it false for the whole
             * run -- which is why the progress below must not sit behind it. */
            if (stat->readyvalid && !reinit_attempted && !stat->ready &&
                stat->processed_entries == 0 && stat->commit_step == 0)
            {
                reinit_attempted = true;
                tagcache_rebuild();
                idle_passes = 0;  /* it gets a grace window of its own */
            }

            /* Nothing is building, and nothing here can start one: either a
             * rebuild has been asked for already and did not take, or
             * readyvalid withholds the one above. The progress splash below
             * has no timeout, so left to itself it reports a build that is
             * not happening, for as long as the screen is up.
             *
             * A few passes of grace first -- the tagcache thread finalizes
             * about a second after boot, and until it does this state is
             * indistinguishable from a database that is merely still being
             * checked. After that a restart really is the repair: the boot
             * check commits a leftover database_tmp.tcd, and rebuilds
             * outright when the headers do not pass. */
            if (stat->commit_step == 0 && stat->processed_entries == 0)
            {
                if (++idle_passes > 6)
                {
                    splash(HZ*2, ID2P(LANG_PLEASE_REBOOT));
                    break;
                }
            }
            else
                idle_passes = 0;

            /* Announce building progress by voice, ahead of the splash below
             * so the richer wording is the one that is spoken. */
            static long talked_tick = 0;
            if(global_settings.talk_menu &&
               (talked_tick == 0
                || TIME_AFTER(current_tick, talked_tick+7*HZ)))
            {
                talked_tick = current_tick;
                if (stat->commit_step > 0)
                {
                    talk_id(LANG_TAGCACHE_INIT, false);
                    talk_number(stat->commit_step, true);
                    talk_id(VOICE_OF, true);
                    talk_number(tagcache_get_max_commit_step(), true);
                } else if(stat->processed_entries)
                {
                    talk_number(stat->processed_entries, false);
                    talk_id(LANG_BUILDING_DATABASE, true);
                }
            }

            /* The status-bar activity indicator (%ld) reports a scan running
             * behind another screen, and cannot report this one: the wait is
             * blocking, so the screen underneath is frozen and reads as broken
             * without something drawn over it saying why and how to leave. */
            if (stat->commit_step > 0)
            {
                if (lang_is_rtl())
                    splash_progress(stat->commit_step,
                                    tagcache_get_max_commit_step(),
                                    "(%s) [%d/%d] %s", str(LANG_OFF_ABORT),
                                    stat->commit_step,
                                    tagcache_get_max_commit_step(),
                                    str(LANG_TAGCACHE_INIT));
                else
                    splash_progress(stat->commit_step,
                                    tagcache_get_max_commit_step(),
                                    "%s [%d/%d] (%s)", str(LANG_TAGCACHE_INIT),
                                    stat->commit_step,
                                    tagcache_get_max_commit_step(),
                                    str(LANG_OFF_ABORT));
            }
            else
                splashf(0, str(LANG_BUILDING_DATABASE),
                        stat->processed_entries); /* (voiced above) */
        }

        splash_progress_set_silent(false);
    }
    return tagcache_reachable();
}

/* The album and artist tables come with the RAM copy, which loads some time
 * after the database is usable. A held RAM buffer means a load is coming; with
 * none, the copy was refused for this session and waiting cannot help. */
static bool wait_for_album_tables(void)
{
    if (!wait_for_tagcache_ready())
        return false;

    while (!tagcache_is_in_ram())
    {
        if (tagcache_get_stat()->ramcache_allocated <= 0)
        {
            splash(HZ*2, tagcache_ram_failed()
                       ? ID2P(LANG_TAGCACHE_RAM_FAILED)
                       : tagcache_ram_refused()
                       ? ID2P(LANG_TAGCACHE_RAM_REFUSED)
                       : ID2P(LANG_TAGCACHE_BUSY));
            return false;
        }
        splashf(0, "%s (%s)", str(LANG_WAIT), str(LANG_OFF_ABORT));
        if (action_userabort(HZ/2))
            return false;
    }
    return true;
}

/* The way a screen leaving with `ret_val` slides: back to the root or the
 * screen before, on to any other */
static enum transition_dir leaving_to(int ret_val)
{
    return ret_val >= 0 || ret_val == GO_TO_PREVIOUS_MUSIC
           ? TRANSITION_FORWARD : TRANSITION_BACK;
}

static int browser(void* param)
{
    int ret_val;
    struct browser_context* tc = browser_get_context();
    int filter = SHOW_SUPPORTED;
    char folder[MAX_PATH] = "/";
    /* stuff needed to remember position in file browser */
    static char last_folder[MAX_PATH] = "/";
    /* and stuff for the database browser */
    static int last_db_dirlevel = 0, last_db_selection = 0, last_ft_dirlevel = 0;
    /* A main-menu row's browse left for a screen one of its rows opens, kept
     * so BACK from that screen lands on the list it was opened from: a
     * tagnavi row's slot, or ROW_SLOT_PODCASTS */
    enum { ROW_SLOT_PODCASTS = -2 };
    static int row_slot = -1, row_dirlevel, row_selection, row_table;

    switch ((intptr_t)param)
    {
        case GO_TO_FILEBROWSER:
            filter = global_settings.dirfilter;
            if (reveal_path[0])
            {
                strcpy(folder, reveal_path);
                reveal_path[0] = '\0';
            }
            else if (global_settings.browse_current &&
                    last_screen == GO_TO_WPS &&
                    current_track_path[0])
            {
                strcpy(folder, current_track_path);
            }
            else if (!strcmp(last_folder, "/"))
            {
                strcpy(folder, global_settings.start_directory);
            }
            else
            {
#ifdef HAVE_HOTSWAP
                /* A folder on a card that is out opens the root instead */
                bool ejected = false;
                for (int i = 0; i < NUM_VOLUMES; i++)
                {
                    char vol_string[VOL_MAX_LEN + 1];
                    if (!volume_removable(i))
                        continue;
                    get_volume_name(i, vol_string);
                    if (!volume_present(i) &&
                        (strstr(last_folder, vol_string)
#ifdef HAVE_HOTSWAP_STORAGE_AS_MAIN
                         || i == 0
#endif
                        ))
                    {
                        ejected = true;
                        break;
                    }
                }
                if (ejected)
                    strcpy(folder, "/");
                else
#endif /* HAVE_HOTSWAP */
                    strcpy(folder, last_folder);
            }
            push_current_activity(ACTIVITY_FILEBROWSER);
        break;
        case GO_TO_DBBROWSER:
            if (!wait_for_tagcache_ready() || !db_browser_ready())
            {
                /* else the next Music opens on the album */
                browser_db_cancel_walk();
                return GO_TO_PREVIOUS;
            }
            filter = SHOW_ID3DB;
            last_ft_dirlevel = tc->dirlevel;
            /* Go to Album walks in from Music's root, not the resume point */
            if (browser_db_walk_pending())
                last_db_dirlevel = last_db_selection = 0;
            tc->dirlevel = last_db_dirlevel;
            tc->selected_item = last_db_selection;
            /* dirlevel and currtable have to agree, and this entry restores
             * only the first of them -- the table is whatever the last
             * database session left behind, which is not always a session
             * this one is resuming. A shortcut's listing or an album entered
             * from Album covers both end at level 0 with the table pointing
             * into the tree, and Music then opened inside that listing with
             * nothing above it: BACK left the browser instead of climbing to
             * the Music menu, and no press reached the menu at all.
             *
             * Level 0 is the Music menu, so that is the only table it can
             * mean. Forcing it also takes browser_db_load()'s fresh-root
             * path, which is where the shortcut base below is cleared. */
            if (tc->dirlevel == 0)
                tc->currtable = 0;
            /* A resume of its own is never a shortcut's jump, at any level. */
            browser_db_clear_shortcut_base();
            push_current_activity(ACTIVITY_DATABASEBROWSER);
        break;

#define TAGNAVI_CASE(n) case GO_TO_TAGNAVI_FIRST + (n):
        TAGNAVI_CASE(0)  TAGNAVI_CASE(1)  TAGNAVI_CASE(2)  TAGNAVI_CASE(3)
        TAGNAVI_CASE(4)  TAGNAVI_CASE(5)  TAGNAVI_CASE(6)  TAGNAVI_CASE(7)
        TAGNAVI_CASE(8)  TAGNAVI_CASE(9)  TAGNAVI_CASE(10) TAGNAVI_CASE(11)
        TAGNAVI_CASE(12) TAGNAVI_CASE(13) TAGNAVI_CASE(14) TAGNAVI_CASE(15)
        TAGNAVI_CASE(16) TAGNAVI_CASE(17) TAGNAVI_CASE(18) TAGNAVI_CASE(19)
#undef TAGNAVI_CASE
        {
            int slot = (intptr_t)param - GO_TO_TAGNAVI_FIRST;

            if (!wait_for_tagcache_ready() || !db_browser_ready())
                return GO_TO_PREVIOUS;
            if (!browser_db_get_main_menu_row(slot, NULL))
                return GO_TO_PREVIOUS; /* slot not backed by a real row */

            filter = SHOW_ID3DB;
            last_ft_dirlevel = tc->dirlevel;
            if (came_back && slot == row_slot)
            {
                tc->dirlevel = row_dirlevel;
                tc->selected_item = row_selection;
                tc->currtable = row_table;
                row_slot = -1;
                push_current_activity(ACTIVITY_DATABASEBROWSER);
                break;
            }
            row_slot = -1;
            /* Jump straight into this row's branch of the Database's root
             * menu, independent of the plain Database entry's own
             * last_db_dirlevel/selection resume memory. Looked up by the
             * row's identity (not position) so it survives tagnavi.config
             * reordering, and armed for browser_db_load() to apply on its next
             * fresh root load. Both halves of that fresh root are forced
             * here: rockbox_browse() resets nothing for an ID3-DB browse, so
             * dirlevel and currtable arrive holding whatever the last browse
             * left -- dirlevel the file tree's own depth, which
             * last_ft_dirlevel carries across this one. A shortcut is applied
             * only at TABLE_ROOT and dirlevel 0, so without both of these the
             * jump is dropped and the Music menu root is drawn in its place. */
            tc->dirlevel = 0;
            tc->currtable = 0;
            browser_db_enter_main_menu_row_on_next_load(slot);
            push_current_activity(ACTIVITY_DATABASEBROWSER);
        }
        break;

        case GO_TO_PODCASTS:
            if (!wait_for_tagcache_ready() || !db_browser_ready())
                return GO_TO_PREVIOUS;
            filter = SHOW_ID3DB;
            last_ft_dirlevel = tc->dirlevel;
            if (came_back && row_slot == ROW_SLOT_PODCASTS)
            {
                tc->dirlevel = row_dirlevel;
                tc->selected_item = row_selection;
                tc->currtable = row_table;
                row_slot = -1;
                push_current_activity(ACTIVITY_DATABASEBROWSER);
                break;
            }
            row_slot = -1;
            /* A fresh root, as a tagnavi row's above */
            tc->dirlevel = 0;
            tc->currtable = 0;
            browser_db_clear_shortcut_base();
            browser_db_enter_menu_on_next_load(BROWSER_DB_MENU_PODCASTS);
            push_current_activity(ACTIVITY_DATABASEBROWSER);
        break;

        case GO_TO_ALBUM_COVERS_TRACKS:
            if (!wait_for_tagcache_ready() || !db_browser_ready())
                return GO_TO_PREVIOUS;
            filter = SHOW_ID3DB;
            last_ft_dirlevel = tc->dirlevel;
            album_tracks_from = (last_screen == GO_TO_ALBUM_COVERS
                                 || last_screen == GO_TO_ARTIST_PORTRAITS)
                                ? last_screen : GO_TO_ROOT;
            /* browser_db_enter_album_tracks_on_next_load() was already armed by
             * album_covers.c's SELECT handler before it returned this code --
             * just need the standard ID3DB browse boilerplate here, same as
             * the TAGNAVI_CASE block above -- including the reset to a fresh
             * root, which is what the armed jump is applied on. */
            tc->dirlevel = 0;
            tc->currtable = 0;
            push_current_activity(ACTIVITY_DATABASEBROWSER);
        break;
    }

    struct browse_context browse = {
        .dirfilter = filter,
        .icon = Icon_NOICON,
        .root = folder,
    };

    /* The Search row at the top of the file browser's root. Offered only when
     * the directory cache can answer it: the names it searches are the cache's
     * and there is no second source, so without one the row would open a box
     * that finds nothing. Decided per browse rather than per directory load --
     * a cache that finishes building while the browser is open is picked up
     * the next time it is entered. */
    if ((intptr_t)param == GO_TO_FILEBROWSER && dircache_is_ready())
        browse.flags |= BROWSE_SEARCH_ROW;

    ret_val = rockbox_browse(&browse);

    /* Ahead of the activity's pop, which clears the list */
    transition_begin(leaving_to(ret_val));

    if (ret_val == GO_TO_WPS
        || ret_val == GO_TO_PREVIOUS_MUSIC
        || ret_val == GO_TO_PLUGIN)
        pop_current_activity_without_refresh();
    else
        pop_current_activity();

    switch ((intptr_t)param)
    {
        case GO_TO_FILEBROWSER:
            if (!get_current_file(last_folder, MAX_PATH) ||
                (!strchr(&last_folder[1], '/') &&
                 global_settings.start_directory[1] != '\0'))
            {
                last_folder[0] = '/';
                last_folder[1] = '\0';
            }
        break;
        case GO_TO_DBBROWSER:
            last_db_dirlevel = tc->dirlevel;
            last_db_selection = tc->selected_item;
            tc->dirlevel = last_ft_dirlevel;
            /* Go to Album's album on its own goes back as Direct's does, for
             * the same reason as GO_TO_ALBUM_COVERS_TRACKS below */
            if (browser_db_take_walk_fallback() && ret_val == GO_TO_ROOT
                && !browser_left_by_menu())
                ret_val = GO_TO_PREVIOUS;
        break;

#define TAGNAVI_CASE(n) case GO_TO_TAGNAVI_FIRST + (n):
        TAGNAVI_CASE(0)  TAGNAVI_CASE(1)  TAGNAVI_CASE(2)  TAGNAVI_CASE(3)
        TAGNAVI_CASE(4)  TAGNAVI_CASE(5)  TAGNAVI_CASE(6)  TAGNAVI_CASE(7)
        TAGNAVI_CASE(8)  TAGNAVI_CASE(9)  TAGNAVI_CASE(10) TAGNAVI_CASE(11)
        TAGNAVI_CASE(12) TAGNAVI_CASE(13) TAGNAVI_CASE(14) TAGNAVI_CASE(15)
        TAGNAVI_CASE(16) TAGNAVI_CASE(17) TAGNAVI_CASE(18) TAGNAVI_CASE(19)
#undef TAGNAVI_CASE
            /* The screens a row opens in place of a deeper list, and Now
             * Playing; the browser leaves for them with its own state
             * untouched. */
            if (ret_val == GO_TO_WPS
                || ret_val == GO_TO_BOOK_SHELF || ret_val == GO_TO_ALBUM_CHARTS
                || ret_val == GO_TO_DB_SEARCH
                || ret_val == GO_TO_FEATURED_ARTISTS
                || ret_val == GO_TO_LISTEN_STATS)
            {
                row_slot = (intptr_t)param - GO_TO_TAGNAVI_FIRST;
                row_dirlevel = tc->dirlevel;
                row_selection = tc->selected_item;
                row_table = tc->currtable;
            }
            /* Leave the database browser as a fresh Music entry would find it.
             * A shortcut enters at dirlevel 0 so one BACK leaves, so it never
             * passes back up through the Music menu, where browser_db_exit()
             * restores currtable from table_history. Left alone, currtable
             * points at the shortcut's own listing, and the next plain Music
             * entry opens that instead. The resume position is cleared with
             * it, as dirlevel and currtable have to agree. */
            tc->dirlevel = last_ft_dirlevel;
            tc->currtable = 0;
            last_db_dirlevel = 0;
            last_db_selection = 0;
        break;

        /* The same as a tagnavi row: Podcasts' table history is the Music
         * menu's, so Music cannot resume inside its own list after it. */
        case GO_TO_PODCASTS:
            if (ret_val == GO_TO_WPS
                || ret_val == GO_TO_DB_SEARCH || ret_val == GO_TO_LISTEN_STATS)
            {
                row_slot = ROW_SLOT_PODCASTS;
                row_dirlevel = tc->dirlevel;
                row_selection = tc->selected_item;
                row_table = tc->currtable;
            }
            tc->dirlevel = last_ft_dirlevel;
            tc->currtable = 0;
            last_db_dirlevel = 0;
            last_db_selection = 0;
        break;

        case GO_TO_ALBUM_COVERS_TRACKS:
            tc->dirlevel = last_ft_dirlevel;
            /* enter_album_tracks_directly() leaves currtable/currextra at the
             * album's flat track listing, and a later plain Music entry does
             * not reset currtable itself, so it would open this album with
             * dirlevel claiming the top. currtable 0 forces
             * browser_db_load()'s fresh-root path, and the Music resume
             * position is cleared so the two agree. */
            tc->currtable = 0;
            last_db_dirlevel = 0;
            last_db_selection = 0;
            /* BACK from an album's track list returns straight to Album
             * covers, not the main menu. Redirecting GO_TO_ROOT is safe here
             * and nowhere else in the tag-tree cases: this entry point is
             * reached only from Album covers and never passes dirlevel 0, so
             * GO_TO_ROOT can only mean BACK or MENU, and
             * browser_left_by_menu() tells them apart.
             *
             * Trap: GO_TO_PREVIOUS, never GO_TO_ALBUM_COVERS. load_screen()
             * restores last_screen from its old_previous, which is Album
             * covers, only on GO_TO_PREVIOUS; any other code leaves
             * last_screen at GO_TO_ALBUM_COVERS_TRACKS, and Album covers'
             * next GO_TO_PREVIOUS then bounces to the bare Music menu. Menu
             * is not redirected: it goes to the main menu, as in any list. */
            if (ret_val == GO_TO_ROOT && !browser_left_by_menu())
                ret_val = GO_TO_PREVIOUS;

            /* Both the ways back to Album covers are GO_TO_PREVIOUS by now,
             * so anything else is the user leaving this track list for good --
             * playing a track, which goes to the WPS. Album covers' resume
             * signal describes the track list, and outranks the playing track
             * on the next open whenever that comes, so it goes with it. */
            if (ret_val != GO_TO_PREVIOUS)
                album_covers_cancel_resume();
        break;
    }
    return ret_val;
}

/* The generic Plugins browser (apps/menus/plugin_menu.c's old Games/Apps/
 * Demos picker, and this screen's own later flat-PLUGIN_DIR replacement)
 * has been removed entirely: lastfm_scrobbler is the only plugin meant to
 * be user-reachable now (see apps/menus/main_menu.c's lastfm_scrobbler_item),
 * everything else is invoked directly by whatever core feature needs it.
 * GO_TO_BROWSEPLUGINS itself can't be removed from the enum/items[] table
 * without risk, though: a device with an existing saved config could still
 * have global_status.last_screen (or, with "start in: previous screen",
 * global_settings.start_in_screen) pointing at this slot from before this
 * change, and an unlisted items[] entry silently zero-initializes to a
 * NULL function pointer -- load_screen() would call through it and crash.
 * This stub exists purely so that stale reference redirects safely to the
 * root menu instead. GO_TO_RECENTBMARKS, Rockbox's Recent Bookmarks, and
 * GO_TO_MUSIC_QUIZ, the Music Quiz before it was a cart, are gone the same
 * way and take the same stub. */
static int plugins_browser_removed(void* param)
{
    (void)param;
    return GO_TO_ROOT;
}

/* While a computer plays through the sound card, the player's own playback is
 * refused, and Now Playing shows the stream as Line In. Not while the player
 * streams to a DAC, where its playback carries on. */
static bool line_in_playing(void)
{
#ifdef USB_ENABLE_AUDIO
    return usb_audio_get_active() && usb_audio_get_playing();
#else
    return false;
#endif
}

static int wpsscrn(void* param)
{
    int ret_val = GO_TO_PREVIOUS;
    int audstatus = audio_status();
    bool line_in = line_in_playing();
    (void)param;

    /* Playing, the WPS opens at once and clears the screen for its first
     * frame, so a render of the bar for the new activity would be thrown
     * away; the other two ways in can show a splash or a question first */
    if (audstatus || line_in)
        push_activity_without_refresh(ACTIVITY_WPS);
    else
        push_current_activity(ACTIVITY_WPS);

#ifdef USB_ENABLE_AUDIO
    if (line_in)
        ret_val = gui_wps_show_line_in();
    else
#endif
    if (audstatus)
    {
        talk_shutup();
        /* A station on air is the radio's to show; paused, Now Playing's,
         * which can play it again. Party Mode keeps the radio shut. */
        if (stations_playing() >= 0 && !(audstatus & AUDIO_STATUS_PAUSE)
            && !global_settings.party_mode)
            ret_val = radio_tuner();
        else
            ret_val = gui_wps_show();
    }
    /* A station stopped -- by its own Stop or a theme change -- is tuned in
     * again by the radio, live */
    else if (stations_playing() >= 0 && !global_settings.party_mode)
        ret_val = radio_tuner();
    else if (global_status.resume_index != -1)
    {
        DEBUGF("Resume index %d crc32 %lX offset %lX\n",
               global_status.resume_index,
               (unsigned long)global_status.resume_crc32,
               (unsigned long)global_status.resume_offset);
        if (playlist_resume() != -1)
        {
            playlist_resume_track(global_status.resume_index,
                global_status.resume_crc32,
                global_status.resume_elapsed,
                global_status.resume_offset);
            ret_val = gui_wps_show();
        }
    }
    else if (!file_exists(PLAYLIST_CONTROL_FILE))
        splash(HZ*2, ID2P(LANG_NOTHING_TO_RESUME));
    else if (yesno_pop(ID2P(LANG_REPLAY_FINISHED_PLAYLIST)) &&
             playlist_resume() != -1)
    {
        playlist_start(0, 0, 0);
        ret_val = gui_wps_show();
    }

    if (ret_val == GO_TO_PLAYLIST_VIEWER
        || ret_val == GO_TO_PLUGIN
        || ret_val == GO_TO_WPS
        || ret_val == GO_TO_PREVIOUS_MUSIC
        || ret_val == GO_TO_PREVIOUS_BROWSER
        || (ret_val == GO_TO_PREVIOUS
               && (last_screen == GO_TO_MAINMENU /* Settings */
                || last_screen == GO_TO_BROWSEPLUGINS
                || last_screen == GO_TO_SYSTEM_SCREEN
                || last_screen == GO_TO_PLAYLISTS_SCREEN)))
    {
        pop_current_activity_without_refresh();
    }
    else
        pop_current_activity();

    back_from_wps = ret_val == GO_TO_PREVIOUS;
    return ret_val;
}

/* Where going back from Now Playing lands, given the screen it was opened
 * from. Only a screen that reopens as it was left is gone back to. Album
 * covers' track list opens on a jump armed once, so it gives way to the screen
 * that opened it; the rest act on being entered -- Random Album would play
 * another album -- and give way to the root. */
static int wps_back_to(int screen)
{
    if (screen >= GO_TO_TAGNAVI_FIRST && screen <= GO_TO_TAGNAVI_LAST)
        return screen;
    switch (screen)
    {
        case GO_TO_FILEBROWSER:
        case GO_TO_DBBROWSER:
        case GO_TO_PODCASTS:
        case GO_TO_PLAYLISTS_SCREEN:
        case GO_TO_PLAYLIST_VIEWER:
        case GO_TO_ALBUM_COVERS:
        case GO_TO_ARTIST_PORTRAITS:
            return screen;
        case GO_TO_ALBUM_COVERS_TRACKS:
            return album_tracks_from;
        default:
            return GO_TO_ROOT;
    }
}

/* The screens that slide in and out with Screen Transitions: lists, which
 * draw once and wait for a button. Now Playing slides too, the whole screen,
 * its exits to a list beginning the slide away from it in wps.c, and so do
 * the carousels, which send theirs after their first frame. */
static bool slides(int screen)
{
    if (screen >= GO_TO_TAGNAVI_FIRST && screen <= GO_TO_TAGNAVI_LAST)
        return true;
    switch (screen)
    {
        case GO_TO_ALBUM_COVERS:
        case GO_TO_ARTIST_PORTRAITS:
        case GO_TO_FILEBROWSER:
        case GO_TO_DBBROWSER:
        case GO_TO_PODCASTS:
        case GO_TO_MAINMENU:
        case GO_TO_SYSTEM_SCREEN:
        case GO_TO_PLAYLISTS_SCREEN:
        case GO_TO_PLAYLIST_VIEWER:
        case GO_TO_ALBUM_COVERS_TRACKS:
        case GO_TO_ARCADE:
            return true;
        default:
            return false;
    }
}

/* Which of do_menu()'s return codes the root menu passes on, and which it
 * treats as "we are done with that menu". */
static int menu_result(int result)
{
    switch (result)
    {
        case GO_TO_PLUGIN:
        case GO_TO_PLAYLIST_VIEWER:
        case GO_TO_WPS:
        case GO_TO_PREVIOUS_MUSIC:
            return result;
        default:
            return GO_TO_ROOT;
    }
}

static int miscscrn(void * param)
{
    const struct menu_item_ex *menu = (const struct menu_item_ex*)param;
    return menu_result(do_menu(menu, NULL, NULL, false));
}


static int playlist_view_catalog(void * param)
{
    (void)param;
    push_current_activity(ACTIVITY_PLAYLISTBROWSER);
    bool item_was_selected = catalog_view_playlists();

    /* Ahead of the activity's pop, which clears the list */
    transition_begin(item_was_selected ? TRANSITION_FORWARD : TRANSITION_BACK);
    if (item_was_selected)
    {
        pop_current_activity_without_refresh();
        return GO_TO_WPS;
    }
    pop_current_activity();
    return GO_TO_ROOT;
}

static int playlist_view(void * param)
{
    (void)param;
    int val;

    val = playlist_viewer();
    switch (val)
    {
        case PLAYLIST_VIEWER_MAINMENU:
        case PLAYLIST_VIEWER_USB:
            return GO_TO_ROOT;
        case PLAYLIST_VIEWER_GO_TO_LIBRARY:
            return GO_TO_ALBUM_COVERS_TRACKS;
        case PLAYLIST_VIEWER_OK:
            return GO_TO_PREVIOUS;
    }
    return GO_TO_PREVIOUS;
}

static int album_covers_scrn(void* param)
{
    (void)param;
    if (!wait_for_album_tables())
        return GO_TO_PREVIOUS;
    return album_covers(NULL);
}

static int db_search_scrn(void* param)
{
    (void)param;
    /* Nothing armed here. Every Search reaches db_search_run() through this
     * function, the Music and Audiobooks rows included, so arming anything
     * would overwrite what browser_db_enter() had just asked for. Covering
     * the whole library is what an unarmed search already does, and that is
     * exactly what the main menu's own row wants. */
    return db_search_run();
}

static int file_search_scrn(void* param)
{
    (void)param;
    return file_search_run();
}

static int featured_artists_scrn(void* param)
{
    (void)param;
    if (!wait_for_tagcache_ready())
        return GO_TO_PREVIOUS;
    return featured_artists_show();
}

static int featured_tracks_scrn(void* param)
{
    (void)param;
    if (!wait_for_tagcache_ready())
        return GO_TO_PREVIOUS;
    return featured_artists_run();
}

static int artist_portraits_scrn(void* param)
{
    (void)param;
    if (!wait_for_album_tables())
        return GO_TO_PREVIOUS;
    return artist_portraits(NULL);
}

/* The text viewer restores the reading position itself, so this only has to
 * find the document. text_viewer_last_document() has normally already hidden
 * the row when there is nothing to open, but it is asked when the menu is
 * drawn and the file can go away between then and the keypress -- hence the
 * same question again here, with something to say when the answer has
 * changed. */
static int lastdoc_scrn(void* param)
{
    char path[MAX_PATH];
    (void)param;

    if (!text_viewer_last_document(path, sizeof(path)) || !file_exists(path))
    {
        splash(HZ*2, ID2P(LANG_FILE_NOT_FOUND));
        return GO_TO_PREVIOUS;
    }
    return text_viewer(path);
}

/* Both read the album tables, which come with the database in RAM -- so they
 * wait for the RAM copy, not merely for a database that exists. */
static int album_charts_scrn(void* param)
{
    (void)param;
    if (!wait_for_album_tables())
        return GO_TO_PREVIOUS;
    return album_charts_run();
}

static int random_album_scrn(void* param)
{
    (void)param;
    if (!wait_for_album_tables())
        return GO_TO_PREVIOUS;
    return album_random();
}

static int book_shelf_scrn(void* param)
{
    (void)param;
    if (!wait_for_album_tables())
        return GO_TO_PREVIOUS;
    return book_shelf_run();
}

/* No database wait for these two: their list comes from the file index, which
 * walks the disk itself and knows nothing about the tag database. */
static int documents_scrn(void* param)
{
    (void)param;
    return browser_flat(false);
}

static int images_scrn(void* param)
{
    (void)param;
    return browser_flat(true);
}

static int books_scrn(void* param)
{
    (void)param;
    return ebook_shelf_run();
}

static int videos_scrn(void* param)
{
    (void)param;
#ifdef HAVE_VIDEO_SHELF
    return video_shelf_run();
#else
    return GO_TO_PREVIOUS;
#endif
}

/* Whether the Videos row has anything to open: never on a player that
 * plays no video */
static bool videos_found(void)
{
#ifdef HAVE_VIDEO_SHELF
    return video_index_has_videos();
#else
    return false;
#endif
}

static int arcade_scrn(void* param)
{
    (void)param;
#ifdef HAVE_ARCADE
    return arcade_shelf_run();
#else
    return GO_TO_PREVIOUS;
#endif
}

/* Spun.
 *
 * It has to be a root-menu screen to work at all now that a card can be
 * played: GO_TO_WPS is zero, and a menu action signals "I am finished" by
 * returning non-zero, so nothing below the root menu can ask for the WPS. */
static int playback_viewer_scrn(void* param)
{
    (void)param;
    return pv_row_screen();
}

static int listen_stats_scrn(void* param)
{
    (void)param;
    return listen_progress_show_all();
}

/* These are all static const'd from apps/menus/ *.c
   so little hack so we can use them */
/* system_menu is not here: exported_settings.h declares it properly, and this
   list drops the const, which conflicts. */
extern struct menu_item_ex
        file_menu,
        tagcache_menu,
        music_menu,
        main_menu_,
        manage_settings,
        playlist_options,
        info_menu;

/* One tree. Settings Mode decides how much of it is shown rather than which of
 * two menus opens -- see the enum in settings.h.
 *
 * Opens on Sound Settings, with Search scrolled off the top rather than merely
 * unselected. Search is a way *into* the tree rather than a part of it, and a
 * settings screen whose first row is a search box reads as though that is
 * where the settings start. Same treatment the album lists give [Random] and
 * <All tracks>: one flick of the wheel brings it back. A remembered row comes
 * first. */
static int settings_scrn(void * param)
{
    (void)param;
    int selected = 1;
    if (!menu_recall(&main_menu_, &selected) || selected == 1)
        menu_set_pending_top_item(1);
    return menu_result(do_menu(&main_menu_, &selected, NULL, false));
}

static const struct root_items items[] = {
    [GO_TO_FILEBROWSER] =   { browser, (void*)GO_TO_FILEBROWSER, &file_menu},
    [GO_TO_DBBROWSER] =     { browser, (void*)GO_TO_DBBROWSER, &tagcache_menu },
    [GO_TO_WPS] =           { wpsscrn, NULL, &playback_settings },
    [GO_TO_MAINMENU] =      { settings_scrn, NULL, &manage_settings },


    [GO_TO_RECENTBMARKS] =  { plugins_browser_removed, NULL, NULL },
    [GO_TO_BROWSEPLUGINS] = { plugins_browser_removed, NULL, NULL },
    [GO_TO_PLAYLISTS_SCREEN] = { playlist_view_catalog, NULL,
                                                        &playlist_options },
    [GO_TO_PLAYLIST_VIEWER] = { playlist_view, NULL, &playlist_options },
    [GO_TO_SYSTEM_SCREEN] = { miscscrn, &info_menu, &system_menu },
    [GO_TO_SHORTCUTMENU] = { do_shortcut_menu, NULL, NULL },
    [GO_TO_ALBUM_COVERS] = { album_covers_scrn, NULL, NULL },
    [GO_TO_ARTIST_PORTRAITS] = { artist_portraits_scrn, NULL, NULL },
    [GO_TO_LASTDOC] = { lastdoc_scrn, NULL, &text_viewer_menu },
    [GO_TO_ALBUM_CHARTS] = { album_charts_scrn, NULL, &tagcache_menu },
    [GO_TO_RANDOM_ALBUM] = { random_album_scrn, NULL, &tagcache_menu },
    [GO_TO_BOOK_SHELF] = { book_shelf_scrn, NULL, &tagcache_menu },
    [GO_TO_DB_SEARCH] = { db_search_scrn, NULL, &tagcache_menu },
    [GO_TO_FILE_SEARCH] = { file_search_scrn, NULL, &file_menu },
    [GO_TO_FEATURED_ARTISTS] = { featured_artists_scrn, NULL, &music_menu },
    [GO_TO_FEATURED_TRACKS] = { featured_tracks_scrn, NULL, &music_menu },
    [GO_TO_DOCUMENTS] = { documents_scrn, NULL, &text_viewer_menu },
    [GO_TO_IMAGES] = { images_scrn, NULL, NULL },
    [GO_TO_BOOKS] = { books_scrn, NULL, &text_viewer_menu },
    [GO_TO_ARCADE] = { arcade_scrn, NULL, NULL },
    [GO_TO_VIDEOS] = { videos_scrn, NULL, NULL },
    [GO_TO_PODCASTS] = { browser, (void*)GO_TO_PODCASTS, &tagcache_menu },
    [GO_TO_SPUN] = { playback_viewer_scrn, NULL, NULL },
    [GO_TO_MUSIC_QUIZ] = { plugins_browser_removed, NULL, NULL },
    [GO_TO_LISTEN_STATS] = { listen_stats_scrn, NULL, &tagcache_menu },
    [GO_TO_ALBUM_COVERS_TRACKS] = { browser, (void*)GO_TO_ALBUM_COVERS_TRACKS, &tagcache_menu },
/* One reserved slot per tagnavi.config root-menu tag-browse row (see
 * GO_TO_TAGNAVI_FIRST in root_menu.h); all share the same dispatch function
 * and only differ in which slot index they carry as param. */
#define TAGNAVI_ITEMS_ENTRY(n) \
    [GO_TO_TAGNAVI_FIRST + (n)] = \
        { browser, (void*)(GO_TO_TAGNAVI_FIRST + (n)), &tagcache_menu }
    TAGNAVI_ITEMS_ENTRY(0),  TAGNAVI_ITEMS_ENTRY(1),  TAGNAVI_ITEMS_ENTRY(2),
    TAGNAVI_ITEMS_ENTRY(3),  TAGNAVI_ITEMS_ENTRY(4),  TAGNAVI_ITEMS_ENTRY(5),
    TAGNAVI_ITEMS_ENTRY(6),  TAGNAVI_ITEMS_ENTRY(7),  TAGNAVI_ITEMS_ENTRY(8),
    TAGNAVI_ITEMS_ENTRY(9),  TAGNAVI_ITEMS_ENTRY(10), TAGNAVI_ITEMS_ENTRY(11),
    TAGNAVI_ITEMS_ENTRY(12), TAGNAVI_ITEMS_ENTRY(13), TAGNAVI_ITEMS_ENTRY(14),
    TAGNAVI_ITEMS_ENTRY(15), TAGNAVI_ITEMS_ENTRY(16), TAGNAVI_ITEMS_ENTRY(17),
    TAGNAVI_ITEMS_ENTRY(18), TAGNAVI_ITEMS_ENTRY(19),
#undef TAGNAVI_ITEMS_ENTRY

};
#define NUM_ITEMS (int)(sizeof(items)/sizeof(*items))

static int item_callback(int action,
                         const struct menu_item_ex *this_item,
                         struct gui_synclist *this_list);

/* Hide the Shortcuts root entry entirely when no shortcuts are defined -- a
 * menu item whose callback returns ACTION_EXIT_MENUITEM for the count request is
 * left out of the list (see init_menu_lists() in menu.c). */
static int shortcut_menu_callback(int action,
                                  const struct menu_item_ex *this_item,
                                  struct gui_synclist *this_list)
{
    (void)this_item;
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM && !shortcuts_available())
        return ACTION_EXIT_MENUITEM;
    return action;
}

MENUITEM_RETURNVALUE(shortcut_menu, ID2P(LANG_SHORTCUTS), GO_TO_SHORTCUTMENU,
                        shortcut_menu_callback, Icon_Bookmark);

MENUITEM_RETURNVALUE(file_browser, ID2P(LANG_DIR_BROWSER), GO_TO_FILEBROWSER,
                        NULL, Icon_file_view_menu);
MENUITEM_RETURNVALUE(db_browser, ID2P(LANG_MUSIC_BROWSER), GO_TO_DBBROWSER,
                        NULL, Icon_Audio);
MENUITEM_RETURNVALUE(album_covers_item, ID2P(LANG_ALBUM_COVERS),
                     GO_TO_ALBUM_COVERS,
                        NULL, Icon_Folder);
MENUITEM_RETURNVALUE(artist_portraits_item, ID2P(LANG_ARTIST_PORTRAITS), GO_TO_ARTIST_PORTRAITS,
                        NULL, Icon_Folder);
MENUITEM_RETURNVALUE(continue_reading, ID2P(LANG_CONTINUE_READING), GO_TO_LASTDOC,
                        item_callback, Icon_Font);
MENUITEM_RETURNVALUE(random_album_item, ID2P(LANG_RANDOM_ALBUM), GO_TO_RANDOM_ALBUM,
                        NULL, Icon_Playlist);
MENUITEM_RETURNVALUE(db_search_item, ID2P(LANG_DB_SEARCH), GO_TO_DB_SEARCH,
                        NULL, Icon_Audio);
MENUITEM_RETURNVALUE(documents_item, ID2P(LANG_DOCUMENTS), GO_TO_DOCUMENTS,
                        item_callback, Icon_Font);
MENUITEM_RETURNVALUE(images_item, ID2P(LANG_IMAGES), GO_TO_IMAGES,
                        item_callback, Icon_Font);
MENUITEM_RETURNVALUE(books_item, ID2P(LANG_EBOOKS), GO_TO_BOOKS,
                        item_callback, Icon_Font);
MENUITEM_RETURNVALUE(arcade_item, ID2P(LANG_ARCADE), GO_TO_ARCADE,
                        item_callback, Icon_Plugin);
MENUITEM_RETURNVALUE(videos_item, ID2P(LANG_VIDEOS), GO_TO_VIDEOS,
                        item_callback, Icon_Font);
MENUITEM_RETURNVALUE(spun_item, ID2P(LANG_SPUN), GO_TO_SPUN,
                        NULL, Icon_Audio);
MENUITEM_RETURNVALUE(podcasts_item, ID2P(LANG_PODCASTS), GO_TO_PODCASTS,
                        NULL, Icon_Audio);

/* Dynamic-text menu items for the reserved GO_TO_TAGNAVI_FIRST.. slots: the
 * displayed name/voice for slot N is fetched fresh from browser_db's parsed
 * "main" menu every time it's drawn (via list_get_name_data carrying the
 * slot index), rather than a compile-time string -- so these track
 * tagnavi.config's actual row names/order without needing a rebuild. A slot
 * with no backing row (index >= browser_db_get_main_menu_tag_row_count())
 * safely renders as blank rather than returning NULL. */
static char *tagnavi_item_get_name(int selected_item, void *data,
                                    char *buffer, size_t buffer_len)
{
    (void)selected_item;
    int index = (int)(intptr_t)data;
    const unsigned char *name;

    if (!browser_db_get_main_menu_row(index, &name))
    {
        buffer[0] = '\0';
        return buffer;
    }
    strlcpy(buffer, P2STR((unsigned char *)name), buffer_len);
    return buffer;
}

static int tagnavi_item_speak(int selected_item, void *data)
{
    (void)selected_item;
    int index = (int)(intptr_t)data;
    const unsigned char *name;

    if (browser_db_get_main_menu_row(index, &name))
    {
        talk_string((const char *)name, false);
    }
    return 0;
}

#define TAGNAVI_DECL(n) \
    MENUITEM_RETURNVALUE_DYNTEXT(tagnavi_item_##n, GO_TO_TAGNAVI_FIRST + (n), \
        NULL, tagnavi_item_get_name, tagnavi_item_speak, \
        (void*)(intptr_t)(n), Icon_Audio)
TAGNAVI_DECL(0)
TAGNAVI_DECL(1)
TAGNAVI_DECL(2)
TAGNAVI_DECL(3)
TAGNAVI_DECL(4)
TAGNAVI_DECL(5)
TAGNAVI_DECL(6)
TAGNAVI_DECL(7)
TAGNAVI_DECL(8)
TAGNAVI_DECL(9)
TAGNAVI_DECL(10)
TAGNAVI_DECL(11)
TAGNAVI_DECL(12)
TAGNAVI_DECL(13)
TAGNAVI_DECL(14)
TAGNAVI_DECL(15)
TAGNAVI_DECL(16)
TAGNAVI_DECL(17)
TAGNAVI_DECL(18)
TAGNAVI_DECL(19)
#undef TAGNAVI_DECL
static char *get_wps_item_name(int selected_item, void * data,
                               char *buffer, size_t buffer_len)
{
    (void)selected_item; (void)data; (void)buffer; (void)buffer_len;
    if (audio_status() || line_in_playing())
        return ID2P(LANG_NOW_PLAYING);
    return ID2P(LANG_RESUME_PLAYBACK);
}
MENUITEM_RETURNVALUE_DYNTEXT(wps_item, GO_TO_WPS, item_callback,
                                get_wps_item_name,
                                NULL, NULL, Icon_Playback_menu);
MENUITEM_RETURNVALUE(menu_, ID2P(LANG_SETTINGS), GO_TO_MAINMENU,
                        NULL, Icon_Submenu_Entered);
MENUITEM_RETURNVALUE(playlists, ID2P(LANG_PLAYLISTS), GO_TO_PLAYLISTS_SCREEN,
                     NULL, Icon_Playlist);
/* The dynamic playlist -- what playing an album built, not a saved .m3u. Named
 * for it: "queue" means a single track carrying PLAYLIST_QUEUED, which the
 * viewer marks with a "+" in this very list. */
MENUITEM_RETURNVALUE(current_playlist, ID2P(LANG_CURRENT_PLAYLIST),
                     GO_TO_PLAYLIST_VIEWER, NULL, Icon_Playlist);
MENUITEM_RETURNVALUE(system_menu_, ID2P(LANG_SYSTEM), GO_TO_SYSTEM_SCREEN,
                     NULL, Icon_System_menu);

struct menu_item_ex root_menu_;
static struct menu_callback_with_desc root_menu_desc = {
        item_callback, ID2P(LANG_ROCKBOX_TITLE), Icon_Rockbox };

/* These strings are the tokens written into the saved main-menu order, so they
 * are an on-disk format and not free to rename with the code. "pictureflow" is
 * the screen now called Album covers; changing it would drop the row from
 * every config.cfg already out there. */
static struct menu_table menu_table[] = {
    { "pictureflow", &album_covers_item },
    { "artistportraits", &artist_portraits_item },
    { "database", &db_browser },
    { "files", &file_browser },
    { "wps", &wps_item },
    { "reading", &continue_reading },
    { "random", &random_album_item },
    { "search", &db_search_item },
    { "docs", &documents_item },
    { "images", &images_item },
    { "books", &books_item },
    { "videos", &videos_item },
    { "arcade", &arcade_item },
    { "spun", &spun_item },
    { "podcasts", &podcasts_item },
    { "playlists", &playlists },
    { "currentplaylist", &current_playlist },
    { "shortcuts", &shortcut_menu },
    { "settings", &menu_ },
    { "system_menu", &system_menu_ },
    /* Kept last: root_menu_get_options()/root_menu_set_default() trim the
     * *tail* of this array down to however many of these are actually backed
     * by a tagnavi.config row (browser_db_get_main_menu_tag_row_count()), so any
     * unbacked slots must be the last entries here, not mixed in earlier. */
#define TAGNAVI_TABLE_ENTRY(n) { "tagnavi" #n, &tagnavi_item_##n }
    TAGNAVI_TABLE_ENTRY(0),  TAGNAVI_TABLE_ENTRY(1),  TAGNAVI_TABLE_ENTRY(2),
    TAGNAVI_TABLE_ENTRY(3),  TAGNAVI_TABLE_ENTRY(4),  TAGNAVI_TABLE_ENTRY(5),
    TAGNAVI_TABLE_ENTRY(6),  TAGNAVI_TABLE_ENTRY(7),  TAGNAVI_TABLE_ENTRY(8),
    TAGNAVI_TABLE_ENTRY(9),  TAGNAVI_TABLE_ENTRY(10), TAGNAVI_TABLE_ENTRY(11),
    TAGNAVI_TABLE_ENTRY(12), TAGNAVI_TABLE_ENTRY(13), TAGNAVI_TABLE_ENTRY(14),
    TAGNAVI_TABLE_ENTRY(15), TAGNAVI_TABLE_ENTRY(16), TAGNAVI_TABLE_ENTRY(17),
    TAGNAVI_TABLE_ENTRY(18), TAGNAVI_TABLE_ENTRY(19),
#undef TAGNAVI_TABLE_ENTRY
};
#define MAX_MENU_ITEMS (sizeof(menu_table) / sizeof(struct menu_table))
static struct menu_item_ex *root_menu__[MAX_MENU_ITEMS];

/* How many of root_menu__[] the menu shows. */
static void root_menu_set_count(unsigned count)
{
    root_menu_.flags &= ~(MENU_COUNT_MASK << MENU_COUNT_SHIFT);
    root_menu_.flags |= MENU_ITEM_COUNT(count);
}

/* The default order of the main menu: Resume/Now Playing, Music, Album
 * covers, [tagnavi rows, in whatever order they're already in], Playlists,
 * Files, Books, Shortcuts, Settings, System. Applied by root_menu_set_default()
 * only -- a saved order is the user's, and nothing that loads or amends it
 * may re-sort it, or Move in Customize Main Menu is undone on the spot. It is
 * a pass rather than the order of menu_table[] because tagnavi slots must
 * stay the *last* entries there for root_menu_active_count() to trim
 * unbacked ones from the end.
 *
 * Every item not named in before_tagnavi/after_tagnavi falls into the
 * middle "tagnavi" group by construction, preserving its relative order.
 * Missing items are skipped, not left as gaps. */
static void root_menu_apply_canonical_order(void)
{
    static const struct menu_item_ex * const before_tagnavi[] = {
        &wps_item, &continue_reading,
        &db_browser, &album_covers_item, &artist_portraits_item,
        &random_album_item,
    };
    static const struct menu_item_ex * const after_tagnavi[] = {
        &current_playlist, &playlists, &spun_item,
        &file_browser, &books_item, &videos_item, &documents_item,
        &images_item,
        &arcade_item, &shortcut_menu,
        &menu_, &system_menu_,
    };
    struct menu_item_ex *reordered[MAX_MENU_ITEMS];
    unsigned count = MENU_GET_COUNT(root_menu_.flags);
    unsigned out = 0;
    unsigned i, k;

    for (k = 0; k < ARRAYLEN(before_tagnavi); k++)
        for (i = 0; i < count; i++)
            if (root_menu__[i] == before_tagnavi[k])
            {
                reordered[out++] = root_menu__[i];
                break;
            }

    for (i = 0; i < count; i++)
    {
        bool matched = false;
        for (k = 0; !matched && k < ARRAYLEN(before_tagnavi); k++)
            matched = (root_menu__[i] == before_tagnavi[k]);
        for (k = 0; !matched && k < ARRAYLEN(after_tagnavi); k++)
            matched = (root_menu__[i] == after_tagnavi[k]);
        if (!matched)
            reordered[out++] = root_menu__[i];
    }

    for (k = 0; k < ARRAYLEN(after_tagnavi); k++)
        for (i = 0; i < count; i++)
            if (root_menu__[i] == after_tagnavi[k])
            {
                reordered[out++] = root_menu__[i];
                break;
            }

    memcpy(root_menu__, reordered, out * sizeof(root_menu__[0]));

    /* The count follows what was actually written. It cannot normally change
     * -- every item lands in exactly one of the three groups -- but if it ever
     * did, leaving the old count standing would draw whatever stale pointer
     * was left in the tail as if it were a real row. */
    if (out != count)
        root_menu_set_count(out);
}

/* Of MAX_MENU_ITEMS, how many are actually usable right now -- hides any
 * trailing GO_TO_TAGNAVI_FIRST.. slots beyond browser_db's real row count (see
 * the comment on menu_table[] above) from both the Customize Main Menu
 * screen and the default-enabled root menu. Safe to call at any time: with
 * no tagcache/browser_db, or before browser_db_init() has parsed tagnavi.config,
 * browser_db_get_main_menu_tag_row_count() simply returns 0 and every reserved
 * slot is hidden until real data is available. */
static int root_menu_active_count(void)
{
    int real = browser_db_get_main_menu_tag_row_count();
    if (real > TAGNAVI_MAIN_MENU_SLOTS)
        real = TAGNAVI_MAIN_MENU_SLOTS;
    return MAX_MENU_ITEMS - (TAGNAVI_MAIN_MENU_SLOTS - real);
}

/* The tagnavi slot an item is, or -1. */
static int tagnavi_slot_of_item(const struct menu_item_ex *item)
{
    int tagnavi_start = MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS;
    int n;

    for (n = 0; n < TAGNAVI_MAIN_MENU_SLOTS; n++)
        if (menu_table[tagnavi_start + n].item == item)
            return n;
    return -1;
}

enum list_row_kind root_menu_item_kind(const struct menu_item_ex *item)
{
    int slot = tagnavi_slot_of_item(item);

    return slot < 0 ? LIST_ROW_ACTION : browser_db_get_main_menu_row_kind(slot);
}

/* The items that are turned off, and where: after this many of the items
 * that are on. The root menu shows none of them; they are kept so that
 * its editor can show each where it was, and written back into
 * "root menu order" with a '!' before the key. */
static struct {
    int8_t idx;                 /* into menu_table[] */
    uint8_t after;
} root_menu_off[MAX_MENU_ITEMS];
static unsigned root_menu_off_count;

/* Keeps each item that is turned off in its place when an item that is on
 * is added at, or taken from, position 'at' */
static void root_menu_off_shift(unsigned at, int by)
{
    unsigned k;

    for (k = 0; k < root_menu_off_count; k++)
        if (root_menu_off[k].after > at)
            root_menu_off[k].after += by;
}

/* The root_menu_off[] entry for 'item', or -1 */
static int root_menu_off_find(const struct menu_item_ex *item)
{
    unsigned k;

    for (k = 0; k < root_menu_off_count; k++)
        if (menu_table[root_menu_off[k].idx].item == item)
            return k;
    return -1;
}

/* Where a row goes that the order does not name, on or off -- the rows off by
 * default, or new since the order was saved: turned off, after the first of
 * its anchors that is on, else before Settings. Customize Main Menu then
 * shows it there, and turning it on leaves it there. Podcasts and the tagnavi
 * rows are left out: their settings and tagnavi.config place them. The
 * Arcade and Videos join turned on instead: each shows itself only once
 * there is a game or a video (item_callback()), so it costs an order saved
 * before it nothing. */
static const struct {
    const struct menu_item_ex *item;
    const struct menu_item_ex *after[3];
} root_menu_homes[] = {
    { &books_item,        { &file_browser, NULL } },
    { &videos_item,       { &books_item, &file_browser } },
    { &documents_item,    { &books_item, &file_browser } },
    { &images_item,       { &documents_item, &books_item, &file_browser } },
    { &arcade_item,        { &images_item, &documents_item, &file_browser } },
    { &random_album_item, { &db_browser, NULL } },
    { &db_search_item,    { &db_browser, NULL } },
    { &current_playlist,  { &playlists, NULL } },
};

/* Where in root_menu__[] 'item' is, or 'count' */
static unsigned root_menu_find(const struct menu_item_ex *item, unsigned count)
{
    unsigned i;

    for (i = 0; i < count && root_menu__[i] != item; i++)
        ;
    return i;
}

/* Turned off at its home, if the order does not name it. 'home' indexes
 * root_menu_homes[], or is -1 for before Settings. */
static void root_menu_place(int idx, int home)
{
    const struct menu_item_ex *item = menu_table[idx].item;
    unsigned count = MENU_GET_COUNT(root_menu_.flags);
    unsigned at = root_menu_find(&menu_, count);

    if (root_menu_find(item, count) < count || item == &podcasts_item
        || root_menu_off_find(item) >= 0
        || root_menu_off_count >= MAX_MENU_ITEMS)
        return;
    for (int a = 0; home >= 0 && a < 3; a++)
    {
        unsigned i = root_menu_find(root_menu_homes[home].after[a], count);

        if (i < count)
        {
            at = i + 1;
            break;
        }
    }
    if (item == &arcade_item || item == &videos_item)
    {
        if (count < MAX_MENU_ITEMS)
        {
            memmove(&root_menu__[at + 1], &root_menu__[at],
                    (count - at) * sizeof(root_menu__[0]));
            root_menu__[at] = (struct menu_item_ex *)item;
            root_menu_off_shift(at, 1);
            root_menu_set_count(count + 1);
        }
        return;
    }
    root_menu_off[root_menu_off_count].idx = idx;
    root_menu_off[root_menu_off_count].after = at;
    root_menu_off_count++;
}

/* The homes in their table's order, which is theirs where two share a
 * place, then every other row */
static void root_menu_place_unlisted(void)
{
    int tagnavi_start = MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS;
    int idx;

    for (unsigned k = 0; k < ARRAYLEN(root_menu_homes); k++)
        for (idx = 0; idx < tagnavi_start; idx++)
            if (menu_table[idx].item == root_menu_homes[k].item)
                root_menu_place(idx, k);
    for (idx = 0; idx < tagnavi_start; idx++)
        root_menu_place(idx, -1);
}

/* A Music row on the main menu is saved by its name, as tagnavi.config writes
 * it: "t:" and its key for one of Music's own rows, "c:" for one of the custom
 * menu's (browser_db_main_menu_slot_key()). Editing the file then leaves the
 * other rows alone. config.cfg is read before the file is parsed, so a name
 * read then is kept here with where it stood, and placed by
 * root_menu_fixup_tagnavi_slots(). "tagnavi<n>", the slot number older builds
 * saved, is still read, and written back as a name. */
#define SLOT_KEY_MAX (LAYOUT_KEY_MAX + 3)
static struct {
    char key[SLOT_KEY_MAX];
    bool off;
    uint8_t at;                 /* how many rows that are on stood before it */
} pending_slots[TAGNAVI_MAIN_MENU_SLOTS];
static unsigned pending_slot_count;

static bool is_slot_key(const char *key)
{
    return (key[0] == 't' || key[0] == 'c') && key[1] == ':';
}

/* settings_load() reads the saved order before browser_db_init() has parsed
 * tagnavi.config, so root_menu_load_from_cfg() cannot tell which tagnavi
 * slots are backed by a row and keeps every one the order names, in place.
 * Called once from root_menu()'s first entry, when the row count is known,
 * this drops the slots that turned out to have no row. Trap: re-adding the
 * named slots here instead, after the load dropped them, puts them at the
 * end of the menu wherever the user had moved them. */
static void root_menu_fixup_tagnavi_slots(void)
{
    unsigned count = MENU_GET_COUNT(root_menu_.flags);
    unsigned i, out = 0, placed = 0;

    /* The rows saved by name, now that the names have slots: each where it
     * stood, counting those already put back before it */
    for (i = 0; i < pending_slot_count; i++)
    {
        int slot = browser_db_main_menu_slot_of_key(pending_slots[i].key);
        int idx = MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS + slot;
        const struct menu_item_ex *item;
        unsigned at = pending_slots[i].at + placed;

        if (slot < 0 || slot >= TAGNAVI_MAIN_MENU_SLOTS)
            continue;
        item = menu_table[idx].item;
        if (root_menu_find(item, count) < count
            || root_menu_off_find(item) >= 0)
            continue;
        if (at > count)
            at = count;
        if (pending_slots[i].off)
        {
            if (root_menu_off_count < MAX_MENU_ITEMS)
            {
                root_menu_off[root_menu_off_count].idx = idx;
                root_menu_off[root_menu_off_count].after = at;
                root_menu_off_count++;
            }
        }
        else if (count < MAX_MENU_ITEMS)
        {
            memmove(&root_menu__[at + 1], &root_menu__[at],
                    (count - at) * sizeof(root_menu__[0]));
            root_menu__[at] = (struct menu_item_ex *)item;
            root_menu_off_shift(at, 1);
            count++;
            placed++;
        }
    }
    pending_slot_count = 0;
    root_menu_set_count(count);

    for (i = 0; i < count; i++)
    {
        int slot = tagnavi_slot_of_item(root_menu__[i]);

        if (slot < 0 || browser_db_get_main_menu_row(slot, NULL))
            root_menu__[out++] = root_menu__[i];
        else
            root_menu_off_shift(out, -1);
    }

    if (out != count)
        root_menu_set_count(out);
}

/* Segregate Audiobooks owns the Audiobooks row: one setting, one feature.
 * Auto puts the row in the main menu while the library holds any books and
 * Off takes it away, so nobody has to visit Customize Main Menu to finish
 * switching the thing on.
 *
 * Customize Main Menu still lists it, which is deliberate -- that screen is
 * how a row is *positioned*, and taking it away would mean the one row nobody
 * could move. Toggling the setting re-asserts whichever state it wants.
 *
 * A row the user has hidden stays hidden on first entry, and comes back where
 * it was when the setting is turned on.
 *
 * Safe before tagnavi.config is parsed: the slot comes back -1 and this does
 * nothing, which is why root_menu() calls it again on first entry. */
static void spoken_row(struct menu_item_ex *item,
                       const struct menu_item_ex *after, bool on, bool unhide)
{
    unsigned count = MENU_GET_COUNT(root_menu_.flags);
    unsigned i;
    int off;

    for (i = 0; i < count; i++)
        if (root_menu__[i] == item)
            break;

    if (on)
    {
        unsigned at = count;

        off = root_menu_off_find(item);
        if (i < count || count >= MAX_MENU_ITEMS || (off >= 0 && !unhide))
            return;                     /* already there, no room, or hidden */

        if (off >= 0)
        {
            /* Where it was hidden, and no longer listed as turned off */
            if (root_menu_off[off].after < count)
                at = root_menu_off[off].after;
            root_menu_off_count--;
            memmove(&root_menu_off[off], &root_menu_off[off + 1],
                    (root_menu_off_count - off) * sizeof(root_menu_off[0]));
        }
        else
        {
            /* After 'after', else after Music, else before Settings, else
             * last */
            if ((i = root_menu_find(after, count)) < count
                || (i = root_menu_find(&db_browser, count)) < count)
                at = i + 1;
            else
                at = root_menu_find(&menu_, count);
        }

        memmove(&root_menu__[at + 1], &root_menu__[at],
                (count - at) * sizeof(root_menu__[0]));
        root_menu__[at] = item;
        root_menu_off_shift(at, 1);
        count++;
    }
    else
    {
        if (i >= count)
            return;                     /* already absent */
        memmove(&root_menu__[i], &root_menu__[i + 1],
                (count - i - 1) * sizeof(root_menu__[0]));
        root_menu_off_shift(i, -1);
        count--;
    }

    root_menu_set_count(count);
}

/* The Audiobooks row: the main menu's tagnavi row opening the audiobooks
 * menu, or NULL before tagnavi.config is parsed */
static struct menu_item_ex *audiobooks_item(void)
{
    int slot = browser_db_spoken_main_menu_slot();

    if (slot < 0 || slot >= TAGNAVI_MAIN_MENU_SLOTS)
        return NULL;
    return (struct menu_item_ex *)
        menu_table[MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS + slot].item;
}

/* Whether the library holds spoken word of 'kind', counting genres not read
 * yet as holding it: a row shown for nothing beats one missing at boot */
static bool spoken_held(int kind)
{
    int held = db_spoken_kinds_held();

    return held < 0 || (held & (1 << kind));
}

static void audiobooks_row(bool on, bool unhide)
{
    struct menu_item_ex *books = audiobooks_item();

    if (books)
        spoken_row(books, &db_browser, on && spoken_held(1), unhide);
}

/* After Audiobooks where that is on, else after Music */
static void podcasts_row(bool on, bool unhide)
{
    if (audiobooks_item())
        spoken_row((struct menu_item_ex *)&podcasts_item, audiobooks_item(),
                   on && spoken_held(2), unhide);
}

void root_menu_set_audiobooks_row(bool on)
{
    audiobooks_row(on, true);
}

void root_menu_set_podcasts_row(bool on)
{
    podcasts_row(on, true);
}

/* menu_table[] less the tagnavi slots whose row is hidden, such as Custom
 * menu with no tagnavi_custom.config: the slot keeps its number, but Customize
 * Main Menu does not offer it. */
struct menu_table *root_menu_get_options(int *nb_options)
{
    static struct menu_table shown[MAX_MENU_ITEMS];
    int tagnavi_start = MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS;
    int i, n = 0;

    for (i = 0; i < root_menu_active_count(); i++)
        if (i < tagnavi_start
            || browser_db_get_main_menu_row(i - tagnavi_start, NULL))
            shown[n++] = menu_table[i];

    *nb_options = n;
    return shown;
}

const char *root_menu_option_key(const struct menu_table *option, char *buf,
                                 size_t size)
{
    int slot = tagnavi_slot_of_item(option->item);

    if (slot >= 0 && browser_db_main_menu_slot_key(slot, buf, size))
        return buf;
    return option->string;
}

/* The menu_table[] index a config token names, or -1. Tagnavi slots by number
 * match whether or not tagnavi.config has been parsed yet: see
 * root_menu_fixup_tagnavi_slots(). Anything else unmatched is a key from an
 * older build, or a typo, and is dropped. */
static int menu_table_index_of_key(const char *key)
{
    int i;

    if (is_slot_key(key))
    {
        i = browser_db_main_menu_slot_of_key(key);
        return i >= 0 && i < TAGNAVI_MAIN_MENU_SLOTS
               ? (int)MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS + i : -1;
    }

    for (i = 0; i < root_menu_active_count(); i++)
        if (!strcmp(key, menu_table[i].string))
            return i;
    for (i = MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS; i < (int)MAX_MENU_ITEMS; i++)
        if (!strcmp(key, menu_table[i].string))
            return i;
    return -1;
}

void root_menu_load_from_cfg(void* setting, char *value)
{
    char *next = value, *start, *end;
    unsigned int menu_item_count = 0;
    bool main_menu_added = false;

    if (*value == '-')
    {
        root_menu_set_default(setting, NULL);
        return;
    }
    root_menu_off_count = 0;
    pending_slot_count = 0;
    root_menu_.flags = MENU_HAS_DESC | MT_MENU;
    root_menu_.submenus = (const struct menu_item_ex **)&root_menu__;
    root_menu_.callback_and_desc = &root_menu_desc;

    while (next && menu_item_count < MAX_MENU_ITEMS)
    {
        start = next;
        next = strchr(next, ',');
        if (next)
        {
            *next = '\0';
            next++;
        }
        start = skip_whitespace(start);
        /* Trailing spaces only: a row's name can have them inside */
        for (end = start + strlen(start); end > start && end[-1] == ' '; end--)
            ;
        *end = '\0';
        if (is_slot_key(start + (*start == '!')) && !browser_db_ready())
        {
            if (pending_slot_count < ARRAYLEN(pending_slots))
            {
                bool off = *start == '!';

                strmemccpy(pending_slots[pending_slot_count].key, start + off,
                           SLOT_KEY_MAX);
                pending_slots[pending_slot_count].off = off;
                pending_slots[pending_slot_count].at = menu_item_count;
                pending_slot_count++;
            }
            continue;
        }
        if (*start == '!')
        {
            int off = menu_table_index_of_key(start + 1);

            if (off >= 0 && root_menu_off_count < MAX_MENU_ITEMS)
            {
                root_menu_off[root_menu_off_count].idx = off;
                root_menu_off[root_menu_off_count].after = menu_item_count;
                root_menu_off_count++;
            }
            continue;
        }
        int idx = *start ? menu_table_index_of_key(start) : -1;
        unsigned k;

        if (idx < 0)
            continue;

        /* Once only, however many times the key is listed. Nothing
         * downstream removes a repeat: it goes into root_menu__ twice,
         * root_menu_write_to_cfg() writes it out twice from there, and
         * the next load reads it back twice -- so a configuration that
         * ever gained a duplicate key kept it, showing the row twice in
         * Customize Main Menu and on the main menu itself. Skipping it
         * here also repairs such a configuration on its next save. */
        for (k = 0; k < menu_item_count; k++)
        {
            if (root_menu__[k] == menu_table[idx].item)
                break;
        }
        if (k < menu_item_count)
            continue;

        root_menu__[menu_item_count++] = (struct menu_item_ex *)menu_table[idx].item;
        if (menu_table[idx].item == &menu_)
            main_menu_added = true;
    }
    if (!main_menu_added)
        root_menu__[menu_item_count++] = (struct menu_item_ex *)&menu_;
    /* An item listed both on and off is off, but for Settings */
    for (unsigned i = menu_item_count; i-- > 0; )
    {
        if (root_menu__[i] == &menu_
            || root_menu_off_find(root_menu__[i]) < 0)
            continue;
        memmove(&root_menu__[i], &root_menu__[i + 1],
                (menu_item_count - i - 1) * sizeof(root_menu__[0]));
        root_menu_off_shift(i, -1);
        menu_item_count--;
    }
    root_menu_.flags |= MENU_ITEM_COUNT(menu_item_count);
    root_menu_place_unlisted();
    /* A .cfg loaded once tagnavi.config is parsed gets no first entry to
     * drop the slots it names that have no row. */
    if (browser_db_ready())
        root_menu_fixup_tagnavi_slots();
    *(bool*)setting = true;
}

/* One key of "root menu order", '!' before it for an item turned off. A
 * Music row by its name, once tagnavi.config is parsed. */
static int write_key(char *buf, int buf_len, bool off, int idx)
{
    char name[SLOT_KEY_MAX];
    int slot = idx - (MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS);
    const char *key = menu_table[idx].string;
    int written;

    if (slot >= 0 && browser_db_main_menu_slot_key(slot, name, sizeof name))
        key = name;
    written = snprintf(buf, buf_len, "%s%s, ", off ? "!" : "", key);

    return written >= buf_len ? buf_len - 1 : written;
}

/* Whether 'item', a row Segregate owns, is out of the menu only because the
 * library holds none of its kind: not there, not turned off, its setting
 * Auto. Saved as shown, or a save made meanwhile would turn it off. */
static bool auto_absent(const struct menu_item_ex *item, unsigned count)
{
    bool on;
    int kind;

    if (item == NULL)
        return false;
    if (item == &podcasts_item)
    {
        on = global_settings.segregate_podcasts;
        kind = 2;
    }
    else if (item == audiobooks_item())
    {
        on = global_settings.segregate_audiobooks;
        kind = 1;
    }
    else
        return false;
    return on && !spoken_held(kind) && root_menu_find(item, count) >= count
           && root_menu_off_find(item) < 0;
}

static void write_shown(char **buf, int *buf_len,
                        const struct menu_item_ex *item)
{
    for (unsigned j = 0; j < MAX_MENU_ITEMS && *buf_len > 0; j++)
        if (menu_table[j].item == item)
        {
            int written = write_key(*buf, *buf_len, false, j);

            *buf_len -= written;
            *buf += written;
            return;
        }
}

char* root_menu_write_to_cfg(void* setting, char*buf, int buf_len)
{
    (void)setting;
    unsigned i, written, j;
    unsigned count = MENU_GET_COUNT(root_menu_.flags);
    const struct menu_item_ex *books = audiobooks_item();

    for (i = 0; i <= count; i++)
    {
        /* With Music off the menu, the rows Auto keeps out go at the end */
        if (i == count && root_menu_find(&db_browser, count) >= count)
        {
            if (auto_absent(books, count))
                write_shown(&buf, &buf_len, books);
            /* After a shown Audiobooks row it is written below, with it */
            if (root_menu_find(books, count) >= count
                && auto_absent(&podcasts_item, count))
                write_shown(&buf, &buf_len, &podcasts_item);
        }
        /* The items turned off that stood before this one, or at the end */
        for (unsigned k = 0; k < root_menu_off_count && buf_len > 0; k++)
        {
            if (root_menu_off[k].after == i
                || (i == count && root_menu_off[k].after > count))
            {
                written = write_key(buf, buf_len, true, root_menu_off[k].idx);
                buf_len -= written;
                buf += written;
            }
        }
        if (i == count)
            break;

        /* Stop once the buffer is full. snprintf() returns how much it
         * would have written, so on truncation buf_len goes negative, and
         * passed to the next call it converts to a huge size_t: an
         * out-of-bounds write, not a truncated string. */
        if (buf_len <= 0)
            break;
        for (j=0; j<MAX_MENU_ITEMS; j++)
        {
            if (menu_table[j].item == root_menu__[i])
            {
                written = write_key(buf, buf_len, false, j);
                buf_len -= written;
                buf += written;
                break;
            }
        }

        /* The rows Auto keeps out for now, where they would stand */
        if (root_menu__[i] == &db_browser && auto_absent(books, count))
            write_shown(&buf, &buf_len, books);
        if ((root_menu__[i] == books
             || (root_menu__[i] == &db_browser
                 && root_menu_find(books, count) >= count))
            && auto_absent(&podcasts_item, count))
            write_shown(&buf, &buf_len, &podcasts_item);
    }
    /* Rows saved by name and not placed yet, because tagnavi.config is not
     * parsed: kept, at the end rather than lost */
    for (i = 0; i < pending_slot_count && buf_len > 0; i++)
    {
        written = snprintf(buf, buf_len, "%s%s, ",
                           pending_slots[i].off ? "!" : "",
                           pending_slots[i].key);
        written = written >= (unsigned)buf_len ? (unsigned)buf_len - 1
                                               : written;
        buf_len -= written;
        buf += written;
    }
    return buf;
}

void root_menu_set_default(void* setting, void* defaultval)
{
    unsigned i;
    int active_count = root_menu_active_count();
    int tagnavi_start = MAX_MENU_ITEMS - TAGNAVI_MAIN_MENU_SLOTS;
    unsigned out = 0;
    (void)defaultval;
    pending_slot_count = 0;

    root_menu_.flags = MENU_HAS_DESC | MT_MENU;
    root_menu_.submenus = (const struct menu_item_ex **)&root_menu__;
    root_menu_.callback_and_desc = &root_menu_desc;
    root_menu_off_count = 0;

    for (i=0; i<(unsigned)active_count; i++)
    {
        /* Tagnavi rows start disabled on a fresh/default configuration --
         * opt in via Customize Main Menu, rather than every "main"
         * tagnavi.config row automatically cluttering the menu on first
         * boot. Requested explicitly. They're still counted by
         * root_menu_active_count() (so main_menu_config.c's "not yet
         * enabled" section can list them as available to turn on), just
         * not included here. */
        if ((int)i >= tagnavi_start)
            continue;
        /* Likewise off to begin with. Random album and Search have homes in
         * the Music menu, so leaving them out of the root menu costs nothing
         * but a level of nesting -- and a root entry that plays something the
         * moment it is chosen is not one to hand someone unasked. Documents
         * and Images are off because most players hold neither; on a device
         * with no documents on it they would be two rows that only ever say
         * there is nothing to show.
         *
         * That home is a setting now: Edit Menus > Music
         * turns any Music row off, and nothing here knows. Turn off
         * Random album there without adding it here and the feature has
         * nowhere left to be reached from -- the user's to make, but not one
         * either screen warns about.
         *
         * Current playlist is off for a different reason: it is already the
         * first entry of the Playlists context menu ("View Current Playlist"),
         * and the WPS reaches it too, so nothing is stranded by leaving the
         * root row out -- unlike the four above, this one cannot be made
         * unreachable from here. The Quiz has its home in the Music menu
         * as well. Podcasts is placed by its setting, after Audiobooks:
         * see podcasts_row(). */
        if (menu_table[i].item == &random_album_item
            || menu_table[i].item == &db_search_item
            || menu_table[i].item == &documents_item
            || menu_table[i].item == &images_item
            || menu_table[i].item == &current_playlist
            || menu_table[i].item == &podcasts_item)
            continue;
        root_menu__[out++] = (struct menu_item_ex *)menu_table[i].item;
    }
    root_menu_.flags |= MENU_ITEM_COUNT(out);
    root_menu_apply_canonical_order();
    root_menu_place_unlisted();
    audiobooks_row(global_settings.segregate_audiobooks, false);
    podcasts_row(global_settings.segregate_podcasts, false);
    *(bool*)setting = false;
}

bool root_menu_is_changed(void* setting, void* defaultval)
{
    (void)defaultval;
    return *(bool*)setting;
}

static int item_callback(int action,
                         const struct menu_item_ex *this_item,
                         struct gui_synclist *this_list)
{
    (void)this_list;
    switch (action)
    {
        case ACTION_TREE_STOP:
            return ACTION_REDRAW;
        case ACTION_REQUEST_MENUITEM:
            if (this_item == &wps_item)
            {
                /* Hide the row when choosing it could only report "nothing to
                 * resume". These are wpsscrn()'s own ways of producing a
                 * screen -- playing already, the sound card's Line In, a
                 * stored resume point, or a finished playlist it can offer to
                 * replay -- so the two must be kept in step: if they drift,
                 * the row either lies or hides something that would have
                 * worked. */
                if (!audio_status() && !line_in_playing() &&
                    global_status.resume_index == -1 &&
                    !file_exists(PLAYLIST_CONTROL_FILE))
                    return ACTION_EXIT_MENUITEM;
            }
            else if (this_item == &continue_reading)
            {
                /* Hide the row unless there is a document to reopen. Costs
                 * the same two file lookups the row above already spends,
                 * and on the same terms: this runs while the menu is being
                 * drawn for someone who just pressed a button, not on a
                 * timer, so it is not disk traffic that can hold off
                 * spindown or idle poweroff. */
                char path[MAX_PATH];
                if (!text_viewer_last_document(path, sizeof(path)) ||
                    !file_exists(path))
                    return ACTION_EXIT_MENUITEM;
            }
            else if (this_item == &arcade_item)
            {
                /* On from the start, and shown once the File Index has
                 * found a game: one header read, on the same terms. A
                 * player without the Arcade never shows it. */
#ifdef HAVE_ARCADE
                if (!file_index_has_games())
#endif
                    return ACTION_EXIT_MENUITEM;
            }
            /* Shown once the File Index has found one to open, on the same
             * terms as the Arcade: opened empty, each would only say so */
            else if ((this_item == &documents_item &&
                      !file_index_has_documents()) ||
                     (this_item == &images_item &&
                      !file_index_has_images()) ||
                     (this_item == &books_item && !book_index_has_books()) ||
                     (this_item == &videos_item && !videos_found()))
                return ACTION_EXIT_MENUITEM;
        break;
    }
    return action;
}

static int get_selection(int last_screen)
{
    int i;
    /* Only the populated prefix of root_menu__[] is valid -- MAX_MENU_ITEMS
     * (ARRAYLEN(root_menu__)) now includes the reserved-but-often-unused
     * tagnavi slots (see menu_table[]'s comment), and entries beyond the
     * current count are stale/uninitialized, not NULL-safe zeroed slots to
     * skip past silently. Scanning past the real count risks dereferencing
     * garbage on a target where address 0 is mapped, ordinary DRAM rather
     * than a faulting NULL page. */
    int len = MENU_GET_COUNT(root_menu_.flags);
    for(i=0; i < len; i++)
    {
        if (((root_menu__[i]->flags&MENU_TYPE_MASK) == MT_RETURN_VALUE) &&
            (root_menu__[i]->value == last_screen))
        {
            return i;
        }
    }
    return 0;
}

static inline int load_screen(int screen)
{
    /* set the global_status.last_screen before entering,
        if we dont we will always return to the wrong screen on boot */
    int old_previous = last_screen;
    int ret_val;
    enum current_activity activity = ACTIVITY_UNKNOWN;
    if (screen <= GO_TO_ROOT)
        return screen;
    if (screen == GO_TO_ALBUM_COVERS_TRACKS && featured_artists_take_instead())
        screen = GO_TO_FEATURED_TRACKS;
    if (screen == GO_TO_WPS)
        transition_whole_screen();
    else if (!slides(screen))
        transition_cancel();
    if (screen == old_previous)
        old_previous = GO_TO_ROOT;
    global_status.last_screen = screen;
    status_save(false);

    if (screen == GO_TO_BROWSEPLUGINS)
        activity = ACTIVITY_PLUGINBROWSER;
    else if (screen == GO_TO_MAINMENU)
        activity = ACTIVITY_SETTINGS;
    else if (screen == GO_TO_SYSTEM_SCREEN)
        activity =  ACTIVITY_SYSTEMSCREEN;
    /* Deliberately NOT handling GO_TO_ALBUM_COVERS here: album_covers()
     * itself is also reachable directly from apps/gui/wps.c (the "coverflow"
     * WPS select-action and the custom STOP-opens-coverflow behavior),
     * bypassing this dispatcher entirely, so it pushes/pops
     * ACTIVITY_ALBUMCOVERS itself to cover both entry paths. See
     * screens/covers/album_covers.c's album_covers(). */

    if (activity != ACTIVITY_UNKNOWN)
        push_current_activity(activity);

    ret_val = items[screen].function(items[screen].param);

    if (slides(screen))
        transition_begin(leaving_to(ret_val));

    if (activity != ACTIVITY_UNKNOWN)
    {
        if (ret_val == GO_TO_PLUGIN
            || ret_val == GO_TO_WPS
            || ret_val == GO_TO_PREVIOUS_MUSIC
            || ret_val == GO_TO_PREVIOUS_BROWSER
            || ret_val == GO_TO_FILEBROWSER)
        {
            pop_current_activity_without_refresh();
        }
        else
            pop_current_activity();
    }

    last_screen = screen;
    if (ret_val == GO_TO_PREVIOUS)
        last_screen = old_previous;
    return ret_val;
}

/* The main menu row a long press is on, and the settings it opens on, for
 * the menu below */
static const struct menu_item_ex *ctx_row;
static const struct menu_item_ex *ctx_settings;

enum { ROW_MOVE, ROW_HIDE, ROW_SETTINGS, ROW_COUNT };

/* Titled with the row's own name */
static char *row_menu_name(int selected_item, void *data,
                           char *buffer, size_t buffer_len)
{
    (void)data;
    switch (selected_item)
    {
        case ROW_MOVE:
            return (char *)str(LANG_MOVE);
        case ROW_HIDE:
            return (char *)str(LANG_HIDE);
        case ROW_SETTINGS:
            return (char *)str(LANG_SETTINGS);
    }

    /* A row can name itself by a lang ID rather than text -- Now Playing and
     * Resume Playback do -- so it is read through P2STR() like a desc */
    if (ctx_row->flags & MENU_DYNAMIC_DESC)
        return (char *)P2STR((unsigned char *)
            ctx_row->menu_get_name_and_icon->list_get_name(0,
                ctx_row->menu_get_name_and_icon->list_get_name_data,
                buffer, buffer_len));
    if (ctx_row->flags & MENU_HAS_DESC)
        return (char *)P2STR(ctx_row->callback_and_desc->desc);
    return (char *)str(LANG_ONPLAY_MENU_TITLE);
}

static int row_menu_callback(int action, const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list)
{
    (void)this_list;
    if (action == ACTION_REQUEST_MENUITEM)
    {
        intptr_t row = (intptr_t)this_item;

        if ((row == ROW_HIDE && !main_menu_item_hideable(ctx_row))
            || (row == ROW_SETTINGS && ctx_settings == NULL))
            return ACTION_EXIT_MENUITEM;
    }
    return action;
}

static const struct menu_get_name_and_icon row_menu_desc =
    { row_menu_callback, row_menu_name, NULL, NULL, Icon_NOICON };
static const struct menu_item_ex row_menu =
    { MT_RETURN_ID|MENU_DYNAMIC_DESC|MENU_ITEM_COUNT(ROW_COUNT),
      { .strings = NULL }, { .menu_get_name_and_icon = &row_menu_desc } };

/* The order as Move found it: the turned-off rows' places count the rows
 * before it, so the drop is made from it */
static struct menu_item_ex *carry_order[MAX_MENU_ITEMS];
static unsigned carry_count;

/* A row Move carried, kept where it was dropped */
static void row_dropped(const struct menu_item_ex *item)
{
    unsigned count = MENU_GET_COUNT(root_menu_.flags);
    unsigned i = root_menu_find(item, count);
    const struct menu_item_ex *after = i > 0 ? root_menu__[i - 1] : NULL;

    if (count == carry_count)
        memcpy(root_menu__, carry_order, count * sizeof(root_menu__[0]));
    main_menu_place_item(item, after);
    /* Saving lists a Segregate row with nothing in it; out again, as the
     * root loop takes it out on its way into the menu */
    audiobooks_row(global_settings.segregate_audiobooks, false);
    podcasts_row(global_settings.segregate_podcasts, false);
}

/* A main menu row's long press: Move, Hide, and the settings of the screen
 * it opens */
static int load_context_screen(int selection)
{
    int retval = GO_TO_PREVIOUS;

    ctx_row = root_menu__[selection];
    ctx_settings = NULL;
    push_current_activity(ACTIVITY_CONTEXTMENU);
    if ((ctx_row->flags&MENU_TYPE_MASK) == MT_RETURN_VALUE)
        ctx_settings = items[ctx_row->value].context_menu;
    /* special cases */
    else if (ctx_row == &info_menu)
        ctx_settings = &system_menu;

    switch (do_menu(&row_menu, NULL, NULL, false))
    {
        case ROW_MOVE:
            carry_count = MENU_GET_COUNT(root_menu_.flags);
            memcpy(carry_order, root_menu__,
                   carry_count * sizeof(root_menu__[0]));
            menu_carry(ctx_row, row_dropped);
            break;
        case ROW_HIDE:
            main_menu_hide_item(ctx_row);
            break;
        case ROW_SETTINGS:
            retval = do_menu(ctx_settings, NULL, NULL, false);
            break;
        case MENU_ATTACHED_USB:
            retval = GO_TO_ROOT;
            break;
    }
    pop_current_activity();
    return retval;
}

static void ignore_back_button_stub(bool ignore)
{
    (void) ignore;
}

static int root_menu_setup_screens(void)
{
    int new_screen = next_screen;
    if (global_settings.start_in_screen == 0)
        new_screen = global_status.last_screen;
    else
        new_screen = global_settings.start_in_screen - 2;

    /* A saved index can outlive the screen it named -- this fork removes root
       entries -- and an unlisted items[] slot is a NULL function pointer that
       load_screen() would call through. GO_TO_ROOT is the only negative
       ever saved: another is a damaged file, and one with no case in
       root_menu()'s switch spins that loop for ever. */
    if (new_screen < GO_TO_ROOT || new_screen >= NUM_ITEMS
        || (new_screen >= 0 && new_screen != GO_TO_PLUGIN
            && !items[new_screen].function))
        new_screen = GO_TO_ROOT;
    else if (new_screen == GO_TO_PLUGIN)
    {
        if (global_status.last_screen == GO_TO_SHORTCUTMENU)
        {
            /* Can make this any value other than GO_TO_SHORTCUTMENU
               otherwise it takes over on startup when the user wanted
               the plugin at key - LANG_START_SCREEN */
            global_status.last_screen = GO_TO_PLUGIN;
        }
        if(global_status.last_screen == GO_TO_SHORTCUTMENU ||
           global_status.last_screen == GO_TO_PLUGIN)
        {
            if (global_settings.start_in_screen == 0)
            {  /* Start in: Previous Screen */
                last_screen = GO_TO_PREVIOUS;
                global_status.last_screen = GO_TO_ROOT;
                /* since the plugin has GO_TO_PLUGIN as origin it
                   will just return GO_TO_PREVIOUS <=> GO_TO_PLUGIN in a loop
                   To allow exit after restart we check for GO_TO_ROOT
                   if so exit to ROOT after the plugin exits */
            }
        }
    }
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, rootmenu_track_changed_callback);

    if (new_screen == GO_TO_WPS && global_settings.unplug_autoresume)
    {
       new_screen = GO_TO_ROOT;
        if (headphones_inserted())
            new_screen = GO_TO_WPS;
    }

    return new_screen;
}

/* Whether the screen just left was left by the Menu button, from its last
 * press, which is the one that left it. Menu Returns to Top asks. */
static bool left_by_menu_button(void)
{
    int button;

    get_action_statuscode(&button);
    return (button & ~(BUTTON_REL | BUTTON_REPEAT)) == PAD_BACK;
}

static int browser_default(void)
{
    switch (global_settings.browser_default)
    {
        case BROWSER_DEFAULT_DB:
            return GO_TO_DBBROWSER;
        case BROWSER_DEFAULT_PL_CAT:
            return GO_TO_PLAYLISTS_SCREEN;
        case BROWSER_DEFAULT_FILES:
        default:
            return GO_TO_FILEBROWSER;
    }
}

void root_menu(void)
{
    int previous_browser = browser_default();
    int selected = 0;

    /* A failed tagnavi.config parse reports no rows at all, and the fixup
     * would drop every database slot from the saved order for good. */
    if (browser_db_ready())
        root_menu_fixup_tagnavi_slots();
    /* Now that tagnavi.config has been parsed the slot can be found, which it
     * could not be when the setting was loaded. */
    audiobooks_row(global_settings.segregate_audiobooks, false);
    podcasts_row(global_settings.segregate_podcasts, false);
    /* No refresh: whichever screen comes first draws the bar in full */
    push_activity_without_refresh(ACTIVITY_MAINMENU);
    next_screen = root_menu_setup_screens();

    while (true)
    {
        debug_log_notice();
        /* A playlist that ran out, extended here rather than where it ended:
         * this is the UI thread, and the work is seconds of disk. Silent
         * either way -- nobody is looking at the screen when the music
         * stops.
         *
         * The music resumes and the screen does not move. The flag can be
         * minutes old by the time control reaches here -- a playlist ending
         * while somebody browses is only noticed when they leave the browser
         * -- so sending them to the playing screen would take over a press
         * that was going somewhere else. */
        if (sound_mix_continue_due())
            sound_mix_continue(global_settings.mix_length);

        switch (next_screen)
        {
            case MENU_ATTACHED_USB:
            case MENU_SELECTED_EXIT:
                /* fall through */
            case GO_TO_ROOT:
                /* The library may have gained or lost its books since:
                 * before the cursor is placed, which a row added or taken
                 * away above it would move */
                audiobooks_row(global_settings.segregate_audiobooks, false);
                podcasts_row(global_settings.segregate_podcasts, false);
                if (last_screen != GO_TO_ROOT)
                    selected = get_selection(last_screen);
                if (global_settings.menu_returns_to_top && left_by_menu_button())
                    selected = 0;
                global_status.last_screen = GO_TO_ROOT; /* We've returned to ROOT */
                /* When we are in the main menu we want the hardware BACK
                 * button to be handled by HOST instead of rockbox */
                ignore_back_button_stub(true);

                next_screen = do_menu(&root_menu_, &selected, NULL, false);
                if (next_screen >= 0 || next_screen == GO_TO_PREVIOUS_MUSIC)
                    transition_begin(TRANSITION_FORWARD);

                ignore_back_button_stub(false);
                came_back = false;

                if (next_screen != GO_TO_PREVIOUS)
                    last_screen = GO_TO_ROOT;
                break;
            case GO_TO_DBBROWSER:
#define TAGNAVI_CASE(n) case GO_TO_TAGNAVI_FIRST + (n):
            TAGNAVI_CASE(0)  TAGNAVI_CASE(1)  TAGNAVI_CASE(2)  TAGNAVI_CASE(3)
            TAGNAVI_CASE(4)  TAGNAVI_CASE(5)  TAGNAVI_CASE(6)  TAGNAVI_CASE(7)
            TAGNAVI_CASE(8)  TAGNAVI_CASE(9)  TAGNAVI_CASE(10) TAGNAVI_CASE(11)
            TAGNAVI_CASE(12) TAGNAVI_CASE(13) TAGNAVI_CASE(14) TAGNAVI_CASE(15)
            TAGNAVI_CASE(16) TAGNAVI_CASE(17) TAGNAVI_CASE(18) TAGNAVI_CASE(19)
#undef TAGNAVI_CASE
            case GO_TO_FILEBROWSER:
            case GO_TO_PLAYLISTS_SCREEN:
                previous_browser = next_screen;
                goto load_next_screen;
                break;

            case GO_TO_PREVIOUS:
            {
                came_back = true;
                next_screen = last_screen;
                /* A screen other than the one left is reached with no history
                 * of its own, so BACK from it goes to the root rather than to
                 * Now Playing again */
                if (back_from_wps)
                {
                    back_from_wps = false;
                    next_screen = wps_back_to(last_screen);
                    if (next_screen != last_screen)
                        last_screen = GO_TO_ROOT;
                    break;
                }
                if (last_screen == GO_TO_PLUGIN)/* for WPS */
                    last_screen = GO_TO_PREVIOUS;
                else if (last_screen == GO_TO_PREVIOUS)
                    next_screen = GO_TO_ROOT;
                break;
            }

            case GO_TO_PREVIOUS_BROWSER:
                next_screen = previous_browser;
                break;

            case GO_TO_PREVIOUS_MUSIC:
                next_screen = previous_music;
                break;
            case GO_TO_ROOTITEM_CONTEXT:
                next_screen = load_context_screen(selected);
                break;
            case GO_TO_PLUGIN:
                /* Plugins are gone; nothing produces this screen anymore. A
                 * stale config (start screen / last screen set to a plugin)
                 * can still land here -- fall back to the root menu. */
                next_screen = GO_TO_ROOT;
                break;
            default:
                goto load_next_screen;
                break;
        } /* switch() */
        continue;
load_next_screen: /* load_screen is inlined */
        next_screen = load_screen(next_screen);
        came_back = false;
    }

}
