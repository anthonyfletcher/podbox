/***************************************************************************
 * Original code from RockBox
 * was: apps/tagtree.c
 * Copyright (C) 2005 by Miika Pekkarinen
 * GNU General Public License (version 2+)
 *
 * Turns database queries into a browsable tree, driven by tagnavi.config.
 * The database equivalent of the filesystem browser's backend.
 * The largest file in screens/.
 *
 * There is no fixed menu structure here. tagnavi.config describes the tree --
 * which tag each level browses, how entries are formatted, what conditions
 * filter them -- and roughly the first third of this file is the parser for
 * that config. The rest answers the browser's requests by running a tagcache
 * search for the current level and formatting the results.
 *
 * Two things to know before editing:
 *   - Parsed config (menus, formats, search clauses) lives in one buflib
 *     allocation, sub-allocated by browser_db_alloc() bumping a pointer.
 *     Nothing is individually freed; the whole block is dropped and reparsed.
 *     move_callback() fixes up the internal pointers when buflib moves it.
 *   - The parser functions read from a shared cursor over the config text,
 *     not from arguments, so their order of call matters.
 *
 * Parts, in order:
 *   - types: tag entries, the table/variable enums, formats and menu roots
 *   - the buflib block and its bump allocator
 *   - tagnavi.config parser: tokens, tags, clauses, formats, conditions
 *   - buffering and track-finish event handlers
 *   - config import/export, and building the generated first-letter menu
 *   - init, reload and unload
 *   - retrieving and formatting entries for the current level
 *   - "enter by tag" entry points used to jump straight to an album/artist
 *   - the browser_db_* API the browser calls: load, enter, exit, queries
 *   - playlist insertion, including the shuffled all-subentries path
 ****************************************************************************/

/**
 * Basic structure on this file was copied from dbtree.c and modified to
 * support the tag cache interface.
 */

//#define LOGF_ENABLE

#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system/hash.h"
#include "system.h"
#include "kernel.h"
#include "rbpaths.h"
#include "widgets/splash.h"
#include "draw/icon_bitmaps.h"
#include "browser.h"
#include "root_menu.h"   /* GO_TO_* codes the synthetic rows return */
#include "album_charts.h"
#include "book_shelf.h"
#include "input/action.h"
#include "settings/settings.h"
#include "database/tagcache.h"
#include "database/db_summary.h"
#include "database/db_featured.h"  /* the guest table the rows are drawn from */
#include "database/db_names.h"     /* split album artists */
#include "database/db_spoken.h"    /* which albums and artists are books */
#include "metadata/book_resume.h"  /* where a book was left */
#include "metadata/art_cache.h"    /* art keys of album and artist rows */
#include "metadata/art_name.h"     /* an artist's, by name */
#include "database/path_key.h"
#include "metadata/cuesheet.h"      /* the chapter list screen */
#include "metadata/chapters.h"      /* reading a book's chapter marks */
#include "screens/browse/featured_artists.h"
#include "screens/browse/listen_progress.h"
#include "screens/system/db_search.h"   /* db_search_arm_scope */
#include "browser_db.h"
#include "lang.h"
#include "logf.h"
#include "speech/talk.h"
#include "playlist/playlist.h"
#include "widgets/keyboard.h"
#include "widgets/list.h"
#include "core_alloc.h"
#include "widgets/yesno.h"
#include "system/activity.h"
#include "system/app_util.h"
#include "system/strutil.h"
#include "files/filetypes.h"
#include "audio.h"
#include "system/appevents.h"
#include "storage.h"
#include "dir.h"
#include "dircache.h"                 /* whether a folder listing is free */
#include "audio/playback.h"
#include "system/collate.h"
#include "panic.h"
#include "screens/context_menu.h"
#include "system/app_buffer.h"
#include "speech/language.h"
#include "playlist/catalog.h"
#include "crc32.h"
#include "widgets/list_memory.h"
#include "settings/menu_layout.h"
#include <ctype.h>
#include <limits.h>

#define str_or_empty(x) (x ? x : "(NULL)")

#define TAGNAVI_DEFAULT_CONFIG  ROCKBOX_DIR "/tagnavi.config"
#define TAGNAVI_USER_CONFIG     ROCKBOX_DIR "/tagnavi_user.config"

static int browser_db_play_folder(struct browser_context* c);
static int play_unplayed(struct browser_context *c);
static int play_shuffled_albums(struct browser_context *c);
static bool under_artist_level(struct browser_context* c);

/* reuse of browser_db data after browser_db_play_folder() or a trip to Now
 * Playing, with the things retrieve_entries() works out that a reuse does
 * not rebuild. The level and the marks below are checked as well as the
 * buffers: rows can show play figures, and settings decide what is listed. */
static uint32_t loaded_entries_crc = 0;
static struct tagcache_marks loaded_marks;
static uint32_t loaded_settings_crc;
static int loaded_table, loaded_extra, loaded_level;
static const struct search_instruction *loaded_si;
static unsigned menu_parses;    /* each tagnavi parse, for the reuse check */
static bool loaded_unchanged(struct browser_context* c);
/* Remember List Positions: a level entered afresh opens where it was left */
static bool recall_pending;
static void position_store(struct browser_context *c);
static void position_recall(struct browser_context *c, int count);
static int loaded_head_rows;
static bool loaded_years_valid;
static bool loaded_count_down;
static bool loaded_oldest_first;
static bool loaded_unnumbered;
static bool loaded_podcast_shows;
static bool loaded_show_unplayed;
static bool loaded_split_paged;
/* The list the current playlist was built from, so that selecting its
 * playing track goes to Now Playing only from that list */
static unsigned long played_created_tick;
static uint32_t played_entries_crc;
static int played_table, played_extra, played_level;
static const struct search_instruction *played_si;
static void remember_played(struct browser_context *c);
static bool played_from(struct browser_context *c);


/* this needs to be same size as struct entry (tree.h) and name needs to be
 * the first; so that they're compatible enough to walk arrays of both
 * derefencing the name member*/
struct tagentry {
    char* name;
    int newtable;
    int extraseek;
    int customaction;
    char* album_name;
    int idx_id; /* master index id (tagcache_search.idx_id) -- distinct from
                 * extraseek: for a grouping row (e.g. an album listing),
                 * extraseek holds that tag's own result_seek (used for
                 * filtering a nested search), while idx_id is the value
                 * tagcache_retrieve() actually needs to look up a *different*
                 * tag (filename, albumartist) for this row's representative
                 * track. Only extraseek happens to equal idx_id already for
                 * track-level (tag_title/tag_filename) rows. */
};

static struct tagentry* browser_db_get_entry(struct browser_context *c, int id);

#define SEARCHSTR_SIZE 256

enum table {
    TABLE_ROOT = 1,
    TABLE_NAVIBROWSE,
    TABLE_ALLSUBENTRIES,
    TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS,
    TABLE_PLAYTRACK,
    /* Not tables at all: the markers on the synthetic rows load_root() adds,
     * meaning "leave the browser and do this instead". The chart row carries
     * which chart in its extraseek. Append only -- these values are stored in
     * tagentry.newtable and compared back, so renumbering changes what an
     * already-drawn row means. */
    TABLE_ALBUM_CHARTS,
    TABLE_RANDOM_ALBUM,
    TABLE_DB_SEARCH,
    TABLE_FEATURED_ARTISTS,
    TABLE_FEATURED_TRACKS,
    TABLE_BOOK_RESUME,
    TABLE_BOOK_SHELF,
    TABLE_MUSIC_QUIZ,           /* the Quiz row, never drawn */
    TABLE_PLAY_UNPLAYED,
    TABLE_SHUFFLE_ALBUMS,
    TABLE_LISTEN_STATS,
    TABLE_PODCAST_EPISODES,
};

static const struct id3_to_search_mapping {
    char   *string;
    size_t id3_offset;
} id3_to_search_mapping[] = {
    { "",  0 },              /* offset n/a */
    { "#directory#",  0 },   /* offset n/a */
    { "#title#",  offsetof(struct mp3entry, title) },
    { "#artist#", offsetof(struct mp3entry, artist) },
    { "#album#",  offsetof(struct mp3entry, album) },
    { "#genre#",  offsetof(struct mp3entry, genre_string) },
    { "#composer#",  offsetof(struct mp3entry, composer) },
    { "#albumartist#",   offsetof(struct mp3entry, albumartist) },
};
enum variables {
    var_sorttype = 100,
    var_limit,
    var_strip,
    var_menu_start,
    var_include,
    var_rootmenu,
    var_format,
    menu_byfirstletter,
    menu_next,
    menu_load,
    menu_reload,
    menu_shuffle_songs,
    /* Not a token: "==>" parses as menu_load and becomes this when the id it
     * names turns out to be a built-in row rather than a menu. */
    menu_builtin,
};

/* Rows this file supplies rather than tagnavi.config expressing them as
 * queries. An album chart sums playcount across an album, which a %format
 * cannot express -- it groups by the tag it displays (see album_charts.c) --
 * and Random album and Search are actions, not browse levels.
 *
 * tagnavi.config still says whether each one appears and where, by naming its
 * id with "==>". These ids are reserved: they are matched before menu ids, so
 * a menu cannot shadow one. The label written beside the id there is
 * documentation -- the row draws the language string named here, so it stays
 * translated whatever the config says.
 *
 * 'available' gates a row that cannot always do its job; NULL means always. */
static bool featured_artists_available(void);
static bool shelf_finished_available(void);
static bool shelf_not_started_available(void);
static bool shelf_in_progress_available(void);
static bool episodes_finished_available(void);
static bool episodes_not_started_available(void);
static bool episodes_in_progress_available(void);
static bool episodes_all_available(void);
static bool never_available(void);

/* A podcast episode's state, and every episode, as the Podcasts menu lists
 * them */
enum {
    EPISODES_IN_PROGRESS = 1,
    EPISODES_NOT_STARTED,
    EPISODES_FINISHED,
    EPISODES_ALL,
};

static const struct builtin_row {
    const char *id;
    int lang_id;
    int table;              /* TABLE_* the row enters */
    int param;              /* carried in extraseek */
    bool (*available)(void);
} builtin_rows[] = {
    { "random_album", LANG_RANDOM_ALBUM, TABLE_RANDOM_ALBUM, 0, NULL },
    { "db_search",    LANG_DB_SEARCH,    TABLE_DB_SEARCH,    0, NULL },
    { "chart_albums_most_played",  LANG_MOST_PLAYED_ALBUMS,
      TABLE_ALBUM_CHARTS, ALBUM_CHART_MOST_PLAYED,      NULL },
    { "chart_artists_most_played", LANG_MOST_PLAYED_ARTISTS,
      TABLE_ALBUM_CHARTS, ARTIST_CHART_MOST_PLAYED,     NULL },
    { "chart_albums_recent",       LANG_RECENTLY_PLAYED_ALBUMS,
      TABLE_ALBUM_CHARTS, ALBUM_CHART_RECENTLY_PLAYED,  NULL },
    { "chart_artists_recent",      LANG_RECENTLY_PLAYED_ARTISTS,
      TABLE_ALBUM_CHARTS, ARTIST_CHART_RECENTLY_PLAYED, NULL },
    { "chart_albums_forgotten",    LANG_FORGOTTEN_ALBUMS,
      TABLE_ALBUM_CHARTS, ALBUM_CHART_FORGOTTEN,        NULL },
    { "chart_artists_forgotten",   LANG_FORGOTTEN_ARTISTS,
      TABLE_ALBUM_CHARTS, ARTIST_CHART_FORGOTTEN,       NULL },
    { "featured_artists", LANG_FEATURED_ARTISTS, TABLE_FEATURED_ARTISTS, 0,
      featured_artists_available },
    /* The retired Music Quiz's row, never drawn: tagnavi.config still names
     * it, and the rows after it keep their saved numbers only while it is
     * a built-in row */
    { "quiz", LANG_QUIZ, TABLE_MUSIC_QUIZ, 0, never_available },
    /* The Audiobooks shelves (book_shelf.c), the list in the param */
    { "book_finished", LANG_BOOK_SHELF_ROW_FINISHED, TABLE_BOOK_SHELF,
      BOOK_SHELF_FINISHED, shelf_finished_available },
    { "book_not_started", LANG_BOOK_SHELF_ROW_NEW, TABLE_BOOK_SHELF,
      BOOK_SHELF_NOT_STARTED, shelf_not_started_available },
    { "book_in_progress", LANG_BOOK_SHELF_ROW_PROGRESS, TABLE_BOOK_SHELF,
      BOOK_SHELF_IN_PROGRESS, shelf_in_progress_available },
    /* Every book's Listening Stats (listen_progress.c), the kind in the
     * param */
    { "book_stats", LANG_LISTENING_STATS, TABLE_LISTEN_STATS, 1, NULL },
    /* The Podcasts menu's episodes in each state, the state in the param,
     * and every show's Listening Stats */
    { "podcast_finished", LANG_BOOK_SHELF_ROW_FINISHED,
      TABLE_PODCAST_EPISODES, EPISODES_FINISHED,
      episodes_finished_available },
    { "podcast_in_progress", LANG_BOOK_SHELF_ROW_PROGRESS,
      TABLE_PODCAST_EPISODES, EPISODES_IN_PROGRESS,
      episodes_in_progress_available },
    { "podcast_not_started", LANG_BOOK_SHELF_ROW_NEW,
      TABLE_PODCAST_EPISODES, EPISODES_NOT_STARTED,
      episodes_not_started_available },
    { "podcast_all", LANG_PODCAST_ALL_EPISODES,
      TABLE_PODCAST_EPISODES, EPISODES_ALL, episodes_all_available },
    { "podcast_stats", LANG_LISTENING_STATS, TABLE_LISTEN_STATS, 2, NULL },
};

/* The setting says what the user asked for. An empty table means the library
 * credits nobody, or that it could not be built without the database in RAM,
 * so the row would lead to a list with nothing in it.
 *
 * Nothing here builds: load_root() has already called db_featured_ensure()
 * by the time it asks, which is what lets the emptiness test be honest. */
static bool featured_artists_available(void)
{
    return global_settings.featured_artists && db_featured_count() > 0;
}

static bool never_available(void)
{
    return false;
}

/* A shelf's row, unless the shelf is empty. Kept where the books cannot be
 * counted. */
static bool shelf_available(enum book_shelf kind)
{
    int counts[3];

    return !book_shelf_count(counts) || counts[kind] > 0;
}

static bool shelf_finished_available(void)
{
    return shelf_available(BOOK_SHELF_FINISHED);
}

static bool shelf_not_started_available(void)
{
    return shelf_available(BOOK_SHELF_NOT_STARTED);
}

static bool shelf_in_progress_available(void)
{
    return shelf_available(BOOK_SHELF_IN_PROGRESS);
}

static bool episodes_available(int state);

static bool episodes_finished_available(void)
{
    return episodes_available(EPISODES_FINISHED);
}

static bool episodes_not_started_available(void)
{
    return episodes_available(EPISODES_NOT_STARTED);
}

static bool episodes_in_progress_available(void)
{
    return episodes_available(EPISODES_IN_PROGRESS);
}

static bool episodes_all_available(void)
{
    return episodes_available(EPISODES_ALL);
}

/* Capacity 10 000 entries (for example 10k different artists) */
#define UNIQBUF_SIZE (64*1024)
static uint32_t uniqbuf[UNIQBUF_SIZE / sizeof(uint32_t)];

#define MAX_TAGS BROWSER_DB_MAX_TAGS
#define MAX_MENU_ID_SIZE 32

#define RELOAD_BROWSER_DB (-1024)

static int(*qsort_fn)(const char*, const char*, size_t);
/* The two orders, either way round, in qsort_fn's shape */
static int collate_natcmp_n(const char *a, const char *b, size_t n)
{
    (void)n;
    return collate_natcmp(a, b);
}
static int collate_natcmp_n_inv(const char *a, const char *b, size_t n)
{
    (void)n;
    return collate_natcmp(b, a);
}
static int collate_cmp_n(const char *a, const char *b, size_t n)
{
    (void)n;
    return collate_cmp(a, b);
}
static int collate_cmp_n_inv(const char *a, const char *b, size_t n)
{
    (void)n;
    return collate_cmp(b, a);
}

/*
 * "%3d. %s" autoscore title %sort = "inverse" %limit = "100"
 *
 * valid = true
 * formatstr = "%-3d. %s"
 * tags[0] = tag_autoscore
 * tags[1] = tag_title
 * tag_count = 2
 *
 * limit = 100
 * sort_inverse = true
 */
struct display_format {
    char name[32];
    struct tagcache_search_clause *clause[TAGCACHE_MAX_CLAUSES];
    int clause_count;
    char *formatstr;
    int group_id;
    int tags[MAX_TAGS];
    int tag_count;

    int limit;
    int strip;
    bool sort_inverse;
};

static struct display_format *formats[TAGMENU_MAX_FMTS];
static int format_count;
static int builtin_format_count;    /* formats[] the firmware defines, first */

#define MENUENTRY_MAX_NAME 64
struct menu_entry {
    char _name[MENUENTRY_MAX_NAME];
    const unsigned char *name;
    int type;
    struct search_instruction {
        char name[MENUENTRY_MAX_NAME];
        int tagorder[MAX_TAGS];
        int tagorder_count;
        struct tagcache_search_clause *clause[MAX_TAGS][TAGCACHE_MAX_CLAUSES];
        int format_id[MAX_TAGS];
        int clause_count[MAX_TAGS];
        int result_seek[MAX_TAGS];
        bool hide_special;      /* no [All tracks], [Random] or [Shuffle
                                   Albums] rows */
        int header_levels;      /* a bit for each %header_ level */
        int header_untagged;    /* those of them marked %header_untagged */
    } si;
    int link;
};

struct menu_root {
    char _title[MENUENTRY_MAX_NAME];
    const unsigned char *title;
    char id[MAX_MENU_ID_SIZE];
    int itemcount;
    struct menu_entry *items[TAGMENU_MAX_ITEMS];
    bool custom;            /* started in an %include: the user's own */
};

/* Statusbar text of the current view. */
static char current_title[MAX_TAGS][128];

static struct menu_root * menus[TAGMENU_MAX_MENUS];
static struct menu_root * menu;
static struct search_instruction *csi;
static const char *strp;
static int menu_count;
static int rootmenu;
static int include_depth;   /* %include files being read, nested */

static int current_offset;
static int current_entry_count;
/* The special rows atop the level loaded: <Random> and its kin. Counted
 * whole, where special_entry_count counts only those on the loaded page. */
static int head_rows;

static struct browser_context *tc;

/* A %header_all or %header_untagged level is never a list of its own. It
 * shows the level below it, with its own values as rows at the head:
 * "albumartist -> grouping %header_all -> album" lists an artist's groupings
 * and then all of their albums, %header_untagged only the albums with no
 * grouping. A grouping row descends a level as usual; an album row passes
 * over the header level, whose result_seek is then SEEK_NO_FILTER. */
#define SEEK_NO_FILTER INT_MIN

static bool level_is_header(int level)
{
    return csi && level >= 0 && level < MAX_TAGS
        && (csi->header_levels & (1 << level));
}

/* The level whose rows a list at 'level' shows. */
static int shown_level(int level)
{
    return level_is_header(level) ? level + 1 : level;
}

static int max_history_level; /* depth of menu levels with applicable history */
static int selected_item_history[MAX_DIR_LEVELS];
static int table_history[MAX_DIR_LEVELS];
static int extra_history[MAX_DIR_LEVELS];

/* The top row a load wants shown, carried out to the browser's list sync; -1
 * means no preference. Set at the end of browser_db_load() once the level's
 * special-row count is known. */
static int pending_top_item = -1;

/* The rows a root menu opens past: Search when it is the first drawn row, and
 * a Finished shelf just below it. Set by load_root(), read once the row count
 * is known -- see browser_db_load(). */
static int root_open_row;

/* a few memory alloc helper */
static int browser_db_handle;
static size_t browser_db_bufsize, browser_db_buf_used;

#define UPDATE(x, y) { x = (typeof(x))((char*)(x) + (y)); }
static int move_callback(int handle, void* current, void* new)
{
    (void)handle; (void)current; (void)new;
    ptrdiff_t diff = new - current;

    if (menu)
    {
        if ((char *) menu->title == (char *) menu->_title)
            UPDATE(menu->title, diff);
        UPDATE(menu, diff);
    }

    if (csi)
        UPDATE(csi, diff);

    /* loop over menus */
    for(int i = 0; i < menu_count; i++)
    {
        struct menu_root* menuroot = menus[i];
        /* then over the menu_entries of a menu */
        for(int j = 0; j < menuroot->itemcount; j++)
        {
            struct menu_entry* mentry = menuroot->items[j];
            /* then over the search_instructions of each menu_entry */
            for(int k = 0; k < mentry->si.tagorder_count; k++)
            {
                for(int l = 0; l < mentry->si.clause_count[k]; l++)
                {
                    if(mentry->si.clause[k][l]->str)
                        UPDATE(mentry->si.clause[k][l]->str, diff);
                    UPDATE(mentry->si.clause[k][l], diff);
                }
            }
            if ((char *) menuroot->items[j]->name == (char *) menuroot->items[j]->_name)
                UPDATE(menuroot->items[j]->name, diff);
            UPDATE(menuroot->items[j], diff);
        }
        if ((char *) menus[i]->title == (char *) menus[i]->_title)
            UPDATE(menus[i]->title, diff);
        UPDATE(menus[i], diff);
    }

    /* now the same game for formats */
    for(int i = 0; i < format_count; i++)
    {
        for(int j = 0; j < formats[i]->clause_count; j++)
        {
            UPDATE(formats[i]->clause[j]->str, diff);
            UPDATE(formats[i]->clause[j], diff);
        }

        if (formats[i]->formatstr)
            UPDATE(formats[i]->formatstr, diff);

        UPDATE(formats[i], diff);
    }
    return BUFLIB_CB_OK;
}
#undef UPDATE

static struct buflib_callbacks ops = {
    .move_callback = move_callback,
    .shrink_callback = NULL,
};

/* What the level on screen was built from and shows: the menus as parsed,
 * the search that reached it, and the rows loaded with their names and
 * years. Bounded by these, not by the buffers: hashed whole, the menus and
 * the rows' buffers take ~150 ms on a 5G, longer than reloading an album. A
 * name outside the name buffer is a constant. */
static uint32_t browser_db_data_crc(struct browser_context* c)
{
    const char *names, *names_end;
    const struct tagentry *e;
    int n = MIN(current_entry_count, c->cache.max_entries);
    uint32_t crc;

    crc = crc_32(&menu_parses, sizeof(menu_parses), c->dirlength);
    if (csi)
    {
        crc = crc_32(csi, sizeof(*csi), crc);
        for (int i = 0; i < MAX_TAGS; i++)
            for (int j = 0; j < csi->clause_count[i]; j++)
            {
                const struct tagcache_search_clause *cl = csi->clause[i][j];

                crc = crc_32(cl, sizeof(*cl), crc);
                if (cl->str)
                    crc = crc_32(cl->str, strlen(cl->str), crc);
            }
    }
    browser_lock_cache(c);
    names = core_get_data(c->cache.name_buffer_handle);
    names_end = names + c->cache.name_buffer_size;
    e = core_get_data(c->cache.entries_handle);
    crc = crc_32(e, n * sizeof(*e), crc);
    crc = crc_32(e + c->cache.max_entries, n * sizeof(int16_t), crc);
    for (int i = 0; i < n; i++)
    {
        const char *end;

        if (e[i].name < names || e[i].name >= names_end)
            continue;
        end = memchr(e[i].name, '\0', names_end - e[i].name);
        crc = crc_32(e[i].name, (end ? end : names_end) - e[i].name, crc);
    }
    browser_unlock_cache(c);
    logf("%s 0x%x", __func__, crc);
    return crc;
}

/* Bump allocator over the single buflib block: hands out the next `size`
 * bytes and never frees. Everything it returns is released at once by
 * browser_db_unload() dropping the whole handle, so the returned pointers
 * must not outlive a reload -- and, being raw pointers into a movable
 * allocation, must not be held across a yield. */
static void* browser_db_alloc(size_t size)
{
    size = ALIGN_UP(size, sizeof(void*));
    if (size > (browser_db_bufsize - browser_db_buf_used))
        return NULL;

    char* buf = core_get_data(browser_db_handle) + browser_db_buf_used;

    browser_db_buf_used += size;
    return buf;
}

static void* browser_db_alloc0(size_t size)
{
    void* ret = browser_db_alloc(size);
    if (ret)
        memset(ret, 0, size);
    return ret;
}

static char* browser_db_strdup(const char* buf)
{
    size_t len = strlen(buf) + 1;
    char* dest = browser_db_alloc(len);
    if (dest)
        strcpy(dest, buf);
    return dest;
}

/* save to call without locking */
static int get_token_str(char *buf, int size)
{
    /* Find the start. */
    while (*strp != '"' && *strp != '\0')
        strp++;

    if (*strp == '\0' || *(++strp) == '\0')
        return -1;

    /* Read the data. */
    while (*strp != '"' && *strp != '\0' && --size > 0)
        *(buf++) = *(strp++);

    *buf = '\0';
    if (*strp != '"')
        return -2;

    strp++;

    return 0;
}

static int get_tag(int *tag)
{
    /* case insensitive matching ahead - these should all be lower case */
#define TAG_TABLE \
        TAG_MATCH("lm", tag_virt_length_min) \
        TAG_MATCH("ls", tag_virt_length_sec) \
        TAG_MATCH("pm", tag_virt_playtime_min) \
        TAG_MATCH("ps", tag_virt_playtime_sec) \
        TAG_MATCH("->", menu_next) \
        TAG_MATCH("~>", menu_shuffle_songs) \
        TAG_MATCH("==>", menu_load) \
        TAG_MATCH("year", tag_year) \
        TAG_MATCH("album", tag_album) \
        TAG_MATCH("genre", tag_genre) \
        TAG_MATCH("title", tag_title) \
        TAG_MATCH("mtime", tag_mtime) \
        TAG_MATCH("%sort", var_sorttype) \
        TAG_MATCH("artist", tag_artist) \
        TAG_MATCH("length", tag_length) \
        TAG_MATCH("rating", tag_rating) \
        TAG_MATCH("spoken", tag_virt_spoken) \
        TAG_MATCH("%limit", var_limit) \
        TAG_MATCH("%strip", var_strip) \
        TAG_MATCH("bitrate", tag_bitrate) \
        TAG_MATCH("comment", tag_comment) \
        TAG_MATCH("discnum", tag_discnumber) \
        TAG_MATCH("episode", tag_virt_episode) \
        TAG_MATCH("%format", var_format) \
        TAG_MATCH("%reload", menu_reload) \
        TAG_MATCH("filename", tag_filename) \
        TAG_MATCH("basename", tag_virt_basename) \
        TAG_MATCH("tracknum", tag_tracknumber) \
        TAG_MATCH("composer", tag_composer) \
        TAG_MATCH("ensemble", tag_albumartist) \
        TAG_MATCH("grouping", tag_grouping) \
        TAG_MATCH("entryage", tag_virt_entryage) \
        TAG_MATCH("commitid", tag_commitid) \
        TAG_MATCH("%include", var_include) \
        TAG_MATCH("playcount", tag_playcount) \
        TAG_MATCH("autoscore", tag_virt_autoscore) \
        TAG_MATCH("lastplayed", tag_lastplayed) \
        TAG_MATCH("lastoffset", tag_lastoffset) \
        TAG_MATCH("%root_menu", var_rootmenu) \
        TAG_MATCH("albumartist", tag_albumartist) \
        TAG_MATCH("lastelapsed", tag_lastelapsed) \
        TAG_MATCH("%menu_start", var_menu_start) \
        TAG_MATCH("%byfirstletter", menu_byfirstletter) \
        TAG_MATCH("canonicalartist", tag_virt_canonicalartist) \
    /* END OF TAG_TABLE MACRO */

    /* build two separate arrays tag strings and symbol map*/
    #define TAG_MATCH(str, tag) str,
    static const char * const get_tag_match[] =
    {
        TAG_TABLE
    };
    #undef TAG_MATCH
    #define TAG_MATCH(str, tag) tag,
    static const uint8_t get_tag_symbol[]=
    {
        TAG_TABLE
    };
    #undef TAG_MATCH

    const char *tagstr;
    ptrdiff_t tagstr_len;

    /* Find the start. */
    while (*strp == ' ' || *strp == '>')
        strp++;

    if (*strp == '\0' || *strp == '?')
        return 0;

    tagstr = strp;
    while(*strp != '\0' && *strp != ' ') /* walk to the end of the tag */
    {
        strp++;
    }
    tagstr_len = strp - tagstr;

    char first = tolower(*tagstr++); /* get the first letter elide cmp fn call */

    for (size_t i = 0; i < ARRAYLEN(get_tag_match); i++)
    {
        const char *match = get_tag_match[i];

        if (first == match[0] && strncasecmp(tagstr, match + 1, tagstr_len - 1) == 0)
        {
            /* check for full match */
            if (match[tagstr_len] == '\0')
            {
                *tag = get_tag_symbol[i];
                return 1;
            }
        }
    }
    logf("NO MATCH: %.*s\n", (int)tagstr_len, tagstr);

    return -1;
}

static int get_clause(int *condition)
{
    /* one or two operator conditionals */
    #define OPS2VAL(op1, op2) ((uint16_t)op1 << 8 | (uint16_t)op2)
    #define CLAUSE(op1, op2, symbol) {OPS2VAL(op1, op2), symbol }

    struct clause_symbol {uint16_t value;uint16_t symbol;};
    const struct clause_symbol *match;
    static const struct clause_symbol get_clause_match[] =
    {
        CLAUSE('=', ' ', clause_is),
        CLAUSE('=', '=', clause_is),
        CLAUSE('!', '=', clause_is_not),
        CLAUSE('>', ' ', clause_gt),
        CLAUSE('>', '=', clause_gteq),
        CLAUSE('<', ' ', clause_lt),
        CLAUSE('<', '=', clause_lteq),
        CLAUSE('~', ' ', clause_contains),
        CLAUSE('!', '~', clause_not_contains),
        CLAUSE('^', ' ', clause_begins_with),
        CLAUSE('!', '^', clause_not_begins_with),
        CLAUSE('$', ' ', clause_ends_with),
        CLAUSE('!', '$', clause_not_ends_with),
        CLAUSE('@', '~', clause_contains_oneof),
        CLAUSE('@', '^', clause_begins_oneof),
        CLAUSE('@', '$', clause_ends_oneof),
        CLAUSE('@', ' ', clause_oneof),
        CLAUSE('*', '~', clause_not_contains_oneof),
        CLAUSE('*', '^', clause_not_begins_oneof),
        CLAUSE('*', '$', clause_not_ends_oneof),
        CLAUSE('!', '@', clause_not_oneof),
        CLAUSE(0, 0, 0) /* sentinel */
    };

    /* Find the start. */
    while (*strp == ' ' && *strp != '\0')
        strp++;

    if (*strp == '\0')
        return 0;

    char op1 = strp[0];
    char op2 = strp[1];
    if (op2 == '"') /*allow " to end a single op conditional */
        op2 = ' ';

    uint16_t value = OPS2VAL(op1, op2);

    for (match = get_clause_match; match->value != 0; match++)
    {
        if (value == match->value)
        {
            *condition = match->symbol;
            return 1;
        }
    }

    return 0;
#undef OPS2VAL
#undef CLAUSE
}

/* True while build_firstletter_menu() parses its rows. */
static bool parsing_firstletter;

static bool read_clause(struct tagcache_search_clause *clause)
{
    char buf[SEARCHSTR_SIZE];
    unsigned int i;

    if (get_tag(&clause->tag) <= 0)
        return false;

    if (get_clause(&clause->type) <= 0)
        return false;

    if (parsing_firstletter && tagcache_tag_skips_articles(clause->tag))
        clause->type |= CLAUSE_SORT_NAME;

    if (get_token_str(buf, sizeof buf) < 0)
        return false;

    for (i=0; i<ARRAYLEN(id3_to_search_mapping); i++)
    {
        if (!strcasecmp(buf, id3_to_search_mapping[i].string))
            break;
    }

    if (i<ARRAYLEN(id3_to_search_mapping)) /* runtime search operand found */
    {
        clause->source = source_runtime+i;
        clause->str = browser_db_alloc(SEARCHSTR_SIZE);
    }
    else
    {
        clause->source = source_constant;
        clause->str = browser_db_strdup(buf);
    }

    if (!clause->str)
    {
        logf("browser_db failed to allocate %s", "clause string");
        return false;
    }
    else if (TAGCACHE_IS_NUMERIC(clause->tag))
    {
        clause->numeric = true;
        clause->numeric_data = atoi(clause->str);
    }
    else
        clause->numeric = false;

    logf("got clause: %d/%d [%s]", clause->tag, clause->type, clause->str);

    return true;
}

static bool read_variable(char *buf, int size)
{
    int condition;

    if (!get_clause(&condition))
        return false;

    if (condition != clause_is)
        return false;

    if (get_token_str(buf, size) < 0)
        return false;

    return true;
}

/* "%3d. %s" autoscore title %sort = "inverse" %limit = "100" */
static int get_format_str(struct display_format *fmt)
{
    int ret;
    char buf[128];
    int i;

    memset(fmt, 0, sizeof(struct display_format));

    if (get_token_str(fmt->name, sizeof fmt->name) < 0)
        return -10;

    /* Determine the group id */
    fmt->group_id = 0;
    for (i = 0; i < format_count; i++)
    {
        if (!strcasecmp(formats[i]->name, fmt->name))
        {
            fmt->group_id = formats[i]->group_id;
            break;
        }

        if (formats[i]->group_id > fmt->group_id)
            fmt->group_id = formats[i]->group_id;
    }

    if (i == format_count)
        fmt->group_id++;

    logf("format: (%d) %s", fmt->group_id, fmt->name);

    if (get_token_str(buf, sizeof buf) < 0)
        return -10;

    fmt->formatstr = browser_db_strdup(buf);

    while (fmt->tag_count < MAX_TAGS)
    {
        ret = get_tag(&fmt->tags[fmt->tag_count]);
        if (ret < 0)
            return -11;

        if (ret == 0)
            break;

        switch (fmt->tags[fmt->tag_count]) {
        case var_sorttype:
            if (!read_variable(buf, sizeof buf))
                return -12;
            if (!strcasecmp("inverse", buf))
                fmt->sort_inverse = true;
            break;

        case var_limit:
            if (!read_variable(buf, sizeof buf))
                return -13;
            fmt->limit = atoi(buf);
            break;

        case var_strip:
            if (!read_variable(buf, sizeof buf))
                return -14;
            fmt->strip = atoi(buf);
            break;

        default:
            fmt->tag_count++;
        }
    }

    return 1;
}

