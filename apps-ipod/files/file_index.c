/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The File Index: the documents, images and game carts on the player.
 *
 * Nothing else indexes them. The tag database knows about audio and nothing
 * but audio, so a flat "every document on the device" list has no existing
 * source to read -- which is why this walks the disk itself.
 *
 * One walk produces all three lists. Classifying a file is a lookup on its
 * extension (filetype_get_attr()), so having found a file it is as cheap to
 * ask every question as one; walking again would repeat the only expensive
 * part. The same walk keeps the book index (book_index.c) current, handing
 * it each book with the size and time its directory entry already gave,
 * the table of where the bios and liner notes are (notes_files.c), and on
 * a player with video the video index (video_index.c), handed each video
 * and each audio file, since an .mp4 may hold a picture.
 *
 * The walk passes over every folder whose name starts with a dot, but for
 * one: /.rockbox/games, where the release puts its own carts, is walked for
 * carts alone.
 *
 * The lists are plain text, one path per line, written to a .tmp and renamed
 * only on a completed walk -- so an interrupted one leaves the previous list
 * standing rather than a partial one that reads as the whole truth.
 *
 * Why this is not a normal bg_task
 * --------------------------------
 * bg_task's staleness rule is the database's entry count (see bg_task.c), and
 * that does not move when a .txt or a .jpg appears. So this uses the
 * .request-only shape -- the same one the tag database itself uses -- and
 * supplies its own triggers: the maintenance menu's Rescan row, a USB session
 * (the one moment files reliably change), and having no index at all at
 * startup. It takes its turn on the shared background thread through a tick of
 * its own, after the ranked tasks.
 *
 * Parts, in order:
 *   - the lists on disk
 *   - the walk
 *   - the tick, and what wakes it
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "config.h"
#include "system/library_files.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "rbpaths.h"
#include "usb.h"
#include "core_alloc.h"
#include "database/tagcache.h"
#include "database/scan_skip.h"
#include "system/bg_task.h"
#include "system/debug_log.h"
#include "files/filetypes.h"
#include "files/path_list.h"
#include "files/book_index.h"
#include "files/videos.h"
#ifdef HAVE_VIDEO_SHELF
#include "files/video_index.h"
#endif
#include "metadata/art_cache.h"     /* new covers want a pass */
#include "viewers/notes_viewer/notes_files.h"   /* where the notes are */
#include "settings/settings.h"
#include "file_index.h"

#define FILE_INDEX_DOCS   LIB_DOCUMENTS_FILE
#define FILE_INDEX_IMAGES LIB_IMAGES_FILE
#define FILE_INDEX_GAMES  LIB_GAMES_FILE

/* The release's own carts, under a dot-folder the walk otherwise passes */
#define FILE_INDEX_BUILT_IN_GAMES "/.rockbox/games"

/* Deepest nesting the walk will follow. Recursion here costs stack, and the
 * thread's is modest; anything filed deeper than this is almost certainly not
 * a document someone means to browse. */
#define FILE_INDEX_MAX_DEPTH 12

/* Set when something has happened that the lists would not reflect. */
static volatile bool fi_wants_scan;
static volatile bool fi_abort;
static volatile bool fi_busy;

/* The walk's three output lists. path_list owns the .tmp-and-rename
 * publishing, and the line accounting with it. */
static struct path_list_writer fi_docs;
static struct path_list_writer fi_images;
static struct path_list_writer fi_games;

/* Walking /.rockbox/games: carts only, its saves and data passed over */
static bool fi_games_only;

/* Walking /Notes while Liner Notes and Biographies is on: for the notes
 * table alone, its files being no books then */
static bool fi_notes_only;

/* One path buffer, reused down the recursion rather than one per level:
 * MAX_PATH per frame times the depth limit is far more stack than the thread
 * has. The walk appends to it and truncates on the way back out. */
static char fi_path[MAX_PATH];

bool file_index_is_busy(void)
{
    return fi_busy;
}

