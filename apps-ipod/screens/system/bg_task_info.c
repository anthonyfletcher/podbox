/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Background Tasks: the background work as info_cards.c's cards, one each
 * for the tag database, the artwork thumbnail cache, the document and image
 * index and the EQ fit. A task at work has dashes running along its bar,
 * and its node and dot in the accent; an idle one's are faint. The
 * database's commit is the one with a measure of how far, and fills its
 * bar step by step instead.
 *
 * Everything shown is read from state the tasks keep anyway, and nothing
 * here runs when the screen is closed. Trap: the database's current file is
 * not shown. tc_stat.curentry holds still to be read only under
 * tagcache_screensync_enable(), which slows the scan to this screen's
 * refresh; Debug > Database Info pays that, this screen does not.
 *
 * Parts, in order:
 *   - the cards
 *   - the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "kernel.h"
#include "rbpaths.h"
#include "database/tagcache.h"
#include "metadata/art_cache.h"
#include "files/file_index.h"
#include "system/bg_task.h"
#include "screens/settings/eq_fit.h"
#include "screens/settings/eq_correction.h"
#include "files/videos.h"
#ifdef HAVE_VIDEO_SHELF
#include "files/video_index.h"
#endif
#include "info_cards.h"
#include "bg_task_info.h"

/** the cards **/

/* Glyph order in the icon files, from 0x21 */
enum icon
{
    IC_DATABASE, IC_ART, IC_FILES, IC_EQ_FIT, IC_COUNT
};

enum card
{
    C_DATABASE, C_ART, C_FILES, C_EQ_FIT, C_COUNT
};

#if LCD_HEIGHT >= 176
#define ICON_PATH   ROCKBOX_DIR "/fonts/33-bg-tasks.fnt"
#else
#define ICON_PATH   ROCKBOX_DIR "/fonts/20-bg-tasks.fnt"
#endif

static struct info_card card[C_COUNT];
static bool running[C_COUNT];

/* The database drives itself and is not ticked as a bg_task, so its state
 * is read from its own stat block rather than from bg_task_state() */