static int add_format(const char *buf)
{
    if (format_count >= TAGMENU_MAX_FMTS)
    {
        logf("too many formats");
        return -1;
    }

    strp = buf;

    if (formats[format_count] == NULL)
        formats[format_count] = browser_db_alloc0(sizeof(struct display_format));
    if (!formats[format_count])
    {
        logf("browser_db failed to allocate %s", "format string");
        return -2;
    }
    if (get_format_str(formats[format_count]) < 0)
    {
        logf("get_format_str() parser failed!");
        if (formats[format_count])
            memset(formats[format_count], 0, sizeof(struct display_format));
        return -4;
    }

    while (*strp != '\0' && *strp != '?')
        strp++;

    if (*strp == '?')
    {
        int clause_count = 0;
        strp++;

        core_pin(browser_db_handle);
        while (1)
        {
            struct tagcache_search_clause *new_clause;

            if (clause_count >= TAGCACHE_MAX_CLAUSES)
            {
                logf("too many clauses");
                break;
            }

            new_clause = browser_db_alloc(sizeof(struct tagcache_search_clause));
            if (!new_clause)
            {
                logf("browser_db failed to allocate %s", "search clause");
                core_unpin(browser_db_handle);
                return -3;
            }
            formats[format_count]->clause[clause_count] = new_clause;
            if (!read_clause(new_clause))
                break;

            clause_count++;
        }
        core_unpin(browser_db_handle);

        formats[format_count]->clause_count = clause_count;
    }

    /* A config's format of a built-in name replaces the built-in one */
    for (int i = 0; i < builtin_format_count; i++)
    {
        if (formats[i]->group_id == formats[format_count]->group_id)
        {
            formats[i]->name[0] = '\0';
            formats[i]->group_id = -1;
        }
    }

    format_count++;

    return 1;
}

static int get_condition(struct search_instruction *inst)
{
    struct tagcache_search_clause *new_clause;
    int clause_count;
    char buf[128];

    switch (*strp)
    {
        case '=':
        {
            int i;

            if (get_token_str(buf, sizeof buf) < 0)
                return -1;

            for (i = 0; i < format_count; i++)
            {
                if (!strcasecmp(formats[i]->name, buf))
                    break;
            }

            if (i == format_count)
            {
                logf("format not found: %s", buf);
                return -2;
            }

            inst->format_id[inst->tagorder_count] = formats[i]->group_id;
            return 1;
        }
        case '?':
        case ' ':
        case '&':
            strp++;
            return 1;
        case '%':
        {
            int bit = 1 << inst->tagorder_count;

            /* An option for the whole item, after any of its fields */
            if (strncasecmp(strp, "%hide_special", 13) == 0
                && !isalnum((unsigned char)strp[13]) && strp[13] != '_')
            {
                inst->hide_special = true;
                strp += 13;
                return 1;
            }
            if (strncasecmp(strp, "%header_all", 11) == 0
                && !isalnum((unsigned char)strp[11]) && strp[11] != '_')
                strp += 11;
            else if (strncasecmp(strp, "%header_untagged", 16) == 0
                     && !isalnum((unsigned char)strp[16]) && strp[16] != '_')
            {
                inst->header_untagged |= bit;
                strp += 16;
            }
            else
                return -1;

            inst->header_levels |= bit;
            return 1;
        }
        case '-':
        case '\0':
            return 0;
    }

    clause_count = inst->clause_count[inst->tagorder_count];
    if (clause_count >= TAGCACHE_MAX_CLAUSES)
    {
        logf("Too many clauses");
        return -2;
    }

    new_clause = browser_db_alloc0(sizeof(struct tagcache_search_clause));
    if (!new_clause)
    {
        logf("browser_db failed to allocate %s", "search clause");
        return -3;
    }

    inst->clause[inst->tagorder_count][clause_count] = new_clause;

    if (*strp == '|')
    {
        strp++;
        new_clause->type = clause_logical_or;
    }
    else
    {
        core_pin(browser_db_handle);
        bool ret = read_clause(new_clause);
        core_unpin(browser_db_handle);
        if (!ret)
            return -1;
    }
    inst->clause_count[inst->tagorder_count]++;

    return 1;
}

/* example search:
 * "Best" artist ? year >= "2000" & title !^ "crap" & genre = "good genre" \
 *      : album  ? year >= "2000" : songs
 * ^  begins with
 * *  contains
 * $  ends with
 */

static bool parse_search(struct menu_entry *entry, const char *str)
{
    int ret;
    int type;
    struct search_instruction *inst = &entry->si;
    char buf[MAX_PATH];
    int i;

    strp = str;

    /* Parse entry name */
    if (get_token_str(entry->_name, sizeof entry->_name) < 0)
    {
        logf("No name found.");
        return false;
    }

    /* Attempt to entry name to lang_id for voicing/translation
    (excepted for single character entries like those in the 'First Letter' menus)
    */
    if (entry->_name[0] != '\0' && entry->_name[1] != '\0')
    {
        int lang_id = lang_english_to_id(entry->_name);
        if (lang_id >= 0)
            entry->name = ID2P(lang_id);
        else
            entry->name = entry->_name;
    }
    else
        entry->name = entry->_name;

    /* Parse entry type */
    if (get_tag(&entry->type) <= 0)
        return false;

    if (entry->type == menu_load)
    {
        if (get_token_str(buf, sizeof buf) < 0)
            return false;

        /* Reserved ids first. Checked ahead of the menus so a stray
         * %menu_start cannot shadow a built-in row, and so an id that names
         * one never reaches the "create an empty menu" path below -- which
         * would leave the row parsing cleanly and never drawing. */
        for (i = 0; i < (int)ARRAYLEN(builtin_rows); i++)
        {
            if (!strcasecmp(builtin_rows[i].id, buf))
            {
                entry->type = menu_builtin;
                entry->link = i;
                return true;
            }
        }

        /* Find the matching root menu or "create" it */
        for (i = 0; i < menu_count; i++)
        {
            if (!strcasecmp(menus[i]->id, buf))
            {
                entry->link = i;
                return true;
            }
        }

        if (menu_count >= TAGMENU_MAX_MENUS)
        {
            logf("max menucount reached");
            return false;
        }

        /* Allocate a new menu unless link is found. */
        menus[menu_count] = browser_db_alloc0(sizeof(struct menu_root));
        if (!menus[menu_count])
        {
            logf("browser_db failed to allocate %s", "menu");
            return false;
        }
        strmemccpy(menus[menu_count]->id, buf, MAX_MENU_ID_SIZE);
        entry->link = menu_count;
        ++menu_count;

        return true;
    }

    if (entry->type != menu_next && entry->type != menu_shuffle_songs)
        return false;

    while (inst->tagorder_count < MAX_TAGS)
    {
        ret = get_tag(&inst->tagorder[inst->tagorder_count]);
        if (ret < 0)
        {
            logf("Parse error #1");
            logf("%s", strp);
            return false;
        }

        if (ret == 0)
            break ;

        logf("tag: %d", inst->tagorder[inst->tagorder_count]);

        core_pin(browser_db_handle);
        while ( (ret = get_condition(inst)) > 0 ) ;
        core_unpin(browser_db_handle);

        if (ret < 0)
            return false;

        inst->tagorder_count++;

        if (get_tag(&type) <= 0 || (type != menu_next && type != menu_shuffle_songs))
            break;
    }

    /* The level a header shows must have one below it to descend to, and
     * must not be a header itself. */
    for (i = 0; i < inst->tagorder_count; i++)
    {
        if ((inst->header_levels & (1 << i))
            && (i + 2 >= inst->tagorder_count
                || (inst->header_levels & (1 << (i + 1)))))
        {
            logf("%%header_ needs two levels below it");
            return false;
        }
    }

    return true;
}

/* Set before each sort. An artist or album list with no sort key of its own
 * ahead of the name, or only the year one, sorts its names by
 * tagcache_sort_name(); sort_prefix is then the key's length, and -1 means
 * names compare as written. */
static int sort_prefix;
static bool sort_prefix_inverse;

/* Whether a row's name, past its 'prefix' sort key, is [Untagged]. */
static bool name_is_untagged(const char *name, int prefix)
{
    return !strcmp(name + prefix, str(LANG_TAGNAVI_UNTAGGED));
}

/* [Untagged] heads the list whatever the order, as it does in the database's
 * own: compared as text, "[" sorts after digits and punctuation. */
static int compare(const void *p1, const void *p2)
{
    struct tagentry *e1 = (struct tagentry *)p1;
    struct tagentry *e2 = (struct tagentry *)p2;
    const char *a = e1->name, *b = e2->name;
    int prefix = sort_prefix > 0 ? sort_prefix : 0;
    bool untagged_a = name_is_untagged(a, prefix);

    if (untagged_a != name_is_untagged(b, prefix))
        return untagged_a ? -1 : 1;

    if (sort_prefix >= 0)
    {
        int res = strncmp(a, b, sort_prefix);

        if (res != 0)
            return sort_prefix_inverse ? -res : res;
        a = tagcache_sort_name(a + sort_prefix);
        b = tagcache_sort_name(b + sort_prefix);
    }
    return qsort_fn(a, b, MAX_PATH);
}

static int compare_with_albums(const void *p1, const void *p2)
{
    struct tagentry *e1 = (struct tagentry *)p1;
    struct tagentry *e2 = (struct tagentry *)p2;
    int sort_album_res = qsort_fn(
        e1->album_name == NULL ? "" : tagcache_sort_name(e1->album_name),
        e2->album_name == NULL ? "" : tagcache_sort_name(e2->album_name),
        MAX_PATH);
    if (sort_album_res != 0)
    {
        /* If album name is different */
        return sort_album_res;
    }
    return qsort_fn(e1->name, e2->name, MAX_PATH);
}

/* id3->tagcache_idx holds the entry's index + 1 in its low bits and the
 * database generation it was read in above them. A Rebuild numbers entries
 * afresh, so an index read before one names some other track after it. */
#define TRACK_IDX_BITS 24
#define TRACK_IDX_MASK ((1L << TRACK_IDX_BITS) - 1)
#define TRACK_GEN(g)   ((long)((g) & 0x7f) << TRACK_IDX_BITS)

long browser_db_track_idx(const struct mp3entry *id3)
{
    long v = id3 ? id3->tagcache_idx : 0;

    if (!(v & TRACK_IDX_MASK)
        || (v & ~TRACK_IDX_MASK) != TRACK_GEN(tagcache_generation()))
        return -1;
    return (v & TRACK_IDX_MASK) - 1;
}

static void browser_db_buffer_event(unsigned short id, void *ev_data)
{
    (void)id;
    struct tagcache_search tcs;
    struct mp3entry *id3 = ((struct track_event *)ev_data)->id3;

    bool autoresume = global_settings.autoresume_enable
                      || db_spoken_is_episode(id3->genre_string);

    logf("be:%s", id3->path);

    /* While a commit holds the database the lookup below is refused, so a
     * track buffered then starts from the beginning and its play goes
     * unrecorded: the finish event no-ops on the tagcache_idx never set. */
    if (!tagcache_is_fully_initialized())
        return;

    if (!tagcache_search_ready())
    {
        logf("tc busy, skipping runtime data for: %s", id3->path);
        return;
    }

    if (!tagcache_find_index(&tcs, id3->path))
    {
        logf("tc stat: not found: %s", id3->path);
        return;
    }

    id3->playcount  = tagcache_get_numeric(&tcs, tag_playcount);
    if (!id3->rating)
        id3->rating = tagcache_get_numeric(&tcs, tag_rating);
    id3->lastplayed = tagcache_get_numeric(&tcs, tag_lastplayed);
    id3->score      = tagcache_get_numeric(&tcs, tag_virt_autoscore) / 10;
    id3->playtime   = tagcache_get_numeric(&tcs, tag_playtime);

    logf("-> %ld/%ld", id3->playcount, id3->playtime);

    if (autoresume)
    {
        /* Load current file resume info if not already defined (by
           another resume mechanism) */
        if (id3->elapsed == 0)
        {
            id3->elapsed = tagcache_get_numeric(&tcs, tag_lastelapsed);

            logf("browser_db_buffer_event: Set elapsed for %s to %lX\n",
                 str_or_empty(id3->title), id3->elapsed);
        }

        if (id3->offset == 0)
        {
            id3->offset = tagcache_get_numeric(&tcs, tag_lastoffset);

            logf("browser_db_buffer_event: Set offset for %s to %lX\n",
                 str_or_empty(id3->title), id3->offset);
        }
    }

    /* Store our tagcache index pointer, unless it does not fit the field. */
    if (tcs.idx_id + 1 <= TRACK_IDX_MASK)
        id3->tagcache_idx = TRACK_GEN(tagcache_generation())
                            | (tcs.idx_id + 1);

    tagcache_search_finish(&tcs);
}

static void browser_db_track_finish_event(unsigned short id, void *ev_data)
{
    (void)id;
    struct track_event *te = (struct track_event *)ev_data;
    struct mp3entry *id3 = te->id3;

    long tagcache_idx = browser_db_track_idx(id3);
    if (tagcache_idx < 0)
    {
        logf("No tagcache index pointer found");
        return;
    }

    bool auto_skip = te->flags & TEF_AUTO_SKIP;
    bool counted = true;
    /* Spoken word keeps its place whatever Segregate says: without one, a
     * podcast played partway reads as Finished, and Delete Played Episodes
     * takes it; a book's is where book_resume_find() looks when its own file
     * has none */
    bool autoresume = global_settings.autoresume_enable
                      || db_spoken_is_spoken_genre(id3->genre_string);

    /* Don't process unplayed tracks, or tracks interrupted within the
       first 15 seconds but always process autoresume point */
    if (id3->elapsed == 0 || (id3->elapsed < 15 * 1000 && !auto_skip))
    {
        logf("not db logging unplayed or skipped track");
        counted = false;
    }

    /* 3s because that is the threshold the WPS uses to rewind instead
       of skip backwards */
    if (autoresume && (id3->elapsed == 0
        || (id3->elapsed < 3 * 1000 && !auto_skip)))
    {
        logf("not logging autoresume");
        autoresume = false;
    }

    if (!(counted || autoresume))
    {
        logf("nothing to record");
        return;
    }

    long lastplayed = tagcache_increase_serial();
    if (lastplayed < 0)
    {
        logf("incorrect tc serial:%ld", lastplayed);
        return;
    }

    if (counted)
    {
        long playcount;
        long playtime;

        playcount = id3->playcount + 1;

        /* Ignore the last 15s (crossfade etc.) */
        playtime = id3->playtime + MIN(id3->length, id3->elapsed + 15 * 1000);

        logf("ube:%s", id3->path);
        logf("-> %ld/%ld", playcount, playtime);
        logf("-> %ld/%ld/%ld", id3->elapsed, id3->length,
             MIN(id3->length, id3->elapsed + 15 * 1000));

        /* Queue the updates to the tagcache system. */
        tagcache_update_numeric(tagcache_idx, tag_playcount, playcount);
        tagcache_update_numeric(tagcache_idx, tag_playtime, playtime);
        tagcache_update_numeric(tagcache_idx, tag_lastplayed, lastplayed);

        /* The same play, for the album and artist figures */
        tagcache_album_played(tagcache_idx, lastplayed);
    }

    if (autoresume)
    {
        unsigned long elapsed = auto_skip ? 0 : id3->elapsed;
        unsigned long offset = auto_skip ? 0 : id3->offset;
        tagcache_update_numeric(tagcache_idx, tag_lastelapsed, elapsed);
        tagcache_update_numeric(tagcache_idx, tag_lastoffset, offset);

        logf("browser_db_track_finish_event: Save resume for %s: %lX %lX",
             str_or_empty(id3->title), elapsed, offset);
    }
}

int browser_db_export(void)
{
    struct tagcache_search tcs;

    ui_set_working(true);
    if (!tagcache_create_changelog(&tcs))
    {
        ui_set_working(false);
        splash(HZ*2, ID2P(LANG_FAILED));
        return 0;
    }
    ui_set_working(false);

    return 0;
}

int browser_db_import(void)
{
    ui_set_working(true);
    bool ok = tagcache_import_changelog();
    ui_set_working(false);

    if (!ok)
        splash(HZ*2, ID2P(LANG_FAILED));

    return 0;
}

static bool alloc_menu_parse_buf(char *buf, int type)
{
    /* allocate a new menu item (if needed) initialize it with data parsed
       from buf Note: allows setting menu type, type ignored when < 0
    */
    if (menu->itemcount >= TAGMENU_MAX_ITEMS)
    {
        logf("max itemcount reached");
        return false;
    }

    /* Allocate, or clear the row a rejected one left: parse_search() adds
     * to whatever the row holds. */
    if (menu->items[menu->itemcount] == NULL)
        menu->items[menu->itemcount] = browser_db_alloc0(sizeof(struct menu_entry));
    else
        memset(menu->items[menu->itemcount], 0, sizeof(struct menu_entry));
    if (!menu->items[menu->itemcount])
    {
        logf("browser_db failed to allocate %s", "menu items");
        return false;
    }

    /* Initialize */
    core_pin(browser_db_handle);
    if (parse_search(menu->items[menu->itemcount], buf))
    {
        if (type >= 0)
            menu->items[menu->itemcount]->type = type;
        menu->itemcount++;
    }
    core_unpin(browser_db_handle);
    return true;
}

static void build_firstletter_menu(char *buf, size_t bufsz)
{
    /* Copied out rather than pointed at: the format string built below is
     * written back into buf, so subitem must not alias it. */
    char subitem[32]; /* canonicalartist longest subitem we expect add a bit extra..*/
    strmemccpy(subitem, buf, sizeof(subitem));

    const char * const fmt ="\"%s\"-> %s ? %s %c\"%c\"-> %s =\"fmt_title\"";
    const char * const showsub = /* album subitem for canonicalartist */
        ((strcasestr(subitem, "artist") == NULL) ? "title" : "album -> title");

    /* Using >= "0" & <= "9" does not work as intended in all cases
    we need to use the previous & the next character in the ASCII table
    which are "/" and ":" to get the intended effect */
    const char * fmt_numeric ="\"%s\"-> %s ? %s > \"/\" & %s < \":\" -> %s =\"fmt_title\"";
    snprintf(buf, bufsz, fmt_numeric,
            str(LANG_DISPLAY_NUMERIC), subitem, subitem, subitem, showsub);

    if (!alloc_menu_parse_buf(buf, menu_byfirstletter))
    {
        return;
    }

    for (int i = 0; i < 26; i++)
    {
        snprintf(buf, bufsz, fmt, "#", subitem, subitem,'^', 'A' + i, showsub);
        buf[1] = 'A' + i; /* overwrite the placeholder # with the current letter */
        /* ex: "A" -> title ? title ^ "A" -> title = "fmt_title" */
        if (!alloc_menu_parse_buf(buf, menu_byfirstletter))
        {
            return;
        }
    }

    /* use lower character there because strncasecmp works will convert them anyway */
    const char * fmt_special ="\"%s\"-> %s ? %s *^ "\
    "\"a|b|c|d|e|f|g|h|i|j|k|l|m|n|o|p|q|r|s|t|u|v|w|x|y|z|0|1|2|3|4|5|6|7|8|9\" -> %s =\"fmt_title\"";
    snprintf(buf, bufsz, fmt_special,
        str(LANG_DISPLAY_SPECIAL_CHARACTER), subitem, subitem, showsub);

    if (!alloc_menu_parse_buf(buf, menu_byfirstletter))
    {
        return;
    }
}

static bool parse_menu(const char *filename);
static int parse_line(int n, char *buf, void *parameters)
{
    char data[256];
    int variable;
    static bool read_menu;
    int i;
    char *p;

    (void)parameters;

    /* Strip possible <CR> at end of line. */
    p = strchr(buf, '\r');
    if (p != NULL)
        *p = '\0';

    logf("parse:%d/%s", n, buf);

    /* First line, do initialisation. */
    if (n == 0)
    {
        if (strcasecmp(TAGNAVI_VERSION, buf))
        {
            logf("Version mismatch");
            return -1;
        }

        read_menu = false;
    }

    if (buf[0] == '#')
        return 0;

    if (buf[0] == '\0')
    {
        if (read_menu)
        {
            /* End the menu */
            read_menu = false;
        }
        return 0;
    }

    if (!read_menu)
    {
        strp = buf;
        if (get_tag(&variable) <= 0)
            return 0;

        switch (variable)
        {
            case var_format:
                if (add_format(strp) < 0)
                {
                    logf("Format add fail: %s", data);
                }
                break;

            case var_include:
                if (get_token_str(data, sizeof(data)) < 0)
                {
                    logf("%%include empty");
                    return 0;
                }

                include_depth++;
                if (!parse_menu(data))
                {
                    logf("Load menu fail: %s", data);
                }
                include_depth--;
                break;
            case menu_byfirstletter: /* Fallthrough */
            case var_menu_start:
                if (menu_count >= TAGMENU_MAX_MENUS)
                {
                    logf("max menucount reached");
                    return 0;
                }

                if (get_token_str(data, sizeof data) < 0)
                {
                    logf("%%menu_start id empty");
                    return 0;
                }

                menu = NULL;
                for (i = 0; i < menu_count; i++)
                {
                    if (!strcasecmp(menus[i]->id, data))
                    {
                        menu = menus[i];
                    }
                }

                if (menu == NULL)
                {
                    menus[menu_count] = browser_db_alloc0(sizeof(struct menu_root));
                    if (!menus[menu_count])
                    {
                        logf("browser_db failed to allocate %s", "menu");
                        return -2;
                    }
                    menu = menus[menu_count];
                    ++menu_count;
                    strmemccpy(menu->id, data, MAX_MENU_ID_SIZE);
                }
                menu->custom = include_depth > 0;

                if (get_token_str(menu->_title, sizeof(menu->_title)) < 0)
                {
                    logf("%%menu_start title empty");
                    return 0;
                }

                /* Attempt to match title to lang_id for voicing/translation */
                int lang_id = lang_english_to_id(menu->_title);
                if (lang_id >= 0)
                    menu->title = ID2P(lang_id);
                else
                    menu->title = menu->_title;

                logf("menu: %s id: %ld", P2STR(menu->title), P2ID(menu->title));

                if (variable == menu_byfirstletter)
                {
                    if (get_token_str(data, sizeof(data)) < 0)
                    {
                        logf("%%firstletter_menu has no subitem"); /*artist,album*/
                        return 0;
                    }
                    logf("A-Z Menu subitem: %s", data);
                    read_menu = false;
                    parsing_firstletter = true;
                    build_firstletter_menu(data, sizeof(data));
                    parsing_firstletter = false;
                    break;
                }
                read_menu = true;
                break;

            case var_rootmenu:
                /* Only set root menu once. */
                if (rootmenu >= 0)
                    break;

                if (get_token_str(data, sizeof(data)) < 0)
                {
                    logf("%%rootmenu empty");
                    return 0;
                }

                for (i = 0; i < menu_count; i++)
                {
                    if (!strcasecmp(menus[i]->id, data))
                    {
                        rootmenu = i;
                    }
                }
                break;
        }

        return 0;
    }

    if (menu->itemcount >= TAGMENU_MAX_ITEMS)
    {
        logf("max itemcount reached");
        return 0;
    }

    if (!alloc_menu_parse_buf(buf, -1))
    {
        return -2;
    }

    return 0;
}

static bool parse_menu(const char *filename)
{
    int fd;
    char buf[1024];
    int rc;

    if (menu_count >= TAGMENU_MAX_MENUS)
    {
        logf("max menucount reached");
        return false;
    }

    fd = open(filename, O_RDONLY);
    if (fd < 0)
    {
        logf("Search instruction file not found.");
        return false;
    }

    /* Now read file for real, parsing into si */
    rc = fast_readline(fd, buf, sizeof buf, NULL, parse_line);
    close(fd);

    return (rc >= 0);
}

static void browser_db_unload(struct browser_context *c)
{
    if (browser_db_handle <= 0)
        return;     /* a failed load has unloaded already */

    /* may be spurious... */
    core_pin(browser_db_handle);

    remove_event(PLAYBACK_EVENT_TRACK_BUFFER, browser_db_buffer_event);
    remove_event(PLAYBACK_EVENT_TRACK_FINISH, browser_db_track_finish_event);

    if (c)
    {
        browser_lock_cache(c);
        struct tagentry *dptr = core_get_data(c->cache.entries_handle);
        menu = menus[c->currextra];
        /* No menu still frees the buffer and unlocks the cache below. */
        if (!menu)
            logf("browser_db menu doesn't exist");

        for (int i = 0; menu && i < menu->itemcount; i++)
        {
            dptr->name = NULL;
            dptr->newtable = 0;
            dptr->extraseek = 0;
            dptr->customaction = ONPLAY_NO_CUSTOMACTION;
            dptr++;
        }
    }

    for (int i = 0; i < menu_count; i++)
        menus[i] = NULL;
    menu_count = 0;

    for (int i = 0; i < format_count; i++)
        formats[i] = NULL;
    format_count = 0;

    core_free(browser_db_handle);
    browser_db_handle   = 0;
    browser_db_buf_used = 0;
    browser_db_bufsize  = 0;

    if (c)
        browser_unlock_cache(c);
}

/* The Audiobooks and Podcasts menus. Their screens -- the shelves, the
 * episode states, Play Unplayed -- are built around them, so they are the
 * firmware's, read after the config through the same parser: a config's own
 * menu of either id is replaced, and an older one that lacks them gets them.
 * Lists of spoken word for a library without segregation are made under any
 * other id, in tagnavi_custom.config.
 *
 * Their formats are read ahead of the config, so its menus and
 * tagnavi_custom.config can use them; a config's format of the same name
 * replaces the built-in one, all its variants with it (add_format()). */
static const char *const builtin_format_lines[] = {
    /* A show's episodes newest first, by the order their titles give
     * (db_episode.c) */
    "%format \"fmt_episode\" \"%010d%s\" episode title %sort = \"inverse\" "
        "%strip = \"10\"",
    /* Episodes of every show, for the rows above the shows: newest file
     * first, or last heard first. Found by name. */
    "%format \"fmt_episode_new\" \"%010d%s - %s\" mtime album title "
        "%sort = \"inverse\" %strip = \"10\"",
    "%format \"fmt_episode_heard\" \"%010d%s - %s\" lastplayed album title "
        "%sort = \"inverse\" %strip = \"10\"",
};

static const char *const builtin_menu_lines[] = {
    /* "spoken" is answered from the genre alone (db_spoken.c): 1 a book, 2 a
     * podcast. Search and Finished lead, so the menu opens below them; the
     * three shelves (book_shelf.c) are built-in rows, each hidden while
     * empty. */
    "%menu_start \"" BROWSER_DB_MENU_AUDIOBOOKS "\" \"Audiobooks\"",
    "\"Search\" ==> \"db_search\"",
    "\"Finished\" ==> \"book_finished\"",
    "\"In Progress\" ==> \"book_in_progress\"",
    "\"Not Started\" ==> \"book_not_started\"",
    "\"By Title\"  -> album       ? spoken == \"1\" -> title = \"fmt_title\"",
    "\"By Author\" -> albumartist ? spoken == \"1\" -> album -> title = "
        "\"fmt_title\"",
    /* A series is the grouping tag; its books come out in year order */
    "\"By Series\" -> grouping ? spoken == \"1\" & grouping != "
        "\"<Untagged>\" -> album -> title = \"fmt_title\"",
    "\"By Genre\" -> genre ? spoken == \"1\" -> album -> title = "
        "\"fmt_title\"",
    "\"Listening Stats\" ==> \"book_stats\"",
    "",
    /* Laid out as Audiobooks is, each episode state hidden while empty. The
     * album is the show. */
    "%menu_start \"" BROWSER_DB_MENU_PODCASTS "\" \"Podcasts\"",
    "\"Search\" ==> \"db_search\"",
    "\"Finished\" ==> \"podcast_finished\"",
    "\"In Progress\" ==> \"podcast_in_progress\"",
    "\"Not Started\" ==> \"podcast_not_started\"",
    "\"All Episodes\" ==> \"podcast_all\"",
    "\"By Show\" -> album ? spoken == \"2\" -> title = \"fmt_episode\"",
    "\"Listening Stats\" ==> \"podcast_stats\"",
    "",
};

/* The main menu rows that open them, for a config with none */
static const struct {
    const char *id;
    const char *row;
} builtin_menu_links[] = {
    { BROWSER_DB_MENU_AUDIOBOOKS, "Audiobooks" },
    { BROWSER_DB_MENU_PODCASTS,   "Podcasts" },
};

static int menu_index(const char *id)
{
    for (int i = 0; i < menu_count; i++)
        if (menus[i] && !strcasecmp(menus[i]->id, id))
            return i;
    return -1;
}

/* One line through parse_line(), which writes into it */
static int parse_builtin_line(int n, const char *text)
{
    char line[256];

    strmemccpy(line, text, sizeof(line));
    return parse_line(n, line, NULL);
}

static bool add_builtin_formats(void)
{
    int n = 0;

    builtin_format_count = 0;
    if (parse_builtin_line(n++, TAGNAVI_VERSION) < 0)
        return false;
    for (int i = 0; i < (int)ARRAYLEN(builtin_format_lines); i++)
        if (parse_builtin_line(n++, builtin_format_lines[i]) < 0)
            return false;
    builtin_format_count = format_count;
    return true;
}

static bool add_builtin_menus(void)
{
    struct menu_root *root;
    int n = 0, i, j;

    /* Emptied, so the built-in rows replace the config's rather than
     * following them. */
    for (i = 0; i < (int)ARRAYLEN(builtin_menu_links); i++)
    {
        int m = menu_index(builtin_menu_links[i].id);
        if (m >= 0)
            menus[m]->itemcount = 0;
    }

    if (parse_builtin_line(n++, TAGNAVI_VERSION) < 0)
        return false;
    for (i = 0; i < (int)ARRAYLEN(builtin_menu_lines); i++)
        if (parse_builtin_line(n++, builtin_menu_lines[i]) < 0)
            return false;

    /* A main menu row for each, where the config's main menu has none --
     * appended, so the main menu's own rows keep their slot numbers. The
     * custom menu's rows are numbered after them (main_menu_slot()) and
     * move up one for each row added. */
    root = menus[rootmenu];
    for (i = 0; root && i < (int)ARRAYLEN(builtin_menu_links); i++)
    {
        int m = menu_index(builtin_menu_links[i].id);
        char text[MENUENTRY_MAX_NAME + MAX_MENU_ID_SIZE + 16];
        bool linked = false;

        for (j = 0; j < root->itemcount && !linked; j++)
            linked = root->items[j]->type == menu_load
                     && root->items[j]->link == m;
        if (linked)
            continue;

        snprintf(text, sizeof(text), "%%menu_start \"%s\" \"%s\"",
                 root->id, root->_title);
        if (parse_builtin_line(n++, text) < 0)
            return false;
        snprintf(text, sizeof(text), "\"%s\" ==> \"%s\"",
                 builtin_menu_links[i].row, builtin_menu_links[i].id);
        if (parse_builtin_line(n++, text) < 0
            || parse_builtin_line(n++, "") < 0)
            return false;
    }
    return true;
}

static void unbind_tagnavi_layouts(void);
static void bind_tagnavi_layouts(void);

static bool initialize_browser_db(void) /* also used when user selects 'Reload' in 'custom menu'*/
{
    unbind_tagnavi_layouts();
    menu_parses++;
    max_history_level = 0;
    format_count = 0;
    menu_count = 0;
    menu = NULL;
    rootmenu = -1;
    browser_db_handle = core_alloc_maximum(&browser_db_bufsize, &ops);
    if (browser_db_handle < 0)
        panicf("browser_db OOM");

    if (!add_builtin_formats())
        logf("built-in formats failed");

    /* Use the user tagnavi config if present, otherwise use the default. */
    bool user = file_exists(TAGNAVI_USER_CONFIG);
    bool ok = parse_menu(user ? TAGNAVI_USER_CONFIG : TAGNAVI_DEFAULT_CONFIG);
    if (!ok && user)
    {
        /* An outdated or broken user file: the shipped one, from scratch */
        for (int i = 0; i < menu_count; i++)
            menus[i] = NULL;
        for (int i = 0; i < format_count; i++)
            formats[i] = NULL;
        menu_count = 0;
        format_count = 0;
        max_history_level = 0;
        menu = NULL;
        rootmenu = -1;
        browser_db_buf_used = 0;
        if (!add_builtin_formats())
            logf("built-in formats failed");
        ok = parse_menu(TAGNAVI_DEFAULT_CONFIG);
    }
    if (!ok)
    {
        browser_db_unload(NULL);
        return false;
    }

    /* safety check since tree.c needs to cast tagentry to entry */
    if (sizeof(struct tagentry) != sizeof(struct entry))
        panicf("tagentry(%zu) and entry mismatch(%zu)",
                sizeof(struct tagentry), sizeof(struct entry));

    /* If no root menu is set, assume it's the first single menu
     * we have. That shouldn't normally happen. */
    if (rootmenu < 0)
        rootmenu = 0;

    if (!add_builtin_menus())
        logf("built-in menus failed");
    bind_tagnavi_layouts();

    add_event(PLAYBACK_EVENT_TRACK_BUFFER, browser_db_buffer_event);
    add_event(PLAYBACK_EVENT_TRACK_FINISH, browser_db_track_finish_event);

    core_shrink(browser_db_handle, NULL, browser_db_buf_used);
    return true;
}

void browser_db_init(void)
{
    initialize_browser_db();
}

bool browser_db_ready(void)
{
    return browser_db_handle > 0;
}