const char *file_index_state(void)
{
    if (fi_busy)
        return "Scanning";
    if (fi_wants_scan)
        return "Waiting";
    return "Idle";
}

/* The writers keep their line counts past the close, so these are the last
 * pass's totals once it has finished and its running ones while it walks. */
void file_index_counts(int *docs, int *images, int *games)
{
    *docs = fi_docs.count;
    *images = fi_images.count;
    *games = fi_games.count;
}

const char *file_index_activity(void)
{
    return fi_busy ? fi_path : "";
}

const char *file_index_list(bool images)
{
    return images ? FILE_INDEX_IMAGES : FILE_INDEX_DOCS;
}

const char *file_index_games(void)
{
    return FILE_INDEX_GAMES;
}

/* Whether each list holds anything, read once per walk: the main menu asks
 * each time it is built, and a read then waits behind whatever playback has
 * the disk doing. -1 until read. */
static int fi_has_games = -1, fi_has_docs = -1, fi_has_images = -1;

static bool fi_list_holds(int *cached, const char *list)
{
    struct libfile_header h;

    if (*cached < 0)
        *cached = libfile_peek(list, LIB_PATHS_MAGIC, LIB_PATHS_VERSION, &h)
                  && h.count > 0;
    return *cached;
}

bool file_index_has_games(void)
{
    return fi_list_holds(&fi_has_games, FILE_INDEX_GAMES);
}

bool file_index_has_documents(void)
{
    return fi_list_holds(&fi_has_docs, FILE_INDEX_DOCS);
}

bool file_index_has_images(void)
{
    return fi_list_holds(&fi_has_images, FILE_INDEX_IMAGES);
}

/* A line of a list: the file's time (FAT date and time) in eight hex
 * digits, a tab, and the path */
static void fi_record(struct path_list_writer *w, unsigned long mtime)
{
    static char line[MAX_PATH + 10];

    snprintf(line, sizeof(line), "%08lx\t%s", mtime, fi_path);
    path_list_write_record(w, line);
}

/* ---- the walk ---------------------------------------------------------- */

/* Give up promptly for a USB session, a shutdown, or the artwork cache
 * wanting the thread -- this holds no lock, but it does hold the disk and the
 * thread, and a walk can run for minutes. */
static bool fi_check_abort(void)
{
    if (fi_abort)
        return true;

    if (bg_task_should_stop(&file_index_task))
    {
        fi_abort = true;
        return true;
    }
    return false;
}

/* Cover art rather than a picture someone put here to be looked at.
 *
 * These lists are for images filed deliberately, and a music library holds far
 * more album art than anything else -- unfiltered, the art buries the rest.
 * The names matched are the conventional ones the artwork search itself looks
 * for (see art_folder_file() in metadata/albumart.c): cover.* and
 * folder.*, any extension.
 *
 * It cannot catch everything. Album art is also commonly named after the album
 * or the track, which is indistinguishable from any other filename without
 * asking the database what the album is called -- and this walk deliberately
 * knows nothing about the database. Getting the two conventional names is what
 * makes the difference in practice. */
static bool fi_is_cover_art(const char *name)
{
    static const char * const art_names[] = { "cover", "folder" };
    const char *dot = strrchr(name, '.');
    size_t stem = dot ? (size_t)(dot - name) : strlen(name);
    unsigned i;

    for (i = 0; i < ARRAYLEN(art_names); i++)
    {
        if (stem == strlen(art_names[i])
            && !strncasecmp(name, art_names[i], stem))
            return true;
    }
    return false;
}

/* Every list full: nothing more can be recorded, so stop walking. */
static bool fi_lists_full(void)
{
    return path_list_write_full(&fi_docs)
        && path_list_write_full(&fi_images)
        && path_list_write_full(&fi_games);
}