static const char *tagcache_state(const struct tagcache_stat *stat)
{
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

static void database_card(struct info_card *c)
{
    struct tagcache_stat *stat = tagcache_get_stat();
    struct tagcache_marks marks;
    int tracks = stat->total_entries;

    c->name = "Database";
    c->icon = IC_DATABASE;
    running[C_DATABASE] = stat->commit_step > 0 || stat->scanning ||
                          stat->loading || !stat->initialized;
    c->gauge = running[C_DATABASE] ? INFO_GAUGE_RUNS : -1;
    if (stat->commit_step > 0)
    {
        int max = tagcache_get_max_commit_step();
        if (max > 0)
            c->gauge = stat->commit_step * 256 / max;
        snprintf(c->detail[0], INFO_DETAIL_LEN, "Committing, step %d of %d",
                 stat->commit_step, max);
    }
    /* processed_entries counts every file and directory walked, against a
     * total that is the track count: the two make no percentage, and the
     * count is "items" rather than "files" */
    else if (tagcache_is_busy())
        snprintf(c->detail[0], INFO_DETAIL_LEN, "%s, %d items",
                 tagcache_state(stat), stat->processed_entries);
    else
        strlcpy(c->detail[0], tagcache_state(stat), INFO_DETAIL_LEN);

    /* The entry count keeps every track that has left the player, flagged
     * deleted so its plays come back with it; only the RAM copy can count
     * them. Anything but in RAM means searches have fallen back to the
     * disk, slowly and without saying so. */
    tagcache_get_marks(&marks);
    if (marks.deleted_ct > 0 && marks.deleted_ct <= tracks)
        tracks -= marks.deleted_ct;
    snprintf(c->detail[1], INFO_DETAIL_LEN, "%d tracks, %s", tracks,
             tagcache_is_in_ram() ? "in RAM" : "on disk");
    if (marks.deleted_ct > 0)
    {
        size_t n = strlen(c->detail[1]);
        snprintf(c->detail[1] + n, INFO_DETAIL_LEN - n, ", %d deleted",
                 (int)marks.deleted_ct);
    }
}

/* bg_task_state()'s words, in the terms of what this task does */
static const char *art_state(void)
{
    const char *state = bg_task_state(&art_cache_task);

    if (!strcmp(state, "Running"))
        return "Building";
    if (!strcmp(state, "Backing off"))
        return "Retrying later";
    return state;
}

static void art_card(struct info_card *c)
{
    struct art_cache_counts n;
    const char *dir = art_cache_activity();
    int checked = art_cache_task.done_marks.entries;

    c->name = "Art Cache";
    c->icon = IC_ART;
    running[C_ART] = art_cache_task.running;
    c->gauge = running[C_ART] ? INFO_GAUGE_RUNS : -1;
    strlcpy(c->detail[0], art_state(), INFO_DETAIL_LEN);

    /* The counts are zero until a pass has run this boot, and describe
     * that pass. The checked count is the last completed pass's, kept
     * across boots, and does not move while a pass runs. */
    art_cache_get_counts(&n);
    if (dir[0])
        strlcpy(c->detail[1], dir, INFO_DETAIL_LEN);
    else if (n.albums || n.artists)
        snprintf(c->detail[1], INFO_DETAIL_LEN, "%d/%d albums, %d/%d artists",
                 n.album_art, n.albums, n.artist_art, n.artists);
    else if (checked > 0)
        snprintf(c->detail[1], INFO_DETAIL_LEN, "%d tracks checked", checked);
}

/* A whole-disk walk has no total to count against: where it has got to is
 * the whole of its progress */
static void files_card(struct info_card *c)
{
    int docs, images, games;

    file_index_counts(&docs, &images, &games);
    c->name = "File Index";
    c->icon = IC_FILES;
    running[C_FILES] = file_index_is_busy();
    c->gauge = running[C_FILES] ? INFO_GAUGE_RUNS : -1;
    if (running[C_FILES])
    {
        snprintf(c->detail[0], INFO_DETAIL_LEN, "%s, %d found",
                 file_index_state(), docs + images + games);
        strlcpy(c->detail[1], file_index_activity(), INFO_DETAIL_LEN);
        return;
    }
    strlcpy(c->detail[0], file_index_state(), INFO_DETAIL_LEN);
    /* Zero until a pass has run this boot; the lists on disk may be older */
#ifdef HAVE_VIDEO_SHELF
    if (docs || images || games || video_index_count())
        snprintf(c->detail[1], INFO_DETAIL_LEN, "%d docs, %d images, "
                 "%d games, %d videos", docs, images, games,
                 video_index_count());
#else
    if (docs || images || games)
        snprintf(c->detail[1], INFO_DETAIL_LEN, "%d documents, %d images, "
                 "%d games", docs, images, games);
#endif
}

/* Headphone Correction's fit, which runs on the shared thread too and
 * holds the CPU boosted while it does */
static void eq_fit_card(struct info_card *c)
{
    struct eq_fit_status s;

    eq_correction_status(&s);
    c->name = "EQ Fit";
    c->icon = IC_EQ_FIT;
    running[C_EQ_FIT] = s.phase == EQ_FIT_FITTING;
    c->gauge = running[C_EQ_FIT] ? INFO_GAUGE_RUNS : -1;
    if (s.phase == EQ_FIT_FITTING)
        snprintf(c->detail[0], INFO_DETAIL_LEN, "Fitting %d bands, %ld s",
                 s.bands, (current_tick - s.since) / HZ);
    else if (s.phase == EQ_FIT_SETTLING)
        strlcpy(c->detail[0], "Waiting", INFO_DETAIL_LEN);
    else
        strlcpy(c->detail[0], "Idle", INFO_DETAIL_LEN);

    /* The last result, or before one this boot, what the fits on disk hold.
     * The two together overrun the line. */
    if (!s.last_in)
    {
        if (s.kept > 0)
            snprintf(c->detail[1], INFO_DETAIL_LEN, "%d fits kept", s.kept);
        return;
    }
    if (s.last_folds)
        snprintf(c->detail[1], INFO_DETAIL_LEN, "Last: %d to %d and %d bands, "
                 "%ld.%ld s", s.last_in, s.last_fk[0], s.last_fk[1],
                 s.last_ms / 1000, s.last_ms % 1000 / 100);
    else if (s.last_out > 0)
        snprintf(c->detail[1], INFO_DETAIL_LEN, "Last: %d to %d bands, "
                 "%ld.%ld s", s.last_in, s.last_out, s.last_ms / 1000,
                 s.last_ms % 1000 / 100);
    else
        snprintf(c->detail[1], INFO_DETAIL_LEN, "Last: %d bands, %s, %ld.%ld s",
                 s.last_in, s.last_overtime ? "given up" :
                 s.last_out == EQ_FIT_ABORTED ? "stopped" : "no close fit",
                 s.last_ms / 1000, s.last_ms % 1000 / 100);
}

/** the screen **/

static struct info_cards screen;

static void collect(void)
{
    static void (*const make[C_COUNT])(struct info_card *) = {
        database_card, art_card, files_card, eq_fit_card,
    };

    for (int i = 0; i < C_COUNT; i++)
    {
        card[i].detail[0][0] = card[i].detail[1][0] = '\0';
        card[i].gauge_base = 0;
        make[i](&card[i]);
    }
    screen.count = C_COUNT;
}

static unsigned task_colour(int i)
{
    return running[i] ? info_colours.accent : info_colours.faint;
}

bool bg_task_info_screen(void)
{
    screen = (struct info_cards){
        .icon_file = ICON_PATH, .icon_count = IC_COUNT,
        .card = card,
        .collect = collect, .colour = task_colour,
    };
    return info_cards_screen(&screen);
}