static int format_str(struct tagcache_search *tcs, struct display_format *fmt,
                      char *buf, int buf_size)
{
    static char fmtbuf[20];
    bool read_format = false;
    unsigned fmtbuf_pos = 0;
    int parpos = 0;
    int buf_pos = 0;
    int i;

    if (buf_size <= 0)
        return -4;

    /* memset(buf, 0, buf_size); probably uneeded */
    for (i = 0; fmt->formatstr[i] != '\0'; i++)
    {
        if (fmt->formatstr[i] == '%')
        {
            read_format = true;
            fmtbuf_pos = 0;
            if (parpos >= fmt->tag_count)
            {
                logf("too many format tags");
                return -1;
            }
        }

        char formatchar = fmt->formatstr[i];

        if (read_format)
        {
            fmtbuf[fmtbuf_pos++] = formatchar;
            if (fmtbuf_pos >= sizeof fmtbuf)
            {
                logf("format parse error");
                return -2;
            }

            if (formatchar == 's' || formatchar == 'd')
            {
                unsigned space_left = buf_size - buf_pos;
                char tmpbuf[MAX_PATH];
                char *result;

                fmtbuf[fmtbuf_pos] = '\0';
                read_format = false;

                switch (formatchar)
                {
                case 's':
                    if (fmt->tags[parpos] == tcs->type)
                    {
                        result = tcs->result;
                    }
                    else
                    {
                        /* Need to fetch the tag data. */
                        int tag = fmt->tags[parpos];

                        if (!tagcache_retrieve(tcs, tcs->idx_id,
                                               tag, tmpbuf, sizeof tmpbuf))
                        {
                            logf("retrieve failed");
                            return -3;
                        }

                        result = tmpbuf;
                    }
                    buf_pos +=
                        snprintf(&buf[buf_pos], space_left, fmtbuf, result);
                    break;

                case 'd':
                    buf_pos +=
                        snprintf(&buf[buf_pos], space_left, fmtbuf,
                                 tagcache_get_numeric(tcs, fmt->tags[parpos]));
                }

                parpos++;
            }
        }
        else
            buf[buf_pos++] = formatchar;

        if (buf_pos >= buf_size - 1)    /* need at least one more byte for \0 */
        {
            logf("buffer overflow");
            return -4;
        }
    }

    buf[buf_pos++] = '\0';

    return 0;
}

/* Ordering an album list by year or by artist
 *
 * The sort compares the row's display name, so the key has to be *in* that
 * name: zero-padded digits ahead of it, stripped again after the sort by the
 * same pass that strips a %format's own sort prefix. That is how every ordered
 * list here works -- qsort swaps whole entries, so a key held alongside would
 * have to be swapped in step with them.
 *
 * Neither key can come from the database on this path. tagcache_get_numeric()
 * reads the row's index entry, and a unique tag's rows have none -- their
 * tagfile entries carry idx_id = -1. Both come from the summary index instead,
 * which also holds the better year: the maximum across the album's tracks.
 *
 * Each field is digits and a space. The space is load-bearing: the sort reads a
 * run of digits as one number, so without a non-digit after the last field an
 * album named "21" would extend its year into "200421" and sort after every
 * album whose name starts with a letter. Broken by the space, names order
 * within a key exactly as they do in the plain album list. */
#define YEAR_FIELD_LEN   5      /* "2004 " */
#define ARTIST_FIELD_LEN 6      /* the artist's rank, "00042 " */
#define SERIES_FIELD_LEN 6      /* series_part.h's number, "00251 " */
#define SERIES_UNKNOWN   99999  /* after every numbered book */
#define PLAYS_FIELD_LEN  8      /* PLAYS_MAX less an artist's plays */
#define PLAYS_MAX        9999999

static int artist_plays(int tag, long seek);
/* Albums the summary has no year for -- one added since the last background
 * pass, or one whose tracks are untagged. Parked at the end together, and a
 * value that reads as "unknown" rather than one that hides among real years if
 * it is ever seen on screen. */
#define YEAR_UNKNOWN    9999

/* How many characters the order prepends, 0 for none. */
static int order_prefix_len(int order)
{
    switch (order)
    {
        case DB_SORT_ALBUMS_YEAR:
        case DB_SORT_ALBUMS_YEAR_DESC:
            return YEAR_FIELD_LEN;
        case DB_SORT_ALBUMS_ARTIST_NAME:
            return ARTIST_FIELD_LEN;
        case DB_SORT_ALBUMS_ARTIST_YEAR:
        case DB_SORT_ALBUMS_ARTIST_YEAR_DESC:
            return ARTIST_FIELD_LEN + YEAR_FIELD_LEN;
        case DB_SORT_ALBUMS_SERIES:
            return SERIES_FIELD_LEN + YEAR_FIELD_LEN;
        default:
            return 0;
    }
}

/* 'len' - 1 digits of 'value' and a space. Written a character at a time
 * rather than with snprintf, which would put a terminator where the album name
 * goes. */
static char *write_field(char *dst, int value, int len)
{
    for (int i = len - 2; i >= 0; i--)
    {
        dst[i] = '0' + value % 10;
        value /= 10;
    }
    dst[len - 1] = ' ';
    return dst + len;
}

/* The order table's row for an album, by its seek, or NULL. */
static const struct db_summary_order *find_order(
        const struct db_summary_order *tab, int count, long seek)
{
    int lo = 0, hi = count - 1;

    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;

        if (tab[mid].seek == seek)
            return &tab[mid];
        if (tab[mid].seek < seek)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}

static void write_order_prefix(char *dst, const struct db_summary_order *tab,
                               int count, long seek, int order)
{
    const struct db_summary_order *row = find_order(tab, count, seek);
    int year = row != NULL ? row->year : YEAR_UNKNOWN;
    int artist = row != NULL ? row->artist : DB_SUMMARY_NO_ARTIST;

    if (year <= 0 || year > 9999)
        year = YEAR_UNKNOWN;

    if (order == DB_SORT_ALBUMS_SERIES)
    {
        int part = row != NULL && row->series_part ? row->series_part
                                                   : SERIES_UNKNOWN;

        dst = write_field(dst, part, SERIES_FIELD_LEN);
        write_field(dst, year, YEAR_FIELD_LEN);
        return;
    }

    if (order >= DB_SORT_ALBUMS_ARTIST_NAME)
        dst = write_field(dst, artist, ARTIST_FIELD_LEN);

    /* Newest first under an artist is written reversed rather than sorted
     * inverse, which would reverse the artists and the names as well. */
    if (order == DB_SORT_ALBUMS_ARTIST_YEAR_DESC && year != YEAR_UNKNOWN)
        year = YEAR_UNKNOWN - year;

    if (order != DB_SORT_ALBUMS_ARTIST_NAME)
        write_field(dst, year, YEAR_FIELD_LEN);
}

static struct tagentry* get_entries(struct browser_context *tc)
{
    return core_get_data(tc->cache.entries_handle);
}

/* Each loaded entry's album year, 0 for none, in the same allocation just past
 * the entries (browser_mem_init() sizes it). Kept apart from the name, which
 * titles the next level and keys a book's position, and from struct
 * tagentry, which must stay the size of struct entry. Valid only for the list
 * retrieve_entries() last filled it for. */
static bool album_years_valid;
/* The list loaded is of podcast episodes sorted newest first */
static bool tracks_count_down;
/* ...or a show's own, turned round by Episodes By */
static bool tracks_oldest_first;
/* ...of every show's, in one state or all, whose order numbers nothing */
static bool tracks_unnumbered;

static int16_t *album_years(struct browser_context *c)
{
    return (int16_t *)(get_entries(c) + c->cache.max_entries);
}

static void tcs_get_basename(struct tagcache_search *tcs, bool is_basename)
{
    if (is_basename)
    {
        char* basename = strrchr(tcs->result, '/');
        if (basename != NULL)
        {
            tcs->result = basename + 1;
            tcs->result_len = strlen(tcs->result) + 1;
        }
    }
}

/* Three bits per context, holding the order plus one so that 0 is free to mean
 * "nothing chosen here". The low two bits sit at ctx * 2 and the third at
 * 8 + ctx, which leaves a value saved with two bits per context reading the
 * same. Twelve bits used of the setting's range. */
#define ALBUM_SORT_SHIFT(ctx)   ((ctx) * 2)
#define ALBUM_SORT_HIGH(ctx)    (8 + (ctx))

int browser_db_album_sort_get(int ctx)
{
    int packed = global_settings.database_album_sort_ctx;
    int slot;

    if (ctx < 0 || ctx >= DB_ALBUM_CTX_COUNT)
        return -1;

    slot = ((packed >> ALBUM_SORT_SHIFT(ctx)) & 3)
         | (((packed >> ALBUM_SORT_HIGH(ctx)) & 1) << 2);
    /* A hand-edited slot past the last order reads as unset */
    if (slot == 0 || slot - 1 > DB_SORT_ALBUMS_ARTIST_YEAR_DESC)
        return -1;
    return slot - 1;
}

void browser_db_album_sort_set(int ctx, int order)
{
    int packed;

    if (ctx < 0 || ctx >= DB_ALBUM_CTX_COUNT)
        return;

    packed = global_settings.database_album_sort_ctx
           & ~(3 << ALBUM_SORT_SHIFT(ctx)) & ~(1 << ALBUM_SORT_HIGH(ctx));
    if (order >= 0)
    {
        int slot = (order + 1) & 7;

        packed |= (slot & 3) << ALBUM_SORT_SHIFT(ctx);
        packed |= (slot >> 2) << ALBUM_SORT_HIGH(ctx);
    }
    global_settings.database_album_sort_ctx = packed;
}

/* Under one artist every album has the same artist, so an artist-first order
 * is the same order without it -- except where an album's summary artist
 * differs, which splits it off into a group of its own for no visible reason.
 * Those contexts read the artist-first orders as the plain ones. */
bool browser_db_album_sort_artist_first_moot(int ctx)
{
    return ctx == DB_ALBUM_CTX_ARTIST || ctx == DB_ALBUM_CTX_ALBUMARTIST;
}

/* Which context an album list at this level belongs to, or -1 for a parent
 * with no slot of its own. */
static int album_sort_ctx(int level)
{
    if (level_is_header(level - 1))
        level--;
    if (level <= 0)
        return DB_ALBUM_CTX_ROOT;

    switch (csi->tagorder[level - 1])
    {
        case tag_artist:
        case tag_virt_canonicalartist:
            return DB_ALBUM_CTX_ARTIST;
        case tag_albumartist:
            return DB_ALBUM_CTX_ALBUMARTIST;
        case tag_composer:
            return DB_ALBUM_CTX_COMPOSER;
        default:
            return -1;
    }
}

static int csi_spoken_kind(void);

/* The order an album list at this level is drawn in. */
static int album_sort_order(int level)
{
    int ctx = album_sort_ctx(level);
    int order = browser_db_album_sort_get(ctx);

    /* Audiobooks' books have a setting of their own, and a series' come in
     * its own order where tagged, and otherwise as they were published */
    if (csi_spoken_kind() == 1)
    {
        if (level > 0 && csi->tagorder[level - 1] == tag_grouping)
            return DB_SORT_ALBUMS_SERIES;
        order = global_settings.audiobook_sort_books_by
                == BOOKS_SORT_AUTHOR_NAME ? DB_SORT_ALBUMS_ARTIST_NAME
                                          : DB_SORT_ALBUMS_NAME;
    }
    else if (order < 0)
        order = global_settings.database_sort_albums_by;
    if (browser_db_album_sort_artist_first_moot(ctx)
        && order >= DB_SORT_ALBUMS_ARTIST_NAME)
        order -= DB_SORT_ALBUMS_ARTIST_NAME;
    return order;
}

/* Whether a level browsing 'tag' lists artists. */
static bool is_artist_tag(int tag)
{
    return tag == tag_virt_canonicalartist || tag == tag_albumartist
        || tag == tag_artist;
}

/* How many tracks the [Featured In] row would show at browse level 'level':
 * the ones crediting this artist as a guest on somebody else's record. 0 when
 * the row does not belong here at all.
 *
 * Three things have to hold. The level lists albums; the level above it is an
 * artist level, which is what keeps the row off the root Album list while
 * letting it appear on the album lists reached through Genre and Year; and the
 * artist has guest appearances that are not their own.
 *
 * current_title[level] is that artist -- it is what browser_db_get_title()
 * draws at the top of the screen. It is a *display* name, so a
 * tagnavi_user.config that formats its artist level will not match the tag and
 * the row simply will not appear. The alternative is carrying the seek down a
 * level, which is not worth it. */
static int featured_row_count(int level)
{
    int above = level - 1;

    if (!csi || level < 1 || level >= csi->tagorder_count)
        return 0;
    if (csi->tagorder[level] != tag_album)
        return 0;
    /* The albums a header level shows are the artist's own list */
    if (level_is_header(above) && csi->result_seek[above] == SEEK_NO_FILTER)
        above--;
    if (above < 0 || !is_artist_tag(csi->tagorder[above]))
        return 0;

    return db_featured_guest_tracks(current_title[above + 1], NULL, 0);
}

/* Whether the browse being set up asks about spoken word itself.
 *
 * The whole instruction is searched, not the current level, because a clause
 * written at the album level still governs the tracks below it (see
 * retrieve_entries(), which adds every level's clauses up to the current one).
 * So an audiobook browse answers true at each of its levels.
 *
 * Naming the tag is the whole of what marks a row as being about books, and
 * it is deliberately not a list of menus: anything keyed on which menu a row
 * sits in would be tied to one tagnavi.config, and a tagnavi_user.config
 * would silently lose both the art and the exclusion. */
static bool csi_mentions_spoken(void)
{
    int i, j;

    if (!csi)
        return false;

    for (i = 0; i < MAX_TAGS; i++)
        for (j = 0; j < csi->clause_count[i]; j++)
            if (csi->clause[i][j]->tag == tag_virt_spoken)
                return true;

    return false;
}

/* Which spoken word a spoken browse is about, from its `spoken == "n"`
 * clause: 1 books, 2 podcasts, 0 either (`spoken > "0"`, or none). */
static int search_spoken_kind(const struct search_instruction *si)
{
    int i, j;

    for (i = 0; i < MAX_TAGS; i++)
        for (j = 0; j < si->clause_count[i]; j++)
            if (si->clause[i][j]->tag == tag_virt_spoken
                && si->clause[i][j]->type == clause_is
                && si->clause[i][j]->numeric_data > 0)
                return si->clause[i][j]->numeric_data;
    return 0;
}

static int csi_spoken_kind(void)
{
    return csi ? search_spoken_kind(csi) : 0;
}

/* The clause that keeps spoken word out. One object, reused for every place
 * it has to be inserted -- tagcache stores the pointer and only reads it. */
static struct tagcache_search_clause exclude_spoken_clause = {
    .tag = tag_virt_spoken,
    .type = clause_is,
    .numeric = true,
    .source = source_constant,
    .numeric_data = 0,
    .str = NULL,
};

/* Set while a browse the user reached by *naming* what they wanted is open --
 * a result chosen in Search, which is not scoped to music. Such a browse shows
 * whatever was picked, book or not: filtering it would answer a request for
 * one album by name with an empty list. Cleared by load_root(), i.e. as soon
 * as any menu is drawn again. */
static bool browse_picked_by_name;

/* Set while goto_allsubentries() loads a level the user does not see. */
static bool loading_hidden;

/* Set while an album opened from a cover or chart is shown through the Album
 * Artist row, which makes it an album browse to under_artist_level() rather
 * than an artist one. Cleared by load_root(). */
static bool album_via_artist_row;

/* Whether a search on 'tag' can afford to be told by clause.
 *
 * Adding any clause moves tagcache off the tag file and onto the master
 * index (see build_lookup_list() there), so a search on a unique-valued tag
 * comes back in database order rather than alphabetically. A root list has no
 * clauses and no %format of its own and so is not sorted afterwards, which
 * leaves the tag file's own order the whole of what puts it in order. Track
 * and numeric lists are sorted either way and can carry the clause; the
 * unique tags are answered from db_spoken's tables instead, and the one with
 * no table -- composer -- keeps its books.
 *
 * Asked with the tag the browse names as well as the one it searches on, so
 * tag_virt_basename belongs here beside the tag_filename it becomes below. */
static bool exclude_by_clause_ok(int tag)
{
    return tag == tag_title || tag == tag_filename
        || tag == tag_virt_basename || TAGCACHE_IS_NUMERIC(tag);
}

/* Whether every level of this browse can have spoken word kept out of it.
 *
 * Composer can have it neither way: a clause would cost its list its order,
 * and db_spoken keeps no table for it. Filtering the levels below it anyway
 * is worse than filtering none of it -- the browse would offer a narrator and
 * then show nothing underneath -- so a browse that passes through such a
 * level is left alone entirely, and its books stay listed. */
static bool exclude_spoken_possible(void)
{
    int i;

    for (i = 0; i < csi->tagorder_count; i++)
    {
        int tag = csi->tagorder[i];

        if (!db_spoken_group_tag(tag) && !exclude_by_clause_ok(tag))
            return false;
    }

    return true;
}

/* Whether this browse should have spoken word kept out of it. */
static bool exclude_spoken_wanted(void)
{
    return db_spoken_apart()
        && csi
        && !browse_picked_by_name
        && !csi_mentions_spoken()
        && exclude_spoken_possible();
}

/* ------------------------------------------------------------------ *
 * the Resume row                                                     *
 * ------------------------------------------------------------------ */

/* A book's track list opens with a row that picks it up where it was left,
 * and that row is the whole of how a book played from the shelf is resumed:
 * its playlist is built out of the database, so there is no directory and no
 * playlist file for a position to be keyed to. Choosing a chapter by hand
 * still plays it from its start, which is the only way left to hear one
 * again.
 *
 * The position is held from the load that drew the row to the press that
 * plays it, and across the later pages of the same level -- the file is read
 * on the first page, which is the only one the row can appear on.
 */
static struct book_resume resume_pos;
static bool resume_row;             /* the level being shown has the row */
static bool resume_armed;           /* the next playlist starts at it */


/* The album artist chosen above 'level', or -1 */
static long level_artist(int level)
{
    for (int i = 0; i < level; i++)
        if (csi->tagorder[i] == tag_albumartist)
            return csi->result_seek[i];
    return -1;
}

/* The id of the book a track list is under -- its album, by the album artist
 * chosen above it or else the one whose book it is -- or NULL where this is
 * not one. */
static const char *level_book(struct browser_context *c, int level, int tag)
{
    static char id[BOOK_ID_MAX];

    if (c->currtable != TABLE_NAVIBROWSE || tag != tag_title)
        return NULL;
    if (!csi || level < 1 || level >= csi->tagorder_count)
        return NULL;
    if (csi->tagorder[level - 1] != tag_album || !csi_mentions_spoken()
        || csi_spoken_kind() == 2)
        return NULL;

    return book_resume_id_of(csi->result_seek[level - 1],
                             level_artist(level - 1), id, sizeof(id))
           ? id : NULL;
}

/* Whether this level opens with a Resume row. */
/* A book whose saved chapter played to its end is resumed from the chapter
 * after it, as the shelf does, unless that was its last: then it is finished
 * and there is nothing to resume. Nor is there in a book marked by hand. */
static bool book_resume_row(struct browser_context *c, int level, int tag)
{
    const char *book = level_book(c, level, tag);

    if (book == NULL || !book_resume_find(book, &resume_pos))
        return false;

    switch (resume_pos.left)
    {
        case BOOK_LEFT_PARTWAY:
            return resume_pos.track != 0;
        case BOOK_LEFT_ENDED:
            return !book_shelf_is_last_track(book, resume_pos.track);
        default:
            return false;
    }
}

/* The album-table row of the album at 'seek' on 'level', or -1: placed by the
 * album artist above it, or by its name where no other album shares it. */
static int table_album_row(int level, long seek)
{
    struct tagcache_album al;
    int i, n;

    for (i = 0; i < level; i++)
        if (csi->tagorder[i] == tag_albumartist)
            return tagcache_album_find(seek, csi->result_seek[i]);
    n = tagcache_album_find_name(seek);
    if (tagcache_album_get(n + 1, &al) && al.album_seek == seek)
        return -1;
    return n;
}

/* Whether row 'seek' of a 'tag' list at 'level' is a book, or a podcast.
 * An album under an album artist is answered by its own table row, so a book
 * and a music album of one name are told apart there; anything else by
 * db_spoken. */
static bool row_is_book(int tag, long seek, int level)
{
    struct tagcache_album al;
    int i;

    for (i = 0; tag == tag_album && i < level; i++)
        if (csi->tagorder[i] == tag_albumartist
            && tagcache_album_get(tagcache_album_find(seek,
                                                      csi->result_seek[i]),
                                  &al))
            return db_spoken_album_is_kind(&al, csi_spoken_kind());
    return db_spoken_group_is_book(tag, seek);
}

/* Whether row 'seek' holds a book. An album placed by its album artist is
 * one or is not; an album name holds one if any album of that name is one,
 * and its spoken-word clause then lists only that book's tracks under it. */
static bool row_has_book(int tag, long seek, int level)
{
    int i;

    if (tag == tag_albumartist)
        return db_spoken_artist_has_book(seek, csi_spoken_kind());
    for (i = 0; tag == tag_album && i < level; i++)
        if (csi->tagorder[i] == tag_albumartist)
            return row_is_book(tag, seek, level);
    if (tag == tag_album)
        return db_spoken_album_has_book(seek, csi_spoken_kind());
    return row_is_book(tag, seek, level);
}

/* Which rows a list keeps: a music browse drops the books, and a spoken-word
 * one keeps only the rows holding one -- its clause alone would keep any
 * album with one spoken track. Its <All tracks> keeps the tracks of albums
 * that are books, by the test the album list applies. */
enum spoken_keep { KEEP_ALL, KEEP_MUSIC, KEEP_BOOKS, KEEP_BOOK_TRACKS };

static bool row_kept(enum spoken_keep keep, int tag, long seek, int level,
                     int idx_id)
{
    struct tagcache_album al;

    if (keep == KEEP_MUSIC)
        return !row_is_book(tag, seek, level);
    if (keep == KEEP_BOOKS)
        return row_has_book(tag, seek, level);
    if (keep == KEEP_BOOK_TRACKS)
        return tagcache_album_get(tagcache_album_of(idx_id), &al)
               && db_spoken_album_is_kind(&al, csi_spoken_kind());
    return true;
}

/* The database entries in the playing track's folder, answering a
 * `filename ^ "#directory#"` clause ANDed with the rest ("Same as currently
 * played track > Directory") from the dircache and the path index, where the
 * clause reads every entry's filename from disk. Subfolders are not listed.
 * -1 leaves the clause to answer: no RAM copy, no dircache, any "|", any
 * other use of "#directory#", or more tracks than dir_ids holds. */
static int dir_ids[512];

static int dir_ids_fill(int level)
{
    const char *folder = NULL;
    static char path[MAX_PATH];   /* off retrieve_entries()' large frame */
    DIR *dir;
    struct dirent *ent;
    int i, j, count = 0;

    for (i = 0; i <= level; i++)
        for (j = 0; j < csi->clause_count[i]; j++)
        {
            struct tagcache_search_clause *cl = csi->clause[i][j];

            if (cl->type == clause_logical_or)
                return -1;
            if (cl->source != source_current_path)
                continue;
            if (cl->tag != tag_filename
                || (cl->type & ~CLAUSE_SORT_NAME) != clause_begins_with)
                return -1;
            folder = cl->str;
        }

    if (!folder || !folder[0] || !tagcache_is_in_ram() || !dircache_is_ready())
        return -1;

    dir = opendir(folder);
    if (!dir)
        return -1;

    while ((ent = readdir(dir)))
    {
        int idx_id;

        if (dir_get_info(dir, ent).attribute & ATTR_DIRECTORY)
            continue;

        snprintf(path, sizeof(path), "%s/%s", folder, ent->d_name);
        idx_id = tagcache_find_path(path);
        if (idx_id < 0)
            continue;

        if (count == (int)ARRAYLEN(dir_ids))
        {
            count = -1;
            break;
        }
        dir_ids[count++] = idx_id;
    }

    closedir(dir);
    return count;
}

/* Filter on the row chosen at each level above 'level'. */
static void add_level_filters(struct tagcache_search *tcs, int level)
{
    for (int i = 0; i < level; i++)
    {
        if (csi->result_seek[i] == SEEK_NO_FILTER)
            continue;

        if (TAGCACHE_IS_NUMERIC(csi->tagorder[i]))
        {
            static struct tagcache_search_clause cc;

            memset(&cc, 0, sizeof(struct tagcache_search_clause));
            cc.tag = csi->tagorder[i];
            cc.type = clause_is;
            cc.numeric = true;
            cc.numeric_data = csi->result_seek[i];
            tagcache_search_add_clause(tcs, &cc);
        }
        else
        {
            tagcache_search_add_filter(tcs, csi->tagorder[i],
                                       csi->result_seek[i]);
        }
    }
}

/* Keeps a %header_untagged level's list to the rows no header row holds. Its
 * tag is set per search; tagcache stores the pointer and only reads it. */
static struct tagcache_search_clause header_untagged_clause = {
    .type = clause_is,
    .source = source_constant,
    .str = UNTAGGED,
};

/* The rows a header level puts at the head of the list: its values under
 * the rows chosen above, sorted. [Untagged] is left out, as everything it
 * holds is in the list below. Names are kept here because a special row's
 * name must outlive the entries. */
#define HEADER_ROWS_MAX 32
static struct header_value {
    long seek;
    char name[MENUENTRY_MAX_NAME];
} header_values[HEADER_ROWS_MAX];
static int header_count;

static int header_row_compare(const void *p1, const void *p2)
{
    const char *a = ((const struct header_value *)p1)->name;
    const char *b = ((const struct header_value *)p2)->name;

    return global_settings.interpret_numbers ? collate_natcmp(a, b)
                                             : collate_cmp(a, b);
}

static int header_rows_fill(int level, char *buf, long bufsz)
{
    struct tagcache_search tcs;
    int n = 0;

    if (!tagcache_search(&tcs, csi->tagorder[level]))
        return 0;
    tagcache_search_set_uniqbuf(&tcs, uniqbuf, UNIQBUF_SIZE);
    add_level_filters(&tcs, level);

    core_pin(browser_db_handle);
    for (int i = 0; i <= level; i++)
        for (int j = 0; j < csi->clause_count[i]; j++)
            tagcache_search_add_clause(&tcs, csi->clause[i][j]);

    while (n < HEADER_ROWS_MAX && tagcache_get_next(&tcs, buf, bufsz))
    {
        if (strcmp(tcs.result, UNTAGGED) == 0)
            continue;
        header_values[n].seek = tcs.result_seek;
        strmemccpy(header_values[n].name, tcs.result, MENUENTRY_MAX_NAME);
        n++;
    }
    tagcache_search_finish(&tcs);
    core_unpin(browser_db_handle);

    qsort(header_values, n, sizeof(header_values[0]), header_row_compare);
    return n;
}

/* Special row *sidx at the head of the list, written at dptr only when the
 * page starting at 'offset' holds it. Returns where the next row goes. */
/* ------------------------------------------------------------------ *
 * the Podcasts menu's episode states                                 *
 * ------------------------------------------------------------------ */

/* Each state's row in the Podcasts menu is hidden while it has no episode,
 * and opens the By Show row's <All tracks> list with the state as its seek,
 * which that list turns into clauses (podcast_episodes_enter()). */
/* The tagnavi.config %format each state is listed by */
static const char *const episode_formats[] = {
    [EPISODES_IN_PROGRESS] = "fmt_episode_heard",
    [EPISODES_NOT_STARTED] = "fmt_episode_new",
    [EPISODES_FINISHED]    = "fmt_episode_heard",
    [EPISODES_ALL]         = "fmt_episode_new",
};

static struct tagcache_search_clause episode_elapsed_clause = {
    .tag = tag_lastelapsed, .numeric = true, .source = source_constant,
};
static struct tagcache_search_clause episode_plays_clause = {
    .tag = tag_playcount, .numeric = true, .source = source_constant,
};

/* Episodes in each state, counted once per load of a menu that asks; 0 for
 * a state with none */
static int episode_counts[EPISODES_ALL + 1];
static bool episode_counts_valid;
/* The list being loaded is a podcast's shows */
static bool podcast_shows;

static bool is_podcast_shows(struct browser_context *c, int tag, int level)
{
    return c->currtable == TABLE_NAVIBROWSE && level == 0
           && tag == tag_album && csi_spoken_kind() == 2;
}

static int episode_state(int idx_id)
{
    long elapsed, plays;

    if (!tagcache_entry_numeric(idx_id, tag_lastelapsed, &elapsed)
        || !tagcache_entry_numeric(idx_id, tag_playcount, &plays))
        return 0;
    if (elapsed > 0)
        return EPISODES_IN_PROGRESS;
    return plays > 0 ? EPISODES_FINISHED : EPISODES_NOT_STARTED;
}

/* From the album table, so only with the database in RAM; without it every
 * row shows */
static void episode_counts_fill(void)
{
    struct tagcache_album al;
    int n, i;

    memset(episode_counts, 0, sizeof(episode_counts));
    if (tagcache_album_count() == 0)
    {
        for (i = 0; i <= EPISODES_ALL; i++)
            episode_counts[i] = 1;
        return;
    }
    for (n = 0; tagcache_album_get(n, &al); n++)
    {
        if (db_spoken_album_kind(&al) != 2)
            continue;
        for (i = al.first; i <= al.last; i++)
            if (tagcache_album_of(i) == n)
            {
                episode_counts[episode_state(i)]++;
                episode_counts[EPISODES_ALL]++;
            }
    }
}

static bool episodes_available(int state)
{
    if (!episode_counts_valid)
    {
        episode_counts_fill();
        episode_counts_valid = true;
    }
    return episode_counts[state] > 0;
}

/* A show's list opens with Play Unplayed while any of its episodes is not
 * finished */
static bool show_unplayed;

static bool show_has_unplayed(int level)
{
    struct tagcache_album al;
    int n, i;

    if (level < 1 || csi->tagorder[level - 1] != tag_album)
        return false;
    n = table_album_row(level - 1, csi->result_seek[level - 1]);
    if (!tagcache_album_get(n, &al))
        return false;
    for (i = al.first; i <= al.last; i++)
        if (tagcache_album_of(i) == n && episode_state(i) != EPISODES_FINISHED)
            return true;
    return false;
}

/* Over every episode of the show named at album seek 'seek': how many are
 * in 'state', and the newest file's time (tag_mtime) */
static int show_episodes(long seek, int state, unsigned long *newest)
{
    struct tagcache_album al;
    int n = tagcache_album_find_name(seek);
    int fresh = 0, i;
    long mtime;

    *newest = 0;
    for (; n >= 0 && tagcache_album_get(n, &al) && al.album_seek == seek; n++)
    {
        if (db_spoken_album_kind(&al) != 2)
            continue;
        for (i = al.first; i <= al.last; i++)
        {
            if (tagcache_album_of(i) != n)
                continue;
            if (episode_state(i) == state)
                fresh++;
            if (tagcache_entry_numeric(i, tag_mtime, &mtime)
                && (unsigned long)mtime > *newest)
                *newest = mtime;
        }
    }
    return fresh;
}

/* Shows By Newest Episode: the shows the newest file first, after the sort
 * by name, which keeps shows of one date in name order */
static void sort_shows_newest(struct tagentry *rows, int count)
{
    static unsigned long keys[256];
    int i, j;

    if (count > (int)ARRAYLEN(keys))
        return;
    for (i = 0; i < count; i++)
        show_episodes(rows[i].extraseek, EPISODES_NOT_STARTED, &keys[i]);
    for (i = 1; i < count; i++)
    {
        struct tagentry row = rows[i];
        unsigned long key = keys[i];

        for (j = i; j > 0 && keys[j - 1] < key; j--)
        {
            rows[j] = rows[j - 1];
            keys[j] = keys[j - 1];
        }
        rows[j] = row;
        keys[j] = key;
    }
}

/* The clauses for the state an <All tracks> row's seek names, and the
 * format group to list them by; -1 where the seek names none */
static int add_episode_clauses(struct tagcache_search *tcs, long state)
{
    int i;

    if (state < EPISODES_IN_PROGRESS || state > EPISODES_ALL)
        return -1;
    if (state == EPISODES_IN_PROGRESS)
    {
        episode_elapsed_clause.type = clause_gt;
        tagcache_search_add_clause(tcs, &episode_elapsed_clause);
    }
    else if (state != EPISODES_ALL)
    {
        episode_elapsed_clause.type = clause_is;
        episode_plays_clause.type = state == EPISODES_FINISHED ? clause_gt
                                                               : clause_is;
        tagcache_search_add_clause(tcs, &episode_elapsed_clause);
        tagcache_search_add_clause(tcs, &episode_plays_clause);
    }
    for (i = 0; i < format_count; i++)
        if (!strcmp(formats[i]->name, episode_formats[state]))
            return formats[i]->group_id;
    return -1;
}

/* ---- Split Album Artists' rows ------------------------------------------ */

/* Under Split Album Artists a list of album artists hides each joint string
 * ("A; B") and shows its artists instead (db_names.h): a part whose name is a
 * string of its own takes that string's row, browsing by the part's handle so
 * their joint albums come too, and one with no such row gets one after the
 * list, which is then sorted. A list too long to hold whole is read a page at
 * a time and sorted on no page, so those rows stay at its end. A part is
 * listed only where one of its strings passes this list's filters. */
#define SPLIT_PRESENT 1     /* a string naming the part is in this list */
#define SPLIT_ROWED   2     /* the part has a row already */
static uint8_t split_state[DB_NAMES_PARTS_MAX];
static bool split_paged;    /* the current list is too long to hold whole */

/* One album-artist row of the crawl: false to leave it out, a joint string,
 * whose parts are present if they pass the list's clauses on the tag (a
 * letter, a search); else *seek is what the row browses by */
static bool split_row(const struct tagcache_search *search, long *seek)
{
    int parts[DB_FEATURED_MAX_GUESTS];
    int n = db_names_joint_parts(*seek, parts, ARRAYLEN(parts));
    int p;

    for (int i = 0; i < n; i++)
        if (tagcache_name_passes(search, tag_albumartist,
                                 db_names_name(parts[i])))
            split_state[parts[i]] |= SPLIT_PRESENT;
    if (n > 0)
        return false;
    *seek = db_names_browse_seek(*seek);
    if ((p = db_names_index(*seek)) >= 0)
        split_state[p] |= SPLIT_ROWED;
    return true;
}

/* The rows of the parts present with none of their own, counted into
 * *total and, while the page at 'offset' has room, written at dptr.
 * Returns where the next row goes. */