/* Walk 'fi_path' (a directory) and everything under it. */
static void fi_walk(int depth)
{
    DIR *dir;
    struct dirent *entry;
    size_t len = strlen(fi_path);

    if (depth > FILE_INDEX_MAX_DEPTH)
        return;

    dir = opendir(fi_path);
    if (!dir)
        return;

    while ((entry = readdir(dir)))
    {
        struct dirinfo info;

        if (fi_check_abort() || fi_lists_full())
            break;

        /* /.rockbox in particular is full of files that would classify as
         * documents */
        if (scan_skips_name((char *)entry->d_name, depth))
            continue;

        /* Rebuild the path at this level each time round; the previous
         * entry's name is simply overwritten. */
        if (len + 1 + strlen((char *)entry->d_name) >= sizeof(fi_path))
            continue;
        snprintf(fi_path + len, sizeof(fi_path) - len, "%s%s",
                 len > 1 ? "/" : "", (char *)entry->d_name);

        info = dir_get_info(dir, entry);
        if (info.attribute & ATTR_DIRECTORY)
        {
            /* /Artwork holds the art cache's pictures, as cover.* does,
             * and /Notes the bios and liner notes, which are no books --
             * while Liner Notes and Biographies is on to read them, and
             * walked then for the notes table alone */
            if (depth == 0 && !strcasecmp((char *)entry->d_name, "Artwork"))
            {
                /* not walked */
            }
            else if (depth == 0 && global_settings.liner_notes
                     && !strcasecmp((char *)entry->d_name, "Notes"))
            {
                fi_notes_only = true;
                fi_walk(depth + 1);
                fi_notes_only = false;
            }
            else
                fi_walk(depth + 1);
        }
        else if (fi_notes_only)
            notes_where_found(fi_path, info.size, info.mtime);
        else if (fi_games_only)
        {
            if ((filetype_get_attr(fi_path) & FILE_ATTR_MASK)
                == FILE_ATTR_GAME)
                fi_record(&fi_games, info.mtime);
        }
        else
        {
            notes_where_found(fi_path, info.size, info.mtime);
            switch (filetype_get_attr(fi_path) & FILE_ATTR_MASK)
            {
                case FILE_ATTR_TXT:
                case FILE_ATTR_BOOK:
                case FILE_ATTR_LYRICS:
                    fi_record(&fi_docs, info.mtime);
                    book_index_found(fi_path, info.size, info.mtime);
                    break;
                case FILE_ATTR_IMG:
                    if (!fi_is_cover_art((char *)entry->d_name))
                        fi_record(&fi_images, info.mtime);
                    break;
                case FILE_ATTR_GAME:
                    fi_record(&fi_games, info.mtime);
                    break;
#ifdef HAVE_VIDEO_SHELF
                case FILE_ATTR_VIDEO:
                case FILE_ATTR_AUDIO:   /* an .mp4 may hold a picture */
                    video_index_found(fi_path, info.size, info.mtime);
                    break;
#endif
            }
        }

        /* Back to the directory this level is walking. */
        fi_path[len] = '\0';
        yield();
    }

    closedir(dir);
}

