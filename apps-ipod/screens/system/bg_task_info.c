/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A live view of the background work: the tag database, the artwork
 * thumbnail cache, the document and image index and the EQ fit.
 *
 * Everything shown is read from state the tasks keep anyway -- the EQ
 * fit's for the Background Task Log as much as for here -- and nothing here
 * runs when the screen is closed. The one thing deliberately *not* shown is
 * the database's current file: tc_stat.curentry is only held still long enough
 * to read if tagcache_screensync_enable() is on, and that makes the scanning
 * thread yield in a loop waiting for this screen to acknowledge every entry --
 * it would slow the scan down to the refresh rate to display it. The Debug
 * menu's Database Info screen does that; this one stays out of the way.
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include "config.h"
#include "kernel.h"
#include "lang.h"
#include "widgets/list.h"
#include "input/action.h"
#include "database/tagcache.h"
#include "metadata/art_cache.h"
#include "files/file_index.h"
#include "system/bg_task.h"
#include "screens/settings/eq_fit.h"
#include "screens/settings/eq_correction.h"
#include "bg_task_info.h"

/* The database drives itself and is not ticked as a bg_task, so its state has
 * to be read from its own stat block rather than from bg_task_state(). */
static const char *tagcache_state(const struct tagcache_stat *stat)
{
    if (stat->commit_step > 0)
        return "Committing";
    if (stat->scanning)
        return "Scanning";
    if (stat->loading)
        return "Loading into RAM";
    if (!stat->initialized)
        return "Starting";
    if (!stat->ready)
        return "No database";
    return "Idle";
}

static void add_tagcache_lines(void)
{
    struct tagcache_stat *stat = tagcache_get_stat();

    simplelist_addline("Database: %s", tagcache_state(stat));

    if (stat->commit_step > 0)
        simplelist_addline("  Step %d of %d", stat->commit_step,
                           tagcache_get_max_commit_step());

    /* The entry count keeps every track that has left the player, flagged
     * deleted so its plays come back with it: a file retagged and synced
     * again is a new entry beside its old one. Only the RAM copy can count
     * them. */
    {
        struct tagcache_marks marks;
        int tracks = stat->total_entries;

        tagcache_get_marks(&marks);
        if (marks.deleted_ct > 0 && marks.deleted_ct <= tracks)
            tracks -= marks.deleted_ct;
        simplelist_addline("  Tracks found: %d", tracks);
        if (marks.deleted_ct > 0)
            simplelist_addline("  Deleted entries: %d", (int)marks.deleted_ct);
    }

    /* Whether searches are answered from memory or the disk. It falls back
     * silently and everything merely gets slow, which is a bad way to find
     * out -- the database is under a megabyte for a normal library, so on
     * this player anything but "in RAM" means something is wrong. */
    simplelist_addline("  Storage: %s",
                       tagcache_is_in_ram() ? "in RAM" : "on disk");

    /* Only meaningful mid-scan; processed_entries is left over otherwise. No
     * percentage: it is a count of every file and directory walked, against a
     * total that is the track count, so the two do not divide into anything. */
    if (tagcache_is_busy())
        simplelist_addline("  Processed: %d", stat->processed_entries);
}

static void add_art_cache_lines(void)
{
    struct art_cache_counts c;
    const char *dir = art_cache_activity();

    art_cache_get_counts(&c);

    simplelist_addline("Art cache: %s", bg_task_state(&art_cache_task));
    simplelist_addline("  Covered: %d entries", art_cache_task.done_marks.entries);

    if (dir[0])
        simplelist_addline("  Now: %s", dir);

    /* Zero until a pass has run this boot; the counts describe that pass. */
    if (c.albums || c.artists)
    {
        simplelist_addline("  Albums: %d seen, %d art", c.albums, c.album_art);
        simplelist_addline("  Artists: %d seen, %d art", c.artists,
                           c.artist_art);
    }
}

/* A .request task on the shared thread, with triggers of its own and none of
 * the ranked tasks' state, so its state comes from the walk rather than from
 * bg_task_state(). */
static void add_file_index_lines(void)
{
    const char *dir = file_index_activity();
    int docs, images, games;

    file_index_counts(&docs, &images, &games);

    simplelist_addline("File Index: %s", file_index_state());

    /* Zero until a pass has run this boot; the lists on disk may be older. */
    if (docs || images || games)
        simplelist_addline("  Found: %d documents, %d images, %d games",
                           docs, images, games);

    /* A whole-disk walk has no total to count against, so where it has got to
     * is the whole of the progress there is. */
    if (dir[0])
        simplelist_addline("  Now: %s", dir);
}

/* Headphone Correction's fit, which runs on the shared thread too and
 * holds the CPU boosted while it does */
static void add_eq_fit_lines(void)
{
    struct eq_fit_status s;

    eq_correction_status(&s);
    if (s.phase == EQ_FIT_FITTING)
        simplelist_addline("EQ Fit: Fitting %d bands, %ld s", s.bands,
                           (current_tick - s.since) / HZ);
    else
        simplelist_addline("EQ Fit: %s", s.phase == EQ_FIT_SETTLING ?
                           "Waiting for changes to settle" : "Idle");
    if (s.last_in)
    {
        if (s.last_out > 0)
            simplelist_addline("  Last: %d bands to %d%s in %ld.%ld s",
                               s.last_in, s.last_out,
                               s.last_vs ? " with Virtual Speakers" : "",
                               s.last_ms / 1000, s.last_ms % 1000 / 100);
        else
            simplelist_addline("  Last: %d bands, %s after %ld.%ld s",
                               s.last_in, s.last_overtime ? "given up" :
                               s.last_out == EQ_FIT_ABORTED ? "stopped" :
                               "no close fit",
                               s.last_ms / 1000, s.last_ms % 1000 / 100);
    }
    simplelist_addline("  Fits kept: %d", s.kept);
}

static int bg_task_info_callback(int action, struct gui_synclist *lists)
{
    (void)lists;

    simplelist_reset_lines();

    add_tagcache_lines();
    add_art_cache_lines();
    add_file_index_lines();
    add_eq_fit_lines();

    if (action == ACTION_NONE)
        return ACTION_REDRAW;

    return action;
}

bool bg_task_info_screen(void)
{
    struct simplelist_info info;

    simplelist_info_init(&info, "Background Tasks", 0, NULL);
    info.action_callback = bg_task_info_callback;
    info.scroll_all = true;
    /* Twice a second. The tasks tick every five, so nothing here changes
     * faster than that, and a status screen is not worth a redraw per tick. */
    info.timeout = HZ / 2;

    return simplelist_show_list(&info);
}