static struct tagentry *add_split_rows(struct browser_context *c,
                                       struct tagentry *dptr, int offset,
                                       int *total, int *namebufused,
                                       int prefix, bool by_plays)
{
    for (int p = 0; p < db_names_count(); p++)
    {
        const char *name = db_names_name(p);
        long seek = db_names_handle(p);
        int need = prefix + strlen(name) + 1;

        if (split_state[p] != SPLIT_PRESENT || (*total)++ < offset)
            continue;
        if (c->dirfull || current_entry_count >= c->cache.max_entries
            || *namebufused + need > c->cache.name_buffer_size)
        {
            c->dirfull = true;
            continue;
        }
        dptr->name = core_get_data(c->cache.name_buffer_handle)
                     + *namebufused;
        *namebufused += need;
        if (by_plays)
            write_field(dptr->name,
                        PLAYS_MAX - artist_plays(tag_albumartist, seek),
                        PLAYS_FIELD_LEN);
        else
            memset(dptr->name, ' ', prefix);
        strcpy(dptr->name + prefix, name);
        dptr->album_name = NULL;
        dptr->newtable = TABLE_NAVIBROWSE;
        dptr->extraseek = seek;
        dptr->customaction = ONPLAY_NO_CUSTOMACTION;
        dptr->idx_id = -1;
        dptr++;
        current_entry_count++;
    }
    return dptr;
}

static struct tagentry *add_head_row(struct browser_context *c,
                                     struct tagentry *dptr, int offset,
                                     int *sidx, int newtable,
                                     unsigned char *name,
                                     int extraseek)
{
    bool on_page = offset <= *sidx;

    (*sidx)++;
    if (!on_page)
        return dptr;

    dptr->newtable = newtable;
    dptr->name = name;
    dptr->extraseek = extraseek;
    dptr->customaction = ONPLAY_NO_CUSTOMACTION;
    dptr->idx_id = 0;
    current_entry_count++;
    c->special_entry_count++;
    return dptr + 1;
}

static int retrieve_entries(struct browser_context *c, int offset, bool init)
{
    logf( "%s", __func__);
    char tcs_buf[TAGCACHE_BUFSZ];
    const long tcs_bufsz = sizeof(tcs_buf);
    struct tagcache_search tcs;
    struct display_format *fmt;
    int i;
    int namebufused = 0;
    int total_count = 0;
    c->special_entry_count = 0;
    int level = c->currextra;
    int tag;
    bool sort = false;
    bool articles_only = false; /* sorted only to move The/A/An */
    bool sort_inverse;
    bool is_basename = false;
    int sort_limit;
    int strip;
    struct db_summary_order *order_tab = NULL;
    int order_count = 0;
    int order_prefix = 0;  /* characters this level prepends for the sort */
    bool header = false;

    long episodes = 0;  /* the episode state an <All tracks> row named */

    if (c->currtable == TABLE_ALLSUBENTRIES || c->currtable == TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS)
    {
        tag = tag_title;
        level--;
        if (csi_spoken_kind() == 2)
            episodes = csi->result_seek[level];
    }
    else
    {
        header = level_is_header(level);
        if (header)
        {
            csi->result_seek[level] = SEEK_NO_FILTER;
            level++;
        }
        tag = csi->tagorder[level];
    }

    if (tag == menu_reload)
        return RELOAD_BROWSER_DB;

    if (tag == tag_virt_basename) /* basename shortcut */
    {
        is_basename = true;
        tag = tag_filename;
    }

    /* Before the search and the cache lock, because it reads a file of its
     * own. Only the first page can carry the row, and the pages after it
     * keep the answer this one wrote. */
    if (offset == 0)
    {
        header_count = header ? header_rows_fill(level - 1, tcs_buf, tcs_bufsz)
                              : 0;
        resume_row = book_resume_row(c, level, tag);
        podcast_shows = is_podcast_shows(c, tag, level);
        show_unplayed = c->currtable == TABLE_NAVIBROWSE && tag == tag_title
                        && csi_spoken_kind() == 2 && show_has_unplayed(level);
    }

    /* Before the search: the table is built by searches of its own, which
     * cannot run inside this one. A table that would not build -- another
     * thread is building it -- leaves this browse unfiltered rather than
     * half-filtered; the next entry to the screen has it. */
    bool exclude = exclude_spoken_wanted();

    if (exclude)
        db_spoken_music_clause(&exclude_spoken_clause);
    enum spoken_keep keep = KEEP_ALL;

    if (exclude && db_spoken_group_ensure(tag))
        keep = KEEP_MUSIC;
    else if ((tag == tag_album || tag == tag_albumartist)
             && csi_mentions_spoken() && !browse_picked_by_name
             && tagcache_album_count() > 0)
        keep = KEEP_BOOKS;
    else if (tag == tag_title && c->currtable != TABLE_NAVIBROWSE
             && csi_mentions_spoken() && !browse_picked_by_name
             && tagcache_album_count() > 0)
        keep = KEEP_BOOK_TRACKS;

    bool trim_marks = tag == tag_genre && csi_mentions_spoken()
                      && csi_spoken_kind() != 0;

    int dir_count = dir_ids_fill(level);

    /* Before the search, which the table's own build cannot run inside */
    bool split = tag == tag_albumartist && c->currtable == TABLE_NAVIBROWSE
                 && db_names_ensure();
    bool split_counted = false;

    if (split)
        memset(split_state, 0, sizeof(split_state));

    if (!tagcache_search(&tcs, tag))
        return -1;

    /* Prevent duplicate entries in the search list. */
    tagcache_search_set_uniqbuf(&tcs, uniqbuf, UNIQBUF_SIZE);

    if (dir_count >= 0 && !tagcache_search_set_ids(&tcs, dir_ids, dir_count))
        dir_count = -1;

    if (level || is_basename|| csi->clause_count[0] || TAGCACHE_IS_NUMERIC(tag))
        sort = true;

    add_level_filters(&tcs, level);
    int episode_format = add_episode_clauses(&tcs, episodes);
    if (header && (csi->header_untagged & (1 << (level - 1))))
    {
        header_untagged_clause.tag = csi->tagorder[level - 1];
        tagcache_search_add_clause(&tcs, &header_untagged_clause);
    }

    /* An album's tracks lie between its first and last master entries, so a
     * placed album's list walks those rather than the whole index. */
    if (c->currtable == TABLE_NAVIBROWSE && tag == tag_title && level > 0
        && csi->tagorder[level - 1] == tag_album)
    {
        struct tagcache_album al;

        if (tagcache_album_get(table_album_row(level - 1,
                                           csi->result_seek[level - 1]),
                               &al))
            tagcache_search_set_range(&tcs, al.first, al.last);
    }

    /* because tagcache saves the clauses, we need to lock the buffer
     * for the entire duration of the search */
    core_pin(browser_db_handle);
    {
        /* Spoken word is kept out of every browse that does not ask for it,
         * by clause where a clause is affordable and by seek below where it
         * is not.
         *
         * Once per group, not once per search. A condition list is a flat sum
         * of products -- "|" separates groups of ANDed clauses, and a group
         * that passes ends the check (see check_clauses() in tagcache.c) -- so
         * a single clause appended at the end would only ever guard the last
         * group. The "Same as currently played track" rows have four, and
         * three of them would let audiobooks straight through.
         *
         * One clause object serves every insertion: the search stores the
         * pointer and only ever reads it. */
        bool exclude_by_clause = exclude && exclude_by_clause_ok(tag);

        if (exclude_by_clause)
            tagcache_search_add_clause(&tcs, &exclude_spoken_clause);

        for (i = 0; i <= level; i++)
        {
            int j;

            for (j = 0; j < csi->clause_count[i]; j++)
            {
                /* The id list already holds only the folder's entries. */
                if (dir_count >= 0
                    && csi->clause[i][j]->source == source_current_path)
                    continue;

                tagcache_search_add_clause(&tcs, csi->clause[i][j]);

                if (exclude_by_clause
                    && csi->clause[i][j]->type == clause_logical_or)
                    tagcache_search_add_clause(&tcs, &exclude_spoken_clause);
            }
        }
    }

    current_offset = offset;
    current_entry_count = 0;
    c->dirfull = false;

    /* If it is sorted by albums, we need to use the proper view that includes
     * the disc number etc so sorting will be correct for each albums.
     * Otherwise, tracks will be sorted by title names */
    int format_group = c->currtable == TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS
                       ? csi->format_id[level + 1] : csi->format_id[level];

    if (episode_format >= 0)
        format_group = episode_format;

    fmt = NULL;
    for (i = 0; i < format_count; i++)
    {
        if (formats[i]->group_id == format_group)
            fmt = formats[i];
    }

    tracks_count_down = fmt && fmt->sort_inverse && tag == tag_title
                        && csi_spoken_kind() == 2;
    tracks_oldest_first = tracks_count_down && episodes == 0
        && global_settings.podcast_sort_episodes_by == PODCAST_EPISODES_OLDEST;
    if (tracks_oldest_first)
        tracks_count_down = false;
    tracks_unnumbered = episodes != 0;
    if (fmt)
    {
        sort_inverse = fmt->sort_inverse && !tracks_oldest_first;
        sort_limit = fmt->limit;
        strip = fmt->strip;
        sort = true;
    }
    else
    {
        sort_inverse = false;
        sort_limit = 0;
        strip = 0;
    }

    /* A top-level list arrives in the database's own order and is otherwise
     * not sorted here, which is the order Sort Ignoring The/A/An
     * has to change. */
    if (global_settings.sort_ignore_articles && tagcache_tag_skips_articles(tag)
        && !sort)
    {
        sort = true;
        articles_only = true;
    }

    /* Album lists ordered by year or artist rather than name; see
     * write_order_prefix(). The order is per context, so Artist's albums can
     * run by year while the root Albums list runs by name. The table is refused
     * outright when the saved index predates the current database commit,
     * because its seeks would then match the wrong albums -- so a stale index
     * leaves the list in name order rather than a wrong one. */
    int album_order = tag == tag_album ? album_sort_order(level)
                                       : DB_SORT_ALBUMS_NAME;
    bool show_year = tag == tag_album
                     && global_settings.album_show_year != ALBUM_YEAR_OFF;

    album_years_valid = false;
    if (album_order != DB_SORT_ALBUMS_NAME || show_year)
    {
        size_t otab_sz;

        order_tab = app_get_buffer(&otab_sz, "album sort");
        order_count = db_summary_read_order_table(order_tab,
                                    otab_sz / sizeof(*order_tab),
                                    global_settings.sort_ignore_articles,
                                    csi_spoken_kind() != 0);
        if (order_count <= 0)
            order_tab = NULL;
        /* A %format row is written without the prefix, so a level that has
         * one keeps the format's own sort. */
        else if (album_order != DB_SORT_ALBUMS_NAME && !fmt)
        {
            order_prefix = order_prefix_len(album_order);
            strip = order_prefix;
            sort = true;
            articles_only = false;
            sort_inverse = (album_order == DB_SORT_ALBUMS_YEAR_DESC);
        }
    }

    /* Artist lists by plays, the key ahead of the name as the album orders
     * write theirs. The plays are counted down from PLAYS_MAX, so the most
     * played sorts first and a tie keeps name order. Without the RAM copy there
     * are no figures, and the list stays in name order. An audiobook author
     * list is not a Music list and keeps name order too. */
    bool artist_by_plays = !fmt && keep != KEEP_BOOKS
        && global_settings.database_sort_artists_by == DB_SORT_ARTISTS_PLAYS
        && is_artist_tag(tag)
        && tagcache_artist_count() > 0;
    if (artist_by_plays)
    {
        order_prefix = PLAYS_FIELD_LEN;
        strip = order_prefix;
        sort = true;
        articles_only = false;
        sort_inverse = false;
    }

    /* The split artists' own rows go after the list, so it is sorted, by the
     * database's own comparison when nothing else asked for one */
    if (split && !sort)
    {
        sort = true;
        articles_only = true;
    }

    /* lock buflib out due to possible yields */
    browser_lock_cache(c);
    struct tagentry *dptr = core_get_data(c->cache.entries_handle);

    /* Special entries, in display order at the head of the list. Which ones
     * apply depends on the level:
     *
     * <All tracks> flattens everything below this node, so it only means
     * something above the track level -- at a track list there is nothing
     * below, and selecting the top track already plays on through the rest.
     *
     * <Random> works at every level, including the track list: the handler in
     * browser_db_enter() picks a random NON-special row and adopts that
     * row's own newtable/extraseek, so on a track list it lands on
     * TABLE_PLAYTRACK and plays a random track from the album.
     *
     * `sidx` is the logical index of the next special entry, which is what the
     * paging `offset` is compared against -- so <Random> sits at index 1 when
     * <All tracks> precedes it and at index 0 when it does not. */
    int sidx = 0;
    int shuffle_at = -1;    /* where [Shuffle Albums] went, if on this page */

    /* -1 so insert_all_playlist() drops the row when it builds the
     * book's playlist: it retrieves a track by this seek, and a 0
     * would resolve to whichever track the database indexed first
     * and put it at the head of the book. */
    if (resume_row)
        dptr = add_head_row(c, dptr, offset, &sidx, TABLE_BOOK_RESUME,
                            ID2P(LANG_BOOK_RESUME), -1);

    /* Neither over spoken word: a book is heard whole and in order, so
     * every track of an author, or of a book shuffled, is not something to
     * offer. A hidden load still gets <All tracks>, because
     * goto_allsubentries() descends through it to act on every book, and
     * sorted by album with the title level's disc and track, so each book
     * is inserted whole and in order -- and whatever Extra Rows says, since
     * without it the descent reaches only the first album. */
    if (tag != tag_title && tag != tag_filename
        && (loading_hidden
            || (!csi->hide_special && !csi_mentions_spoken()
                && global_settings.show_all_tracks_row)))
        dptr = add_head_row(c, dptr, offset, &sidx,
                            csi_mentions_spoken()
                            ? TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS
                            : TABLE_ALLSUBENTRIES,
                            ID2P(LANG_TAGNAVI_ALL_TRACKS), 0);
    if (tag != tag_filename && !csi->hide_special && !csi_mentions_spoken()
        && global_settings.show_random_row)
        dptr = add_head_row(c, dptr, offset, &sidx, TABLE_NAVIBROWSE,
                            ID2P(LANG_TAGNAVI_RANDOM), -1);
    /* [Shuffle Albums] on a list of albums: its rows are what it shuffles,
     * and the album table it reads them through is only in RAM */
    if (tag == tag_album && !csi->hide_special && !csi_mentions_spoken()
        && global_settings.show_shuffle_albums_row
        && tagcache_album_count() > 0)
    {
        if (offset <= sidx)
            shuffle_at = current_entry_count;
        dptr = add_head_row(c, dptr, offset, &sidx, TABLE_SHUFFLE_ALBUMS,
                            ID2P(LANG_TAGNAVI_SHUFFLE_ALBUMS), -1);
    }
    /* [Featured In], on an artist's album list only -- see
     * featured_row_count(). It goes after the rows above: putting it ahead
     * of them would renumber them, and browser_db_load() scrolls a level past
     * its special rows by counting them.
     *
     * The label cannot be the artist's name. A special row's name has to
     * outlive the entry, which is why these all point at static strings
     * rather than into the entries arena.
     *
     * The tag test keeps it off <All tracks>, whose `level` was stepped back
     * to the album level above and so passes featured_row_count(). The -1 is
     * the Resume row's: insert_all_playlist() drops the row rather than
     * playing whichever track the database indexed first, which would shift
     * every selection onto the row before it. */
    if (show_unplayed)
        dptr = add_head_row(c, dptr, offset, &sidx, TABLE_PLAY_UNPLAYED,
                            ID2P(LANG_PODCAST_PLAY_UNPLAYED), -1);
    if (tag == tag_album && featured_row_count(level) > 0)
        dptr = add_head_row(c, dptr, offset, &sidx, TABLE_FEATURED_TRACKS,
                            ID2P(LANG_FEATURED_IN), -1);
    /* Last, so a header level's other special rows keep their places. */
    for (i = 0; i < header_count; i++)
        dptr = add_head_row(c, dptr, offset, &sidx, TABLE_NAVIBROWSE,
                            (unsigned char *)header_values[i].name,
                            header_values[i].seek);

    total_count += sidx;
    head_rows = sidx;

    while (tagcache_get_next(&tcs, tcs_buf, tcs_bufsz))
    {
        long row_seek = tcs.result_seek;

        /* Ahead of the offset count, or a page would be short by however
         * many rows fell inside it. */
        if (!row_kept(keep, tag, tcs.result_seek, level, tcs.idx_id)
            || (split && !split_row(&tcs, &row_seek)))
            continue;

        if (total_count++ < offset)
            continue;

        dptr->newtable = TABLE_NAVIBROWSE;
        if (tag == tag_title || tag == tag_filename)
        {
            dptr->newtable = TABLE_PLAYTRACK;
            dptr->extraseek = tcs.idx_id;
        }
        else
            dptr->extraseek = row_seek;
        dptr->customaction = ONPLAY_NO_CUSTOMACTION;
        dptr->idx_id = tcs.idx_id;

        fmt = NULL;
        /* Check the format */
        for (i = 0; i < format_count; i++)
        {
            if (formats[i]->group_id != format_group)
                continue;

            if (tagcache_check_clauses(&tcs, formats[i]->clause,
                                       formats[i]->clause_count))
            {
                fmt = formats[i];
                break;
            }
        }

        bool untagged = false;
        if (strcmp(tcs.result, UNTAGGED) == 0)
        {
            if (tag == tag_title && tcs.type == tag_title && tcs.filter_count <= 1)
            { /* Fallback to basename */
                char *lastname = dptr->name;
                dptr->name = core_get_data(c->cache.name_buffer_handle)+namebufused;
                if ((c->cache.name_buffer_size - namebufused) > 0 && 
                    tagcache_retrieve(&tcs, tcs.idx_id, tag_virt_basename, dptr->name,
                                      c->cache.name_buffer_size - namebufused))
                {
                    namebufused += strlen(dptr->name)+1;
                    dptr->album_name = core_get_data(c->cache.name_buffer_handle)+namebufused;
                    if ((c->cache.name_buffer_size - namebufused) > 0 &&
                        tagcache_retrieve(&tcs, tcs.idx_id, tag_album, dptr->album_name,
                                    c->cache.name_buffer_size - namebufused))
                        namebufused += strlen(dptr->album_name)+1;
                    else
                        dptr->album_name = NULL;
                    goto entry_skip_formatter;
                }
                dptr->name = lastname; /* restore last entry if filename failed */
                dptr->album_name = NULL;
            }

            tcs.result = str(LANG_TAGNAVI_UNTAGGED);
            untagged = true;
            /* Every other result_len counts the terminator, and the copy below
             * writes one -- without it the next name starts on this row's. */
            tcs.result_len = strlen(tcs.result) + 1;
            tcs.ramresult = true;
        }

        /* order_prefix forces the copy: the branch below that skips it points
         * dptr->name straight at shared memory, which has no room for a prefix
         * and which the strip pass would then walk past the name's start. */
        if (!tcs.ramresult || fmt || order_prefix)
        {

            dptr->name = core_get_data(c->cache.name_buffer_handle)+namebufused;

            if (fmt)
            {
                int ret = format_str(&tcs, fmt, dptr->name,
                                     c->cache.name_buffer_size - namebufused);
                bool error_on_str_format = ret < 0;
                if (!error_on_str_format)
                {
                    namebufused += strlen(dptr->name)+1; /* include NULL */
                    dptr->album_name = core_get_data(c->cache.name_buffer_handle)+namebufused;
                    if ((c->cache.name_buffer_size - namebufused) > 0 &&
                            tagcache_retrieve(&tcs, tcs.idx_id, tag_album, dptr->album_name,
                                      c->cache.name_buffer_size - namebufused))
                        namebufused += strlen(dptr->album_name)+1;
                    else
                        dptr->album_name = NULL;
                }
                else
                {
                    if (ret == -4)          /* buffer full */
                    {
                        logf("chunk mode #2: %d", current_entry_count);
                        c->dirfull = true;
                        sort = false;
                        break;
                    }

                    logf("format_str() failed");
                    tagcache_search_finish(&tcs);
                    browser_unlock_cache(c);
                    core_unpin(browser_db_handle);
                    return 0;
                }
            }
            else
            {
                tcs_get_basename(&tcs, is_basename);
                namebufused += tcs.result_len + order_prefix;
                bool buffer_full = (namebufused >= c->cache.name_buffer_size);
                if (!buffer_full)
                {
                    dptr->album_name = core_get_data(c->cache.name_buffer_handle)+namebufused;
                    if (tagcache_retrieve(&tcs, tcs.idx_id, tag_album, dptr->album_name,
                                      c->cache.name_buffer_size - namebufused))
                        namebufused += strlen(dptr->album_name)+1;
                    else
                        dptr->album_name = NULL;
                    /* [Untagged] stands for no one album, so it heads the
                     * list rather than taking whichever year and artist the
                     * index pairs with it: a prefix below any digit, or above
                     * any for the one order that sorts inverse. */
                    if (order_prefix && untagged)
                        memset(dptr->name,
                               album_order == DB_SORT_ALBUMS_YEAR_DESC
                               ? '~' : ' ', order_prefix);
                    else if (artist_by_plays)
                        write_field(dptr->name,
                                    PLAYS_MAX - artist_plays(tag, row_seek),
                                    PLAYS_FIELD_LEN);
                    else if (order_prefix)
                        write_order_prefix(dptr->name, order_tab, order_count,
                                           tcs.result_seek, album_order);
                    strcpy(dptr->name + order_prefix, tcs.result);
                }
                else
                {
                    logf("chunk mode #2a: %d", current_entry_count);
                    c->dirfull = true;
                    sort = false;
                    break ;
                }
            }
        }
        else
        {
            tcs_get_basename(&tcs, is_basename);
            dptr->name = tcs.result;
            dptr->album_name = NULL;
        }
        /* A spoken-word list of genres drops the mark every row has in
         * common: Audiobooks' "Audiobook/Fantasy" is listed as Fantasy */
        if (trim_marks && !fmt)
            dptr->name += db_spoken_mark_len(dptr->name);
entry_skip_formatter:
        dptr++;
        current_entry_count++;

        if (current_entry_count >= c->cache.max_entries)
        {
            logf("chunk mode #3: %d", current_entry_count);
            c->dirfull = true;
            sort = false;
            break ;
        }
    }

    /* The crawl read whole, so every part present is known, and counted
     * here */
    split_counted = split && !c->dirfull;
    if (split_counted)
        dptr = add_split_rows(c, dptr, offset, &total_count, &namebufused,
                              order_prefix, artist_by_plays);
    if (init)
        split_paged = split && c->dirfull;
    if (split && (c->dirfull || split_paged))
        sort = false;

    /* [Shuffle Albums] has nothing to shuffle on a list of one album. Its row
     * went in before the list was read, so it comes out now; a list too long
     * to hold whole has more than one. */
    if (shuffle_at >= 0 && !c->dirfull
        && current_entry_count - c->special_entry_count < 2)
    {
        struct tagentry *entries = get_entries(c);

        memmove(&entries[shuffle_at], &entries[shuffle_at + 1],
                (current_entry_count - shuffle_at - 1) * sizeof(*entries));
        current_entry_count--;
        c->special_entry_count--;
        head_rows--;
        total_count--;
    }

    if (sort)
    {
        /* A list sorted only to move The/A/An compares as the database
         * ordered it, a character at a time, as Cover Flow does: the setting
         * must not also move names that start with a number. */
        if (global_settings.interpret_numbers && !articles_only)
            qsort_fn = sort_inverse ? collate_natcmp_n_inv : collate_natcmp_n;
        else
            qsort_fn = sort_inverse ? collate_cmp_n_inv : collate_cmp_n;

        sort_prefix = -1;
        if (tagcache_tag_skips_articles(tag) && strip == order_prefix)
            sort_prefix = order_prefix;
        sort_prefix_inverse = sort_inverse;

        struct tagentry *entries = get_entries(c);
        qsort(&entries[c->special_entry_count],
              current_entry_count - c->special_entry_count,
              sizeof(struct tagentry),
              c->currtable == TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS ? compare_with_albums : compare
        );
        if (podcast_shows && !c->dirfull
            && global_settings.podcast_sort_shows_by == PODCAST_SHOWS_NEWEST)
            sort_shows_newest(&entries[c->special_entry_count],
                              current_entry_count - c->special_entry_count);
    }

    if (show_year && order_tab != NULL)
    {
        struct tagentry *entries = get_entries(c);
        int16_t *years = album_years(c);

        for (i = 0; i < current_entry_count; i++)
        {
            const struct db_summary_order *row = i < c->special_entry_count
                ? NULL : find_order(order_tab, order_count,
                                    entries[i].extraseek);
            int year = row != NULL ? row->year : 0;

            /* [Untagged] is no one album, so it has no year of its own. */
            if (row != NULL && name_is_untagged(entries[i].name, order_prefix))
                year = 0;
            years[i] = (year > 0 && year < YEAR_UNKNOWN) ? year : 0;
        }
        album_years_valid = true;
    }

    if (!init)
    {
        tagcache_search_finish(&tcs);
        browser_unlock_cache(c);
        core_unpin(browser_db_handle);
        return current_entry_count;
    }

    while (tagcache_get_next(&tcs, tcs_buf, tcs_bufsz))
    {
        long row_seek = tcs.result_seek;

        if (!row_kept(keep, tag, tcs.result_seek, level, tcs.idx_id)
            || (split && !split_row(&tcs, &row_seek)))
            continue;

        total_count++;
    }

    /* A list too long to hold whole: the split artists' rows are counted at
     * its end, and written when a page reaches them */
    if (split && c->dirfull && !split_counted)
        add_split_rows(c, NULL, INT_MAX, &total_count, &namebufused,
                       order_prefix, artist_by_plays);

    tagcache_search_finish(&tcs);
    browser_unlock_cache(c);
    core_unpin(browser_db_handle);

    if (!sort && (sort_inverse || sort_limit))
    {
        if (global_settings.talk_menu) {
            talk_id(LANG_SHOWDIR_BUFFER_FULL, true);
            talk_value(total_count, UNIT_INT, true);
            talk_force_enqueue_next();
        }

        /* (voiced above) */
        splashf(HZ*4, str(LANG_SHOWDIR_BUFFER_FULL), total_count);
        logf("Too small dir buffer");
        return 0;
    }

    if (sort_limit)
        total_count = MIN(total_count, sort_limit);

    if (strip)
    {
        /* Past the special rows, as the sort above is. They carry no formatted
         * name to strip, and dptr->name on one is an ID2P() virtual pointer
         * rather than a string -- measuring it reads a stray address, and
         * advancing it names a different phrase entirely. */
        dptr = &get_entries(c)[c->special_entry_count];
        for (i = c->special_entry_count; i < current_entry_count; i++, dptr++)
        {
            int len = strlen(dptr->name);

            if (len < strip)
                continue;

            dptr->name = &dptr->name[strip];
        }
    }

    return total_count;

}

/* Does this "==>" row lead anywhere?
 *
 * An "==>" naming a menu that was never defined does not fail to parse: the
 * parser allocates an empty menu and links to it (see the menu_load case in
 * parse_search()). The row then exists and opens a blank list. That is exactly
 * what a "Custom menu" row does on a player with no tagnavi_custom.config --
 * which is every player, until someone writes one.
 *
 * So a submenu row is shown only once its menu has something in it. Nothing
 * here is specific to the custom menu; any "==>" pointing at an empty or
 * missing menu is hidden, and appears by itself the moment a config gives it
 * contents. The generated %byfirstletter menus are unaffected -- those are
 * filled with 28 real rows at parse time. */
static bool row_submenu_has_items(const struct menu_entry *item)
{
    return item->link >= 0 && item->link < menu_count
        && menus[item->link] && menus[item->link]->itemcount > 0;
}

/* Set while the root is being built to find one row in it rather than to show
 * it. Rows turned off in the Music settings are still built then, so a
 * main-menu shortcut to one keeps working: that screen hides rows from the
 * Music menu and says nothing about the main menu, and the two are separate
 * choices the user made on separate screens. The unfiltered root is never
 * drawn -- the row is entered straight away, and BACK leaves the browser (see
 * enter_as_root_shortcut()). */
static bool loading_for_shortcut;

static int load_root(struct browser_context *c);
static bool menu_mentions_spoken(const struct menu_root *m);

static int load_root_for_shortcut(struct browser_context *c)
{
    int rows;

    loading_for_shortcut = true;
    rows = load_root(c);
    loading_for_shortcut = false;

    return rows;
}

/* Rows the Music menu turns on and off
 *
 * The mask is one bit per row of tagnavi.config's root menu, by position --
 * which only means anything for the row set it was chosen against. So it is
 * stored with a signature of that set, and a config that has changed at all
 * discards it rather than hiding whatever now sits at those positions.
 *
 * Positions past the bit count simply cannot be hidden. The shipped root menu
 * fits with room to spare, and a longer one fails by offering too much rather
 * than by hiding the wrong thing. */
#define ROW_HIDE_BITS 31

static uint32_t row_hide_bit(int index)
{
    return index >= 0 && index < ROW_HIDE_BITS ? (1u << index) : 0;
}

/* Does the menu draw this row at all, leaving aside whether it is turned off?
 * A submenu that leads nowhere is not drawn (see row_submenu_has_items()), and
 * neither is a built-in row that cannot presently do its job. */
static bool root_row_drawable(const struct menu_entry *item)
{
    if (item->type == menu_load)
        return row_submenu_has_items(item);

    if (item->type == menu_builtin)
    {
        const struct builtin_row *b = &builtin_rows[item->link];

        return !b->available || b->available();
    }

    return true;
}

/* Whether a row browsing the grouping tag -- By Series -- has anything to
 * list: most libraries leave that tag empty, where the other tags a row
 * opens on are filled. A row whose clauses need input is taken to have. */
static bool row_lists_anything(const struct search_instruction *si)
{
    char buf[TAGCACHE_BUFSZ];
    struct tagcache_search tcs;
    bool any;
    int j;

    if (si->tagorder_count < 1 || si->tagorder[0] != tag_grouping)
        return true;
    for (j = 0; j < si->clause_count[0]; j++)
        if (si->clause[0][j]->type != clause_logical_or
            && si->clause[0][j]->source != source_constant)
            return true;
    if (!tagcache_search(&tcs, tag_grouping))
        return true;
    /* The search keeps the clauses, which live in the movable buffer */
    core_pin(browser_db_handle);
    for (j = 0; j < si->clause_count[0]; j++)
        tagcache_search_add_clause(&tcs, si->clause[0][j]);
    any = tagcache_get_next(&tcs, buf, sizeof(buf));
    tagcache_search_finish(&tcs);
    core_unpin(browser_db_handle);
    return any;
}

/* The root menu as parsed, or NULL when there is none. */
static struct menu_root *parsed_root_menu(void)
{
    if (rootmenu < 0 || rootmenu >= menu_count)
        return NULL;
    return menus[rootmenu];
}

/* Over each row's name as the config writes it, so a change of language
 * leaves it alone. 'shown' hashes the translated name instead: the signature
 * an older config.cfg carries, still honoured. */
static int root_row_signature(bool shown)
{
    struct menu_root *root = parsed_root_menu();
    uint32_t h = FNV1A_BASIS;
    int i;

    if (root == NULL)
        return 0;

    /* Every row, not just the drawable ones: whether Search can open right now
     * depends on a setting rather than on the config, and that must not read
     * as the menu having been rewritten. */
    for (i = 0; i < root->itemcount; i++)
    {
        const char *s = shown
            ? (const char *)P2STR((unsigned char *)root->items[i]->name)
            : root->items[i]->_name;

        for (; *s; s++)
            h = fnv1a_byte(h, (unsigned char)*s);
        h = fnv1a_byte(h, (unsigned char)root->items[i]->type);
    }

    /* Positive, so it never collides with the 0 a menu-less parse returns. */
    return (int)(h & 0x7fffffff);
}

static uint32_t old_music_mask(void)
{
    int sig = global_settings.music_menu_sig;

    if (sig == 0)
        return 0;
    if (sig != root_row_signature(false) && sig != root_row_signature(true))
        return 0;
    return (uint32_t)global_settings.music_menu_hidden;
}

/* ---- Music, Audiobooks and Podcasts as layouts ---------------------------
 *
 * Their rows come from tagnavi.config (or the owner's tagnavi_user.config) and
 * the built-in lines above, so a layout (settings/menu_layout.c) is bound to
 * them each time the files are parsed. A row is keyed by its name as the file
 * writes it, untranslated: up to twelve characters as they are, a longer name
 * its first eight, '~' and three hex digits of a hash of the whole, and a name
 * used twice in one menu "#2" and on. Adding, moving or dropping a row in the
 * file leaves the others' places and visibility alone; a renamed row starts
 * over as a new one. Search, By Title and By Show stay. */

enum { TAGNAVI_MUSIC, TAGNAVI_AUDIOBOOKS, TAGNAVI_PODCASTS, TAGNAVI_LAYOUTS };

_Static_assert(TAGMENU_MAX_ITEMS <= LAYOUT_MAX_ROWS,
               "every row of a tagnavi menu fits a layout");

static struct tagnavi_layout {
    struct menu_layout layout;
    struct layout_row rows[TAGMENU_MAX_ITEMS];
    char keys[TAGMENU_MAX_ITEMS][LAYOUT_KEY_MAX + 1];
    char pending[SETTINGS_MAX_LINE];
    int menu;                   /* bound to menus[menu], or -1 */
} tagnavi_layouts[TAGNAVI_LAYOUTS];

#define TAGNAVI_LAYOUT(k, var)                                              \
    [k] = { .layout = { .may_move = true, .state = &global_settings.var,    \
                        .pending = tagnavi_layouts[k].pending,              \
                        .pending_size = SETTINGS_MAX_LINE },                \
            .menu = -1 }

static struct tagnavi_layout tagnavi_layouts[TAGNAVI_LAYOUTS] = {
    TAGNAVI_LAYOUT(TAGNAVI_MUSIC, music_layout),
    TAGNAVI_LAYOUT(TAGNAVI_AUDIOBOOKS, audiobooks_layout),
    TAGNAVI_LAYOUT(TAGNAVI_PODCASTS, podcasts_layout),
};
#undef TAGNAVI_LAYOUT