/* One complete pass. */
static void fi_run_scan(void)
{
    bool completed;
    long started;

    fi_abort = false;
    fi_busy = true;

    /* All or none. One walk fills every list, so a pass that could only
     * open some of them has nothing worth publishing -- and publishing part
     * of a pass would leave the lists describing different walks. */
    if (!path_list_write_open(&fi_docs, FILE_INDEX_DOCS)
        || !path_list_write_open(&fi_images, FILE_INDEX_IMAGES)
        || !path_list_write_open(&fi_games, FILE_INDEX_GAMES))
    {
        path_list_write_close(&fi_docs, false);
        path_list_write_close(&fi_images, false);
        path_list_write_close(&fi_games, false);
        fi_busy = false;
        fi_wants_scan = true;     /* no room to write now; try again later */
        return;
    }

    debug_log(DEBUG_LOG_TASKS, "%s: walk started", file_index_task.name);
    started = current_tick;
    book_index_begin();
#ifdef HAVE_VIDEO_SHELF
    video_index_begin();
#endif
    notes_where_begin();
    strcpy(fi_path, "/");
    fi_games_only = false;
    fi_walk(0);
    if (!fi_abort)
    {
        strcpy(fi_path, FILE_INDEX_BUILT_IN_GAMES);
        fi_games_only = true;
        fi_walk(1);
    }

    completed = !fi_abort;
    notes_where_end(completed);
    if (book_index_end(completed))
    {
        debug_log(DEBUG_LOG_TASKS, "%s: book index changed",
                  file_index_task.name);
        bg_task_update(&art_cache_task);
    }
#ifdef HAVE_VIDEO_SHELF
    if (video_index_end(completed))
    {
        debug_log(DEBUG_LOG_TASKS, "%s: video index changed",
                  file_index_task.name);
        bg_task_update(&art_cache_task);
    }
#endif
    debug_log(DEBUG_LOG_TASKS, "%s: walk %s after %ld s",
              file_index_task.name, completed ? "done" : "interrupted",
              (long)(current_tick - started) / HZ);
    path_list_write_close(&fi_docs, completed);
    path_list_write_close(&fi_images, completed);
    path_list_write_close(&fi_games, completed);
    fi_has_games = fi_has_docs = fi_has_images = -1;

    fi_busy = false;
    /* interrupted, or asked for again while walking: walk again later */
    fi_wants_scan = fi_wants_scan || !completed;
}

/* ---- the tick, and what wakes it --------------------------------------- */

/* bg_task.tick: this task's turn on the shared thread. */
static void fi_tick(void)
{
    /* Only while the database is leaving the disk alone: both walk it, and two
     * at once makes each slower than the pair run in turn. Nor ahead of a
     * task that outranks this one, which would only stop the walk again.
     *
     * And never while a host has hold of us: the disk is about to be taken
     * back. The run is gated rather than the arming, so the request stays
     * pending and a real extraction still gets its scan however early the
     * question is asked. */
    if (fi_wants_scan && !tagcache_is_busy() && !usb_host_wants_storage()
        && !bg_task_preempted(&file_index_task))
    {
        fi_wants_scan = false;
        fi_run_scan();
    }
}

/* bg_task.request: both triggers do the same thing here. There is nothing to
 * keep between passes -- the walk rewrites every list from scratch -- so a
 * rebuild and an update are the same walk. The thread sends one after a USB
 * session too: the host has had the disk, the one moment files reliably
 * appear and disappear without anyone telling us. */
static void fi_request(bool rebuild)
{
    (void)rebuild;
    fi_wants_scan = true;
}

struct bg_task file_index_task =
{
    .name    = "file index",
    .rank    = BG_RANK_FILES,
#ifdef HAVE_VIDEO_SHELF
    .work_bytes = BOOK_INDEX_WORK_BYTES + VIDEO_INDEX_WORK_BYTES,
#else
    .work_bytes = BOOK_INDEX_WORK_BYTES,
#endif
    .request = fi_request,
    .tick    = fi_tick,
};

void file_index_init(void)
{
    bool notes;

    bg_task_init(&file_index_task);
    notes = notes_where_load();

    /* Nothing to read on a first boot, or after the lists were deleted; or
     * a book index an older version wrote, which only a walk replaces; or
     * no list of games, or of where the notes are, which a walk before
     * they were indexed left. */
    if ((!file_exists(FILE_INDEX_DOCS) && !file_exists(FILE_INDEX_IMAGES))
        || !file_exists(FILE_INDEX_GAMES) || book_index_stale() || !notes)
        fi_wants_scan = true;
#ifdef HAVE_VIDEO_SHELF
    /* a walk from before videos were indexed, or by an older version */
    if (!file_exists(LIB_VIDEO_INDEX_FILE) || video_index_stale())
        fi_wants_scan = true;
#endif
}