LAYOUT_CFG_HANDLERS(music_layout, tagnavi_layouts[TAGNAVI_MUSIC].layout)
LAYOUT_CFG_HANDLERS(audiobooks_layout,
                    tagnavi_layouts[TAGNAVI_AUDIOBOOKS].layout)
LAYOUT_CFG_HANDLERS(podcasts_layout, tagnavi_layouts[TAGNAVI_PODCASTS].layout)

static const char *const keep_rows[] = { "Search", "By Title", "By Show" };

static void row_key(const char *name, char *key)
{
    if (strlen(name) <= LAYOUT_KEY_MAX)
        strcpy(key, name);
    else
    {
        uint32_t h = FNV1A_BASIS;
        int cut = 8;

        for (const char *c = name; *c; c++)
            h = fnv1a_byte(h, (unsigned char)*c);
        /* Not inside a character: back to its first byte */
        while (cut > 0 && ((unsigned char)name[cut] & 0xc0) == 0x80)
            cut--;
        snprintf(key, LAYOUT_KEY_MAX + 1, "%.*s~%03x", cut, name,
                 (unsigned)(h & 0xfff));
    }
    /* Not config.cfg's separator, nor its mark for a hidden row */
    for (char *c = key; *c; c++)
        if (*c == ',')
            *c = ';';
    if (key[0] == '!')
        key[0] = '?';
}

/* Row i of menu m's key, "#2" and on for a name used before it in m */
static void menu_row_key(const struct menu_root *m, int i, char *key)
{
    const char *name = m->items[i]->_name;
    int same = 0;

    row_key(name, key);
    for (int j = 0; j < i; j++)
        if (!strcmp(m->items[j]->_name, name))
            same++;
    if (same)
    {
        char base[LAYOUT_KEY_MAX + 1];

        strcpy(base, key);
        snprintf(key, LAYOUT_KEY_MAX + 1, "%.*s#%d", LAYOUT_KEY_MAX - 3, base,
                 same + 1);
    }
}

static void bind_tagnavi_layout(int k, int menu_index)
{
    struct tagnavi_layout *t = &tagnavi_layouts[k];
    struct menu_root *m = menu_index >= 0 && menu_index < menu_count
                        ? menus[menu_index] : NULL;
    int n = m ? MIN(m->itemcount, TAGMENU_MAX_ITEMS) : 0;

    for (int i = 0; i < n; i++)
    {
        const char *name = m->items[i]->_name;

        menu_row_key(m, i, t->keys[i]);
        t->rows[i].key = t->keys[i];
        t->rows[i].lang_id = -1;
        t->rows[i].flags = 0;
        for (size_t j = 0; j < ARRAYLEN(keep_rows); j++)
            if (!strcmp(name, keep_rows[j]))
                t->rows[i].flags = LAYOUT_KEEP;
    }
    t->menu = m ? menu_index : -1;
    layout_bind(&t->layout, t->rows, n);
}

/* "music menu hidden", the rows hidden from Music in a config.cfg with no
 * layout line: a mask of positions in the root menu, meaningful while its
 * signature still matches. Read once into the layout, then cleared. */
static void migrate_music_mask(void)
{
    const struct menu_layout *l = &tagnavi_layouts[TAGNAVI_MUSIC].layout;
    uint32_t mask = old_music_mask();

    for (int i = 0; i < l->count && i < ROW_HIDE_BITS; i++)
        if (mask & row_hide_bit(i))
            layout_set_hidden(l, i, true);
    global_settings.music_menu_hidden = 0;
    global_settings.music_menu_sig = 0;
}

static void unbind_tagnavi_layouts(void)
{
    for (int k = 0; k < TAGNAVI_LAYOUTS; k++)
    {
        layout_unbind(&tagnavi_layouts[k].layout);
        tagnavi_layouts[k].menu = -1;
    }
}

static void bind_tagnavi_layouts(void)
{
    bool saved = tagnavi_layouts[TAGNAVI_MUSIC].pending[0] != '\0';

    bind_tagnavi_layout(TAGNAVI_MUSIC, rootmenu);
    bind_tagnavi_layout(TAGNAVI_AUDIOBOOKS,
                        menu_index(BROWSER_DB_MENU_AUDIOBOOKS));
    bind_tagnavi_layout(TAGNAVI_PODCASTS, menu_index(BROWSER_DB_MENU_PODCASTS));
    if (!saved)
        migrate_music_mask();
}

static struct tagnavi_layout *layout_of_menu(int menu_index)
{
    for (int k = 0; k < TAGNAVI_LAYOUTS; k++)
        if (menu_index >= 0 && tagnavi_layouts[k].menu == menu_index
            && tagnavi_layouts[k].layout.count > 0)
            return &tagnavi_layouts[k];
    return NULL;
}

/* The menu row behind each list row of the menu last loaded */
static int8_t list_row_item[TAGMENU_MAX_ITEMS];
static int list_row_menu = -1;

const struct menu_layout *browser_db_menu_layout(
                                            const struct browser_context *c)
{
    struct tagnavi_layout *t;

    if (c->currtable != TABLE_ROOT)
        return NULL;
    t = layout_of_menu(c->currextra);
    return t ? &t->layout : NULL;
}

int browser_db_layout_row_at(const struct browser_context *c, int pos)
{
    if (!browser_db_menu_layout(c) || c->currextra != list_row_menu
        || pos < 0 || pos >= current_entry_count || pos >= TAGMENU_MAX_ITEMS)
        return -1;
    return list_row_item[pos];
}

/* Edit Menus > Music, Audiobooks or Podcasts */
static struct tagnavi_layout *editing;

static const char *editing_row_name(int row)
{
    const struct menu_entry *item = menus[editing->menu]->items[row];

    /* A built-in row draws its own translated name, not the label beside its
     * id in the config, so the editor shows that one too */
    if (item->type == menu_builtin)
        return str(builtin_rows[item->link].lang_id);
    return P2STR((unsigned char *)item->name);
}

static bool editing_row_offered(int row)
{
    const struct menu_entry *item = menus[editing->menu]->items[row];

    if (!root_row_drawable(item))
        return false;
    /* The Audiobooks row lives in Music but is drawn on the main menu */
    return !(editing->menu == rootmenu && item->type == menu_load
             && menu_mentions_spoken(menus[item->link]));
}

int browser_db_layout_editor(void *param)
{
    int which = (intptr_t)param;

    static const short titles[TAGNAVI_LAYOUTS] = {
        LANG_MUSIC_BROWSER, LANG_AUDIOBOOKS, LANG_PODCASTS,
    };

    editing = &tagnavi_layouts[which];
    if (editing->layout.count == 0)
    {
        /* No database, or a tagnavi.config that parsed into nothing */
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
        return 0;
    }
    return layout_editor(&editing->layout, str(titles[which]),
                         editing_row_name, editing_row_offered);
}

static int load_root(struct browser_context *c)
{
    struct tagentry *dptr = core_get_data(c->cache.entries_handle);
    struct tagnavi_layout *lay;
    int pos, i, rows = 0;

    tc = c;
    c->currtable = TABLE_ROOT;
    root_open_row = 0;
    /* Not while loading the root only to find a row in it: the jump straight
     * into a named album runs load_root_for_shortcut() first, and clearing
     * here wiped the exemption before the browse it exists to protect --
     * which showed up as a searched-for book opening an empty list. */
    if (!loading_for_shortcut)
        browse_picked_by_name = false;
    album_via_artist_row = false;
    /* Before the rows are enumerated, because one of them asks the table
     * whether it is empty. The crawl happens once per boot; after that this
     * is a comparison against what the database looked like then. */
    db_featured_ensure();
    episode_counts_valid = false;
    /* The root menu has no <All tracks>/<Random> rows. Only retrieve_entries()
     * cleared this, so without it the count from the last browse level would
     * still be standing when a root submenu is loaded -- and anything keyed on
     * it (row positioning, the art callback) would skip that many real rows. */
    c->special_entry_count = 0;
    if (c->dirlevel == 0)
        c->currextra = rootmenu;

    /* rootmenu is -1 and there are no menus when tagnavi.config failed */
    if (c->currextra < 0 || c->currextra >= menu_count)
        return 0;
    menu = menus[c->currextra];
    if (menu == NULL)
        return 0;

    /* Every row is one of the menu's own now, so this is the whole count.
     * Still checked: it panics rather than truncating. */
    if (menu->itemcount > c->cache.max_entries)
            panicf("%s browser_cache too small", __func__);

    /* Music, Audiobooks and Podcasts in their layouts' order, less the rows
     * turned off there. Not while a shortcut is being resolved -- see
     * loading_for_shortcut: the row it looks for may be one turned off. */
    lay = loading_for_shortcut ? NULL : layout_of_menu(c->currextra);
    if (lay && lay->layout.count != menu->itemcount)
        lay = NULL;
    list_row_menu = c->currextra;

    for (pos = 0; pos < menu->itemcount; pos++)
    {
        i = lay ? layout_row_at(&lay->layout, pos) : pos;

        if (!root_row_drawable(menu->items[i]))
            continue;

        if (lay && layout_hidden(&lay->layout, i))
            continue;

        if (menu->items[i]->type == menu_next
            && !row_lists_anything(&menu->items[i]->si))
            continue;

        /* The Audiobooks row belongs to Segregate Audiobooks and is a
         * main-menu row, so it is not drawn here. It has to *live* in this
         * menu even so: only rows of the root menu can be offered as
         * main-menu shortcuts (see root_row_eligible()), which is why it is
         * hidden rather than moved. Still built while a shortcut is being
         * resolved -- that is how the main-menu row finds it. */
        if (c->currextra == rootmenu && !loading_for_shortcut
            && menu->items[i]->type == menu_load
            && menu_mentions_spoken(menus[menu->items[i]->link]))
            continue;

        dptr->name = (char*)menu->items[i]->name;

        logf( "%s loading menu %d name: %s, lang_id %ld", __func__, i,
             P2STR((unsigned char*)dptr->name),P2ID((unsigned char*)dptr->name));

        switch (menu->items[i]->type)
        {
            case menu_next:
                dptr->newtable = TABLE_NAVIBROWSE;
                dptr->extraseek = i;
                dptr->customaction = ONPLAY_NO_CUSTOMACTION;
                break;

            case menu_load:
                dptr->newtable = TABLE_ROOT;
                dptr->extraseek = menu->items[i]->link;
                dptr->customaction = ONPLAY_NO_CUSTOMACTION;
                break;

            case menu_shuffle_songs:
                dptr->newtable = TABLE_NAVIBROWSE;
                dptr->extraseek = i;
                dptr->customaction = ONPLAY_CUSTOMACTION_SHUFFLE_SONGS;
                break;

            case menu_byfirstletter:
                dptr->newtable = TABLE_NAVIBROWSE;
                dptr->extraseek = i;
                dptr->customaction = ONPLAY_CUSTOMACTION_FIRSTLETTER;
                break;

            case menu_builtin:
            {
                const struct builtin_row *b =
                    &builtin_rows[menu->items[i]->link];

                if (rows == 0 && b->table == TABLE_DB_SEARCH)
                    root_open_row = 1;
                else if (rows == 1 && root_open_row == 1
                         && ((b->table == TABLE_BOOK_SHELF
                              && b->param == BOOK_SHELF_FINISHED)
                             || (b->table == TABLE_PODCAST_EPISODES
                                 && b->param == EPISODES_FINISHED)))
                    root_open_row = 2;

                /* The config's label is documentation; this one is
                 * translated. */
                dptr->name = (char*)ID2P(b->lang_id);
                dptr->newtable = b->table;
                dptr->extraseek = b->param;
                dptr->customaction = ONPLAY_NO_CUSTOMACTION;
                break;
            }
        }

        if (rows < (int)ARRAYLEN(list_row_item))
            list_row_item[rows] = i;
        dptr++;
        rows++;
    }

    current_offset = 0;
    current_entry_count = rows;

    return rows;
}

/* Set by browser_db_enter_by_tag_on_next_load(); consumed the next time
 * browser_db_load() sees a fresh root load. -1 means none armed. */
static int pending_root_shortcut_tag = -1;
/* Its submenu counterpart; empty when none is armed. */
static char pending_root_shortcut_menu[MAX_MENU_ID_SIZE];
/* Its label counterpart, for a caller that knows which row it means rather
 * than only what that row browses. Empty when none is armed. */
static char pending_root_shortcut_label[MENUENTRY_MAX_NAME];
/* With a submenu's row, the value picked on its first level, and the title
 * that value's list takes; -1 for the row itself. */
static long pending_row_seek = -1;
static char pending_row_title[MENUENTRY_MAX_NAME];

/* Arm by the first tag the root row browses (e.g. tag_album): identity rather
 * than position, so it survives tagnavi.config reordering. */
static void browser_db_enter_by_tag_on_next_load(int tag)
{
    pending_root_shortcut_tag = tag;
    pending_root_shortcut_menu[0] = '\0';
    pending_root_shortcut_label[0] = '\0';
}

/* Arm by the row's own label.
 *
 * The tag version above cannot tell two rows apart that browse the same thing
 * first -- the shipped menu's "Album" and "Recently Added" both start on
 * tag_album, so a shortcut to either opened the first. Callers that picked a
 * specific row, rather than a specific kind of browse, arm with this instead.
 *
 * The label is only ever held in RAM, from the moment a row is chosen to the
 * moment the browser opens it, so nothing about how the choice is *stored*
 * changes -- which matters, because a settings line is capped at
 * SETTINGS_MAX_LINE and labels are far longer than the keys it holds today. */
static void browser_db_enter_by_label_on_next_load(const unsigned char *label)
{
    pending_root_shortcut_tag = -1;
    pending_root_shortcut_menu[0] = '\0';
    strmemccpy(pending_root_shortcut_label,
               (const char *)P2STR((unsigned char *)label),
               sizeof(pending_root_shortcut_label));
}

/* The submenu counterpart, armed by id ("runtime" and so on) rather than by
 * position for the same reason the tag version uses tag identity: a row that
 * moves in tagnavi.config must still be found. */
void browser_db_enter_menu_on_next_load(const char *menu_id)
{
    pending_root_shortcut_tag = -1;
    pending_root_shortcut_label[0] = '\0';
    strmemccpy(pending_root_shortcut_menu, menu_id,
               sizeof(pending_root_shortcut_menu));
}

void browser_db_enter_menu_row_on_next_load(const char *menu_id,
                                            const char *label)
{
    browser_db_enter_menu_on_next_load(menu_id);
    strmemccpy(pending_root_shortcut_label, label,
               sizeof(pending_root_shortcut_label));
    pending_row_seek = -1;
}

void browser_db_enter_menu_row_value_on_next_load(const char *menu_id,
                                                  const char *label,
                                                  long seek, const char *title)
{
    browser_db_enter_menu_row_on_next_load(menu_id, label);
    pending_row_seek = seek;
    strmemccpy(pending_row_title, title ? title : "",
               sizeof(pending_row_title));
}

/* Finding a row to select, among the rows actually on screen.
 *
 * c->selected_item is a *screen* position, and a row's position in
 * tagnavi.config is not one: load_root() skips submenus that lead nowhere and
 * inserts synthetic rows of its own (Random album, the album charts), so the
 * two diverge from the first insertion onwards. Selecting by config position
 * therefore picks a neighbour -- with Random album sitting under Album, every
 * shortcut below it opened the row above the one asked for.
 *
 * These match against what load_root() just produced rather than repeating its
 * skip and insert rules, so the two cannot drift apart when either changes.
 * load_root() leaves the raw config index in a tag row's extraseek and the
 * target menu in a submenu row's, which is what makes the identification
 * exact. Synthetic rows carry neither table and are skipped.
 *
 * Note browser_db_find_root_entry_by_tag() below is a different question and
 * still correct: it answers "which entry of menus[rootmenu]->items[]", which
 * is a config position, and its callers index that array with it. */
/* The level a main-menu shortcut landed on, or -1. BACK here leaves the
 * browser instead of popping, so the shortcut takes one press to undo rather
 * than depositing the user in the Music menu it existed to skip. */
static int shortcut_base_level = -1;

/* Note the level a shortcut just entered, and open it the way a descent would.
 *
 * Faking dirlevel = 0 was the obvious way to make BACK leave, and it is wrong
 * twice over. load_root() takes dirlevel 0 to mean the root menu and resets
 * currextra to it, so a submenu shortcut lost which submenu it had chosen and
 * showed the Music root. And exiting from a level the browser thinks is the
 * top skips browser_db_exit(), which is what used to put currtable back --
 * leaving it pointing at the shortcut's listing for the next Music entry to
 * inherit. Recording the level instead keeps dirlevel, currtable and currextra
 * agreeing with each other, which everything else here assumes. */
static void enter_as_root_shortcut(struct browser_context *c)
{
    shortcut_base_level = c->dirlevel;
    c->selected_item = 0;
}

bool browser_db_back_exits(const struct browser_context *c)
{
    return shortcut_base_level >= 0 && c->dirlevel == shortcut_base_level;
}

/* Forget any shortcut base. Entering Music by the front door is never a
 * shortcut, so the level one recorded belongs to a session that has ended.
 *
 * The base level is otherwise cleared only by browser_db_load()'s fresh-root
 * block, which a session resuming at a level of its own never reaches -- so a
 * stale base outlives its jump and makes BACK leave the browser at whatever
 * depth it names, with no way to climb to the Music menu above it. */
void browser_db_clear_shortcut_base(void)
{
    shortcut_base_level = -1;
}

static int loaded_row_for_menu_id(struct browser_context *c, int rows,
                                  const char *menu_id)
{
    int i;

    for (i = 0; i < rows; i++)
    {
        struct tagentry *e = browser_db_get_entry(c, i);
        int link = e->extraseek;

        if (e->newtable != TABLE_ROOT)
            continue;
        if (link >= 0 && link < menu_count && menus[link]
            && !strcasecmp(menus[link]->id, menu_id))
            return i;
    }
    return -1;
}

static int loaded_row_for_tag(struct browser_context *c, int rows, int tag)
{
    struct menu_root *root = parsed_root_menu();
    int i;

    if (!root)
        return -1;

    for (i = 0; i < rows; i++)
    {
        struct tagentry *e = browser_db_get_entry(c, i);
        int raw = e->extraseek;

        if (e->newtable != TABLE_NAVIBROWSE)
            continue;
        if (raw < 0 || raw >= root->itemcount)
            continue;
        /* Shuffle and by-first-letter rows share TABLE_NAVIBROWSE. */
        if (root->items[raw]->type == menu_next
            && root->items[raw]->si.tagorder_count > 0
            && root->items[raw]->si.tagorder[0] == tag)
            return i;
    }
    return -1;
}

/* The same by the row's label rather than by what it browses.
 *
 * A first tag does not identify a row: the shipped menu has two that start on
 * tag_album ("Album" and "Recently Added"), so matching on it lands both of
 * them on whichever comes first. The label is what tagnavi.config names the
 * row and what the user picked off the main menu, so it is the identity that
 * matches what they asked for. */
static int loaded_row_for_label(struct browser_context *c, int rows,
                                const char *label)
{
    int i;

    if (!label || !*label)
        return -1;

    for (i = 0; i < rows; i++)
    {
        struct tagentry *e = browser_db_get_entry(c, i);

        if (strcmp((const char *)P2STR((unsigned char *)e->name), label) == 0)
            return i;
    }
    return -1;
}

/* Set by browser_db_enter_album_tracks_on_next_load(); consumed on the next
 * fresh root load. -1 means none armed. */
static long pending_album_seek = -1;
static long pending_album_artist_seek = -1;
static char pending_album_title[MENUENTRY_MAX_NAME];
static bool pending_album_select_playing = false;

/* Arms a direct jump straight from the root into a specific album's own
 * track list -- skipping the intermediate "Album" grouping listing (all
 * albums) entirely, unlike a normal Album-browse session. Used by Album
 * covers (screens/covers/album_covers.c): it already knows exactly which album
 * by tagcache seek (carousel_idx.album_index[].seek), the same identifier
 * tagcache_search_add_filter() takes elsewhere in this file, so there's no
 * need to search for the album by name/position at all -- that was the
 * root cause of an earlier, much more fragile version of this landing on
 * the wrong row (or none): it tried to replicate retrieve_entries()' qsort
 * + special-entry-count row numbering with a separate, unsorted search.
 * Filtering directly by seek sidesteps that whole class of bug.
 *
 * This also means dirlevel only ever advances by one from the root (see
 * enter_album_tracks_directly()), not two -- so a single BACK press exits
 * the browse entirely, matching Album covers' own requirement that this
 * "specific entry point" not need to show or remember the intermediate
 * Album listing at all. */
void browser_db_enter_album_tracks_on_next_load(long album_seek,
                                             const char *album_title)
{
    pending_album_select_playing = false;
    pending_album_seek = album_seek;
    pending_album_artist_seek = -1;
    browse_picked_by_name = true;
    strlcpy(pending_album_title, album_title ? album_title : "",
            sizeof(pending_album_title));
    browser_db_enter_by_tag_on_next_load(tag_album);
}

/* The album tables hold one album per album artist, so a cover or chart row
 * is one artist's album, and its track list filters on both. */
void browser_db_enter_artist_album_tracks_on_next_load(long album_seek,
                                                   long albumartist_seek,
                                                   const char *album_title)
{
    browser_db_enter_album_tracks_on_next_load(album_seek, album_title);
    pending_album_artist_seek = albumartist_seek;
}

void browser_db_select_playing_on_next_album_load(void)
{
    pending_album_select_playing = true;
}

/* Set by browser_db_walk_to_album_on_next_load(); consumed on the next fresh
 * root load. A walk_root_tag of -1 means none armed. */
static int walk_root_tag = -1;
static int walk_track = -1;
static long walk_album_seek = -1;
static long walk_artist_seek = -1;
static char walk_album_title[MENUENTRY_MAX_NAME];

void browser_db_walk_to_album_on_next_load(int root_tag, int track_idx,
                                           long album_seek, long artist_seek,
                                           const char *album_title)
{
    walk_root_tag = root_tag;
    walk_track = track_idx;
    walk_album_seek = album_seek;
    walk_artist_seek = artist_seek;
    strlcpy(walk_album_title, album_title ? album_title : "",
            sizeof(walk_album_title));
}

bool browser_db_walk_pending(void)
{
    return walk_root_tag != -1;
}

void browser_db_cancel_walk(void)
{
    walk_root_tag = -1;
}

/* Set where the walk opened the album on its own instead */
static bool walk_fell_back;

bool browser_db_take_walk_fallback(void)
{
    bool fell_back = walk_fell_back;

    walk_fell_back = false;
    return fell_back;
}

/* Set by browser_db_enter_artist_albums_on_next_load(); consumed on the next
 * fresh root load. -1 means none armed; a split artist's handle is negative
 * too. */
static long pending_artist_seek = -1;
static char pending_artist_title[MENUENTRY_MAX_NAME];

/* Arms a direct jump from the root into a specific album-artist's own album
 * list -- the visual counterpart, for Artist portraits, of
 * browser_db_enter_album_tracks_on_next_load(). Same seek-based approach: the
 * carousel already knows the album-artist by tagcache seek, so no name/position
 * matching is needed. Lands one level deep (the album listing) with dirlevel
 * still 0, so a single BACK returns to the carousel while selecting an album
 * still descends normally into its tracks. */
void browser_db_enter_artist_albums_on_next_load(long albumartist_seek,
                                              const char *artist_title)
{
    pending_artist_seek = albumartist_seek;
    browse_picked_by_name = true;
    strlcpy(pending_artist_title, artist_title ? artist_title : "",
            sizeof(pending_artist_title));
    browser_db_enter_by_tag_on_next_load(tag_albumartist);
}

/* Finds the row in the currently-loaded root ("main") menu whose first tag
 * matches 'tag' (e.g. tag_album), independent of tagnavi.config's row order.
 * Returns the row index, or -1 if not found. Must be called after load_root()
 * has populated 'menu'. */
static int browser_db_find_root_entry_by_tag(int tag)
{
    int i;
    struct menu_root *root;
    /* Look at menus[rootmenu] (populated by parse_menu() at boot) rather than
     * the file-scope 'menu', which only holds the root while a fresh root is
     * loaded. The direct-entry callers below reach this at dirlevel 0, where the
     * two coincide -- but keying off the boot-time root can never go stale from
     * a mid-tree browse state, matching browser_db_get_main_menu_row(). */
    root = parsed_root_menu();
    if (!root)
        return -1;
    for (i = 0; i < root->itemcount; i++)
    {
        if (root->items[i]->type == menu_next &&
            root->items[i]->si.tagorder_count > 0 &&
            root->items[i]->si.tagorder[0] == tag)
            return i;
    }
    return -1;
}

/* Consumes pending_album_seek: points csi straight at the root's "Album"
 * row's own search_instruction (same one a normal two-level Album browse
 * uses) -- or, given an album artist, the "Album Artist" row's -- but jumps
 * directly to its title level, filtered by album_seek, without ever
 * entering/displaying the grouping levels themselves.
 *
 * Deliberately does NOT touch dirlevel/table_history/extra_history the way
 * browser_db_enter() would (leaves dirlevel at the 0 the caller entered with)
 * -- apps/tree.c's dirbrowse() only treats BACK as "exit the browse" when
 * dirlevel == 0; at any deeper level it instead pops one
 * level via browser_db_exit() and keeps browsing. Bumping dirlevel to 1 (tried
 * first) meant BACK from an album's tracks landed on the root Music menu
 * first, needing a second BACK to actually leave -- not the single-press
 * exit this entry point is supposed to give. Leaving dirlevel at 0 makes
 * this look, to tree.c, exactly like any other one-level-deep tag browse
 * (e.g. root_menu.c's GO_TO_DBBROWSER), so BACK exits immediately, which
 * root_menu.c then redirects straight back to Album covers.
 *
 * Returns false if the root has no tag_album row or it isn't a plain
 * "album -> title" chain (e.g. tagnavi_user.config was customized away
 * from the shipped shape) -- caller falls back to just loading the root. */
static bool enter_album_tracks_directly(struct browser_context *c, long album_seek,
                                        long artist_seek, const char *album_title)
{
    int idx;
    struct search_instruction *si;

    /* With an album artist, its own row's albumartist -> album -> title
     * chain, two levels down; without one, or without that row, the album
     * row's one level down. */
    if (artist_seek >= 0
        && (idx = browser_db_find_root_entry_by_tag(tag_albumartist)) >= 0)
    {
        si = &menus[rootmenu]->items[idx]->si;
        if (si->tagorder_count >= 3 && si->tagorder[1] == tag_album
            && si->tagorder[2] == tag_title)
        {
            csi = si;
            csi->result_seek[0] = artist_seek;
            csi->result_seek[1] = album_seek;
            c->currtable = TABLE_NAVIBROWSE;
            c->currextra = 2;
            c->selected_item = 0;
            strmemccpy(current_title[c->currextra], album_title,
                       sizeof(current_title[0]));
            album_via_artist_row = true;
            return true;
        }
    }

    idx = browser_db_find_root_entry_by_tag(tag_album);
    if (idx < 0)
        return false;

    si = &menus[rootmenu]->items[idx]->si;
    if (si->tagorder_count < 2 || si->tagorder[1] != tag_title)
        return false;

    csi = si;
    csi->result_seek[0] = album_seek;
    c->currtable = TABLE_NAVIBROWSE;
    c->currextra = 1;
    c->selected_item = 0;
    strmemccpy(current_title[c->currextra], album_title,
               sizeof(current_title[0]));
    return true;
}

/* Consumes pending_artist_seek: points csi at the root's "Album Artist" row's
 * search_instruction and jumps straight to its second level, filtered by the
 * album-artist's seek, without displaying the album-artist grouping itself.
 * That level is the albums in the shipped albumartist -> album -> title, or
 * whatever a custom tagnavi puts first under the artist (grouping, say); any
 * level above the tracks will do. Leaves dirlevel at 0 (see
 * enter_album_tracks_directly for why). Returns false if the root has no
 * albumartist row of at least three levels. */
static bool enter_artist_albums_directly(struct browser_context *c,
                                         long artist_seek, const char *artist_title)
{
    int idx = browser_db_find_root_entry_by_tag(tag_albumartist);
    struct search_instruction *si;

    if (idx < 0)
        return false;

    si = &menus[rootmenu]->items[idx]->si;
    if (si->tagorder_count < 3)
        return false;

    csi = si;
    csi->result_seek[0] = artist_seek;
    c->currtable = TABLE_NAVIBROWSE;
    c->currextra = 1;
    c->selected_item = 0;
    strmemccpy(current_title[c->currextra], artist_title,
               sizeof(current_title[0]));
    return true;
}

/* root_menu.c's tagnavi-derived main-menu shortcuts (GO_TO_TAGNAVI_FIRST..LAST)
 * cover the root ("main") menu's rows, and then the rows of the custom menu
 * it opens. These look directly at menus[rootmenu] (populated by parse_menu()
 * at boot) rather than the file-scope 'menu' pointer load_root() sets, since
 * root_menu.c may query this before any browsing has actually happened. */
/* Can this row be offered as a main-menu shortcut, on this pass?
 *
 * Both kinds qualify: a "->" row that browses a tag (pass 0), and a "==>" row
 * that opens a submenu (pass 1); pass 2 takes both from the custom menu. What
 * rules a row out is having no stable identity to arm a jump with: a tag
 * browse with no tags. Everything else (shuffle songs, a built-in row) is an
 * action rather than a place, or has a main-menu entry of its own.
 *
 * A submenu that leads nowhere still takes its slot, so writing
 * tagnavi_custom.config moves no other row's number; the slot reports no row
 * (see browser_db_get_main_menu_row()) and root_menu.c hides it.
 *
 * A saved main menu names each slot by its row's key
 * (browser_db_main_menu_slot_key()), so the numbering is free to change with
 * the file. Older builds saved the slot number itself, "tagnavi6", which is
 * read once and written back as a key; the passes keep those numbers meaning
 * what they did when they were saved. So: only ever append a new kind of row
 * as a later pass. */
static bool root_row_eligible(const struct menu_entry *item, int pass)
{
    bool browse = item->type == menu_next && item->si.tagorder_count > 0;

    if (pass == 0)
        return browse;
    if (pass == 1)
        return item->type == menu_load;
    return browse || item->type == menu_load;
}

#define ROOT_ROW_PASSES 3

/* The menu a root "==>" row opens under the id tagnavi.config gives the
 * custom menu, or NULL. */
static struct menu_root *root_custom_menu(const struct menu_root *root)
{
    for (int i = 0; i < root->itemcount; i++)
    {
        const struct menu_entry *item = root->items[i];

        if (item->type == menu_load && item->link >= 0
            && item->link < menu_count && menus[item->link]
            && !strcasecmp(menus[item->link]->id, "custom"))
            return menus[item->link];
    }
    return NULL;
}

/* Slot 'index' of the enumeration, and the menu holding it; NULL past the
 * last. */
static struct menu_entry *main_menu_slot(int index, struct menu_root **in)
{
    struct menu_root *root = parsed_root_menu();
    int count = 0;

    if (!root)
        return NULL;

    for (int pass = 0; pass < ROOT_ROW_PASSES; pass++)
    {
        struct menu_root *m = pass < 2 ? root : root_custom_menu(root);

        for (int i = 0; m && i < m->itemcount; i++)
        {
            if (!root_row_eligible(m->items[i], pass))
                continue;
            if (count++ == index)
            {
                if (in)
                    *in = m;
                return m->items[i];
            }
        }
    }
    return NULL;
}

/* A root row PodBox has a main menu row of its own for: Podcasts, whose own
 * row opens the same menu. Offered as well, it would be a second Podcasts. */
static bool main_menu_row_owned(const struct menu_entry *item)
{
    return item->type == menu_load && menus[item->link]
           && !strcasecmp(menus[item->link]->id, BROWSER_DB_MENU_PODCASTS);
}

bool browser_db_main_menu_slot_key(int index, char *key, size_t size)
{
    struct menu_root *in;
    struct menu_entry *item = main_menu_slot(index, &in);
    char k[LAYOUT_KEY_MAX + 1];
    int i;

    if (!item)
        return false;
    for (i = 0; in->items[i] != item; i++)
        ;
    menu_row_key(in, i, k);
    snprintf(key, size, "%c:%s", in == parsed_root_menu() ? 't' : 'c', k);
    return true;
}

int browser_db_main_menu_slot_of_key(const char *key)
{
    char k[LAYOUT_KEY_MAX + 3];

    for (int n = 0; browser_db_main_menu_slot_key(n, k, sizeof k); n++)
        if (!strcmp(k, key))
            return n;
    return -1;
}

bool browser_db_get_main_menu_row(int index, const unsigned char **out_name)
{
    struct menu_entry *item = main_menu_slot(index, NULL);

    if (!item || main_menu_row_owned(item))
        return false;
    if (item->type == menu_load && !row_submenu_has_items(item))
        return false;

    if (out_name)
        *out_name = item->name;
    return true;
}

enum list_row_kind browser_db_get_main_menu_row_kind(int index)
{
    struct menu_root *in;
    struct menu_entry *item = main_menu_slot(index, &in);

    if (!item)
        return LIST_ROW_ACTION;
    if (item->type == menu_load && menus[item->link]->custom)
        return LIST_ROW_CUSTOM_MENU;
    if (item->type == menu_next && in->custom)
        return LIST_ROW_CUSTOM;
    return LIST_ROW_ACTION;
}

bool browser_db_enter_main_menu_row_on_next_load(int index)
{
    struct menu_root *in;
    struct menu_entry *item = main_menu_slot(index, &in);

    if (!browser_db_get_main_menu_row(index, NULL))
        return false;

    if (in != parsed_root_menu())
    {
        /* Two hops: open the custom menu, then this row of it */
        browser_db_enter_menu_on_next_load(in->id);
        strmemccpy(pending_root_shortcut_label,
                   (const char *)P2STR((unsigned char *)item->name),
                   sizeof(pending_root_shortcut_label));
    }
    else if (item->type == menu_load)
        browser_db_enter_menu_on_next_load(menus[item->link]->id);
    else
        browser_db_enter_by_label_on_next_load(item->name);
    return true;
}

/* The Search scope of menu 'm': music, or the spoken word its rows ask for */
static int menu_spoken_scope(const struct menu_root *m)
{
    int i;

    if (!menu_mentions_spoken(m))
        return DB_SEARCH_MUSIC;
    for (i = 0; i < m->itemcount; i++)
        if (search_spoken_kind(&m->items[i]->si) == 2)
            return DB_SEARCH_PODCAST;
    return DB_SEARCH_SPOKEN;
}

/* An episode state's row of the Podcasts menu: the menu's list of shows,
 * entered as its <All tracks> list with the state as the show level's seek
 * and the row's name as its title. False where the menu has no such list. */
static bool podcast_episodes_enter(struct browser_context *c, int state,
                                   const unsigned char *name)
{
    int i;

    for (i = 0; i < menu->itemcount; i++)
    {
        struct search_instruction *si = &menu->items[i]->si;

        if (menu->items[i]->type == menu_next && si->tagorder_count > 1
            && si->tagorder[0] == tag_album && search_spoken_kind(si) == 2)
        {
            csi = si;
            csi->result_seek[0] = state;
            c->currextra = 1;
            strmemccpy(current_title[1], P2STR(name),
                       sizeof(current_title[0]));
            return true;
        }
    }
    return false;
}

/* Whether any row of 'm' asks about spoken word. Used to recognise the
 * audiobooks menu without knowing what it is called: a tagnavi_user.config may
 * name it anything, and the tag is the only thing that has to be there. */
static bool menu_mentions_spoken(const struct menu_root *m)
{
    int i, j, k;

    if (!m)
        return false;

    for (i = 0; i < m->itemcount; i++)
    {
        const struct search_instruction *si = &m->items[i]->si;

        for (j = 0; j < MAX_TAGS; j++)
            for (k = 0; k < si->clause_count[j]; k++)
                if (si->clause[j][k]->tag == tag_virt_spoken)
                    return true;
    }

    return false;
}

int browser_db_spoken_main_menu_slot(void)
{
    struct menu_root *in;
    struct menu_entry *item;

    for (int i = 0; (item = main_menu_slot(i, &in)) != NULL; i++)
    {
        if (in == parsed_root_menu() && item->type == menu_load
            && menu_mentions_spoken(menus[item->link]))
            return i;
    }
    return -1;
}

int browser_db_get_main_menu_tag_row_count(void)
{
    int count = 0;

    while (main_menu_slot(count, NULL))
        count++;
    return count;
}

/* Whether row 'i' is the one standing for everything with no value for the
 * level's tag. */
static bool entry_is_untagged(struct browser_context *c, int i)
{
    struct tagentry *e = browser_db_get_entry(c, i);

    return e != NULL
        && !strcmp((const char *)P2STR((unsigned char *)e->name),
                   (const char *)str(LANG_TAGNAVI_UNTAGGED));
}

/* Enter loaded root row 'idx' for a main-menu shortcut, and load where it
 * leads. */
static int enter_shortcut_row(struct browser_context *c, int idx)
{
    c->selected_item = idx;
    browser_db_enter(c, false);
    enter_as_root_shortcut(c);
    return browser_db_load(c);
}

/* Open the submenu's row at 'idx' already past its first level, as if 'seek'
 * had been picked there: one show, book or author. False for a row that does
 * not browse at least two levels. */
static bool enter_row_value(struct browser_context *c, int idx, long seek)
{
    struct tagentry *e = browser_db_get_entry(c, idx);
    struct menu_root *m = menus[c->currextra];
    struct search_instruction *si;

    if (e->newtable != TABLE_NAVIBROWSE || e->extraseek < 0
        || e->extraseek >= m->itemcount)
        return false;
    si = &m->items[e->extraseek]->si;
    if (si->tagorder_count < 2)
        return false;

    csi = si;
    csi->result_seek[0] = seek;
    c->currtable = TABLE_NAVIBROWSE;
    c->currextra = 1;
    enter_as_root_shortcut(c);
    strmemccpy(current_title[1], pending_row_title, sizeof(current_title[0]));
    return true;
}

/* Puts the cursor on the playing track, where the list has it */
static void select_playing_row(struct browser_context *c, int rows)
{
    for (int i = 0; i < rows; i++)
    {
        if (browser_db_entry_is_playing(c, i))
        {
            c->selected_item = i;
            return;
        }
    }
}

/* The row of a loaded list whose value is 'seek', or -1. The head rows are
 * passed over: a grouping's seek is into another tag's file. */
static int loaded_row_for_seek(struct browser_context *c, int rows, long seek)
{
    for (int i = MAX(c->special_entry_count, head_rows); i < rows; i++)
    {
        struct tagentry *e = browser_db_get_entry(c, i);

        if (e && e->newtable == TABLE_NAVIBROWSE && e->extraseek == seek)
            return i;
    }
    return -1;
}

/* Enters a row as Select does, so BACK returns to it */
static int walk_into(struct browser_context *c, int row)
{
    c->selected_item = row;
    browser_db_enter(c, true);
    return browser_db_load(c);
}

/* The root's 'root_row', then at each level the row of track's own value,
 * down to the tracks with that one selected. False, back at the root, where
 * a level has no row for it: whole or not at all, never part of the way. */
static bool walk_to_track(struct browser_context *c, int root_row, int track,
                          int *rows)
{
    int depth;

    *rows = walk_into(c, root_row);
    for (depth = 0; depth < MAX_TAGS && c->currtable == TABLE_NAVIBROWSE;
         depth++)
    {
        long seek;
        int row;

        if (browser_db_get_attr(c) == FILE_ATTR_AUDIO)
        {
            select_playing_row(c, *rows);
            return true;
        }
        int tag = csi->tagorder[shown_level(c->currextra)];

        seek = tagcache_entry_seek(track, tag);
        row = seek < 0 ? -1 : loaded_row_for_seek(c, *rows, seek);
        if (row < 0 && seek >= 0 && tag == tag_albumartist)
        {
            /* A split album artist's row browses by their handle; a joint
             * string's album is walked through its first artist */
            int parts[DB_FEATURED_MAX_GUESTS];

            seek = db_names_joint_parts(seek, parts, ARRAYLEN(parts)) > 0
                   ? db_names_handle(parts[0]) : db_names_browse_seek(seek);
            row = loaded_row_for_seek(c, *rows, seek);
        }
        if (row < 0)
            break;
        *rows = walk_into(c, row);
    }

    while (c->dirlevel > 0)
        browser_db_exit(c, false);
    return false;
}

int browser_db_load(struct browser_context* c)
{
    logf( "%s", __func__);

    int count;
    int table = c->currtable;

    c->dirsindir = 0;
    head_rows = 0;
    album_years_valid = false;      /* retrieve_entries() sets it again */

    if (!table)
    {
        c->dirfull = false;
        table = TABLE_ROOT;
        c->currtable = table;
        c->currextra = rootmenu;
        /* A session starting at the root is not one a shortcut opened. */
        shortcut_base_level = -1;
    }

    /* A shortcut (e.g. root_menu.c's Artists/Albums/Genres entries) armed a
     * jump straight into a specific tag's browse table. It is applied here,
     * on the first load of a fresh root, rather than before rockbox_browse()
     * is called: the row it names is matched against a loaded root, and
     * load_root_for_shortcut() below is what produces one.
     *
     * Both conditions on it are load-bearing. rockbox_browse() resets nothing
     * for an ID3-DB browse -- set_current_file() returns immediately for
     * SHOW_ID3DB -- so dirlevel and currtable arrive holding whatever the last
     * browse left, dirlevel the file tree's own depth. An entry point that
     * arms a shortcut puts both back at the root itself, or the jump is
     * dropped here and load_root() draws the Music menu in its place. */
    /* The submenu form of the same thing, for a root row that opens a nested
     * menu ("Playback History ==> runtime") rather than browsing a tag. One
     * plain hop: select the row and enter it, exactly as pressing it would.
     * A label armed with it names a row of that submenu -- a custom menu
     * row -- and takes a second hop into it. */
    if (pending_root_shortcut_menu[0] && table == TABLE_ROOT
        && c->dirlevel == 0)
    {
        char target[MAX_MENU_ID_SIZE];
        char row[MENUENTRY_MAX_NAME];
        int idx, rows;

        long seek = pending_row_seek;

        strmemccpy(target, pending_root_shortcut_menu, sizeof(target));
        strmemccpy(row, pending_root_shortcut_label, sizeof(row));
        pending_root_shortcut_menu[0] = '\0';
        pending_root_shortcut_label[0] = '\0';
        pending_row_seek = -1;

        rows = load_root_for_shortcut(c);

        idx = loaded_row_for_menu_id(c, rows, target);
        if (idx >= 0 && !row[0])
            return enter_shortcut_row(c, idx);
        if (idx >= 0)
        {
            c->selected_item = idx;
            browser_db_enter(c, false);
            rows = browser_db_load(c);

            idx = loaded_row_for_label(c, rows, row);
            if (idx >= 0 && seek >= 0 && enter_row_value(c, idx, seek))
                return browser_db_load(c);
            if (idx >= 0)
                return enter_shortcut_row(c, idx);
            /* Row renamed or removed: the submenu, and BACK leaves */
            enter_as_root_shortcut(c);
            return rows;
        }
        /* Submenu gone (a customised tagnavi_user.config) -- fall through and
         * show the root menu rather than a dead end, as the tag case does. */
    }

    /* The label form: a caller that means one specific row. Tried before the
     * tag form because it is the more exact of the two. */
    if (pending_root_shortcut_label[0] && table == TABLE_ROOT
        && c->dirlevel == 0)
    {
        char target[MENUENTRY_MAX_NAME];
        int idx, rows;

        strmemccpy(target, pending_root_shortcut_label, sizeof(target));
        pending_root_shortcut_label[0] = '\0';

        rows = load_root_for_shortcut(c);

        idx = loaded_row_for_label(c, rows, target);
        if (idx >= 0)
            return enter_shortcut_row(c, idx);
        /* Row renamed, removed, or turned off in the Music settings -- show
         * the root menu rather than a dead end, as the other two forms do. */
    }

    if (walk_root_tag != -1 && table == TABLE_ROOT && c->dirlevel == 0)
    {
        int rows = load_root(c);
        int row = loaded_row_for_tag(c, rows, walk_root_tag);

        walk_root_tag = -1;
        if (row >= 0 && walk_to_track(c, row, walk_track, &rows))
            return rows;
        /* That list hidden, or not leading to this track: the album on its
         * own */
        walk_fell_back = true;
        browser_db_enter_artist_album_tracks_on_next_load(walk_album_seek,
                                                          walk_artist_seek,
                                                          walk_album_title);
        browser_db_select_playing_on_next_album_load();
        return browser_db_load(c);
    }

    if (pending_root_shortcut_tag != -1 && table == TABLE_ROOT && c->dirlevel == 0)
    {
        int target_tag = pending_root_shortcut_tag;
        int rows;
        pending_root_shortcut_tag = -1;

        rows = load_root_for_shortcut(c);

        /* Album covers' jump (only ever paired with target_tag == tag_album)
         * bypasses the normal single-hop browser_db_enter() below entirely --
         * it goes straight to the album's track level itself, never
         * entering/displaying the "Album" grouping listing at all. */
        if (target_tag == tag_album && pending_album_seek != -1)
        {
            long album_seek = pending_album_seek;
            long artist_seek = pending_album_artist_seek;
            char album_title[MENUENTRY_MAX_NAME];
            strlcpy(album_title, pending_album_title, sizeof(album_title));
            pending_album_seek = -1;
            pending_album_artist_seek = -1;

            bool select_playing = pending_album_select_playing;
            pending_album_select_playing = false;

            if (enter_album_tracks_directly(c, album_seek, artist_seek,
                                            album_title))
            {
                int rows = browser_db_load(c);

                if (select_playing)
                    select_playing_row(c, rows);
                return rows;
            }
            /* Root has no plain tag_album row to anchor on (e.g. tagnavi
             * customized away from the shipped shape) -- fall through to
             * the root menu instead of a dead end. */
        }
        else if (target_tag == tag_albumartist && pending_artist_seek != -1)
        {
            /* Artist portraits' jump: straight to a specific album-artist's
             * album listing, mirroring the tag_album case above. */
            long artist_seek = pending_artist_seek;
            char artist_title[MENUENTRY_MAX_NAME];
            strlcpy(artist_title, pending_artist_title, sizeof(artist_title));
            pending_artist_seek = -1;

            if (enter_artist_albums_directly(c, artist_seek, artist_title))
                return browser_db_load(c);
            /* No albumartist row to anchor on -- fall through. */
        }
        else
        {
            int idx = loaded_row_for_tag(c, rows, target_tag);
            if (idx >= 0)
                return enter_shortcut_row(c, idx);
            /* Tag not found (e.g. removed from tagnavi_user.config) -- fall
             * through and show the root menu instead of a blank screen. */
        }
    }

    switch (table)
    {
        case TABLE_ROOT:
            logf( "root...");
            count = load_root(c);
            break;

        case TABLE_ALLSUBENTRIES:
        case TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS:
        case TABLE_NAVIBROWSE:
            logf("navibrowse...");

            if (loaded_unchanged(c))
            {
                count = c->dirlength;
                head_rows = loaded_head_rows;
                album_years_valid = loaded_years_valid;
                tracks_count_down = loaded_count_down;
                tracks_oldest_first = loaded_oldest_first;
                tracks_unnumbered = loaded_unnumbered;
                podcast_shows = loaded_podcast_shows;
                show_unplayed = loaded_show_unplayed;
                split_paged = loaded_split_paged;
                logf("Reusing %d entries", count);
                break;
            }

            cpu_boost(true);
            {
                /* The indicator costs two full status-bar renders, ~60 ms
                 * each on a 5G -- more than a level read from the RAM copy
                 * takes. Shown only for a read from disk. */
                bool slow = !tagcache_is_in_ram();
                if (slow)
                    ui_set_working(true);
                count = retrieve_entries(c, 0, true);
                if (slow)
                    ui_set_working(false);
            }
            cpu_boost(false);
            break;

        default:
            logf("Unsupported table %d\n", table);
            return -1;
    }

    loaded_entries_crc = 0;

    if (count < 0)
    {
        /* No modal "Loading..."/"Database busy" splash here -- background
         * database activity is surfaced by the status-bar indicator (%ld)
         * instead. A busy load just recovers to the root level. */
        if (count == RELOAD_BROWSER_DB) /* unload and re-init the database browser */
        {
            browser_db_unload(c);
            if (!initialize_browser_db())
                return 0;
        }
        c->dirlevel = 0;
        count = load_root(c);
    }

    /* The _total_ numer of entries available. */
    c->dirlength = c->filesindir = count;

    /* The Music menu opens past Search, the way the settings tree does
     * (settings_scrn() in root_menu.c). A search box as the first row reads as
     * though that is where the library starts, and one flick of the wheel
     * brings it back -- the same treatment the album lists give their special
     * rows just below. The Audiobooks menu opens past its Finished shelf too,
     * which is rarely what it is opened for.
     *
     * Only when Search really is the first row: it can be turned off or moved
     * in the Music settings, and a tagnavi_user.config may not have it at all.
     * selected_item == 0 is what tells an opening list from one restoring a
     * position, exactly as it does below. */
    if (table == TABLE_ROOT && root_open_row > 0
        && c->selected_item == 0 && count > root_open_row)
    {
        c->selected_item = root_open_row;
        pending_top_item = root_open_row;
    }

    if (recall_pending)
    {
        recall_pending = false;
        position_recall(c, count);
    }

    /* Every list shows with its special rows -- <All tracks>, <Random> --
     * scrolled off the top and the cursor on a real row,
     * however it was arrived at: opened, come back up to, or returned to from
     * a screen one of those rows led to. They are shortcuts, not what the list
     * is for, and a list that looked different depending on how it was reached
     * read as a fault. A stored position on a special row is moved off it for
     * the same reason. Deferred to here because special_entry_count is only
     * known once the entries have been built.
     *
     * Except the cursor on a book already started: its Resume row is what the
     * list is for, and moving off it would hide the only row that plays the
     * book rather than a chapter of it. */
    if (c->special_entry_count > 0 && count > c->special_entry_count)
    {
        int first = c->special_entry_count;

        /* [Untagged] sorts to the head of a list of names, where it reads as
         * one more special row, and goes with them. Asked only when the
         * cursor would land on or above it: that row is on the page just
         * loaded, where one lower down might not be. */
        if (c->selected_item <= first && first + 1 < count
            && entry_is_untagged(c, first))
            first++;

        /* A header row is where the user was, so it is kept. */
        if (c->selected_item < first - header_count && !resume_row)
            c->selected_item = first;

        /* Consumed once by the browser's list sync. It drops the request if
         * the selection is too far down for it, in which case the special
         * rows are off the top anyway. */
        if (c->selected_item >= first)
            pending_top_item = first;
    }

    return count;
}

/* Returns the top row a freshly loaded database list wants shown, or -1 if it
 * has no preference. Clears the request, so a later redraw (or a list the user
 * has since scrolled) is not forced back to it. */
int browser_db_take_pending_top_item(void)
{
    int item = pending_top_item;
    pending_top_item = -1;
    return item;
}

/* Enters menu or table for selected item in the database.
 *
 * Call this with the is_visible parameter set to false to
 * prevent selected_item_history from being updated or applied, in
 * case the menus aren't displayed to the user.
 * Before calling browser_db_enter again with the parameter set to
 * true, make sure that you are back at the previous dirlevel, by
 * calling browser_db_exit as needed, with is_visible set to false.
 */
/* Whether album row 'seek' certainly opens on more than one track: the album
 * table counts them, where nothing but its album artist narrows the list. */
static bool album_has_tracks(struct browser_context *c, int seek)
{
    struct tagcache_album al;
    int i;

    if (csi->tagorder[c->currextra] != tag_album)
        return false;
    for (i = 0; i < c->currextra; i++)
        if (csi->tagorder[i] != tag_albumartist)
            return false;
    for (i = 0; i <= c->currextra + 1; i++)
        if (csi->clause_count[i])
            return false;
    return tagcache_album_get(table_album_row(c->currextra, seek), &al)
           && al.tracks > 1;
}

/* The path of the one track below the row whose tag entry is at `seek`, if
 * there is exactly one.
 *
 * This is what lets a book held in a single file play when it is chosen
 * rather than opening a list holding only itself.
 *
 * Filters and clauses are built the way retrieve_entries() builds them, and
 * for the same reason -- an album seek identifies a *name*, so counting
 * without the levels above would count every album that shares one.
 *
 * An album the table counts as several tracks is answered without a search.
 * Otherwise two rows are read, but that is not what it costs: a filtered
 * search fills its seek list a batch at a time, and an album holds fewer
 * tracks than a batch, so the first read scans the index to the end.
 * Affordable on a select, where it happens once; unthinkable per row while
 * drawing a list.
 */
static bool single_track_path(struct browser_context* c, int seek,
                              char *buf, int buflen)
{
    struct tagcache_search tcs;
    struct tagcache_search_clause level_clause[MAX_TAGS];
    int level = c->currextra + 1;   /* the level a descent would enter */
    int i, j, found = 0;

    if (!csi || c->currextra < 0 || level >= csi->tagorder_count)
        return false;
    if (csi->tagorder[level] != tag_title)
        return false;
    if (album_has_tracks(c, seek))
        return false;

    if (!tagcache_search(&tcs, tag_filename))
        return false;

    for (i = 0; i < level; i++)
    {
        /* The row just chosen has no result_seek yet -- it is only recorded
         * once the descent actually happens. */
        int s = (i == c->currextra) ? seek : csi->result_seek[i];

        if (s == SEEK_NO_FILTER)    /* a header level passed over */
            continue;

        if (TAGCACHE_IS_NUMERIC(csi->tagorder[i]))
        {
            struct tagcache_search_clause *cc = &level_clause[i];

            memset(cc, 0, sizeof(*cc));
            cc->tag = csi->tagorder[i];
            cc->type = clause_is;
            cc->numeric = true;
            cc->numeric_data = s;
            tagcache_search_add_clause(&tcs, cc);
        }
        else
            tagcache_search_add_filter(&tcs, csi->tagorder[i], s);
    }

    for (i = 0; i <= level; i++)
        for (j = 0; j < csi->clause_count[i]; j++)
            tagcache_search_add_clause(&tcs, csi->clause[i][j]);

    /* One buffer serves both: the first path is written into it and stays
     * there unless a second row exists, in which case the path is not
     * wanted. */
    while (tagcache_get_next(&tcs, buf, buflen))
    {
        if (++found > 1)
            break;
    }

    tagcache_search_finish(&tcs);

    return found == 1;
}

/* Play `path` on its own, as the whole of a new playlist. 'book' names the
 * book it holds, or is NULL where it is not one.
 *
 * A book in one file has no track list and so no Resume row to put on one,
 * which leaves playing the book as the only gesture there is -- so that is
 * the one that resumes it. The track has to match as well as the name: two
 * books can share an album tag, and the position belongs to a file. */
static int start_single_track(const char *path, unsigned long elapsed,
                              unsigned long offset)
{
    if (playlist_create(NULL, NULL) < 0)
        return 0;
    if (playlist_insert_track(NULL, path, PLAYLIST_INSERT_LAST, false, true) < 0)
        return 0;

    playlist_start(0, elapsed, offset);
    return GO_TO_WPS;
}

/* Where 'book' was left, or the start of it. */
static bool single_track_resume(const char *path, const char *book,
                                struct book_resume *pos)
{
    return book != NULL
           && (book_resume_get(book, pos) || book_resume_get(path, pos))
           && pos->track == path_key(path);
}

static int play_single_track(const char *path, const char *book)
{
    struct book_resume pos;

    if (single_track_resume(path, book, &pos))
        return start_single_track(path, pos.elapsed, pos.offset);

    return start_single_track(path, 0, 0);
}

/* A book held in one file opens on its chapters, the way a book held in
 * several opens on its tracks, and with the same Resume row at the head of
 * the list. A book with no chapter marks has nothing to list, so it plays
 * where it left off as it always did. Nor does a book with a cuesheet, which
 * playback reads in place of the chapter marks: a list of the marks would
 * name chapters the player then does not use.
 *
 * The chapters are read here rather than taken from the playing track: this
 * book is not playing, and reading them is what the screen is for.
 */
static bool has_cuesheet(const char *path)
{
    /* Static: an mp3entry is nearly 3 KB, and this sits under
     * browser_db_enter()'s own path buffer on the 8 KB main stack. */
    static struct mp3entry id3;
    static struct cuesheet_file cue_file;

    return global_settings.cuesheet
           && get_metadata(&id3, -1, path)
           && look_for_cuesheet_file(&id3, &cue_file);
}

static int open_single_book(const char *path, const char *book,
                            const char *name)
{
    struct book_resume pos;
    struct cuesheet *cue;
    size_t bufsize = 0;

    if (!chapters_wanted(path, true) || has_cuesheet(path))
        return play_single_track(path, book);

    cue = (struct cuesheet *)app_get_buffer(&bufsize, "chapters");

    if (cue == NULL || bufsize < sizeof (struct cuesheet)
        || !parse_chapters_path(path, name, NULL, cue))
        return play_single_track(path, book);

    cue->resume_row = single_track_resume(path, book, &pos);

    switch (browse_cuesheet(cue))
    {
        case CUE_BROWSE_RESUME:
            return start_single_track(path, pos.elapsed, pos.offset);

        case CUE_BROWSE_START:
            return start_single_track(path, cue->curr_track->offset, 0);

        case CUE_BROWSE_PLAYED:
            return GO_TO_WPS;

        case CUE_BROWSE_USB:
            return GO_TO_ROOT;

        default:
            return 0;
    }
}

int browser_db_enter(struct browser_context* c, bool is_visible)
{
    logf( "%s", __func__);

    int rc = 0;
    struct tagentry *dptr;
    struct mp3entry *id3;
    int newextra;
    int seek;
    int source;
    bool is_random_item = false;
    bool adjust_selection = true;

    dptr = browser_db_get_entry(c, c->selected_item);

    c->dirfull = false;

    /* Ahead of the <Random> test below, which this row's seek would
     * otherwise answer, and ahead of the history and dirlevel bookkeeping,
     * so that returning from the WPS lands on the list as it was. The row
     * plays the level it sits on, like the track rows do, but from where the
     * book was left. */
    if (dptr->newtable == TABLE_PLAY_UNPLAYED
        || dptr->newtable == TABLE_SHUFFLE_ALBUMS)
    {
        bool unplayed = dptr->newtable == TABLE_PLAY_UNPLAYED;

        if (global_settings.party_mode && audio_status())
        {
            splash(HZ, ID2P(LANG_PARTY_MODE));
            return 0;
        }
        if (!warn_on_pl_erase()
            || (unplayed ? play_unplayed(c) : play_shuffled_albums(c)) < 0)
            return 0;
        return GO_TO_WPS;
    }

    if (dptr->newtable == TABLE_BOOK_RESUME)
    {
        if (global_settings.party_mode && audio_status())
        {
            splash(HZ, ID2P(LANG_PARTY_MODE));
            return 0;
        }
        if (!warn_on_pl_erase())
            return 0;

        /* Read again: warn_on_pl_erase() saves the book being played, and
         * the position read when the list loaded predates that save. A book
         * with nothing left to resume plays from its start. */
        resume_armed = book_resume_row(c, c->currextra,
                                       csi->tagorder[c->currextra]);
        if (browser_db_play_folder(c) < 0)
        {
            resume_armed = false;
            return 0;
        }
        return GO_TO_WPS;
    }

    /* Ahead of the <Random> test for the same reason: this row's seek is -1
     * too. Still the album level here, so this is the artist whose list the
     * row was drawn on. */
    if (dptr->newtable == TABLE_FEATURED_TRACKS)
    {
        featured_artists_arm(current_title[c->currextra]);
        return GO_TO_FEATURED_TRACKS;
    }

    seek = dptr->extraseek;
    if (seek == -1) /* <Random> menu item was selected */
    {
        is_random_item = true;
        if(c->filesindir<=head_rows) /* Menu contains only special entries */
            return 0;
        srand(current_tick);
        int random_item = head_rows +
                          (rand() % (c->filesindir - head_rows));
        dptr = browser_db_get_entry(c, random_item);
        /* NULL when the entry had to be read and the search was refused,
         * as it is while the database is being committed */
        if (!dptr)
        {
            splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
            return 0;
        }
        seek = dptr->extraseek;
        /* On a track list the chosen row plays rather than descending, and
         * browser_db_play_folder() reads its start position from
         * c->selected_item -- still the <Random> row. Point it at the row
         * actually drawn, or every "random" would start the album at track one.
         * Only track rows carry TABLE_PLAYTRACK, so this cannot fire on the
         * levels where <Random> descends instead. */
        if (dptr->newtable == TABLE_PLAYTRACK)
            c->selected_item = random_item;
    }
    newextra = dptr->newtable;
    /* A header level's own rows are the special ones that browse */
    bool header_row = !is_random_item && c->selected_item < head_rows;

    /* The synthetic rows are actions, not browse levels. Leaving here --
     * before any of the history/dirlevel bookkeeping below, and before the
     * cache lock is taken -- is what makes returning from one land back on
     * this menu exactly as it was. Descending first and unwinding afterwards
     * would have to undo four separate pieces of state.
     *
     * Which chart is in the row's extraseek, already read into 'seek'; the
     * armed value is picked up by root_menu.c's dispatch. */
    if (newextra == TABLE_ALBUM_CHARTS)
    {
        album_charts_arm(seek);
        return GO_TO_ALBUM_CHARTS;
    }
    if (newextra == TABLE_RANDOM_ALBUM)
        return GO_TO_RANDOM_ALBUM;
    if (newextra == TABLE_BOOK_SHELF)
    {
        book_shelf_arm(seek);
        return GO_TO_BOOK_SHELF;
    }
    if (newextra == TABLE_LISTEN_STATS)
    {
        listen_progress_arm(seek);
        return GO_TO_LISTEN_STATS;
    }

    if (newextra == TABLE_DB_SEARCH)
    {
        /* Which menu the row sits in is the scope: the Audiobooks menu's
         * Search covers books, the Podcasts menu's podcasts, every other
         * menu's music. The main menu's own Search row is not this one --
         * root_menu.c arms that, and it covers both. */
        db_search_arm_scope(menu_spoken_scope(menus[c->currextra]));
        return GO_TO_DB_SEARCH;
    }

    if (newextra == TABLE_FEATURED_ARTISTS)
        return GO_TO_FEATURED_ARTISTS;

    /* A book held in one file is an album of one track, and descending into
     * it opens a list holding only itself. Play it instead. Only in the
     * Audiobooks menus: a music album of one track opens as every other
     * album does, and choosing it never replaces the Queue.
     *
     * Here with the synthetic rows above, and for their reason: this leaves
     * before the dirlevel and history bookkeeping, so coming back from the
     * WPS lands on this list exactly as it was. The clauses being read live
     * in the browser_db buffer, which is movable and not yet pinned this far
     * up the function.
     *
     * A hidden descent is reading the tracks, not opening the book, so it
     * takes the ordinary path down to the one-track list. */
    if (is_visible && c->currtable == TABLE_NAVIBROWSE
        && newextra == TABLE_NAVIBROWSE && !level_is_header(c->currextra))
    {
        char path[MAX_PATH];
        char book[BOOK_ID_MAX];
        char name[BOOK_KEY_MAX];
        bool spoken = csi_mentions_spoken() && csi_spoken_kind() != 2;
        bool one;

        book[0] = '\0';
        name[0] = '\0';

        /* single_track_path() searches and yields, and dptr points into the
         * entries, which a core_alloc on another thread could move. */
        browser_lock_cache(c);
        core_pin(browser_db_handle);
        one = spoken && single_track_path(c, seek, path, sizeof(path));
        /* The row's name titles the chapter list whatever level it is on;
         * only an album row, the book itself, carries it as a key as well,
         * since that is what a position is remembered under. */
        if (one)
            strmemccpy(name, (const char *)P2STR((unsigned char *)dptr->name),
                       sizeof(name));
        if (one && csi->tagorder[c->currextra] == tag_album
            && !book_resume_id_of(seek, level_artist(c->currextra), book,
                                  sizeof(book)))
            book[0] = '\0';
        core_unpin(browser_db_handle);
        browser_unlock_cache(c);

        if (one)
        {
            if (global_settings.party_mode && audio_status())
            {
                splash(HZ, ID2P(LANG_PARTY_MODE));
                return 0;
            }
            if (!warn_on_pl_erase())
                return 0;
            return open_single_book(path, book[0] ? book : NULL,
                                    name[0] ? name : NULL);
        }
    }

    if (c->dirlevel >= MAX_DIR_LEVELS)
        return 0;

    if (is_visible) /* update selection history only for user-selected items */
    {
        position_store(c);
        /* We need to discard selected item history for levels
        descending from current one if selection has changed */
        if (max_history_level < c->dirlevel + 1
            || (max_history_level > c->dirlevel
                && selected_item_history[c->dirlevel] != c->selected_item)
            || is_random_item)
        {
            max_history_level = c->dirlevel + 1;
            if (max_history_level < MAX_DIR_LEVELS)
                selected_item_history[max_history_level] = 0;
        }

        selected_item_history[c->dirlevel]=c->selected_item;
    }
    table_history[c->dirlevel] = c->currtable;
    extra_history[c->dirlevel] = c->currextra;

    if (c->dirlevel + 1 < MAX_DIR_LEVELS)
    {
        c->dirlevel++;
        /*DEBUGF("Tagtree depth %d\n", c->dirlevel);*/
    }
    else
    {
        DEBUGF("Tagtree depth exceeded\n");
    }

    /* lock buflib for possible I/O to protect dptr */
    browser_lock_cache(c);
    core_pin(browser_db_handle);

    switch (c->currtable) {
        case TABLE_ROOT:
            c->currextra = newextra;

            if (newextra == TABLE_ROOT)
            {
                menu = menus[seek];
                c->currextra = seek;
            }

            else if (newextra == TABLE_PODCAST_EPISODES)
            {
                if (!podcast_episodes_enter(c, seek,
                                            (unsigned char *)dptr->name))
                {
                    c->dirlevel--;
                    c->currextra = extra_history[c->dirlevel];
                    break;
                }
                newextra = TABLE_ALLSUBENTRIES;
            }

            else if (newextra == TABLE_NAVIBROWSE)
            {
                int i, j;

                csi = &menu->items[seek]->si;
                c->currextra = 0;

                unsigned char *name = dptr->name;

                strmemccpy(current_title[c->currextra], P2STR(name),
                           sizeof(current_title[0]));

                logf("%s (ROOT) current title %s", __func__, P2STR(name));

                /* Read input as necessary. */
                for (i = 0; i < csi->tagorder_count; i++)
                {
                    for (j = 0; j < csi->clause_count[i]; j++)
                    {
                        char* searchstring;

                        if (csi->clause[i][j]->type == clause_logical_or)
                            continue;

                        source = csi->clause[i][j]->source;

                        if (source == source_constant)
                            continue;

                        /* discard history for lower levels when doing runtime searches */
                        if (is_visible)
                            max_history_level = c->dirlevel - 1;

                        searchstring=csi->clause[i][j]->str;
                        *searchstring = '\0';

                        id3 = audio_current_track();

                        if (source == source_current_path && id3)
                        {
                            char *e;
                            strmemccpy(searchstring, id3->path, SEARCHSTR_SIZE);
                            e = strrchr(searchstring, '/');
                            if (e)
                                *e = '\0';
                        }
                        else if (source > source_runtime && id3)
                        {

                            int k = source-source_runtime;
                            int offset = id3_to_search_mapping[k].id3_offset;
                            char **src = (char**)((char*)id3 + offset);
                            if (*src)
                            {
                                strmemccpy(searchstring, *src, SEARCHSTR_SIZE);
                            }
                        }
                        else
                        {
                            /* No live substitution available: prompt the user
                             * to type the search string (the "Search by..."
                             * menu and any other runtime-input clause). */
                            rc = dialog_input(str(LANG_DB_SEARCH), searchstring,
                                              SEARCHSTR_SIZE);
                            if (rc < 0 || !searchstring[0])
                            {
                                browser_db_exit(c, is_visible);
                                browser_unlock_cache(c);
                                core_unpin(browser_db_handle);
                                return 0;
                            }
                            if (csi->clause[i][j]->numeric)
                                csi->clause[i][j]->numeric_data = atoi(searchstring);
                        }


                    }
                }
            }
            c->currtable = newextra;

            break;

        case TABLE_NAVIBROWSE:
        case TABLE_ALLSUBENTRIES:
        case TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS:
            if (newextra == TABLE_PLAYTRACK)
            {
                adjust_selection = false;

                if (global_settings.party_mode && audio_status()) {
                    splash(HZ, ID2P(LANG_PARTY_MODE));
                    break;
                }
                c->dirlevel--;
                /* The track already playing goes on where it is, when the
                 * playlist is this list's */
                if (played_from(c)
                    && browser_db_entry_is_playing(c, c->selected_item))
                {
                    rc = 2;
                    break;
                }
                /* about to create a new current playlist...
                 allow user to cancel the operation */
                char path[MAX_PATH];
                enum pl_erase_answer answer;

                if (browser_db_get_filename(c, path, sizeof(path)) >= 0)
                    answer = warn_on_pl_erase_track(path);
                else
                    answer = warn_on_pl_erase() ? PL_ERASE_REPLACE
                                                : PL_ERASE_CANCEL;
                if (answer == PL_ERASE_PLAY_NOW)
                    rc = 2;
                if (answer != PL_ERASE_REPLACE)
                    break;
                if (browser_db_play_folder(c) >= 0)
                    rc = 2;
                break;
            }

            c->currtable = newextra;
            if (newextra == TABLE_NAVIBROWSE && !header_row
                && level_is_header(c->currextra))
            {
                csi->result_seek[c->currextra] = SEEK_NO_FILTER;
                c->currextra++;
            }
            csi->result_seek[c->currextra] = seek;
            if (c->currextra < csi->tagorder_count-1)
                c->currextra++;
            else
                c->dirlevel--;

            unsigned char *name = dptr->name;
            name = P2STR(name);
            logf("%s (NAVI/ALLSUB) current title %s", __func__, name);
            /* Update the statusbar title */
            strmemccpy(current_title[c->currextra], name, sizeof(current_title[0]));
            break;

        default:
            c->dirlevel--;
            break;
    }

    if (adjust_selection)
    {
        if (is_visible && c->dirlevel <= max_history_level)
            c->selected_item = selected_item_history[c->dirlevel];
        else
        {
            c->selected_item = 0;
        }
        /* Where the level was left is stored as it is left, so it is never
         * older than the history above, which starts a level afresh at its
         * top once a different row above it has been entered */
        recall_pending = true;
    }

    browser_unlock_cache(c);
    core_unpin(browser_db_handle);

    return rc;
}

/* Exits current database menu or table */
void browser_db_exit(struct browser_context* c, bool is_visible)
{
    logf( "%s", __func__);
    if (is_visible) /* update selection history only for user-selected items */
    {
        position_store(c);
        if (c->selected_item != selected_item_history[c->dirlevel])
            max_history_level = c->dirlevel; /* discard descending item history */
        selected_item_history[c->dirlevel] = c->selected_item;
    }
    c->dirfull = false;
    if (c->dirlevel > 0)
    {
        c->dirlevel--;
        /*DEBUGF("Tagtree depth %d\n", c->dirlevel);*/
    }
    else
    {
        DEBUGF("Tagtree nothing to exit\n");
    }

    if (is_visible)
        c->selected_item = selected_item_history[c->dirlevel];
    c->currtable = table_history[c->dirlevel];
    c->currextra = extra_history[c->dirlevel];
}

int browser_db_get_filename(struct browser_context* c, char *buf, int buflen)
{
    struct tagcache_search tcs;
    int extraseek = browser_db_get_entry(c, c->selected_item)->extraseek;


    if (!tagcache_search(&tcs, tag_filename))
        return -1;

    if (!tagcache_retrieve(&tcs, extraseek, tcs.type, buf, buflen))
    {
        tagcache_search_finish(&tcs);
        return -2;
    }

    tagcache_search_finish(&tcs);

    return 0;
}

int browser_db_get_custom_action(struct browser_context* c)
{
    if (c->dirlength == 0)
        return 0;
    return browser_db_get_entry(c, c->selected_item)->customaction;
}

static void swap_array_bool(bool *a, bool *b)
{
    bool temp = *a;
    *a = *b;
    *b = temp;
}

/**
 * Randomly shuffle an array using the Fisher-Yates algorithm :
 *  https://en.wikipedia.org/wiki/Random_permutation
 *  This algorithm has a linear complexity.
 *  Don't forget to srand before call to use it with a relevant seed.
 */
static bool* fill_random_playlist_indexes(bool *bool_array, size_t arr_sz,
                                         size_t track_count, size_t max_slots)
{
    size_t i;
    if (track_count * sizeof(bool) > arr_sz || max_slots > track_count)
        return NULL;

    for (i = 0; i < arr_sz; i++) /* fill max_slots with TRUE */
        bool_array[i] = i < max_slots;

    /* shuffle bool array */
    for (i = track_count - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        swap_array_bool(&bool_array[i], &bool_array[j]);
    }
    return bool_array;
}

static bool insert_all_playlist(struct browser_context *c,
                                const char* playlist, bool new_playlist,
                                int position, bool queue)
{
    struct tagcache_search tcs;
    int n;
    int fd = -1;
    unsigned long last_tick;
    int slots_remaining = 0;
    bool fill_randomly = false;
    bool *rand_bool_array = NULL;
    char buf[MAX_PATH];
    struct playlist_insert_context context;
    bool count_down = browser_db_counts_down(c);

    cpu_boost(true);

    if (!tagcache_search(&tcs, tag_filename))
    {
        splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
        cpu_boost(false);
        return false;
    } /* NOTE: you need to close this search before returning */

    if (playlist == NULL)
    {
        if (playlist_insert_context_create(NULL, &context, position, queue, false) < 0)
        {
            /* create() keeps the playlist lock even when it fails;
             * release() is the only thing that gives it back. */
            playlist_insert_context_release(&context);
            tagcache_search_finish(&tcs);
            cpu_boost(false);
            return false;
        }
    }
    else
    {
        if (new_playlist)
            fd = open_utf8(playlist, O_CREAT|O_WRONLY|O_TRUNC);
        else
            fd = open(playlist, O_CREAT|O_WRONLY|O_APPEND, 0666);
        if(fd < 0)
        {
            tagcache_search_finish(&tcs);
            cpu_boost(false);
            return false;
        }
        catalog_seen_count_from_zero();
        catalog_seen_begin(fd, playlist, new_playlist);
    }

    last_tick = current_tick + HZ/2; /* Show splash after 0.5 seconds have passed */
    splash_progress_set_delay(HZ / 2); /* wait 1/2 sec before progress */
    n = c->filesindir;

    if (playlist == NULL)
    {
        int max_playlist_size = playlist_get_current()->max_playlist_size;
        slots_remaining = max_playlist_size - playlist_get_current()->amount;
        if (slots_remaining <= 0)
        {
            logf("Playlist has no space remaining");
            playlist_insert_context_release(&context);
            tagcache_search_finish(&tcs);
            cpu_boost(false);
            return false;
        }

        fill_randomly = n > slots_remaining;

        if (fill_randomly)
        {
            srand(current_tick);
            size_t bufsize = 0;
            bool *buffer = (bool *) app_get_buffer(&bufsize, "playlist insert");
            rand_bool_array = fill_random_playlist_indexes(buffer, bufsize,
                                                           n, slots_remaining);

            splashf(HZ * 2, ID2P(LANG_RANDOM_SHUFFLE_RANDOM_SELECTIVE_SONGS_SUMMARY),
                    slots_remaining); /* voiced above */
        }
    }

    bool exit_loop_now = false;
    for (int i = 0; i < n; i++)
    {
        if (TIME_AFTER(current_tick, last_tick + HZ/4))
        {
            /* (voiced) */
            splash_progress(i, n, "%s (%s)", str(LANG_WAIT), str(LANG_OFF_ABORT));
            if (action_userabort(TIMEOUT_NOBLOCK))
            {
                exit_loop_now = true;
                break;
            }
            last_tick = current_tick;
        }

        if (playlist == NULL)
        {
            if (fill_randomly)
            {
                int remaining_tracks = n - i;
                if (remaining_tracks > slots_remaining)
                {
                    if (rand_bool_array)
                    {
                        /* Skip the track if rand_bool_array[i] is FALSE */
                        if (!rand_bool_array[i])
                            continue;
                    }
                    else
                    {
                        /* Generate random value between 0 and remaining_tracks - 1 */
                        int selrange = RAND_MAX / remaining_tracks; /* Improve distribution */
                        int random;

                        for (int r = 0; r < 0x0FFF; r++) /* limit loops */
                        {
                            random = rand() / selrange;
                            if (random < remaining_tracks)
                                break;
                            else
                                random = 0;
                        }
                        /* Skip the track if random >= slots_remaining */
                        if (random >= slots_remaining)
                            continue;
                    }
                }
            }
        }

        /* A show listed newest first still plays oldest first */
        struct tagentry *entry = browser_db_get_entry(c,
                                     count_down ? n - 1 - i : i);

        /* NULL when the entry had to be read and the search was refused,
         * as it is once a database commit has started */
        if (!entry)
        {
            exit_loop_now = true;
            break;
        }

        if (!tagcache_retrieve(&tcs, entry->extraseek, tcs.type, buf, sizeof buf))
            continue;

        if (playlist == NULL)
        {
            if (fill_randomly)
            {
                if (--slots_remaining <= 0)
                {
                    exit_loop_now = true;
                    break;
                }
            }

            if (playlist_insert_context_add(&context, buf) < 0) {
                logf("playlist_insert_track failed");
                exit_loop_now = true;
                break;
            }
        }
        else if (catalog_seen_new(buf) && fdprintf(fd, "%s\n", buf) <= 0)
        {
            exit_loop_now = true;
            break;
        }
        yield();

        if (exit_loop_now)
            break;
    }

    if (playlist == NULL)
        playlist_insert_context_release(&context);
    else
    {
        catalog_seen_end(fd);
        close(fd);
    }

    tagcache_search_finish(&tcs);
    cpu_boost(false);
    if (playlist != NULL)
        catalog_seen_report();

    return true;
}

static bool goto_allsubentries(int newtable)
{
    int i = 0;
    while (i < 2 && (newtable == TABLE_NAVIBROWSE || newtable == TABLE_ALLSUBENTRIES
        || newtable == TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS))
    {
        browser_db_enter(tc, false);
        loading_hidden = true;
        browser_db_load(tc);
        loading_hidden = false;

        /* The next descent goes through <All tracks> where the level has it,
         * and through the first real row where it does not -- never through
         * another special row. browser_db_load() has already moved the cursor
         * past all of them, <All tracks> included, and taking the first real
         * row there reaches only the first album. <Random> acts on a random
         * sibling rather than the row this loop judges, and a track picked
         * that way plays; [Resume] plays too. */
        int pick = tc->special_entry_count;
        for (int j = 0; j < tc->special_entry_count; j++)
        {
            int t = browser_db_get_entry(tc, j)->newtable;
            if (t == TABLE_ALLSUBENTRIES
                || t == TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS)
            {
                pick = j;
                break;
            }
        }
        if (pick < tc->filesindir)
            tc->selected_item = pick;

        newtable = browser_db_get_entry(tc, tc->selected_item)->newtable;
        i++;
    }
    return (newtable == TABLE_PLAYTRACK);
}

static void reset_tc_to_prev(int dirlevel, int selected_item)
{
    while (tc->dirlevel > dirlevel)
        browser_db_exit(tc, false);
    tc->selected_item = selected_item;
    browser_db_load(tc);
}

static bool browser_db_insert_selection(int position, bool queue,
                                     const char* playlist, bool new_playlist)
{
    char buf[MAX_PATH];
    int dirlevel = tc->dirlevel;
    int selected_item = tc->selected_item;
    int newtable;
    int ret;

    show_search_progress(
        storage_disk_is_active()
        , 0, 0, 0);

    newtable = browser_db_get_entry(tc, tc->selected_item)->newtable;

    if (newtable == TABLE_PLAYTRACK) /* Insert a single track? */
    {
        if (browser_db_get_filename(tc, buf, sizeof buf) < 0)
            return false;

        if (!playlist)
            playlist_insert_track(NULL, buf, position, queue, true);
        else
            catalog_insert_into(playlist, new_playlist, buf, FILE_ATTR_AUDIO);

        return true;
    }

    ret = goto_allsubentries(newtable);
    if (ret)
    {
        if (tc->filesindir <= 0)
            splash(HZ, ID2P(LANG_END_PLAYLIST));
        else if (!insert_all_playlist(tc, playlist, new_playlist, position, queue))
            splash(HZ*2, ID2P(LANG_FAILED));
    }

    reset_tc_to_prev(dirlevel, selected_item);
    return ret;
}

/* Execute action_cb for all subentries of the current table's
 * selected item, handing over each entry's filename in the
 * callback function parameter. Parameter will be NULL for
 * entries whose filename couldn't be retrieved. Rows that are not
 * tracks, such as <Random>, are passed over.
 *
 * The caller supplies the filename buffer. A MAX_PATH array here would sit on
 * the stack underneath splash_progress() and the callback, which is deep
 * enough already to overflow.
 */
bool browser_db_subentries_do_action(struct tagcache_search *tcs,
                                     bool (*action_cb)(const char *file_name),
                                     char *buf, size_t buf_sz)
{
    int i, n;
    unsigned long last_tick;
    int ret = true;
    int dirlevel = tc->dirlevel;
    int selected_item = tc->selected_item;
    int newtable = browser_db_get_entry(tc, tc->selected_item)->newtable;

    cpu_boost(true);
    if (!goto_allsubentries(newtable))
        ret = false;
    else if (tagcache_search(tcs, tag_filename))
    {
        last_tick = current_tick + HZ/2;
        splash_progress_set_delay(HZ / 2); /* wait 1/2 sec before progress */
        n = tc->filesindir;
        for (i = 0; i < n; i++)
        {
            /* (voiced) */
            splash_progress(i, n, "%s (%s)", str(LANG_WAIT), str(LANG_OFF_ABORT));
            if (TIME_AFTER(current_tick, last_tick + HZ/4))
            {
                if (action_userabort(TIMEOUT_NOBLOCK))
                    break;
                last_tick = current_tick;
            }

            struct tagentry *entry = browser_db_get_entry(tc, i);
            if (!entry)
                break;
            if (entry->newtable != TABLE_PLAYTRACK)
                continue;
            if (!action_cb(tagcache_retrieve(tcs, entry->extraseek,
                                             tcs->type, buf, buf_sz) ? buf : NULL))
            {
                ret = false;
                break;
            }
            yield();
        }

        tagcache_search_finish(tcs);
    }
    else
    {
        splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
        ret = false;
    }
    reset_tc_to_prev(dirlevel, selected_item);
    cpu_boost(false);
    return ret;
}

long browser_db_selected_track_idx(void)
{
    struct tagentry *entry;

    if (!tc || tc->dirlength == 0)
        return -1;
    entry = browser_db_get_entry(tc, tc->selected_item);
    return entry && entry->newtable == TABLE_PLAYTRACK ? entry->extraseek : -1;
}

int browser_db_get_rating(long idx_id)
{
    struct tagcache_search tcs;
    long rating;

    if (!tagcache_search(&tcs, tag_filename))
        return 0;
    tcs.idx_id = idx_id;
    rating = tagcache_get_numeric(&tcs, tag_rating);
    tagcache_search_finish(&tcs);
    return rating > 0 ? rating : 0;
}

/* The playing track's id3 is the live entry, so the WPS shows the new rating
 * at once rather than at the next track. Its entry number is from the
 * generation it was buffered in, so after an Update it is found by path. */
void browser_db_set_rating(long idx_id, int rating)
{
    struct mp3entry *id3 = audio_current_track();
    long playing = browser_db_track_idx(id3);

    tagcache_update_numeric(idx_id, tag_rating, rating);
    if (playing < 0 && id3)
        playing = tagcache_find_path(id3->path);
    if (id3 && idx_id >= 0 && playing == idx_id)
        id3->rating = rating;
}

int browser_db_subentries_set_rating(int rating)
{
    int i, n, written = 0;
    int dirlevel = tc->dirlevel;
    int selected_item = tc->selected_item;
    int newtable = browser_db_get_entry(tc, tc->selected_item)->newtable;

    cpu_boost(true);
    if (!goto_allsubentries(newtable))
        written = -1;
    else
    {
        n = tc->filesindir;
        for (i = 0; i < n; i++)
        {
            struct tagentry *entry = browser_db_get_entry(tc, i);

            if (!entry)
                break;
            if (entry->newtable == TABLE_PLAYTRACK)
            {
                browser_db_set_rating(entry->extraseek, rating);
                written++;
            }
        }
    }
    reset_tc_to_prev(dirlevel, selected_item);
    cpu_boost(false);
    return written;
}

/* Try to return first subentry's filename for current selection
 */
bool browser_db_get_subentry_filename(char *buf, size_t bufsize)
{
    int ret = true;
    int dirlevel = tc->dirlevel;
    int selected_item = tc->selected_item;
    int newtable = browser_db_get_entry(tc, tc->selected_item)->newtable;

    if (!goto_allsubentries(newtable) || browser_db_get_filename(tc, buf, bufsize) < 0)
        ret = false;

    reset_tc_to_prev(dirlevel, selected_item);
    return ret;
}

bool browser_db_current_playlist_insert(int position, bool queue)
{
    return browser_db_insert_selection(position, queue, NULL, false);
}


int browser_db_add_to_playlist(const char* playlist, bool new_playlist)
{
    if (!new_playlist)
        browser_db_load(tc); /* because display_playlists was called */
    return browser_db_insert_selection(0, false, playlist, new_playlist) ? 0 : -1;
}

/* Where 'track' sits in the playlist that was just built. 'hint' is where it
 * sat when the position was saved, which is right whenever the book has not
 * changed since -- the scan behind it is what covers a chapter added, removed
 * or retagged. -1 if the track is not in the playlist at all. */
static int playlist_track_index(uint64_t track, int hint)
{
    struct playlist_track_info info;
    int i, amount = playlist_amount();

    if (hint >= 0 && hint < amount
        && playlist_get_track_info(NULL, hint, &info) >= 0
        && path_key(info.filename) == track)
        return hint;

    for (i = 0; i < amount; i++)
    {
        if (playlist_get_track_info(NULL, i, &info) >= 0
            && path_key(info.filename) == track)
            return i;
    }

    return -1;
}

/* What browser_db_load() reuses if this list is asked for again unchanged. */
static uint32_t settings_crc(void)
{
    return crc_32(&global_settings, sizeof(global_settings), 0xffffffff);
}

static void remember_loaded(struct browser_context* c)
{
    loaded_entries_crc = browser_db_data_crc(c);
    tagcache_get_marks(&loaded_marks);
    loaded_settings_crc = settings_crc();
    loaded_table = c->currtable;
    loaded_extra = c->currextra;
    loaded_level = c->dirlevel;
    loaded_si = csi;
    loaded_head_rows = head_rows;
    loaded_years_valid = album_years_valid;
    loaded_count_down = tracks_count_down;
    loaded_oldest_first = tracks_oldest_first;
    loaded_unnumbered = tracks_unnumbered;
    loaded_podcast_shows = podcast_shows;
    loaded_show_unplayed = show_unplayed;
    loaded_split_paged = split_paged;
}

static bool loaded_unchanged(struct browser_context* c)
{
    struct tagcache_marks now;

    if (loaded_entries_crc == 0 || c->currtable != loaded_table
        || c->currextra != loaded_extra || c->dirlevel != loaded_level
        || csi != loaded_si)
        return false;
    tagcache_get_marks(&now);
    return now.commitid == loaded_marks.commitid
        && now.serial == loaded_marks.serial
        && now.deleted_ct == loaded_marks.deleted_ct
        && now.generation == loaded_marks.generation
        && settings_crc() == loaded_settings_crc
        && browser_db_data_crc(c) == loaded_entries_crc;
}
void browser_db_keep_loaded(struct browser_context* c)
{
    if (c->currtable == TABLE_NAVIBROWSE
        || c->currtable == TABLE_ALLSUBENTRIES
        || c->currtable == TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS)
        remember_loaded(c);
}

bool browser_db_counts_down(struct browser_context *c)
{
    return c->currtable != TABLE_ROOT && tracks_count_down;
}

bool browser_db_oldest_first(struct browser_context *c)
{
    return c->currtable != TABLE_ROOT && tracks_oldest_first;
}

bool browser_db_unnumbered(struct browser_context *c)
{
    return c->currtable != TABLE_ROOT && tracks_unnumbered;
}

int browser_db_list_spoken_kind(struct browser_context *c)
{
    return c->currtable != TABLE_ROOT ? csi_spoken_kind() : 0;
}

int browser_db_episode_state(struct browser_context *c, int id)
{
    struct tagentry *entry;

    if (id < c->special_entry_count || browser_db_get_entry_range(c, id) < 0
        || !(entry = browser_db_get_entry(c, id)))
        return -1;
    switch (episode_state(entry->idx_id))
    {
        case EPISODES_IN_PROGRESS:
            return BROWSER_DB_EPISODE_IN_PROGRESS;
        case EPISODES_FINISHED:
            return BROWSER_DB_EPISODE_FINISHED;
        default:
            return BROWSER_DB_EPISODE_NOT_STARTED;
    }
}

/* Played keeps the plays counted, at least one; either way the place goes */
static void mark_episode(int idx_id, bool played)
{
    long plays;

    if (!tagcache_entry_numeric(idx_id, tag_playcount, &plays))
        return;
    tagcache_update_numeric(idx_id, tag_playcount, played ? MAX(plays, 1) : 0);
    tagcache_update_numeric(idx_id, tag_lastelapsed, 0);
    tagcache_update_numeric(idx_id, tag_lastoffset, 0);
}

/* The show row 'id' is, as its album table row, or -1 */
static int show_row(struct browser_context *c, int id)
{
    long album_seek, artist_seek;

    if (browser_db_list_spoken_kind(c) != 2
        || !browser_db_get_book_album(c, id, &album_seek, &artist_seek))
        return -1;
    return tagcache_album_find(album_seek, artist_seek);
}

int browser_db_played_episodes(struct browser_context *c, int id)
{
    struct tagentry *entry;
    unsigned long newest;

    if (show_row(c, id) < 0 || !(entry = browser_db_get_entry(c, id)))
        return 0;
    return show_episodes(entry->extraseek, EPISODES_FINISHED, &newest);
}

/* Each episode of the show row `id`, over every album row the show's row
 * merges, one for each album artist its episodes name. False if `id` is
 * not a show. */
static bool show_each(struct browser_context *c, int id,
                      void (*fn)(int idx_id, void *data), void *data)
{
    struct tagentry *entry;
    struct tagcache_album al;
    long seek;
    int n, i;

    if (show_row(c, id) < 0 || !(entry = browser_db_get_entry(c, id)))
        return false;
    seek = entry->extraseek;
    for (n = tagcache_album_find_name(seek);
         n >= 0 && tagcache_album_get(n, &al) && al.album_seek == seek; n++)
    {
        if (db_spoken_album_kind(&al) != 2)
            continue;
        for (i = al.first; i <= al.last; i++)
            if (tagcache_album_of(i) == n)
                fn(i, data);
    }
    return true;
}

struct delete_played
{
    struct tagcache_search tcs;
    char path[MAX_PATH];
    int gone;
};

static void delete_if_played(int idx_id, void *data)
{
    struct delete_played *d = data;

    if (episode_state(idx_id) == EPISODES_FINISHED
        && tagcache_retrieve(&d->tcs, idx_id, tag_filename, d->path,
                             sizeof(d->path))
        && remove(d->path) == 0)
        d->gone++;
}

int browser_db_delete_played(struct browser_context *c, int id)
{
    static struct delete_played d;

    d.gone = 0;
    if (!tagcache_search(&d.tcs, tag_filename))
        return 0;
    show_each(c, id, delete_if_played, &d);
    tagcache_search_finish(&d.tcs);
    loaded_entries_crc = 0;
    return d.gone;
}

/* Each finished episode of every show */
static void each_played(void (*fn)(int idx_id, void *data), void *data)
{
    struct tagcache_album al;
    int n, i;

    for (n = 0; tagcache_album_get(n, &al); n++)
    {
        if (db_spoken_album_kind(&al) != 2)
            continue;
        for (i = al.first; i <= al.last; i++)
            if (tagcache_album_of(i) == n
                && episode_state(i) == EPISODES_FINISHED)
                fn(i, data);
    }
}

static void count_played(int idx_id, void *data)
{
    (void)idx_id;
    (*(int *)data)++;
}

int browser_db_played_episodes_all(void)
{
    int n = 0;

    each_played(count_played, &n);
    return n;
}

int browser_db_delete_played_all(void)
{
    static struct delete_played d;

    d.gone = 0;
    if (!tagcache_search(&d.tcs, tag_filename))
        return 0;
    each_played(delete_if_played, &d);
    tagcache_search_finish(&d.tcs);
    loaded_entries_crc = 0;
    return d.gone;
}

static void mark_played(int idx_id, void *data)
{
    (void)data;
    mark_episode(idx_id, true);
}

bool browser_db_mark_episodes(struct browser_context *c, int id,
                              enum browser_db_mark how)
{
    struct tagentry *entry = browser_db_get_entry(c, id);
    int i;

    if (!entry)
        return false;
    /* A commit holds the database's queue, which drops what does not fit:
     * a mark of many episodes waits for it to end */
    if ((how == BROWSER_DB_MARK_OLDER || how == BROWSER_DB_MARK_SHOW)
        && !tagcache_search_ready())
    {
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
        return false;
    }
    /* The rows above the list follow the marks: loaded again, not reused */
    loaded_entries_crc = 0;
    switch (how)
    {
        case BROWSER_DB_MARK_PLAYED:
        case BROWSER_DB_MARK_UNPLAYED:
            mark_episode(entry->idx_id, how == BROWSER_DB_MARK_PLAYED);
            return true;

        case BROWSER_DB_MARK_OLDER:
            /* Below it newest first, above it oldest first; the rows above
             * the episodes are not tracks */
            for (i = tracks_oldest_first ? 0 : id + 1;
                 i < (tracks_oldest_first ? id : c->filesindir); i++)
            {
                entry = browser_db_get_entry(c, i);
                if (entry && entry->newtable == TABLE_PLAYTRACK)
                    mark_episode(entry->idx_id, true);
            }
            return true;

        case BROWSER_DB_MARK_SHOW:
            return show_each(c, id, mark_played, NULL);
    }
    return false;
}

/* A playlist of these episodes alone, in this order, from the first; each
 * resumes where it was left */
static int play_episodes(struct browser_context *c, const int *ids, int n)
{
    struct tagcache_search tcs;
    char path[MAX_PATH];
    int i, added = 0;

    if (n <= 0 || playlist_create(NULL, NULL) < 0)
        return -1;
    if (!tagcache_search(&tcs, tag_filename))
        return -1;
    for (i = 0; i < n; i++)
        if (tagcache_retrieve(&tcs, ids[i], tag_filename, path, sizeof(path))
            && playlist_insert_track(NULL, path, PLAYLIST_INSERT_LAST, false,
                                     i == n - 1) >= 0)
            added++;
    tagcache_search_finish(&tcs);
    if (added == 0)
        return -1;
    playlist_start(0, 0, 0);
    remember_loaded(c);
    return 0;
}

/* Play Unplayed: the show's episodes not finished, oldest first, which is
 * the list read from its end unless it runs oldest first already */
static int play_unplayed(struct browser_context *c)
{
    static int ids[256];
    int i, n = 0;
    int first = c->special_entry_count, last = c->filesindir - 1;

    for (i = first; i <= last && n < 256; i++)
    {
        struct tagentry *e = browser_db_get_entry(c,
                                 tracks_oldest_first ? i : first + last - i);

        if (e && e->newtable == TABLE_PLAYTRACK
            && episode_state(e->idx_id) != EPISODES_FINISHED)
            ids[n++] = e->idx_id;
    }
    return play_episodes(c, ids, n);
}

bool browser_db_row_path(struct browser_context *c,
                         struct tagcache_search *tcs, int row,
                         char *buf, size_t size)
{
    struct tagentry *e = browser_db_get_entry(c, row);

    return e && e->newtable == TABLE_PLAYTRACK
           && tagcache_retrieve(tcs, e->extraseek, tag_filename, buf, size);
}

bool browser_db_album_header(struct browser_context *c,
                             struct browser_db_header *h)
{
    struct tagcache_album al;
    int level = c->currextra;
    long seek, last_disc = -1, genre = -1;
    int row, i;
    bool shared;

    if (c->currtable != TABLE_NAVIBROWSE || level < 1
        || csi->tagorder[level] != tag_title
        || csi->tagorder[level - 1] != tag_album
        || (csi_mentions_spoken() && csi_spoken_kind() == 0)
        || tagcache_album_count() <= 0)
        return false;

    /* An album name several albums share, reached without an album artist
     * to choose between them, is one list of them all: the first one's year
     * and cover stand for it, and no one artist does. */
    seek = csi->result_seek[level - 1];
    row = table_album_row(level - 1, seek);
    shared = row < 0;
    if (shared)
        row = tagcache_album_find_name(seek);
    if (row < 0 || !tagcache_album_get(row, &al))
        return false;

    memset(h, 0, sizeof(*h));
    h->kind = csi_mentions_spoken() ? csi_spoken_kind() : 0;
    h->album_row = row;
    h->year = al.year > 0 ? al.year : 0;
    h->art_hash = al.art_hash;
    if (!tagcache_seek_string(tag_album, al.album_seek, h->name,
                              sizeof(h->name)))
        h->name[0] = '\0';
    if (shared || !tagcache_seek_string(tag_albumartist, al.artist_seek,
                                        h->artist, sizeof(h->artist)))
        h->artist[0] = '\0';

    /* Under a split artist, an album whose tracks name them in different
     * Album Artist strings is listed whole: the artist it was reached by
     * stands for it */
    for (i = 0; shared && i < level - 1; i++)
        if (csi->tagorder[i] == tag_albumartist
            && db_names_is_handle(csi->result_seek[i])
            && !tagcache_seek_string(tag_albumartist, csi->result_seek[i],
                                     h->artist, sizeof(h->artist)))
            h->artist[0] = '\0';

    {
        char joint[sizeof(h->artist)];
        const char *s = db_names_display(h->artist, joint, sizeof(joint));

        if (s != h->artist)
            strlcpy(h->artist, s, sizeof(h->artist));
    }

    /* The list's own rows, not the table's count: a view's clauses can leave
     * some of the album out */
    for (i = c->special_entry_count; i < c->filesindir; i++)
    {
        struct tagentry *e = browser_db_get_entry(c, i);
        long v;

        if (!e)
            break;
        if (e->newtable != TABLE_PLAYTRACK)
            continue;
        h->tracks++;
        /* One genre string for the whole list, or -1, which sticks */
        v = tagcache_entry_seek(e->idx_id, tag_genre);
        if (h->tracks == 1)
            genre = v;
        else if (v != genre)
            genre = -1;
        if (tagcache_entry_numeric(e->idx_id, tag_length, &v) && v > 0)
            h->length_ms += v;
        if (!tagcache_entry_numeric(e->idx_id, tag_discnumber, &v) || v < 0)
            v = 0;
        if (v > h->discs)
            h->discs = v;
        if (last_disc >= 0 && v != last_disc)
            h->several_discs = true;
        last_disc = v;
    }
    if (!tagcache_seek_string(tag_genre, genre, h->genre, sizeof(h->genre)))
        h->genre[0] = '\0';
    return true;
}

/* Albums [Shuffle Albums] plays at most: more than any one list needs, and a
 * longer list is sampled evenly rather than cut short */
#define SHUFFLE_ALBUMS_MAX 2048

struct shuffle_track {
    int idx_id;
    int key;        /* disc above track, as the album's own list sorts */
};

static int compare_shuffle_tracks(const void *p1, const void *p2)
{
    const struct shuffle_track *a = p1, *b = p2;

    return a->key - b->key;
}

/* One album-table row's tracks, in disc and track order, onto the playlist.
 * False once the playlist will take no more. */
static bool insert_album_row(struct tagcache_search *tcs,
                             struct playlist_insert_context *context, int row,
                             struct shuffle_track *tracks, int cap)
{
    struct tagcache_album al;
    char path[MAX_PATH];
    int i, n = 0;

    if (!tagcache_album_get(row, &al))
        return true;
    for (i = al.first; i <= al.last; i++)
    {
        long disc, track;

        if (tagcache_album_of(i) != row)
            continue;
        if (n == cap)
            break;  /* the rest go unsorted, after these */
        if (!tagcache_entry_numeric(i, tag_discnumber, &disc) || disc < 0)
            disc = 0;
        if (!tagcache_entry_numeric(i, tag_tracknumber, &track) || track < 0)
            track = 0;
        tracks[n].idx_id = i;
        tracks[n].key = ((disc & 0x7fff) << 16) | (track & 0xffff);
        n++;
    }
    qsort(tracks, n, sizeof(*tracks), compare_shuffle_tracks);

    for (int j = 0; j < n; j++)
        if (tagcache_retrieve(tcs, tracks[j].idx_id, tag_filename,
                              path, sizeof(path))
            && playlist_insert_context_add(context, path) < 0)
            return false;
    for (; i <= al.last; i++)
        if (tagcache_album_of(i) == row
            && tagcache_retrieve(tcs, i, tag_filename, path, sizeof(path))
            && playlist_insert_context_add(context, path) < 0)
            return false;
    return true;
}

/* [Shuffle Albums]: every album on this list, in a random order, each one
 * whole and in its own order. The albums are the database's album table rows,
 * so an album's tracks are read from RAM without a search per album. */
static int play_shuffled_albums(struct browser_context *c)
{
    static short rows[SHUFFLE_ALBUMS_MAX];
    struct tagcache_search tcs;
    struct playlist_insert_context context;
    struct tagcache_album al;
    struct shuffle_track *tracks;
    size_t bufsize = 0;
    int i, n = 0, seen = 0;
    int level = c->currextra;
    unsigned long last_tick;

    srand(current_tick);

    /* An album name several albums share, with no album artist above to
     * choose between them, stands for all of them. Past the cap, each album
     * replaces a kept one at random, so every album is equally likely in. */
    for (i = c->special_entry_count; i < c->filesindir; i++)
    {
        struct tagentry *e = browser_db_get_entry(c, i);
        int row, last;

        if (!e)
            break;
        row = table_album_row(level, e->extraseek);
        last = row;
        if (row < 0)
        {
            row = last = tagcache_album_find_name(e->extraseek);
            while (row >= 0 && tagcache_album_get(last + 1, &al)
                   && al.album_seek == e->extraseek)
                last++;
        }
        for (; row >= 0 && row <= last; row++, seen++)
        {
            if (n < SHUFFLE_ALBUMS_MAX)
                rows[n++] = row;
            else
            {
                int pick = rand() % (seen + 1);
                if (pick < SHUFFLE_ALBUMS_MAX)
                    rows[pick] = row;
            }
        }
    }
    if (n == 0)
        return -1;

    for (i = n - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        short t = rows[i];
        rows[i] = rows[j];
        rows[j] = t;
    }

    /* Claimed only now: paging the list in above borrows the same buffer */
    tracks = app_claim_buffer(&bufsize, "album shuffle");
    if (bufsize < sizeof(*tracks))
    {
        app_release_buffer("album shuffle");
        return -1;
    }
    if (playlist_create(NULL, NULL) < 0)
    {
        app_release_buffer("album shuffle");
        return -1;
    }
    playlist_set_from_artist(under_artist_level(c));
    if (!tagcache_search(&tcs, tag_filename))
    {
        app_release_buffer("album shuffle");
        return -1;
    }
    if (playlist_insert_context_create(NULL, &context, PLAYLIST_INSERT_LAST,
                                       false, false) < 0)
    {
        /* create() keeps the playlist lock even when it fails; release()
         * is the only thing that gives it back. */
        playlist_insert_context_release(&context);
        tagcache_search_finish(&tcs);
        app_release_buffer("album shuffle");
        return -1;
    }

    cpu_boost(true);
    last_tick = current_tick + HZ/2;
    splash_progress_set_delay(HZ / 2);
    for (i = 0; i < n; i++)
    {
        if (TIME_AFTER(current_tick, last_tick + HZ/4))
        {
            /* (voiced) */
            splash_progress(i, n, "%s (%s)", str(LANG_WAIT),
                            str(LANG_OFF_ABORT));
            if (action_userabort(TIMEOUT_NOBLOCK))
                break;
            last_tick = current_tick;
        }
        if (!insert_album_row(&tcs, &context, rows[i], tracks,
                              bufsize / sizeof(*tracks)))
            break;
        yield();
    }
    cpu_boost(false);

    playlist_insert_context_release(&context);
    tagcache_search_finish(&tcs);
    app_release_buffer("album shuffle");

    if (playlist_amount() <= 0)
        return -1;
    playlist_start(0, 0, 0);
    remember_loaded(c);
    return 0;
}

static int browser_db_play_folder(struct browser_context* c)
{
    logf( "%s", __func__);

    /* c->selected_item indexes the displayed list, whose head is the special
     * rows (<Random> on a track list). insert_all_playlist() drops those --
     * their extraseek doesn't resolve to a track -- so playlist position is the
     * display index less the special rows, and the same correction applies to
     * the track count used for the rescale below. head_rows, not
     * special_entry_count: on a long list loaded a page at a time, a page
     * after the first holds none of them. */
    int start_index = c->selected_item - head_rows;
    if (start_index < 0)
        start_index = 0;
    /* insert_all_playlist() turns a newest-first show round */
    else if (browser_db_counts_down(c))
        start_index = c->filesindir - head_rows - 1 - start_index;
    long album_seek, artist_seek;
    /* A book plays in order whatever Shuffle says */
    bool book = browser_db_is_spoken_list(c)
                || browser_db_get_book_album(c, c->selected_item,
                                             &album_seek, &artist_seek);

    if (playlist_create(NULL, NULL) < 0)
    {
        logf("Failed creating playlist\n");
        return -1;
    }

    /* Which artwork the "auto" WPS art source picks. Set after the create
     * above, which clears it. */
    playlist_set_from_artist(under_artist_level(c));

    if (!insert_all_playlist(c, NULL, false, PLAYLIST_INSERT_LAST, false))
        return -2;

    if (resume_armed)
    {
        /* Neither of the adjustments below: the index came from finding the
         * saved chapter in the playlist just built, and shuffling a book
         * would lose the thing being resumed. */
        int index = playlist_track_index(resume_pos.track, resume_pos.index);

        resume_armed = false;

        if (index >= 0 && resume_pos.left == BOOK_LEFT_ENDED)
        {
            index++;
            resume_pos.elapsed = 0;
            resume_pos.offset = 0;
            if (index >= playlist_amount())
                index = -1;
        }

        if (index >= 0)
        {
            playlist_start(index, resume_pos.elapsed, resume_pos.offset);
            remember_loaded(c);
            remember_played(c);
            return 0;
        }
    }

    int n = c->filesindir - head_rows;
    bool has_playlist_been_randomized = n > playlist_get_current()->max_playlist_size;
    if (has_playlist_been_randomized)
    {
        /* We need to recalculate the start index based on a percentage to put the user
        around its desired start position and avoid out of bounds */

        int percentage_start_index = 100 * start_index / n;
        start_index = percentage_start_index * playlist_get_current()->amount / 100;
    }

    if (global_settings.playlist_shuffle && !book)
    {
        start_index = playlist_shuffle(0, start_index);
        if (!global_settings.play_selected)
            start_index = 0;
    }

    playlist_start(start_index, 0, 0);
    remember_loaded(c); /* in case we return */
    remember_played(c);
    return 0;
}

static void remember_played(struct browser_context *c)
{
    played_created_tick = playlist_get_current()->created_tick;
    played_entries_crc = loaded_entries_crc;
    played_table = c->currtable;
    played_extra = c->currextra;
    played_level = c->dirlevel;
    played_si = csi;
}

static bool played_from(struct browser_context *c)
{
    return played_entries_crc != 0
        && playlist_get_current()->created_tick == played_created_tick
        && c->currtable == played_table && c->currextra == played_extra
        && c->dirlevel == played_level && csi == played_si
        && browser_db_data_crc(c) == played_entries_crc;
}

static struct tagentry* browser_db_get_entry(struct browser_context *c, int id)
{
    struct tagentry *entry;
    int realid = id - current_offset;

    /* Load the next chunk if necessary. */
    if (realid >= current_entry_count || realid < 0)
    {
        cpu_boost(true);
        if (retrieve_entries(c, MAX(0, id - (current_entry_count / 2)),
                             false) < 0)
        {
            logf("retrieve failed");
            cpu_boost(false);
            return NULL;
        }
        realid = id - current_offset;
        cpu_boost(false);
    }

    entry = get_entries(c);
    return &entry[realid];
}

char* browser_db_get_display_name(struct browser_context *c, int id,
                                  char* buf, size_t bufsize)
{
    char *name = browser_db_get_entry_name(c, id, buf, bufsize);
    int realid = id - current_offset;
    int year;

    /* A row named by a phrase comes back as the phrase rather than in buf,
     * and is never an album. */
    if (name != buf || !album_years_valid
        || realid < 0 || realid >= current_entry_count)
        return name;

    year = album_years(c)[realid];
    if (year > 0 && global_settings.album_show_year == ALBUM_YEAR_BEFORE)
    {
        char head[16];
        size_t n = snprintf(head, sizeof(head), "%d \xe2\x80\x93 ", year);
        size_t len = strlen(buf);

        if (n >= bufsize)
            return buf;
        if (len > bufsize - 1 - n)
            len = bufsize - 1 - n;
        memmove(buf + n, buf, len);
        memcpy(buf, head, n);
        buf[n + len] = '\0';
    }
    else if (year > 0)
    {
        size_t len = strlen(buf);

        snprintf(buf + len, bufsize - len, " \xe2\x80\x93 %d", year);
    }
    return buf;
}

char* browser_db_get_entry_name(struct browser_context *c, int id,
                                    char* buf, size_t bufsize)
{
    struct tagentry *entry = browser_db_get_entry(c, id);
    if (!entry)
        return NULL;

    unsigned char *name = entry->name;

    int lang_id = P2ID(name);
    logf("%s: '%s' id: %d\n", __func__,
         P2STR(name), lang_id);
    if (lang_id >= 0)
    {
        strmemccpy(buf,P2STR(name), bufsize);
        return entry->name;
    }

    strmemccpy(buf, entry->name, bufsize);
    return buf;
}


char *browser_db_get_title(struct browser_context* c)
{
    switch (c->currtable)
    {
        case TABLE_ROOT:
            logf("%s (ROOT) %s", __func__,  P2STR(menu->title));
            return P2STR(menu->title);

        case TABLE_NAVIBROWSE:
        case TABLE_ALLSUBENTRIES:
        case TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS:
            logf("%s (NAVI/ALLSUB) idx: %d %s", __func__,
                 c->currextra, current_title[c->currextra]);
            return current_title[c->currextra];
    }

    return "?";
}

/* True when this browse level is listing albums -- i.e. the rows that can carry
 * album art, and so the ones worth giving a taller row to. Kept here rather than
 * exposing csi/tagorder to callers. */
bool browser_db_is_album_list(struct browser_context* c)
{
    if (c->currtable != TABLE_NAVIBROWSE || !csi)
        return false;
    if (c->currextra < 0 || c->currextra >= csi->tagorder_count)
        return false;
    return csi->tagorder[shown_level(c->currextra)] == tag_album;
}

bool browser_db_is_spoken_list(struct browser_context* c)
{
    return c->currtable == TABLE_NAVIBROWSE && csi_mentions_spoken();
}

/* The album artist whose album of the name at 'album_seek' is a book, or -1 */
static long book_artist(long album_seek)
{
    struct tagcache_album al;

    for (int n = tagcache_album_find_name(album_seek);
         n >= 0 && tagcache_album_get(n, &al) && al.album_seek == album_seek;
         n++)
        if (al.spoken == al.tracks)
            return al.artist_seek;
    return -1;
}

bool browser_db_get_book_album(struct browser_context* c, int item,
                               long *album_seek, long *artist_seek)
{
    struct tagentry *entry;
    struct tagcache_album al;
    bool spoken = browser_db_is_spoken_list(c);

    /* Outside the Audiobooks browse too: a book Search opened lands in the
     * music lists, as every book does with Segregate Audiobooks off. There an
     * album name is a book only when every album of it is one; in the
     * Audiobooks browse when any is, as its list shows them. */
    if (item < c->special_entry_count
        || c->currtable != TABLE_NAVIBROWSE
        || !(entry = browser_db_get_entry(c, item)))
        return false;

    if (browser_db_is_album_list(c))
    {
        if (!(spoken ? row_has_book(tag_album, entry->extraseek, c->currextra)
                     : row_is_book(tag_album, entry->extraseek, c->currextra)))
            return false;
        *album_seek = entry->extraseek;
        *artist_seek = level_artist(c->currextra);
        if (*artist_seek < 0)
            *artist_seek = book_artist(entry->extraseek);
        return *artist_seek >= 0;
    }

    /* A track: the book is its album, if that is one */
    if (entry->newtable != TABLE_PLAYTRACK
        || !tagcache_album_get(tagcache_album_of(entry->extraseek), &al)
        || al.spoken != al.tracks)
        return false;
    *album_seek = al.album_seek;
    *artist_seek = al.artist_seek;
    return true;
}

bool browser_db_get_book(struct browser_context* c, int item,
                         char *buf, size_t buflen)
{
    long album_seek, artist_seek;

    return browser_db_get_book_album(c, item, &album_seek, &artist_seek)
           && book_resume_id_of(album_seek, artist_seek, buf, buflen);
}

/* True when this browse level is listing artists -- the rows that can carry
 * artist art, and so the ones worth a taller row. Covers every tag the default
 * menus group artists by: album-artist (the "Album Artist" menu and the
 * artist sublevels under Genre and Year), canonicalartist (the "Artist" menu)
 * and plain artist. */
bool browser_db_is_artist_list(struct browser_context* c)
{
    if (c->currtable != TABLE_NAVIBROWSE || !csi)
        return false;
    if (c->currextra < 0 || c->currextra >= csi->tagorder_count)
        return false;
    return is_artist_tag(csi->tagorder[shown_level(c->currextra)]);
}

/* True when the browse path down to the current level passes through an artist
 * level -- i.e. these rows were reached via one of the artist menus, or via
 * Artist Portraits, which enters under the "Album Artist" row's chain. Every
 * level up to and including the current one counts, so an artist row itself and
 * the albums and tracks below it all answer true, while the Album menu's
 * album -> title chain does not.
 *
 * Recorded on the playlist when one is built from here, for the "auto" WPS art
 * source. */
static bool under_artist_level(struct browser_context* c)
{
    if (c->currtable == TABLE_ROOT || !csi || album_via_artist_row)
        return false;

    for (int i = 0; i <= c->currextra && i < csi->tagorder_count; i++)
    {
        if (is_artist_tag(csi->tagorder[i]))
            return true;
    }

    return false;
}

bool browser_db_current_under_artist_level(void)
{
    return tc && under_artist_level(tc);
}

/* Resolve browse row `item` to a folder on disk: ask the tagcache for the first
 * track filed under that row's selection (ancestor levels -- genre, artist, ...
 * -- still filtered, so the right entry wins when two share a name), then take
 * its filename's folder, the key the art thumbnail cache hashes an album on.
 * False for a row with no retrievable track, or one at the volume root.
 *
 * This is a tagcache search, i.e. far too expensive to call per row per redraw;
 * callers are expected to cache the result. */
static bool browser_db_get_track_dir(struct browser_context* c, int item,
                                  char *buf, int buflen)
{
    struct tagcache_search tcs;
    char tcs_buf[TAGCACHE_BUFSZ];
    struct tagentry *entry;
    int level = c->currextra;
    bool ok = false;
    int i;

    entry = browser_db_get_entry(c, item);
    if (!entry)
        return false;

    if (!tagcache_search(&tcs, tag_filename))
        return false;

    for (i = 0; i < level; i++)
    {
        if (!TAGCACHE_IS_NUMERIC(csi->tagorder[i])
            && csi->result_seek[i] != SEEK_NO_FILTER)
            tagcache_search_add_filter(&tcs, csi->tagorder[i],
                                       csi->result_seek[i]);
    }
    tagcache_search_add_filter(&tcs, csi->tagorder[shown_level(level)],
                               entry->extraseek);

    if (tagcache_get_next(&tcs, tcs_buf, sizeof(tcs_buf)) && tcs.result)
    {
        /* Copy first, then truncate the COPY. tcs.result can point into shared
         * tagcache memory, so writing a NUL into it would corrupt the cache. */
        char *sep;
        strlcpy(buf, tcs.result, buflen);
        sep = strrchr(buf, '/');
        ok = sep && sep != buf;
        if (ok)
            *sep = '\0';        /* no trailing slash */
    }

    tagcache_search_finish(&tcs);
    return ok;
}

/* The album artist named as row 'seek' of a 'tag' list is, the name matched
 * without regard to case, as the database matches names. The artist table is
 * in seek order, which is name order because the album-artist tag file is
 * sorted that way, <Untagged> first: collate_cmp() order, or strcasecmp()
 * order in a database not rebuilt since names were collated, so a miss in
 * the first is looked for in the second. False when no album artist has the
 * name, and always without the RAM copy. A split album artist's row is all
 * of theirs (db_names_artist()). */
static bool artist_by_name(int tag, long seek, struct tagcache_artist *ar)
{
    char name[MAX_PATH], other[MAX_PATH];
    int part;

    if (tag == tag_albumartist && (part = db_names_index(seek)) >= 0)
        return db_names_artist(part, NULL, ar);
    if (tag == tag_albumartist)
        return tagcache_artist_get(tagcache_artist_find(seek), ar);
    if (!tagcache_seek_string(tag, seek, name, sizeof(name)))
        return false;

    for (int byte_order = 0; byte_order < 2; byte_order++)
    {
        int lo = 0, hi = tagcache_artist_count() - 1;

        while (lo <= hi)
        {
            int mid = (lo + hi) / 2;
            int cmp;

            if (!tagcache_artist_get(mid, ar))
                return false;
            if (!tagcache_seek_string(tag_albumartist, ar->seek,
                                      other, sizeof(other)))
                cmp = -1;
            else if (byte_order)
                cmp = strcasecmp(other, name);
            else
                cmp = collate_cmp(other, name);
            if (cmp == 0)
                return true;
            if (cmp < 0)
                lo = mid + 1;
            else
                hi = mid - 1;
        }
    }
    return false;
}

/* The plays of the album artist row 'seek' of a 'tag' list names. An artist
 * who is no album artist -- one who only guests -- has none. */
static int artist_plays(int tag, long seek)
{
    struct tagcache_artist ar;

    if (!artist_by_name(tag, seek, &ar))
        return 0;
    return MIN(ar.playcount, PLAYS_MAX);
}

/* The art key of a row: an artist's, by name, or that of an album
 * table_album_row() finds. 0 for any other row. */
static unsigned int table_art_hash(struct browser_context* c,
                                   const struct tagentry *entry)
{
    int level = shown_level(c->currextra);
    int tag = csi->tagorder[level];
    int n;

    if (is_artist_tag(tag))
    {
        struct tagcache_artist ar;
        char name[MAX_PATH];

        if (artist_by_name(tag, entry->extraseek, &ar))
            return ar.art_hash;
        return tagcache_seek_string(tag, entry->extraseek, name, sizeof(name))
               ? art_name_hash(name) : 0;
    }
    if (tag == tag_album)
    {
        struct tagcache_album al;
        n = table_album_row(level, entry->extraseek);
        return tagcache_album_get(n, &al) ? al.art_hash : 0;
    }
    return 0;
}

unsigned int browser_db_get_art_hash(struct browser_context* c, int item)
{
    char dir[MAX_PATH];
    struct tagentry *entry;
    unsigned int hash;
    bool album = browser_db_is_album_list(c);

    if (item < c->special_entry_count
        || (!album && !browser_db_is_artist_list(c))
        || !(entry = browser_db_get_entry(c, item)))
        return 0;
    hash = table_art_hash(c, entry);
    if (hash == 0 && album
        && browser_db_get_track_dir(c, item, dir, sizeof(dir)))
        hash = art_cache_dir_hash(dir);
    return hash;
}

unsigned int browser_db_get_artist_cover_hash(struct browser_context* c,
                                              int item)
{
    struct tagentry *entry;
    struct tagcache_artist ar;
    int tag;

    if (item < c->special_entry_count
        || !browser_db_is_artist_list(c)
        || !(entry = browser_db_get_entry(c, item)))
        return 0;
    tag = csi->tagorder[shown_level(c->currextra)];
    if (!is_artist_tag(tag) || !artist_by_name(tag, entry->extraseek, &ar))
        return 0;
    return ar.cover_hash;
}

/* ---- scoping a search to the selected row ------------------------------- */

enum browser_db_scope browser_db_current_scope(void)
{
    if (!tc || !csi || tc->selected_item < tc->special_entry_count)
        return BROWSER_DB_SCOPE_NONE;
    if (browser_db_is_album_list(tc))
        return BROWSER_DB_SCOPE_ALBUM;
    if (browser_db_is_artist_list(tc))
        return BROWSER_DB_SCOPE_ARTIST;
    return BROWSER_DB_SCOPE_NONE;
}

char *browser_db_current_entry_name(char *buf, size_t bufsize)
{
    if (!tc)
    {
        if (bufsize > 0)
            buf[0] = '\0';
        return buf;
    }
    return browser_db_get_entry_name(tc, tc->selected_item, buf, bufsize);
}

bool browser_db_current_filters(struct browser_db_filters *out)
{
    struct tagentry *entry;
    int level, i, n = 0;

    memset(out, 0, sizeof(*out));
    out->scope = browser_db_current_scope();
    if (out->scope == BROWSER_DB_SCOPE_NONE)
        return false;

    /* The one read of the browse row, and the reason a caller captures this
     * before borrowing memory: paging a chunk in borrows the app buffer. */
    entry = browser_db_get_entry(tc, tc->selected_item);
    if (!entry)
    {
        out->scope = BROWSER_DB_SCOPE_NONE;
        return false;
    }

    level = tc->currextra;
    for (i = 0; i < level && i < MAX_TAGS - 1; i++)
    {
        if (csi->result_seek[i] == SEEK_NO_FILTER)
            continue;
        out->tag[n] = csi->tagorder[i];
        out->seek[n] = csi->result_seek[i];
        n++;
    }

    /* The row itself last, so the levels read top to bottom. */
    out->tag[n] = csi->tagorder[shown_level(level)];
    out->seek[n] = entry->extraseek;
    out->count = n + 1;
    return true;
}

bool browser_db_add_filters(struct tagcache_search *tcs,
                            struct browser_db_filters *f)
{
    bool ok = true;

    for (int i = 0; i < f->count; i++)
    {
        if (TAGCACHE_IS_NUMERIC(f->tag[i]))
        {
            memset(&f->numeric[i], 0, sizeof(f->numeric[i]));
            f->numeric[i].tag = f->tag[i];
            f->numeric[i].type = clause_is;
            f->numeric[i].numeric = true;
            f->numeric[i].numeric_data = f->seek[i];
            ok = tagcache_search_add_clause(tcs, &f->numeric[i]) && ok;
        }
        else
            ok = tagcache_search_add_filter(tcs, f->tag[i], f->seek[i]) && ok;
    }

    return ok;
}

int browser_db_get_attr(struct browser_context* c)
{
    int attr = -1;
    switch (c->currtable)
    {
        case TABLE_NAVIBROWSE:
            if (csi->tagorder[c->currextra] == tag_title
                || csi->tagorder[c->currextra] == tag_virt_basename)
                attr = FILE_ATTR_AUDIO;
            else
                attr = ATTR_DIRECTORY;
            break;

        case TABLE_ALLSUBENTRIES:
        case TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS:
            attr = FILE_ATTR_AUDIO;
            break;

        default:
            attr = ATTR_DIRECTORY;
            break;
    }

    return attr;
}

/* Row 'id' if the page holding it is loaded, else NULL. Unlike
 * browser_db_get_entry() this never loads one: the skin asks of rows it is not
 * drawing, and a page load is a database search. */
static struct tagentry *loaded_entry(struct browser_context *c, int id)
{
    int realid = id - current_offset;

    if (realid < 0 || realid >= current_entry_count)
        return NULL;
    return &get_entries(c)[realid];
}

/* The level on screen as Remember List Positions names it: the menu, or the
 * search and the rows chosen on the way down to it */
static bool position_key(struct browser_context *c, const void **key,
                         uint32_t *sub)
{
    if (c->currtable == TABLE_ROOT)
    {
        *key = menu;
        *sub = 0;
        return menu != NULL;
    }
    if (!csi || (c->currtable != TABLE_NAVIBROWSE
                 && c->currtable != TABLE_ALLSUBENTRIES
                 && c->currtable != TABLE_ALLSUBENTRIES_SORTED_BY_ALBUMS))
        return false;
    *key = csi;
    *sub = crc_32(&c->currtable, sizeof(c->currtable), 0xffffffff);
    *sub = crc_32(&c->currextra, sizeof(c->currextra), *sub);
    *sub = crc_32(csi->result_seek, c->currextra * sizeof(csi->result_seek[0]),
                  *sub);
    return true;
}

/* The row is kept by what it is, so a list the database has changed under
 * still opens on it; by its place where it is a special row */
static void position_store(struct browser_context *c)
{
    const void *key;
    uint32_t sub;
    struct tagentry *e;

    if (c->selected_item < 0 || !position_key(c, &key, &sub))
        return;
    e = c->selected_item >= c->special_entry_count
        ? loaded_entry(c, c->selected_item) : NULL;
    list_memory_store(key, sub, c->selected_item, e ? e->extraseek : -1);
}

static void position_recall(struct browser_context *c, int count)
{
    const void *key;
    uint32_t sub;
    int item;
    long id;

    if (!position_key(c, &key, &sub)
        || !list_memory_recall(key, sub, &item, &id))
        return;
    if (id >= 0)
    {
        struct tagentry *e = get_entries(c);

        for (int i = 0; i < current_entry_count; i++)
            if (i + current_offset >= c->special_entry_count
                && e[i].extraseek == id)
            {
                c->selected_item = i + current_offset;
                return;
            }
    }
    if (item >= 0 && item < count)
        c->selected_item = item;
}

void browser_db_store_position(struct browser_context *c)
{
    position_store(c);
}

static bool menu_is_custom(int n)
{
    return n >= 0 && n < menu_count && menus[n] && menus[n]->custom;
}

enum list_row_kind browser_db_get_entry_kind(struct browser_context *c, int id)
{
    struct tagentry *entry;

    if (id < head_rows)
        return LIST_ROW_COMMAND;

    if (c->currtable != TABLE_ROOT)
        return browser_db_get_attr(c) == FILE_ATTR_AUDIO ? LIST_ROW_TRACK
                                                         : LIST_ROW_CONTAINER;

    /* A menu row opens a list of its own; the rest play, jump or search. One
     * from the user's own file says so instead, since a theme cannot know
     * its name. A row not loaded is taken for a menu, which most are. */
    entry = loaded_entry(c, id);
    if (!entry)
        return LIST_ROW_MENU;
    if (entry->customaction == ONPLAY_CUSTOMACTION_SHUFFLE_SONGS)
        return LIST_ROW_ACTION;
    switch (entry->newtable)
    {
        case TABLE_ROOT:
            return menu_is_custom(entry->extraseek) ? LIST_ROW_CUSTOM_MENU
                                                    : LIST_ROW_MENU;
        case TABLE_NAVIBROWSE:
            if (entry->customaction == ONPLAY_NO_CUSTOMACTION
                && menu_is_custom(c->currextra))
                return LIST_ROW_CUSTOM;
            return LIST_ROW_MENU;
        case TABLE_ALBUM_CHARTS:
        case TABLE_FEATURED_ARTISTS:
            return LIST_ROW_MENU;
        default:
            return LIST_ROW_ACTION;
    }
}

bool browser_db_entry_is_playing(struct browser_context *c, int id)
{
    struct mp3entry *id3;
    struct tagentry *entry;

    if (browser_db_get_entry_kind(c, id) != LIST_ROW_TRACK)
        return false;
    if (!(audio_status() & AUDIO_STATUS_PLAY)
        || (id3 = audio_current_track()) == NULL
        || browser_db_track_idx(id3) < 0)
        return false;

    entry = loaded_entry(c, id);
    return entry && entry->idx_id == browser_db_track_idx(id3);
}

int browser_db_episode_percent(int idx_id)
{
    long spoken, elapsed, length, plays;

    if (!tagcache_entry_numeric(idx_id, tag_virt_spoken, &spoken)
        || spoken != 2 || !db_spoken_kind_apart(2)
        || !tagcache_entry_numeric(idx_id, tag_lastelapsed, &elapsed)
        || !tagcache_entry_numeric(idx_id, tag_length, &length)
        || !tagcache_entry_numeric(idx_id, tag_playcount, &plays))
        return -1;
    if (elapsed > 0 && length > 0)
        return MAX(1, MIN(99, (int)((int64_t)elapsed * 100 / length)));
    return plays > 0 ? 100 : 0;
}

/* Play Unplayed's: the episodes it plays, in the order it plays them */
static char *unplayed_description(struct browser_context *c, char *buf,
                                  size_t size)
{
    size_t used = 0;
    int i;

    buf[0] = '\0';
    for (i = c->filesindir - 1; i >= c->special_entry_count; i--)
    {
        struct tagentry *e = browser_db_get_entry(c, i);
        const char *name;
        int n;

        if (!e || e->newtable != TABLE_PLAYTRACK
            || episode_state(e->idx_id) == EPISODES_FINISHED)
            continue;
        name = (const char *)P2STR((unsigned char *)e->name);
        n = snprintf(buf + used, size - used, "%s%s", used ? "\n" : "",
                     name);
        if (n < 0 || (size_t)n >= size - used)
            break;
        used += n;
    }
    return buf[0] ? buf : NULL;
}

char *browser_db_get_entry_description(struct browser_context *c, int id,
                                       char *buf, size_t size)
{
    struct tagentry *entry;

    if (id < c->special_entry_count)
    {
        entry = browser_db_get_entry(c, id);
        return entry && entry->newtable == TABLE_PLAY_UNPLAYED
               ? unplayed_description(c, buf, size) : NULL;
    }

    if (browser_db_get_entry_range(c, id) < 0
        || !(entry = browser_db_get_entry(c, id))
        || !tagcache_entry_string(entry->idx_id, tag_comment, buf, size)
        || !buf[0] || !strcmp(buf, UNTAGGED))
        return NULL;
    return buf;
}

bool browser_db_shows_episodes(struct browser_context *c)
{
    return c->currtable != TABLE_ROOT && csi_spoken_kind() == 2
           && browser_db_get_attr(c) == FILE_ATTR_AUDIO;
}

bool browser_db_episodes_have_notes(struct browser_context *c)
{
    static char notes[TAGCACHE_BUFSZ];
    int i;

    for (i = c->special_entry_count; i < c->filesindir; i++)
        if (browser_db_get_entry_description(c, i, notes, sizeof(notes)))
            return true;
    return false;
}

const char *browser_db_get_entry_value(struct browser_context *c, int id,
                                       char *buf, size_t size)
{
    struct tagentry *entry;
    unsigned long newest;
    int fresh;

    if (c->currtable != TABLE_NAVIBROWSE || csi_spoken_kind() != 2
        || csi->tagorder[c->currextra] != tag_album
        || id < c->special_entry_count
        || !(entry = browser_db_get_entry(c, id))
        || (fresh = show_episodes(entry->extraseek, EPISODES_NOT_STARTED,
                                  &newest)) == 0)
        return NULL;
    snprintf(buf, size, "%d", fresh);
    return buf;
}

/* Where a book was left, by album-table row. The resume file is read to
 * answer, so a few books' answers are kept until it is next written. */
struct book_left_cache {
    int row;                    /* -1 for an empty slot */
    long album_seek;            /* with row, so a reloaded table misses */
    unsigned writes;            /* book_resume_writes() when read */
    bool found;
    struct book_resume pos;
    int idx_id;                 /* pos.track's, or -1 */
};
static struct book_left_cache book_left[8] = {
    [0 ... 7] = { .row = -1 },
};

static const struct book_left_cache *book_left_of(int row,
                                                  const struct tagcache_album *al)
{
    struct book_left_cache *b = &book_left[row % ARRAYLEN(book_left)];
    char id[BOOK_ID_MAX];

    if (b->row == row && b->album_seek == al->album_seek
        && b->writes == book_resume_writes())
        return b;
    b->row = row;
    b->album_seek = al->album_seek;
    b->writes = book_resume_writes();
    b->found = book_resume_id_of(al->album_seek, al->artist_seek, id,
                                 sizeof(id))
               && book_resume_find(id, &b->pos);
    b->idx_id = b->found && b->pos.track ? tagcache_find_key(b->pos.track)
                                         : -1;
    return b;
}

/* %Lr of a book's track: how far through, 0 not started and 100 heard. From
 * the resume file, which keeps a book's place whatever Auto-Resume says:
 * the track it was left in by how far into it, a mark by hand for every
 * track, and any other track by whether it has been played. */
static int book_track_percent(int row, const struct tagcache_album *al,
                              int idx_id)
{
    const struct book_left_cache *b = book_left_of(row, al);
    long length, plays;

    if (!tagcache_entry_numeric(idx_id, tag_length, &length)
        || !tagcache_entry_numeric(idx_id, tag_playcount, &plays))
        return -1;
    if (b->found)
    {
        if (b->pos.left == BOOK_LEFT_FINISHED)
            return 100;
        if (b->pos.left == BOOK_LEFT_UNSTARTED)
            return 0;
        if (idx_id == b->idx_id)
        {
            if (b->pos.left == BOOK_LEFT_ENDED)
                return 100;
            if (length > 0)
                return MAX(1, MIN(99, (int)((int64_t)b->pos.elapsed * 100
                                            / length)));
        }
    }
    return plays > 0 ? 100 : 0;
}

/* The album-table row of a book kept apart by Segregate Audiobooks, or -1 */
static int book_row(int row, struct tagcache_album *al)
{
    if (row < 0 || !db_spoken_kind_apart(1) || !tagcache_album_get(row, al)
        || db_spoken_album_kind(al) != 1)
        return -1;
    return row;
}

/* A book row's only track, or -1: a book in chapters says how far through
 * on its chapters instead */
static int book_single_track(int row, const struct tagcache_album *al)
{
    int i, idx_id = -1;

    for (i = al->first; i <= al->last; i++)
        if (tagcache_album_of(i) == row)
        {
            if (idx_id >= 0)
                return -1;
            idx_id = i;
        }
    return idx_id;
}

int browser_db_get_entry_range(struct browser_context *c, int id)
{
    struct tagcache_album al;
    struct tagentry *entry;
    int row, idx_id;

    if (id < c->special_entry_count || !(entry = loaded_entry(c, id)))
        return -1;
    if (browser_db_get_entry_kind(c, id) == LIST_ROW_TRACK)
    {
        row = book_row(tagcache_album_of(entry->idx_id), &al);
        return row >= 0 ? book_track_percent(row, &al, entry->idx_id)
                        : browser_db_episode_percent(entry->idx_id);
    }
    if (c->currtable != TABLE_NAVIBROWSE
        || csi->tagorder[c->currextra] != tag_album
        || csi_spoken_kind() != 1
        || (row = book_row(table_album_row(c->currextra, entry->extraseek),
                           &al)) < 0
        || (idx_id = book_single_track(row, &al)) < 0)
        return -1;
    return book_track_percent(row, &al, idx_id);
}

long browser_db_row_length(struct browser_context *c, int row)
{
    struct tagentry *e = loaded_entry(c, row);
    long v;

    if (row < c->special_entry_count || !e || e->newtable != TABLE_PLAYTRACK
        || !tagcache_entry_numeric(e->idx_id, tag_length, &v) || v < 0)
        return 0;
    return v;
}

int browser_db_row_disc(struct browser_context *c, int row)
{
    struct tagentry *e = loaded_entry(c, row);
    long v;

    if (row < c->special_entry_count || !e || e->newtable != TABLE_PLAYTRACK
        || !tagcache_entry_numeric(e->idx_id, tag_discnumber, &v) || v < 0)
        return 0;
    return v;
}

int browser_db_get_icon(struct browser_context* c)
{
    int icon = Icon_Folder;

    if (browser_db_get_attr(c) == FILE_ATTR_AUDIO)
        icon = Icon_Audio;

    return icon;
}

