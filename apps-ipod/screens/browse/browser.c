/***************************************************************************
 * Original code from RockBox
 * was: apps/tree.c
 * Copyright (C) 2002 Daniel Stenberg
 * GNU General Public License (version 2+)
 *
 * The file browser screen. Owns the browser_context (current directory,
 * selection, filter), the browse loop, and dispatch into the database
 * browser or a viewer.
 *
 * The list widget does not hold the directory. It asks for one item at a
 * time through the callbacks near the top -- name, icon, colour, album art,
 * voice -- each taking a selected_item index that this file resolves against
 * the cached directory entries. That cache is a buflib allocation shared with
 * the database browser, which is why it is taken and released around use
 * (browser_lock_cache) and why it has a move_callback.
 *
 * dirbrowse() is the screen's event loop and the file's centre of gravity.
 *
 * Parts, in order:
 *   - browser_context accessors and directory-entry lookup
 *   - the list callbacks: filename, colour, icon, album art, voice
 *   - album art slots for the browsing screen, and the store's move callback
 *   - init, cache locking, and the directory cache's move callback
 *   - update_dir(): reading a directory into the cache and configuring the list
 *   - current-file and current-directory tracking, including getcwd wrapping
 *   - dirbrowse(): the browse loop and its actions
 *   - rockbox_browse(): the entry point other screens call
 *   - resuming a playlist at a place, playing a file or directory, and
 *     flush/restore
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include "string-extra.h"
#include "panic.h"
#include "rbpaths.h"

#include "system/applimits.h"
#include "dir.h"
#include "file.h"
#include "lcd.h"
#include "font.h"
#include "button.h"
#include "kernel.h"
#include "usb.h"
#include "usb_core.h"    /* usb_core_host_wrote_storage */
#include "browser.h"
#include "audio.h"
#include "playlist/playlist.h"
#include "widgets/menu.h"
#include "skin/skin_engine.h"
#include "skin/statusbar_skinned.h"
#include "settings/settings.h"
#include "debug.h"
#include "storage.h"
#include "rolo.h"
#include "draw/icon_bitmaps.h"
#include "lang.h"
#include "widgets/keyboard.h"
#include "screens/context_menu.h"
#include "core_alloc.h"
#include "draw/img_filter.h"   /* the row chain the skin hands down */
#include "draw/transition.h"
#include "system/format_time.h"   /* %LH(length) */
#include "skin/custom_tokens.h"   /* %LH's fields */
#include "metadata/art_cache.h"
#include "power.h"
#include "input/action.h"
#include "speech/talk.h"
#include "files/filetypes.h"
#include "system/app_util.h"
#include "system/activity.h"   /* ui_set_working -- the status-bar busy indicator */
#include "audio/sound_feedback.h"
#include "system/shutdown.h"
#include "system/strutil.h"
#include "pathfuncs.h"
#include "browser_disk.h"
#include "browser_db.h"
#include "rtc.h"
#include "dircache.h"
#include "database/tagcache.h"
#include "database/path_key.h"
#include "widgets/yesno.h"
#include "eeprom_settings.h"
#include "playlist/catalog.h"

/* gui api */
#include "widgets/list.h"
#include "widgets/list_select.h"
#include "widgets/splash.h"
#include "files/file_ops.h"   /* the ticked rows' Delete */
#include "screens/playback/quick_screen.h"
#include "screens/shortcuts.h"
#include "system/appevents.h"

#include "root_menu.h"

static struct gui_synclist browser_lists;

/* I put it here because other files doesn't use it yet,
 * but should be elsewhere since it will be used mostly everywhere */
static struct browser_context tc;

char lastfile[MAX_PATH];
static char lastdir[MAX_PATH];
static int lasttable, lastextra;

static bool reload_dir = false;

/* The Playlists catalogue's row at list position 'pos', or -1 for a playlist
 * file or any other list */
static int catalog_row_at(int pos)
{
    struct entry *e;

    if (pos < 0 || pos >= tc.special_entry_count)
        return -1;
    e = browser_get_entry_at(&tc, pos);
    return e ? browser_disk_catalog_row(&tc, e->attr) : -1;
}

/* The row being carried: the catalogue's, or Music's, Audiobooks' or
 * Podcasts' (browser_db.c) */
static int carried_row_at(int pos)
{
    if (layout_carried() == browser_disk_catalog_layout())
        return catalog_row_at(pos);
    return browser_db_layout_row_at(&tc, pos);
}

/* Both lists' rows come from their layouts, so a reload redraws them in its
 * order */
static void carried_rebuild(void)
{
    reload_dir = true;
}

static bool start_wps = false;
static int curr_context = false;/* id3db or tree*/

static int dirbrowse(void);
static int browser_play_dirname(char* name);
static int browser_play_filename(char *dir, char *file, int attr);
static void say_filetype(int attr);

struct entry* browser_get_entries(struct browser_context *t)
{
    return core_get_data(t->cache.entries_handle);
}

struct entry* browser_get_entry_at(struct browser_context *t, int index)
{
    if(index < 0 || index >= t->cache.max_entries)
        return NULL; /* no entry */
    struct entry* entries = browser_get_entries(t);
    return &entries[index];
}

static struct entry *get_valid_entry(const char* funcname,
                                     struct browser_context *t, int index)
{
    struct entry *entry = browser_get_entry_at(t, index);
    if (!entry)
        panicf("Invalid tree entry %s", funcname);
    /*DEBUGF("%s tc: %x idx: %d\n", funcname, t, index);*/
    return entry;
}

static bool ext_stripit(bool isdir, int attr, int dirfilter)
{
    if((dirfilter != SHOW_ID3DB) && !isdir)
    {
        switch(global_settings.show_filename_ext)
        {
            case 0:
                /* show file extension: off */
                return true;
                break;
            case 1:
                /* show file extension: on */
                break;
            case 2:
                /* show file extension: only unknown types */
                return filetype_supported(attr);
            case 3:
            default:
                /* show file extension: only when viewing all */
                return (dirfilter != SHOW_ALL);
        }
    }
    return false;
}

static const char* browser_get_filename(int selected_item, void *data,
                                     char *buffer, size_t buffer_len)
{
    struct browser_context * local_tc=(struct browser_context *)data;
    char *name;
    int attr=0;
    bool id3db = *(local_tc->dirfilter) == SHOW_ID3DB;

    if (id3db)
    {
        return browser_db_get_display_name(&tc, selected_item, buffer,
                                           buffer_len);
    }
    else
    {
        struct entry *entry = get_valid_entry(__func__, local_tc, selected_item);
        name = entry->name;
        attr = entry->attr;
    }

    if(ext_stripit((attr & ATTR_DIRECTORY), attr, *(local_tc->dirfilter)))
    {
        return(strip_extension(buffer, buffer_len, name));
    }
    return(name);
}

static int browser_get_filecolor(int selected_item, void * data)
{
    if (*tc.dirfilter == SHOW_ID3DB)
        return -1;
    struct browser_context * local_tc=(struct browser_context *)data;
    struct entry *entry = get_valid_entry(__func__, local_tc, selected_item);

    return filetype_get_color(entry->name, entry->attr);
}

static enum themable_icons browser_get_fileicon(int selected_item, void * data)
{
    struct browser_context * local_tc=(struct browser_context *)data;
    bool id3db = *(local_tc->dirfilter) == SHOW_ID3DB;
    if (id3db) {
        return browser_db_get_icon(&tc);
    }
    else
    {
        struct entry *entry = get_valid_entry(__func__, local_tc, selected_item);
        int masked = entry->attr & FILE_ATTR_MASK;

        /* The Search row is not a file type, so the registry filetype_get_icon
         * consults has no entry for it and the row would draw blank. Which
         * icon follows the browse, the same way the row's destination does:
         * the catalogue searches playlists, everything else searches files.
         *
         * Only themes that draw their own icon column override this -- Scrim
         * tests for the row by name in its .sbs and uses a search glyph. The
         * rest fall through to here. */
        if (masked == FILE_ATTR_SEARCH)
            return (*local_tc->dirfilter == SHOW_M3U) ? Icon_Playlist
                                                      : Icon_Folder;

        /* The Moods, Journeys, Decades, Genres and On Repeat rows are not
         * file types either. All but On Repeat open a list, and On Repeat
         * plays at once, as a saved playlist does; all take the playlist
         * icon, which the themes that draw a chevron key it on. Scrim and
         * Scrim_p override the glyph by name. */
        if (masked == FILE_ATTR_MOODS || masked == FILE_ATTR_JOURNEYS
            || masked == FILE_ATTR_ON_REPEAT || masked == FILE_ATTR_DECADES
            || masked == FILE_ATTR_GENRES || masked == FILE_ATTR_RADIO
            || masked == FILE_ATTR_BUILD)
            return Icon_Playlist;

        return filetype_get_icon(entry->attr);
    }
}

static enum list_row_kind browser_get_kind(int selected_item, void * data)
{
    struct browser_context * local_tc=(struct browser_context *)data;
    struct entry *entry;
    int masked;

    if (*local_tc->dirfilter == SHOW_ID3DB)
        return browser_db_get_entry_kind(&tc, selected_item);

    entry = get_valid_entry(__func__, local_tc, selected_item);
    masked = entry->attr & FILE_ATTR_MASK;
    if (entry->attr & ATTR_DIRECTORY)
        return LIST_ROW_CONTAINER;
    if (file_attr_is_row(masked))
        return LIST_ROW_COMMAND;
    if (masked == FILE_ATTR_AUDIO)
        return LIST_ROW_TRACK;
    return LIST_ROW_FILE;
}

static const char *browser_get_value(int selected_item, void *data,
                                     char *buf, size_t size)
{
    struct browser_context * local_tc=(struct browser_context *)data;

    if (*local_tc->dirfilter == SHOW_ID3DB)
        return browser_db_get_entry_value(&tc, selected_item, buf, size);
    return NULL;
}

static int browser_get_range(int selected_item, void * data)
{
    struct browser_context * local_tc=(struct browser_context *)data;

    if (*local_tc->dirfilter == SHOW_ID3DB)
        return browser_db_get_entry_range(&tc, selected_item);
    return -1;
}

/* Set only on a database list of several discs */
static int browser_get_disc(int selected_item, void * data)
{
    return browser_db_row_disc((struct browser_context *)data, selected_item);
}

static long browser_get_length(int selected_item, void * data)
{
    return browser_db_row_length((struct browser_context *)data,
                                 selected_item);
}

static const char *browser_get_description(int selected_item, void *data,
                                           char *buf, size_t size)
{
    struct browser_context * local_tc=(struct browser_context *)data;

    if (*local_tc->dirfilter == SHOW_ID3DB)
        return browser_db_get_entry_description(&tc, selected_item, buf,
                                                size);
    return NULL;
}

static bool browser_is_playing(int selected_item, void * data)
{
    struct browser_context * local_tc=(struct browser_context *)data;
    struct mp3entry *id3;
    struct entry *entry;
    char path[MAX_PATH];
    size_t len;

    if (*local_tc->dirfilter == SHOW_ID3DB)
        return browser_db_entry_is_playing(&tc, selected_item);

    if (!(audio_status() & AUDIO_STATUS_PLAY)
        || (id3 = audio_current_track()) == NULL)
        return false;

    entry = get_valid_entry(__func__, local_tc, selected_item);
    if ((entry->attr & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return false;

    len = strlen(local_tc->currdir);
    snprintf(path, sizeof(path), "%s%s%s", local_tc->currdir,
             len && local_tc->currdir[len - 1] == '/' ? "" : "/", entry->name);
    /* Without the volume ("/<HDD0>"), which a folder entered from the root
     * carries and a track queued by another route may not. */
    return strcmp(path_key_strip(path), path_key_strip(id3->path)) == 0;
}

/* Album art for database album rows, drawn by the skin's %La tag.
 *
 * Resolving one row can cost a tagcache search (browser_db_get_art_hash) plus a
 * file read, and the skin asks for every visible row on every redraw -- so a few
 * decoded thumbnails are kept, keyed by list item, and thrown away whenever the
 * list reloads. A miss simply returns NULL: thumbnails are produced in the
 * background, so a row just has no cover until the cache catches up. */
#define TREE_AA_SLOTS 8

/* The largest cached size a row will be given. It keeps the 300px "wps" entry
 * out of reach -- that is a 180KB read per slot to draw a thumbnail -- and
 * leaves room for a larger row size to be added to art_sizes[] without this
 * needing to know about it. */
#define TREE_AA_MAX_DIM 64

static int browser_aa_handle = -1;     /* pixel store for the slots */
static int browser_aa_dim;             /* edge of the size currently loaded */
static int browser_aa_size_idx = -1;   /* which art_sizes[] entry that is */
static int browser_aa_victim;               /* round-robin replacement */
static struct bitmap browser_aa_bm;         /* handed back; points into the store */

/* browser_aa_bm.data is a raw address inside the store, and the skin engine
 * holds it across work that yields: %La stashes the bitmap while the line's
 * tags are evaluated and blits it only after write_line(), which draws the
 * row's text and reads any glyph it has not cached from disk. A core_alloc()
 * on the artwork or index thread during that yield compacts the pool, and an
 * ops-less allocation is one buflib moves without telling anyone -- so the
 * blit would read from where the store used to be.
 *
 * Moving it is fine; losing track of it is not. The store holds pixels and
 * nothing that points within itself, and the slot table is keyed by item
 * rather than by address, so the one pointer that has to follow the block is
 * this one. Pinning instead would work but leaves 64K immovable in the middle
 * of the pool for as long as the browser is up. */
static int browser_aa_move_callback(int handle, void *current, void *new)
{
    (void)handle;
    if (browser_aa_bm.data)
        browser_aa_bm.data += (char *)new - (char *)current;
    return BUFLIB_CB_OK;
}

static struct buflib_callbacks browser_aa_ops = {
    .move_callback = browser_aa_move_callback,
    .shrink_callback = NULL,
};

/* A slot holds one item drawn one way. The size and the treatment are part of
 * the key because a skin can ask for either per row config, and a slot loaded
 * under one must never be handed back for another. */
static struct {
    int      item;          /* -1 when empty */
    int      dim;
    int      w, h;          /* the thumbnail's own: a book cover is narrower */
    uint32_t filter_hash;
} browser_aa_slot[TREE_AA_SLOTS];

/* Items that resolved to no art hash, which stays true until the list
 * reloads: finding that out costs a filtered search and a disk read, which a
 * redraw must not repeat for every such row in view. */
#define TREE_AA_NO_HASH 16
static int browser_aa_no_hash[TREE_AA_NO_HASH];
static int browser_aa_no_hash_next;

static void browser_aa_reset(void)
{
    for (int i = 0; i < TREE_AA_SLOTS; i++)
        browser_aa_slot[i].item = -1;
    browser_aa_victim = 0;
    for (int i = 0; i < TREE_AA_NO_HASH; i++)
        browser_aa_no_hash[i] = -1;
    browser_aa_no_hash_next = 0;
}

/* After the list reloads. Its rows' slots are keyed by position, which has
 * moved; the album header's is keyed by album-table row, which holds until
 * the database changes, and is kept so the cover is not read again. */
static void browser_aa_reset_rows(void)
{
    static int32_t seen_commit = -1;
    static uint32_t seen_generation;
    bool db_same = tagcache_commit_id() == seen_commit
                   && tagcache_generation() == seen_generation;

    seen_commit = tagcache_commit_id();
    seen_generation = tagcache_generation();
    for (int i = 0; i < TREE_AA_SLOTS; i++)
        if (!db_same || browser_aa_slot[i].item >= 0)
            browser_aa_slot[i].item = -1;
    for (int i = 0; i < TREE_AA_NO_HASH; i++)
        browser_aa_no_hash[i] = -1;
    browser_aa_no_hash_next = 0;
}

void browser_albumart_invalidate(void)
{
    browser_aa_reset();
}

/* Bytes one slot occupies. Fixed at the ceiling rather than following the size
 * in use: the store is core_alloc'd, so resizing it on every move between two
 * lists asking for different sizes would shrink the audio buffer and force a
 * rebuffer each time. A smaller thumbnail simply uses part of its slot. */
static size_t browser_aa_slot_bytes(void)
{
    return (size_t)TREE_AA_MAX_DIM * TREE_AA_MAX_DIM * FB_DATA_SZ;
}

/* The cached size to draw a row of `want` pixels with: the largest row size
 * that fits inside it. The draw is 1:1 and the viewport only clips, so a
 * larger one would crop the cover rather than shrink it.
 *
 * Falls back to the smallest row size when nothing fits, which is what makes a
 * theme whose art viewport is tiny draw something rather than nothing. */
static int browser_aa_pick_size(int want)
{
    int best = -1, best_dim = 0, smallest = -1, smallest_dim = 0;

    for (int i = 0; i < art_cache_num_sizes(); i++)
    {
        int dim = art_cache_size_dim(i);

        if (art_cache_size_layout(i) != AA_ROWS || dim > TREE_AA_MAX_DIM)
            continue;
        if (smallest < 0 || dim < smallest_dim)
            smallest = i, smallest_dim = dim;
        if (dim <= want && dim > best_dim)
            best = i, best_dim = dim;
    }
    return best >= 0 ? best : smallest;
}

static bool browser_aa_ready(int want)
{
    int idx = browser_aa_pick_size(want);

    if (idx < 0)
        return false;

    if (idx != browser_aa_size_idx)
    {
        browser_aa_size_idx = idx;
        browser_aa_dim = art_cache_size_dim(idx);
        browser_aa_reset();   /* every slot holds the old size */
    }

    if (browser_aa_handle <= 0)
    {
        browser_aa_handle = core_alloc_ex(TREE_AA_SLOTS * browser_aa_slot_bytes(),
                                          &browser_aa_ops);
        if (browser_aa_handle <= 0)
            return false;   /* no memory right now; try again next redraw */
        browser_aa_reset();
    }
    return true;
}

/* Read a cached thumbnail into `slot`: a small header followed by native pixels
 * (see art_cache.h). The read yields, so the store is pinned across it rather
 * than trusting a pointer taken beforehand.
 *
 * Copied in whole, so it has to be stored the way it is drawn: rows. The list
 * size is (art_sizes.h), but that is checked rather than assumed -- a size
 * stored by columns would otherwise load without complaint and draw mirrored.
 * A thumbnail fitted at its own shape, a book's cover, has one side at the
 * size and the other short of it. */
static bool browser_aa_load(const char *path, int slot,
                            const struct img_filter *filter)
{
    struct art_cache_header hdr;
    /* Where the slot starts. It differs from what the thumbnail occupies
     * whenever the size in use is below the ceiling the store was cut for,
     * and reading with the wrong one lands every slot but the first on top
     * of its neighbour. */
    size_t stride = browser_aa_slot_bytes();
    size_t bytes;
    bool ok = false;
    int fd = open(path, O_RDONLY);

    if (fd < 0)
        return false;

    if (read(fd, &hdr, sizeof(hdr)) == (ssize_t)sizeof(hdr) &&
        hdr.magic == ART_CACHE_MAGIC &&
        hdr.version == ART_CACHE_FORMAT_VERSION &&
        hdr.layout == AA_ROWS &&
        hdr.width > 0 && hdr.height > 0 &&
        hdr.width <= browser_aa_dim && hdr.height <= browser_aa_dim &&
        (hdr.width == browser_aa_dim || hdr.height == browser_aa_dim))
    {
        char *store = core_get_data_pinned(browser_aa_handle);

        bytes = (size_t)hdr.width * hdr.height * FB_DATA_SZ;
        ok = read(fd, store + (size_t)slot * stride, bytes) == (ssize_t)bytes;
        if (ok && filter)
            img_filter_apply_banded((fb_data *)(store + (size_t)slot * stride),
                                    hdr.width, hdr.height, filter);
        core_put_data_pinned(store);
        browser_aa_slot[slot].w = hdr.width;
        browser_aa_slot[slot].h = hdr.height;
    }

    close(fd);
    return ok;
}

const struct bitmap *browser_art_row(int selected_item, void *data,
                                     browser_art_hash_fn *get_hash,
                                     struct dim *size,
                                     const struct img_filter *filter,
                                     uint32_t filter_hash)
{
    char aat[MAX_PATH];
    unsigned int hash;
    int slot;
    /* The shorter edge: a row viewport is not always square, and the cover has
     * to fit the tighter of the two or it is cropped. */
    int want = size ? MIN(size->width, size->height) : TREE_AA_MAX_DIM;

    static unsigned seen_generation;
    unsigned generation = art_cache_generation();
    if (generation != seen_generation && !art_cache_is_busy())
    {
        browser_aa_reset();
        seen_generation = generation;
    }
    if (!browser_aa_ready(want))
        return NULL;

    for (slot = 0; slot < TREE_AA_SLOTS; slot++)
        if (browser_aa_slot[slot].item == selected_item &&
            browser_aa_slot[slot].dim == browser_aa_dim &&
            browser_aa_slot[slot].filter_hash == filter_hash)
            goto hit;

    for (slot = 0; slot < TREE_AA_NO_HASH; slot++)
        if (browser_aa_no_hash[slot] == selected_item)
            return NULL;

    hash = get_hash(selected_item, data);
    if (hash == 0)
    {
        /* Not recorded while the RAM copy may still load: an artist row
         * resolves through it, so its miss until then is not the answer. */
        if (tagcache_is_in_ram() || tagcache_ram_refused())
        {
            browser_aa_no_hash[browser_aa_no_hash_next] = selected_item;
            browser_aa_no_hash_next =
                (browser_aa_no_hash_next + 1) % TREE_AA_NO_HASH;
        }
        return NULL;
    }

    /* Both kinds of row want the placeholder returned transparently, so a row
     * with no art still fills its viewport; album and artist rows share one. */
    if (!art_cache_lookup_hash(hash, browser_aa_size_idx, aat, sizeof(aat), NULL))
        return NULL;    /* no art and no placeholder generated yet */

    slot = browser_aa_victim;
    browser_aa_victim = (browser_aa_victim + 1) % TREE_AA_SLOTS;
    browser_aa_slot[slot].item = -1;    /* in case the load fails partway */

    if (!browser_aa_load(aat, slot, filter))
        return NULL;
    browser_aa_slot[slot].item = selected_item;
    browser_aa_slot[slot].dim = browser_aa_dim;
    browser_aa_slot[slot].filter_hash = filter_hash;

hit:
    browser_aa_bm.width  = browser_aa_slot[slot].w;
    browser_aa_bm.height = browser_aa_slot[slot].h;
    browser_aa_bm.format = FORMAT_NATIVE;
    browser_aa_bm.data   = (unsigned char *)core_get_data(browser_aa_handle) +
                        (size_t)slot * browser_aa_slot_bytes();
    /* The size actually drawn, which the renderer clips to its viewport. */
    if (size)
    {
        size->width = browser_aa_bm.width;
        size->height = browser_aa_bm.height;
    }
    return &browser_aa_bm;
}

/* An artist with no photograph takes their latest album's cover, and an
 * author their latest book's, when asked; an album with no cover keeps the
 * placeholder either way. */
static unsigned int browser_row_art_hash(int selected_item, void *data)
{
    struct browser_context *c = (struct browser_context *)data;
    unsigned int hash = browser_db_get_art_hash(c, selected_item);
    unsigned int cover;
    char aat[MAX_PATH];
    bool is_fallback;

    if (hash
        && (browser_db_is_spoken_list(c) ? global_settings.db_author_cover
                                         : global_settings.db_artist_cover)
        && art_cache_lookup_hash(hash, browser_aa_size_idx, aat, sizeof(aat),
                                 &is_fallback)
        && is_fallback
        && (cover = browser_db_get_artist_cover_hash(c, selected_item)))
        hash = cover;
    return hash;
}

unsigned int browser_artist_art_hash(unsigned int own, unsigned int cover)
{
    char aat[MAX_PATH];
    bool is_fallback;

    if (own && cover && global_settings.db_artist_cover
        && art_cache_lookup_hash(own, browser_aa_size_idx, aat, sizeof(aat),
                                 &is_fallback)
        && is_fallback)
        return cover;
    return own;
}

static const struct bitmap *browser_get_albumart(int selected_item, void * data,
                                              struct dim *size,
                                              const struct img_filter *filter,
                                              uint32_t filter_hash)
{
    struct browser_context *local_tc = (struct browser_context *)data;

    if (selected_item < local_tc->special_entry_count)
        return NULL;
    return browser_art_row(selected_item, data, browser_row_art_hash,
                           size, filter, filter_hash);
}


static int browser_voice_cb(int selected_item, void * data)
{
    struct browser_context * local_tc=(struct browser_context *)data;
    unsigned char *name;
    int attr=0;
    int customaction = ONPLAY_NO_CUSTOMACTION;
    bool id3db = *(local_tc->dirfilter) == SHOW_ID3DB;
    char buf[AVERAGE_FILENAME_LENGTH*2];

    if (id3db)
    {
        attr = browser_db_get_attr(local_tc);
        name = browser_db_get_entry_name(local_tc, selected_item, buf, sizeof(buf));
        customaction = browser_db_get_custom_action(local_tc);

        /* See if name is an encoded ID, if it is, then speak it normally */
        int lang_id = P2ID(name);
        /*debugf("%s Found name %s id %d\n", __func__, P2STR(name), lang_id);*/
        if (lang_id >= 0) {
            if (global_settings.talk_menu)
                talk_id(lang_id, true);
            return 0;
        }

        /* Otherwise it is a custom "header" or a database entry, which only
           the synthesiser can say. */
        talk_text((char *)name, true);
        return 0;
    }
    else
    {
        struct entry *entry = get_valid_entry(__func__, local_tc, selected_item);
        name = entry->name;
        attr = entry->attr;
    }
    bool is_dir = (attr & ATTR_DIRECTORY);
    bool did_clip = false;
    /* First the .talk clip case */
    if(is_dir)
    {
        if(global_settings.talk_dir_clip)
        {
            did_clip = true;
            if (browser_play_dirname(name) <= 0)
                /* failed, not existing */
                did_clip = false;
        }
    } else { /* it's a file */
        if (global_settings.talk_file_clip && (attr & FILE_ATTR_THUMBNAIL))
        {
            did_clip = true;
            if (browser_play_filename(local_tc->currdir, name, attr) <= 0)
                /* failed, not existing */
                did_clip = false;
        }
    }
    bool spell_name = (customaction == ONPLAY_CUSTOMACTION_FIRSTLETTER);
    if(!did_clip)
    {
        /* say the number or spell if required or as a fallback */
        switch (is_dir ? global_settings.talk_dir : global_settings.talk_file)
        {
        case 1: /* as numbers */
            talk_id(is_dir ? VOICE_DIR : VOICE_FILE, false);
            talk_number(selected_item+1        - (is_dir ? 0 : local_tc->dirsindir),
                        true);
            break;
        case 2: /* spelled */
            talk_shutup();
            if(global_settings.talk_filetype)
            {
                if(is_dir)
                    talk_id(VOICE_DIR, true);
            }
            spell_name = true;
            break;
        }
    }

    if(global_settings.talk_filetype && !is_dir
       && *local_tc->dirfilter < NUM_FILTER_MODES)
    {
        say_filetype(attr);
    }

    /* spell name AFTER voicing filetype */
    if (spell_name) {
            bool stripit = ext_stripit(is_dir, attr, *(local_tc->dirfilter));
            char *ext = NULL;

            /* Don't spell the extension if it's not displayed */

            if (stripit) {
                ext = strrchr(name, '.');
                if (ext)
                    *ext = 0;
            }

        talk_name(name, true);

        if (stripit && ext)
            *ext = '.';
    }

    return 0;
}

bool check_rockboxdir(void)
{
    if(!dir_exists(ROCKBOX_DIR))
    {   /* No need to localise this message.
           If .rockbox is missing, it wouldn't work anyway */
        FOR_NB_SCREENS(i)
            screens[i].clear_display();
        splash(HZ*2, "No .rockbox directory");
        FOR_NB_SCREENS(i)
            screens[i].clear_display();
        splash(HZ*2, "Installation incomplete");
        return false;
    }
    return true;
}

/* do this really late in the init sequence */
void browser_init(void)
{
    check_rockboxdir();
    strcpy(tc.currdir, "/");
}

struct browser_context* browser_get_context(void)
{
    return &tc;
}

void browser_lock_cache(struct browser_context *t)
{
    core_pin(t->cache.name_buffer_handle);
    core_pin(t->cache.entries_handle);
}

void browser_unlock_cache(struct browser_context *t)
{
    core_unpin(t->cache.name_buffer_handle);
    core_unpin(t->cache.entries_handle);
}

/*
 * Returns the position of a given file in the current directory
 * returns -1 if not found
 */
static int browser_get_file_position(char * filename)
{
    int i, ret = -1;/* no file match, return undefined */

    browser_lock_cache(&tc);
    struct entry *entries = browser_get_entries(&tc);

    /* use lastfile to determine the selected item (default=0) */
    for (i=0; i < tc.filesindir; i++)
    {
        if (!strcasecmp(entries[i].name, filename))
        {
            ret = i;
            break;
        }
    }
    browser_unlock_cache(&tc);
    return(ret);
}

/* Whether the browse level currently on screen draws tall art rows (album or
 * artist art). Set by update_dir() before each redraw, so it is valid when the
 * themed status bar renders its chrome -- unlike the per-row %La, which needs a
 * drawn list row. The theme reads it (via %Ld, or %La outside a row) to drop
 * the left rounded corner that would otherwise clash with the square art.
 *
 * Cleared when the outermost browse returns, or it would still be true over the
 * settings list and the chrome would dress that as an art list. A nested browse
 * returning must not clear it: the browse underneath is still on screen and
 * will not necessarily redraw. It answers only while the activity that set it
 * is on top: a context menu over an art list has no art, and a skin choosing
 * by %Ld would lay it out as the art list's screen. */
static bool db_showing_art;
static enum current_activity db_art_activity;

/* Each change below settles the bar, a whole render of it. update_dir()
 * changes several at once, so it holds them and settles once, before the
 * list is laid out. */
static bool settle_held, settle_owed;

static void browser_settle(void)
{
    if (settle_held)
    {
        settle_owed = true;
        return;
    }
    FOR_NB_SCREENS(i)
        sb_skin_settle(i);
}

bool browser_showing_art(void)
{
    return db_showing_art && get_current_activity() == db_art_activity;
}

/* A skin can pick its UI viewport by %?Ld, and the status bar only renders
 * after the list has drawn -- so the list would open in the previous shape and
 * stay there until something redrew it. Settle the bar first, so the draw
 * that follows takes the viewport it chose. */
void browser_set_showing_art(bool on)
{
    if (on)
        db_art_activity = get_current_activity();
    if (on != db_showing_art)
    {
        db_showing_art = on;
        browser_settle();
    }
}

/* The same for a list of podcast episodes, whose skin can give the selected
 * one's notes a box below a shorter list (%LD) */
static bool db_showing_episodes;

bool browser_showing_episodes(void)
{
    return db_showing_episodes;
}

static void browser_set_showing_episodes(bool on)
{
    if (on != db_showing_episodes)
    {
        db_showing_episodes = on;
        browser_settle();
    }
}

/* And for an album's tracks, a book's or a show's, whose skin can draw the
 * album over them (%LH) */
static bool db_showing_header;
static struct browser_db_header db_header;

static void browser_set_header(bool on)
{
    if (on != db_showing_header)
    {
        db_showing_header = on;
        browser_settle();
    }
}

const char *browser_header_text(int field, char *buf, size_t size)
{
    if (!db_showing_header)
        return NULL;

    switch (field)
    {
        case BROWSER_HEADER_KIND:
            return db_header.kind == 1 ? "book"
                 : db_header.kind == 2 ? "show" : "album";
        case BROWSER_HEADER_NAME:
            return db_header.name[0] ? db_header.name : NULL;
        case BROWSER_HEADER_ARTIST:
            return db_header.artist[0] ? db_header.artist : NULL;
        case BROWSER_HEADER_GENRE:
            return db_header.genre[0] ? db_header.genre : NULL;
        case BROWSER_HEADER_YEAR:
            if (db_header.year <= 0)
                return NULL;
            snprintf(buf, size, "%d", db_header.year);
            return buf;
        case BROWSER_HEADER_TRACKS:
            snprintf(buf, size, "%d", db_header.tracks);
            return buf;
        case BROWSER_HEADER_LENGTH:
            if (db_header.length_ms <= 0)
                return NULL;
            format_time(buf, size, db_header.length_ms);
            return buf;
        case BROWSER_HEADER_DISCS:
            if (!db_header.several_discs)
                return NULL;
            snprintf(buf, size, "%d", db_header.discs);
            return buf;
    }
    return NULL;
}

static unsigned int header_art_hash(int selected_item, void *data)
{
    (void)selected_item;
    (void)data;
    return db_header.art_hash;
}

/* Keyed below -1, which no row is, and by album, so the cover cached for one
 * album is never drawn over another's tracks */
const struct bitmap *browser_header_art(struct dim *size)
{
    if (!db_showing_header || !db_header.art_hash)
        return NULL;
    return browser_art_row(-2 - db_header.album_row, NULL, header_art_hash,
                           size, NULL, 0);
}

/*
 * Called when a new dir is loaded (for example when returning from other apps ...)
 * also completely redraws the tree
 */
static int update_dir(void)
{
    struct gui_synclist * const list = &browser_lists;
    int show_path_in_browser = global_settings.show_path_in_browser;
    bool changed = false;

    const char* title = NULL;/* Must clear the title as the list is reused */
    int icon = NOICON;

    bool id3db = *tc.dirfilter == SHOW_ID3DB;

    /* Initialise before any of the early returns below. exit_to_new_screen()
     * calls gui_synclist_scroll_stop() whenever this returns <= 0, including
     * the -1 paths where the load failed -- e.g. "remember last folder"
     * pointing at a directory that has since been deleted. */
    gui_synclist_init(list, &browser_get_filename, &tc, false, 1, NULL);

    /* Checks for changes */
    if (id3db) {
        if (tc.currtable != lasttable ||
            tc.currextra != lastextra ||
            reload_dir)
        {
            if (browser_db_load(&tc) < 0)
                return -1;

            lasttable = tc.currtable;
            lastextra = tc.currextra;
            changed = true;
        }
    }
    else
    {
        tc.sort_dir = global_settings.sort_dir;
        /* if the tc.currdir has been changed, reload it ...*/
        if (reload_dir || strncmp(tc.currdir, lastdir, sizeof(lastdir)))
        {
            if (browser_disk_load(&tc, NULL) < 0)
                return -1;
            strmemccpy(lastdir, tc.currdir, MAX_PATH);
            changed = true;
        }
    }
    /* the list's contents moved under us, so cached thumbnails (keyed by item
     * index) no longer describe the rows they sit in */
    if (changed)
        browser_aa_reset_rows();
    /* if selected item is undefined */
    if (tc.selected_item == -1)
    {
        if (!id3db)
            /* use lastfile to determine the selected item */
            tc.selected_item = browser_get_file_position(lastfile);

        /* If the file doesn't exists, select the first one (default) */
        if(tc.selected_item < 0)
            tc.selected_item = 0;
        changed = true;
    }
    if (changed)
    {
        if( !id3db && tc.dirfull )
        {
            splash(HZ, ID2P(LANG_SHOWDIR_BUFFER_FULL));
        }
    }

    settle_held = true;
    browser_set_header(id3db && browser_db_album_header(&tc, &db_header));

    if (id3db)
    {
        if (show_path_in_browser == SHOW_PATH_FULL
            || show_path_in_browser == SHOW_PATH_CURRENT)
        {
            title = browser_db_get_title(&tc);
            icon = filetype_get_icon(ATTR_DIRECTORY);

            /* A skin without %LH still gets the year, in the title */
            if (db_showing_header && db_header.kind == 0
                && db_header.year > 0 && !sb_skin_has_header(SCREEN_MAIN))
            {
                static char title_year[MAX_PATH];

                snprintf(title_year, sizeof(title_year), "%s (%d)",
                         P2STR((unsigned char *)title), db_header.year);
                title = title_year;
            }
        }
    }
    else
    {
        if (tc.browse && tc.browse->title)
        {
            title = tc.browse->title;
            icon = tc.browse->icon;
            if (icon == NOICON)
                icon = filetype_get_icon(ATTR_DIRECTORY);
            /* display sub directories in the title of plugin browser */
            if (tc.dirlevel > 0 && *tc.dirfilter == SHOW_PLUGINS)
            {
                char *subdir = strrchr(tc.currdir, '/');
                if (subdir != NULL)
                    title = subdir + 1; /* step past the separator */
            }
        }
        else
        {
            if (show_path_in_browser == SHOW_PATH_FULL)
            {
                title = tc.currdir;
                icon = filetype_get_icon(ATTR_DIRECTORY);
            }
            else if (show_path_in_browser == SHOW_PATH_CURRENT)
            {
                title = strrchr(tc.currdir, '/');
                if (title != NULL)
                {
                    title++; /* step past the separator */
                    if (*title == '\0')
                    {
                        /* Display "Files" for the root dir */
                        title = ID2P(LANG_DIR_BROWSER);
                    }
                    icon = filetype_get_icon(ATTR_DIRECTORY);
                }
            }
        }
    }

    /* set title and icon, if nothing is set, clear the title
     * with NULL and icon as NOICON as the list is reused */
    gui_synclist_scroll_stop(list); /*ADDED*/
    gui_synclist_set_title(list, P2STR((unsigned char*)title), icon);

    /* A skin can choose a level's UI viewport by its title (%Lt), which a
     * level changes without any of the flags below: settle the bar on a new
     * one, or the level opens in the last one's viewport */
    if (id3db)
    {
        static char last_title[64];
        const char *t = P2STR((unsigned char *)title);

        if (!t)
            t = "";
        if (strncmp(t, last_title, sizeof(last_title) - 1))
        {
            strlcpy(last_title, t, sizeof(last_title));
            browser_settle();
        }
    }

    gui_synclist_set_nb_items(list, tc.filesindir);
    gui_synclist_set_icon_callback(list,
                            global_settings.show_icons?browser_get_fileicon:NULL);
    gui_synclist_set_row_callbacks(list, browser_get_kind, browser_get_value,
                                   browser_is_playing);
    gui_synclist_set_range_callback(list, browser_get_range);
    gui_synclist_set_count_down(list, id3db && browser_db_counts_down(&tc));
    gui_synclist_set_unnumbered(list, id3db && browser_db_unnumbered(&tc));
    gui_synclist_set_disc_callback(list, db_showing_header
                                         && db_header.several_discs
                                         ? browser_get_disc : NULL);
    gui_synclist_set_length_callback(list, id3db ? browser_get_length : NULL);
    gui_synclist_set_description_callback(list, browser_get_description);
    /* Art (cover callback + tall uniform rows) on album lists (album art) and
     * artist lists (artist art), each behind its own toggle -- so ordinary lists
     * and the whole off path never touch the art-resolution code.
     *
     * An audiobook browse asks toggles of its own instead of those two, since a
     * book list is an album list and an author list is an artist list, and
     * tall rows are a different bargain over a few dozen books than over a few
     * thousand albums. It has to be asked first for that reason: db_albumart
     * answers for a book list as readily as for any other.
     *
     * Books and authors are toggled apart. A book has a cover, embedded
     * if not beside it, but few people keep a photograph of an author -- so
     * tall rows there usually buy a column of "no art" placeholders at the
     * price of half the rows on screen.
     *
     * Every level of an audiobook browse is a spoken one, the tracks under a
     * book included, which is the other reason the level test governs: a track
     * list carries no art in any menu. */
    {
        bool tall_rows = false;
        if (*tc.dirfilter == SHOW_ID3DB)
        {
            bool album = browser_db_is_album_list(&tc);
            bool artist = !album && browser_db_is_artist_list(&tc);

            if (browser_db_list_spoken_kind(&tc) == 2)
                tall_rows = album && global_settings.db_podcastart;
            else if (browser_db_is_spoken_list(&tc))
                tall_rows = album ? global_settings.db_bookart
                                  : artist && global_settings.db_authorart;
            else if (album)
                tall_rows = global_settings.db_albumart;
            else if (artist)
                tall_rows = global_settings.db_artistart;
        }
        browser_set_showing_art(tall_rows);
        /* With the notes box only where it has something to show: a list
         * whose episodes have no notes keeps all its rows */
        browser_set_showing_episodes(*tc.dirfilter == SHOW_ID3DB
                                     && browser_db_shows_episodes(&tc)
                                     && browser_db_episodes_have_notes(&tc));
        gui_synclist_set_albumart_callback(list,
                                    tall_rows ? browser_get_albumart : NULL);
        /* Uniform tall rows so a cover fits (special rows included); 0 = the
         * skin's default height. */
        gui_synclist_set_row_height(list,
                                    tall_rows ? global_settings.db_art_row_height : 0);
    }
    /* In the database the letter menus voice themselves through this callback,
     * so with "Voice menus" off they would still speak. */
    if (!id3db || global_settings.talk_menu)
        gui_synclist_set_voice_callback(list, &browser_voice_cb);
    gui_synclist_set_color_callback(list, &browser_get_filecolor);
    if( tc.selected_item >= tc.filesindir)
        tc.selected_item=tc.filesindir-1;

    gui_synclist_select_item(list, tc.selected_item);
    /* A freshly entered database level asks to open scrolled past its special
     * rows (<All tracks>/<Random>), so the list reads as starting at the first
     * real entry -- they are still one press up. Must follow the select, which
     * would otherwise keep one row visible above the cursor. */
    {
        /* The file browser asks the same way for its Search row. */
        int top_item = (*tc.dirfilter == SHOW_ID3DB)
                           ? browser_db_take_pending_top_item()
                           : browser_disk_take_pending_top_item();

        settle_held = false;
        if (settle_owed)
        {
            settle_owed = false;
            browser_settle();
        }
        /* Laid out first in the viewport the skin has just chosen (an
         * album's header shortens the list), or the draw would lay it out
         * again and put the row above the cursor back. */
        gui_synclist_layout(list);
        /* Only if the selection still fits on screen below it. The list
         * re-chooses its top row when the selection moves, not on a plain
         * draw, so a top row that pushed the cursor out of sight would simply
         * stay that way until the user scrolled. */
        if (top_item >= 0
            && gui_synclist_get_sel_pos(list)
                 < top_item + gui_synclist_get_nb_lines(list, SCREEN_MAIN))
            gui_synclist_set_top_item(list, top_item);
    }
    /* Settled, because moving between lists of different row heights (tall
     * album-art rows <-> ordinary rows) is exactly what leaves the shared
     * conditionals wrong for a frame. */
    gui_synclist_draw_settled(list);
    gui_synclist_speak_item(list);
    return tc.filesindir;
}

/* load tracks from specified directory to resume play */
void resume_directory(const char *dir)
{
    int dirfilter = *tc.dirfilter;
    int ret;
    bool id3db = *tc.dirfilter == SHOW_ID3DB;
    /* make sure the dirfilter is sane. The only time it should be possible
     * thats its not is when resume playlist is called from a plugin
     */
    if (!id3db)
        *tc.dirfilter = global_settings.dirfilter;
    ret = browser_disk_load(&tc, dir);
    *tc.dirfilter = dirfilter;
    if (ret < 0)
        return;
    lastdir[0] = 0;

    browser_disk_build_playlist(&tc, 0);

    if (id3db)
        browser_db_load(&tc);
}

/* This is the whole firmware's getcwd(): there is no per-process working
 * directory to ask about, so "the current directory" is defined to be the one
 * the browser is showing. Passing buf == NULL returns the internal string
 * directly rather than copying, which is why callers must not hold it across
 * a directory change.
 *
 * Returns the current working directory and also writes cwd to buf if
 * non-NULL.  In case of error, returns NULL. */
char *getcwd(char *buf, getcwd_size_t size)
{
    if (!buf)
        return tc.currdir;
    else if (size)
    {
        if (strmemccpy(buf, tc.currdir, size) != NULL)
            return buf;
    }
    /* size == 0, or truncation in strmemccpy */
    return NULL;
}

/* Force a reload of the directory next time directory browser is called */
void reload_directory(void)
{
    reload_dir = true;
}

char* get_current_file(char* buffer, size_t buffer_len)
{
    /* in ID3DB mode it is a bad idea to call this function */
    /* (only happens with `follow playlist') */
    if( *tc.dirfilter == SHOW_ID3DB )
        return NULL;

    struct entry *entry = browser_get_entry_at(&tc, tc.selected_item);
    if (entry && getcwd(buffer, buffer_len))
    {
        if (!tc.dirlength)
            return buffer;

        size_t usedlen = strlen(buffer);

        if (usedlen + 2 < buffer_len) /* ensure enough room for '/' + '\0' */
        {
            if (buffer[usedlen-1] != '/')
            {
                buffer[usedlen] = '/';
                /* strmemccpy will zero terminate if we run out of space after */
                usedlen++;
            }
            buffer_len -= usedlen;
            if (strmemccpy(buffer + usedlen, entry->name, buffer_len) != NULL)
                return buffer;
        }
    }
    return NULL;
}

/* Allow apps to change our dirfilter directly (required for sub browsers)
   if they're suddenly going to become a file browser for example */
void set_dirfilter(int l_dirfilter)
{
    *tc.dirfilter = l_dirfilter;
}

/* Selects a path + file and update tree context properly */
static void set_current_file_ex(const char *path, const char *filename)
{
    int i;

    /* in ID3DB mode it is a bad idea to call this function */
    /* (only happens with `follow playlist') */
    if( *tc.dirfilter == SHOW_ID3DB )
        return;

    if (!filename) /* path and filename supplied combined */
    {
        /* separate directory from filename */
        /* gets the directory's name and put it into tc.currdir */
        filename = strrchr(path+1,'/');
        size_t endpos = filename - path;
        if (filename && endpos < MAX_PATH - 1)
        {
            strmemccpy(tc.currdir, path, endpos + 1);
            filename++;
        }
        else
        {
            strcpy(tc.currdir, "/");
            filename = path+1;
        }
    }
    else /* path and filename came in separate ensure an ending '/' */
    {
        char *end_p = strmemccpy(tc.currdir, path, MAX_PATH);
        size_t endpos = end_p - tc.currdir;
        if (endpos < MAX_PATH)
        {
            if (tc.currdir[endpos - 2] != '/')
            {
                tc.currdir[endpos - 1] = '/';
                tc.currdir[endpos] = '\0';
            }
        }
    }
    strmemccpy(lastfile, filename, MAX_PATH);


    /* If we changed dir we must recalculate the dirlevel
       and adjust the selected history properly */
    if (strncmp(tc.currdir,lastdir,sizeof(lastdir)))
    {
        tc.dirlevel =  0;
        tc.selected_item_history[tc.dirlevel] = -1;

        /* use '/' to calculate dirlevel */
        for (i = 1; path[i] != '\0'; i++)
        {
            if (path[i] == '/')
            {
                tc.dirlevel++;
                tc.selected_item_history[tc.dirlevel] = -1;
            }
        }
    }
    if (browser_disk_load(&tc, NULL) >= 0)
    {
        tc.selected_item = browser_get_file_position(lastfile);
        if (!tc.is_browsing && tc.out_of_tree == 0)
        {
            /* the browser is closed */
            /* don't allow the previous items to overwrite what we just loaded */
            tc.out_of_tree = tc.selected_item + 1;
        }
    }
}

/* Selects a file and update tree context properly */
void set_current_file(const char *path)
{
    set_current_file_ex(path, NULL);
}


static int exit_to_new_screen(int screen)
{
    if (*tc.dirfilter == SHOW_ID3DB)
    {
        browser_db_store_position(&tc);
        if (screen == GO_TO_WPS)
            browser_db_keep_loaded(&tc);
    }
    gui_synclist_scroll_stop(&browser_lists);
    list_select_end();
    return screen;
}

/* Left and Menu both leave as GO_TO_ROOT; this tells them apart */
static bool left_by_menu;

bool browser_left_by_menu(void)
{
    return left_by_menu;
}

/* A Music, Audiobooks or Podcasts menu row's long press: moved or hidden, as
 * a menu row is. The row is not music, so there is nothing else to offer.
 * MENU_ATTACHED_USB for out to the main menu: USB, or Menu pressed in it. */
static int music_row_menu(void)
{
    const struct menu_layout *l = browser_db_menu_layout(&tc);
    int row = browser_db_layout_row_at(&tc, tc.selected_item);
    int ret;

    if (!l || row < 0)
        return 0;

    ret = layout_hold(l, row, tc.selected_item, &browser_lists, -1);
    if (ret == LAYOUT_HOLD_ROOT)
        left_by_menu = true;

    return ret == LAYOUT_HOLD_USB || ret == LAYOUT_HOLD_ROOT
           ? MENU_ATTACHED_USB : 0;
}

/** Selecting **/

/* A library list longer than its loaded page reloads pages while selecting,
 * and a database update can renumber its rows under the marks: the mode is
 * kept off such a list while one runs */
static bool select_unsafe(void)
{
    struct tagcache_stat *stat = tagcache_get_stat();

    return *tc.dirfilter == SHOW_ID3DB && tc.dirfull
           && (stat->scanning || stat->commit_step > 0);
}

/* Whether a row's Select... is offered: on a library list of tracks, and in
 * Files itself rather than a picker or the catalogue */
bool browser_select_offered(void)
{
    if (!tc.browse || (tc.browse->flags & BROWSE_SELECTONLY)
        || tc.filesindir <= 0 || tc.filesindir > LIST_SELECT_MAX_ROWS
        || select_unsafe())
        return false;
    if (*tc.dirfilter == SHOW_ID3DB)
        return browser_db_get_attr(&tc) == FILE_ATTR_AUDIO;
    return *tc.dirfilter <= NUM_FILTER_MODES;
}

static bool row_selectable(int row, void *data)
{
    struct browser_context *c = data;
    int attr;

    if (*c->dirfilter == SHOW_ID3DB)
        return row >= c->special_entry_count
               && browser_db_get_entry_kind(c, row) == LIST_ROW_TRACK;
    /* Any file or folder, for Cut, Copy and Delete; the ways of playing pass
     * over what does not play */
    attr = get_valid_entry(__func__, c, row)->attr;
    return !file_attr_is_row(attr & FILE_ATTR_MASK);
}

static bool playable(int attr)
{
    return (attr & ATTR_DIRECTORY)
           || (attr & FILE_ATTR_MASK) == FILE_ATTR_AUDIO
           || (attr & FILE_ATTR_MASK) == FILE_ATTR_M3U;
}

/* Set when a row of the ticked rows' menu acts, which ends the mode; backing
 * out of the menu leaves it on */
static bool select_acted;

/* A ticked row's path, for list_select_save(); 'data' is the database
 * search in the library */
static bool row_path(int row, char *buf, size_t size, int *attr, void *data)
{
    struct entry *e;

    if (*tc.dirfilter == SHOW_ID3DB)
    {
        *attr = FILE_ATTR_AUDIO;
        return browser_db_row_path(&tc, data, row, buf, size);
    }
    e = get_valid_entry(__func__, &tc, row);
    browser_disk_assemble_path(buf, size, tc.currdir, e->name);
    *attr = e->attr;
    return true;
}

/* Every ticked row's path saved, before the menu acts on any */
static bool select_save(void)
{
    struct tagcache_search tcs;
    bool db = *tc.dirfilter == SHOW_ID3DB;
    bool ok;

    if (db && !tagcache_search(&tcs, tag_filename))
    {
        splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
        return false;
    }
    ok = list_select_save(row_path, &tcs);
    if (db)
        tagcache_search_finish(&tcs);
    if (!ok)
        splash(HZ, ID2P(LANG_FAILED));
    return ok;
}

static bool insert_one(const char *path, int attr, void *data)
{
    struct playlist_insert_context *context = data;

    if (!playable(attr))
        return true;
    if (attr & ATTR_DIRECTORY)
        return playlist_insert_directory(NULL, path, 0, false,
                   global_settings.recursive_dir_insert != RECURSE_OFF,
                   context) >= 0;
    if ((attr & FILE_ATTR_MASK) == FILE_ATTR_M3U)
        return playlist_entries_iterate(path, context, NULL);
    return playlist_insert_context_add(context, path) >= 0;
}

/* One insert context for the lot, so they keep their order wherever they
 * go: a folder, a playlist and a track can be ticked together */
static bool select_insert(int position, bool queue, bool create_new)
{
    struct playlist_insert_context context;
    int n;

    (void)create_new;
    select_acted = true;
    if (playlist_insert_context_create(NULL, &context, position, queue,
                                       true) < 0)
    {
        playlist_insert_context_release(&context);
        return false;
    }
    n = list_select_saved_each(insert_one, &context);
    playlist_insert_context_release(&context);
    return n > 0;
}

struct write_state {
    const char *playlist;
    bool new_playlist;
};

static bool write_one(const char *path, int attr, void *data)
{
    struct write_state *w = data;
    bool ok;

    if (!playable(attr))
        return true;
    ok = catalog_insert_quietly(w->playlist, w->new_playlist, path,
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

static bool name_one(const char *path, int attr, void *data)
{
    const char *name = strrchr(path, '/');

    (void)attr;
    return fdprintf(*(int *)data, "%s\n", name ? name + 1 : path) > 0;
}

/* Cut or Copy: the names go to the clipboard's list, the folder to the
 * clipboard itself. The list is written aside and swapped in only whole, so
 * a full disk leaves the clipboard as it was. */
static int select_clip(bool copy)
{
    int fd = open(CLIPBOARD_LIST ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int n = -1;

    select_acted = true;
    if (fd >= 0)
    {
        n = list_select_saved_each(name_one, &fd);
        if (close(fd) < 0)
            n = -1;
    }
    if (n <= 0 || n != list_select_count())
    {
        remove(CLIPBOARD_LIST ".tmp");
        splash(HZ, ID2P(LANG_FAILED));
        return 0;
    }
    remove(CLIPBOARD_LIST);
    if (rename(CLIPBOARD_LIST ".tmp", CLIPBOARD_LIST) < 0)
    {
        remove(CLIPBOARD_LIST ".tmp");
        splash(HZ, ID2P(LANG_FAILED));
        return 0;
    }
    context_menu_clip_many(tc.currdir, copy);
    return 0;
}

static int select_cut(void)
{
    return select_clip(false);
}

static int select_copy(void)
{
    return select_clip(true);
}

/* A cancel or a failure stops the lot; 'data' says which it was */
static bool delete_one(const char *path, int attr, void *data)
{
    int rc = delete_fileobject_confirmed(path);

    (void)attr;
    if (rc == FORC_CANCELLED)
        *(bool *)data = true;
    return rc == FORC_SUCCESS || rc == FORC_NOOP;
}

static int select_delete(void)
{
    char text[48];
    const char *lines[] = { text };
    const struct text_message message = { lines, 1 };
    bool cancelled = false;

    snprintf(text, sizeof(text), str(LANG_REALLY_DELETE_N),
             list_select_count());
    select_acted = true;
    if (gui_syncyesno_run(&message, NULL, NULL) != YESNO_YES)
        return 0;
    if (list_select_saved_each(delete_one, &cancelled) < list_select_count())
    {
        int id = cancelled ? LANG_CANCEL : LANG_FAILED;

        splash(HZ, ID2P(id));
    }
    reload_dir = true;
    return 0;
}

/* The ticked rows' menu: the ways of playing them and Add to Playlist, and in
 * Files, Cut, Copy and Delete. Returns what the context menu would. */
static int select_menu(void)
{
    static const struct context_menu_row file_rows[] = {
        { LANG_CUT,    select_cut,    false, false },
        { LANG_COPY,   select_copy,   false, false },
        { LANG_DELETE, select_delete, false, false },
    };
    bool db = *tc.dirfilter == SHOW_ID3DB;
    char name[48];
    int ret;

    if (!select_save())
        return ONPLAY_OK;
    list_select_menu_name(name, sizeof(name), db);
    select_acted = false;
    ret = context_menu_show_item(name, ATTR_DIRECTORY, false, false,
                                 select_insert, select_write,
                                 db ? NULL : file_rows,
                                 db ? 0 : ARRAYLEN(file_rows));
    remove(LIST_SELECT_SAVED);
    if (select_acted)
        list_select_end();
    return ret;
}

/* main loop, handles key events */
static int dirbrowse(void)
{
    int numentries=0;
    char buf[MAX_PATH];
    int button;
    int oldbutton;
    int enter_rc;
    bool reload_root = false;
    int lastfilter = *tc.dirfilter;
    bool lastsortcase = global_settings.sort_case;
    bool exit_func = false;

    char* currdir = tc.currdir; /* just a shortcut */
    bool id3db = *tc.dirfilter == SHOW_ID3DB;

    left_by_menu = false;
    if (id3db)
        curr_context=CONTEXT_ID3DB;
    else
        curr_context=CONTEXT_TREE;
    if (tc.selected_item < 0)
        tc.selected_item = 0;
    lasttable = -1;
    lastextra = -1;

    start_wps = false;
    numentries = update_dir();
    reload_dir = false;
    if (numentries == -1)
        return exit_to_new_screen(GO_TO_PREVIOUS);  /* currdir is not a directory */

    if (*tc.dirfilter > NUM_FILTER_MODES && numentries==0)
    {
        splash(HZ*2, *tc.dirfilter == SHOW_M3U ?
                     ID2P(LANG_CATALOG_NO_PLAYLISTS) : ID2P(LANG_NO_FILES));
        return exit_to_new_screen(GO_TO_PREVIOUS);  /* No files found for rockbox_browse() */
    }

    while(tc.browse && tc.is_browsing) {
        bool restore = false;
        if (tc.dirlevel < 0)
            tc.dirlevel = 0; /* shouldnt be needed.. this code needs work! */

        keyclick_set_callback(gui_synclist_keyclick_callback, &browser_lists);
        button = get_action(list_select_context(CONTEXT_TREE)|ALLOW_SOFTLOCK,
                            list_do_action_timeout(&browser_lists, HZ/2));
        oldbutton = button;
        gui_synclist_do_button(&browser_lists, &button);
        tc.selected_item = gui_synclist_get_sel_pos(&browser_lists);

        /* A Playlists or Music menu row being moved: each step reloads the
         * list, whose rows come in the layout's order */
        if (layout_carried()
            && (layout_carried() == browser_disk_catalog_layout()
                || layout_carried() == browser_db_menu_layout(&tc)))
        {
            button = layout_carry_action(button, &browser_lists,
                                         carried_row_at, carried_rebuild);
            if (button == ACTION_REDRAW)
                button = ACTION_NONE;
            tc.selected_item = gui_synclist_get_sel_pos(&browser_lists);
        }

        if (list_select_active() && select_unsafe())
            list_select_end();
        switch (list_select_action(button))
        {
            case LIST_SELECT_PASS:
                break;
            case LIST_SELECT_MENU:
                switch (select_menu())
                {
                    case ONPLAY_MAINMENU:
                        list_select_end();
                        return exit_to_new_screen(GO_TO_ROOT);
                    case ONPLAY_START_PLAY:
                        list_select_end();
                        return exit_to_new_screen(GO_TO_WPS);
                }
                if (!reload_dir)
                {
                    numentries = update_dir();
                    list_select_retitle();
                    continue;
                }
                /* A Delete: on to the reload below, which ends the mode */
                button = ACTION_NONE;
                break;
            default:
                continue;
        }
        int customaction = ONPLAY_NO_CUSTOMACTION;
        bool do_restore_display = true;
        int level;                  /* tc.dirlevel before an enter or exit */
            if (id3db && (button == ACTION_STD_OK || button == ACTION_STD_CONTEXT))
            {
                customaction = browser_db_get_custom_action(&tc);
                if (customaction == ONPLAY_CUSTOMACTION_SHUFFLE_SONGS)
                {
                    /* The code to insert shuffled is on the context branch of the switch so we always go here */
                    button = ACTION_STD_CONTEXT;
                    do_restore_display = false;
                }
            }
        switch ( button ) {
            case ACTION_STD_OK:
                /* nothing to do if no files to display */
                if ( numentries == 0 )
                    break;
                if (tc.browse->flags & BROWSE_SELECTONLY)
                {
                    struct entry *entry =
                                get_valid_entry(__func__, &tc, tc.selected_item);
                    short attr = entry->attr;
                    /* An invented row is not a file to hand back: a picker
                     * would return it as the chosen one. They fall through to
                     * the enter dispatch, which is what acts on them. */
                    if(!(attr & ATTR_DIRECTORY)
                       && !file_attr_is_row(attr & FILE_ATTR_MASK))
                    {
                        tc.browse->flags |= BROWSE_SELECTED;
                        get_current_file(tc.browse->buf, tc.browse->bufsize);
                        return exit_to_new_screen(GO_TO_PREVIOUS);
                    }
                }
                level = tc.dirlevel;
                enter_rc = id3db ? browser_db_enter(&tc, true)
                                 : browser_disk_enter(&tc);
                switch (enter_rc)
                {
                    case GO_TO_FILEBROWSER: reload_dir = true; break;
                    case GO_TO_PLUGIN:
                    case GO_TO_WPS:
                    /* The database browser's synthetic album-charts row (see
                     * load_root() in browser_db.c). Codes not named here fall
                     * to the default and are silently dropped, so a new one
                     * has to be added in both places. */
                    case GO_TO_ALBUM_CHARTS:
                    case GO_TO_RANDOM_ALBUM:
                    case GO_TO_DB_SEARCH:
                    case GO_TO_FEATURED_ARTISTS:
                    case GO_TO_FEATURED_TRACKS:
                    case GO_TO_BOOK_SHELF:
                    case GO_TO_LISTEN_STATS:
                    /* The file browser's and the catalogue's own Search rows
                     * (the FILE_ATTR_SEARCH case in browser_disk_enter()). */
                    case GO_TO_FILE_SEARCH:
                    case GO_TO_PLAYLIST_SEARCH:
                    /* Radio's menu and Select + Play, run from Playlists */
                    case GO_TO_ALBUM_COVERS_TRACKS:
                    case GO_TO_DBBROWSER:
                    case GO_TO_PREVIOUS_BROWSER:
                    case GO_TO_PLAYLIST_VIEWER:
                        return exit_to_new_screen(enter_rc);
                    case GO_TO_ROOT: exit_func = true; break;
                    default:
                        break;
                }
                /* A level down: the list redrawn below slides in */
                if (!exit_func && tc.dirlevel > level)
                    transition_begin(TRANSITION_FORWARD);
                restore = do_restore_display;
                break;

            case ACTION_STD_CANCEL:
                exit_to_new_screen(0);
                if (*tc.dirfilter > NUM_FILTER_MODES && tc.dirlevel < 1) {
                    exit_func = true;
                    break;
                }
                /* browser_db_back_exits(): a main-menu shortcut jumped
                 * straight to this level, so popping would land on the menu it
                 * was meant to skip. One press undoes one jump. */
                if ((*tc.dirfilter == SHOW_ID3DB
                     && (tc.dirlevel == 0 || browser_db_back_exits(&tc))) ||
                    ((*tc.dirfilter != SHOW_ID3DB && !strcmp(currdir,"/"))))
                {
                    if (oldbutton == ACTION_TREE_PGLEFT)
                        break;
                    else
                        return exit_to_new_screen(GO_TO_ROOT);
                }

                level = tc.dirlevel;
                if (id3db)
                    browser_db_exit(&tc, true);
                else
                    if (browser_disk_exit(&tc) == 3)
                        exit_func = true;
                if (!exit_func && tc.dirlevel < level)
                    transition_begin(TRANSITION_BACK);

                restore = do_restore_display;
                break;

            case ACTION_TREE_STOP:
                if (list_stop_handler())
                    restore = do_restore_display;
                break;

            case ACTION_STD_MENU:
                left_by_menu = true;
                return exit_to_new_screen(GO_TO_ROOT);
                break;


            case ACTION_TREE_WPS:
                return exit_to_new_screen(GO_TO_PREVIOUS_MUSIC);
                break;
            case ACTION_STD_QUICKSCREEN:
            {
                bool enter_shortcuts_menu = global_settings.shortcuts_replaces_qs;
                if (enter_shortcuts_menu && *tc.dirfilter >= NUM_FILTER_MODES)
                    break;
                else if (!enter_shortcuts_menu)
                {
                    int ret = quick_screen_quick(button);
                    if (ret == QUICKSCREEN_IN_USB)
                        reload_dir = true;
                    else if (ret == QUICKSCREEN_GOTO_SHORTCUTS_MENU)
                        enter_shortcuts_menu = true;
                }

                if (enter_shortcuts_menu && *tc.dirfilter < NUM_FILTER_MODES)
                {
                    int last_screen = global_status.last_screen;
                    global_status.last_screen = GO_TO_SHORTCUTMENU;
                    int shortcut_ret = do_shortcut_menu(NULL);
                    if (shortcut_ret == GO_TO_PREVIOUS)
                        global_status.last_screen = last_screen;
                    else
                        return exit_to_new_screen(shortcut_ret);
                }

                restore = do_restore_display;
                break;
            }

            case ACTION_TREE_HOTKEY:
                if (HK_CTX_GET(0, global_settings.hotkey_tree) == HOTKEY_OFF)
                    break;
                /* fall through */
            case ACTION_STD_CONTEXT:
            {
                bool hotkey = button == ACTION_TREE_HOTKEY;
                int context_menu_result;
                int attr = 0;

                if (tc.browse->flags & BROWSE_NO_CONTEXT_MENU)
                    break;

                /* The Search row has no file behind it. Left to itself the
                 * menu below assembles currdir + the row's name and offers
                 * delete, rename and add-to-playlist against a path that does
                 * not exist. */
                if (!id3db && numentries
                    && file_attr_is_row(
                        get_valid_entry(__func__, &tc, tc.selected_item)->attr
                        & FILE_ATTR_MASK))
                {
                    /* What it offers instead, in Playlists, is to be moved
                     * or hidden, as a menu row is */
                    int row = catalog_row_at(tc.selected_item);

                    if (row >= 0 && !hotkey)
                    {
                        switch (layout_hold(browser_disk_catalog_layout(), row,
                                            tc.selected_item, &browser_lists,
                                            -1))
                        {
                            case LAYOUT_HOLD_USB:
                                return exit_to_new_screen(GO_TO_ROOT);
                            case LAYOUT_HOLD_ROOT:
                                left_by_menu = true;
                                return exit_to_new_screen(GO_TO_ROOT);
                        }
                        /* Drawn again, hidden row or not: the hold menu was
                         * over the list, and the list draws only when told */
                        reload_dir = true;
                    }
                    break;
                }

                /* A podcast list's rows above its own -- Search, the
                 * episode states, Play Unplayed -- are actions, with nothing
                 * a menu could act on */
                if (id3db && numentries
                    && tc.selected_item < tc.special_entry_count
                    && browser_db_list_spoken_kind(&tc) == 2)
                    break;

                /* Nor does a Music menu row (Artists, Albums) hold music: it
                 * opens a list. The browser's menu would act on whatever the
                 * descent reaches first -- the first artist's tracks, for
                 * Artists -- so the row's own menu is offered instead, and
                 * the hotkey, which would act on that same music, does
                 * nothing. */
                if (id3db && numentries
                    && customaction == ONPLAY_NO_CUSTOMACTION)
                {
                    enum list_row_kind kind =
                        browser_db_get_entry_kind(&tc, tc.selected_item);

                    if (kind == LIST_ROW_MENU || kind == LIST_ROW_CUSTOM_MENU
                        || kind == LIST_ROW_CUSTOM || kind == LIST_ROW_ACTION)
                    {
                        if (hotkey)
                            break;
                        if (music_row_menu() == MENU_ATTACHED_USB)
                            return exit_to_new_screen(GO_TO_ROOT);
                        reload_dir = true;
                        break;
                    }
                }

                if(!numentries)
                    context_menu_result = context_menu_show(NULL, 0, curr_context, hotkey, customaction);
                else {
                    if (id3db)
                    {
                        if (browser_db_get_attr(&tc) == FILE_ATTR_AUDIO)
                        {
                            attr = FILE_ATTR_AUDIO;

                            /* Look up the filename only once it is needed, so we
                               don't have to wait for the disk to wake up here. */
                            buf[0] = '\0';
                        }
                        else
                        {
                            attr = ATTR_DIRECTORY;
                            int title_len = 0;

                            /* In case of "special entries", add table title as
                               prefix, e.g. "The Beatles [All Tracks]", instead
                               of just "[All Tracks]", to improve the suggested
                               playlist filename.
                            */
                            if (tc.selected_item < tc.special_entry_count)
                            {
                                title_len = snprintf(buf, sizeof(buf), "%s ",
                                                     browser_db_get_title(&tc));
                                if (title_len < 0)
                                    title_len = 0;
                            }

                            if (title_len < (int) sizeof(buf))
                                browser_db_get_entry_name(&tc, tc.selected_item,
                                                       buf + title_len,
                                                       sizeof(buf) - title_len);

                            fix_path_part(buf, 0, sizeof(buf) - 1);
                        }
                    }
                    else
                    {
                        struct entry *entry =
                               get_valid_entry(__func__, &tc, tc.selected_item);

                        attr = entry->attr;

                        browser_disk_assemble_path(buf, sizeof(buf), currdir, entry->name);

                    }
                    context_menu_result = context_menu_show(buf, attr, curr_context, hotkey, customaction);
                }
                switch (context_menu_result)
                {
                    case ONPLAY_MAINMENU:
                        return exit_to_new_screen(GO_TO_ROOT);
                        break;

                    case ONPLAY_REVEAL_FILE:
                        return exit_to_new_screen(GO_TO_FILEBROWSER);
                        break;

                    case ONPLAY_GO_TO_LIBRARY:
                        return exit_to_new_screen(GO_TO_ALBUM_COVERS_TRACKS);
                        break;

                    case ONPLAY_OK:
                        restore = do_restore_display;
                        break;

                    case ONPLAY_RELOAD_DIR:
                        reload_dir = true;
                        break;

                    case ONPLAY_START_PLAY:
                        return exit_to_new_screen(GO_TO_WPS);
                        break;

                    case ONPLAY_SELECT:
                        numentries = update_dir();
                        list_select_begin(&browser_lists, tc.selected_item,
                                          row_selectable, &tc);
                        continue;

                    case ONPLAY_PLUGIN:
                        return exit_to_new_screen(GO_TO_PLUGIN);
                        break;
                }
                break;
            }

#ifdef HAVE_HOTSWAP
            /* A card went in or out. A folder that is gone fails to reload,
             * and the reload below falls back to the root. */
            case SYS_FS_CHANGED:
                if (!id3db)
                    reload_dir = true;
                break;
#endif

            default:
                if (default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    if(*tc.dirfilter > NUM_FILTER_MODES)
                        /* leave sub-browsers after usb, doing otherwise
                           might be confusing to the user */
                        exit_func = true;
                    else
                        reload_dir = true;
                }
                break;
        }
        if (start_wps)
            return exit_to_new_screen(GO_TO_WPS);
        if (button && !IS_SYSEVENT(button))
        {
            storage_spin();
        }


    check_rescan:
        /* do we need to rescan dir? */
        if (reload_dir || reload_root ||
            lastfilter != *tc.dirfilter ||
            lastsortcase != global_settings.sort_case)
        {
            if (reload_root) {
                strcpy(currdir, "/");
                tc.dirlevel = 0;
                tc.currtable = 0;
                tc.currextra = 0;
                lasttable = -1;
                lastextra = -1;
                reload_root = false;
            }

            if (!reload_dir)
            {
                gui_synclist_select_item(&browser_lists, 0);
                gui_synclist_draw(&browser_lists);
                tc.selected_item = 0;
                lastdir[0] = 0;
            }

            lastfilter = *tc.dirfilter;
            lastsortcase = global_settings.sort_case;
            restore = do_restore_display;
        }

        if (exit_func)
            return exit_to_new_screen(GO_TO_PREVIOUS);

        if (restore || reload_dir) {
            FOR_NB_SCREENS(i)
                screens[i].scroll_stop();
            /* A reloaded list may not be the one the marks were made on */
            if (reload_dir)
                list_select_end();
            /* restore display */
            numentries = update_dir();
            list_select_retitle();
            reload_dir = false;
            if (currdir[1] && (numentries < 0))
            {   /* not in root and reload failed */
                reload_root = true; /* try root */
                goto check_rescan;
            }
        }
    }
    return exit_to_new_screen(GO_TO_ROOT);
}

int create_playlist(void)
{
    bool ret;
    trigger_cpu_boost();
    ret = catalog_add_to_a_playlist(PATH_ROOTSTR, ATTR_DIRECTORY, true, NULL, NULL);
    cancel_cpu_boost();

    return (ret) ? 1 : 0;
}

#define NUM_TC_BACKUP   3
static struct browser_context backups[NUM_TC_BACKUP];
/* do not make backup if it is not recursive call */
static int backup_count = -1;
int rockbox_browse(struct browse_context *browse)
{
    tc.is_browsing = (browse != NULL);
    int ret_val = 0;
    int dirfilter = SHOW_ALL;
    if (tc.is_browsing)
        dirfilter = browse->dirfilter;
    else
    {
        DEBUGF("%s browse is [NULL] \n", __func__);
        browse = tc.browse;
    }
    if (backup_count >= NUM_TC_BACKUP)
        return GO_TO_PREVIOUS;
    /* A browse opened from a selecting list, such as Add to Playlist's
     * picker, is not selecting */
    struct gui_synclist *selecting = list_select_suspend();
    if (backup_count >= 0)
        backups[backup_count] = tc;
    backup_count++;
    int *prev_dirfilter = tc.dirfilter;
    tc.dirfilter = &dirfilter;
    tc.sort_dir = global_settings.sort_dir;

    reload_dir = true;

    if (tc.out_of_tree > 0)
    {
        /* an item has already been loaded out_of_tree holds the selected index
         * what happens with the item is dependent on the browse context */
        tc.selected_item = tc.out_of_tree - 1;
        tc.out_of_tree = 0;
        ret_val = browser_disk_enter(&tc);
    }
    else
    {
        if (*tc.dirfilter >= NUM_FILTER_MODES)
        {
            int last_context;
            /* don't reset if its the same browse already loaded */
            if (tc.browse != browse ||
                !(tc.currdir[1] && strstr(tc.currdir, browse->root) != NULL))
            {
                tc.browse = browse;
                tc.selected_item = 0;
                tc.dirlevel = 0;

                strmemccpy(tc.currdir, browse->root, sizeof(tc.currdir));
            }

            start_wps = false;
            last_context = curr_context;

            if (browse->selected)
            {
                set_current_file_ex(browse->root, browse->selected);
                /* set_current_file changes dirlevel, change it back */
                tc.dirlevel = 0;
            }

            ret_val = dirbrowse();
            curr_context = last_context;
        }
        else
        {
            if (dirfilter != SHOW_ID3DB && (browse->flags & BROWSE_DIRFILTER) == 0)
                tc.dirfilter = &global_settings.dirfilter;
            tc.browse = browse;
            set_current_file(browse->root);
            if (browse->flags&BROWSE_RUNFILE)
                ret_val = browser_disk_enter(&tc);
            else
                ret_val = dirbrowse();
        }
    }

    tc.is_browsing = false;
    tc.dirfilter = prev_dirfilter; /* Bugfix restore dirfilter*/

    backup_count--;
    if (backup_count >= 0)
        tc = backups[backup_count];
    else
    {
        db_showing_art = false;    /* no browse left on screen */
        db_showing_episodes = false;
        db_showing_header = false;
    }
    list_select_resume(selecting);

    return ret_val;
}

static int move_callback(int handle, void* current, void* new)
{
    struct browser_cache* cache = &tc.cache;
    ptrdiff_t diff = new - current;
    /* FIX_PTR makes sure to not accidentally update static allocations */
#define FIX_PTR(x) \
    { if ((void*)x >= current && (void*)x < (current+cache->name_buffer_size)) x+= diff; }

    if (handle == cache->name_buffer_handle)
    {   /* update entry structs, *even if they are struct tagentry */
        struct entry *this = core_get_data(cache->entries_handle);
        struct entry *last = this + cache->max_entries;
        for(; this < last; this++)
            FIX_PTR(this->name);
    }
    /* nothing to do if entries moved */
    return BUFLIB_CB_OK;
}

static struct buflib_callbacks ops = {
    .move_callback = move_callback,
    .shrink_callback = NULL,
};

void browser_mem_init(void)
{
    /* initialize tree context struct */
    struct browser_cache* cache = &tc.cache;
    memset(&tc, 0, sizeof(tc));
    tc.dirfilter = &global_settings.dirfilter;
    tc.sort_dir = global_settings.sort_dir;

    cache->name_buffer_size = AVERAGE_FILENAME_LENGTH *
        global_settings.max_files_in_dir;
    cache->name_buffer_handle = core_alloc_ex(cache->name_buffer_size, &ops);

    cache->max_entries = global_settings.max_files_in_dir;
    /* A year per entry follows the entries: see album_years() in
     * browser_db.c. */
    cache->entries_handle =
            core_alloc_ex(cache->max_entries*(sizeof(struct entry)
                                              + sizeof(int16_t)), &ops);

    /* At boot, ahead of the audio buffer: taken at the first art-row draw,
     * it would shrink the buffer under the playing track and rebuffer it. */
    browser_aa_handle = core_alloc_ex(TREE_AA_SLOTS * browser_aa_slot_bytes(),
                                      &browser_aa_ops);
}

bool bookmark_play(char *resume_file, int index, unsigned long elapsed,
                   unsigned long offset, int seed, char *filename)
{
    int i;
    char* suffix = strrchr(resume_file, '.');
    bool started = false;

    if (suffix != NULL && !strncasecmp(suffix, ".m3u", sizeof(".m3u") - 1)) /* gets m3u8 too */
    {
        /* Playlist playback */
        char* slash;
        /* check that the file exists */
        if (!file_exists(resume_file))
            return false;

        slash = strrchr(resume_file,'/');
        if (slash)
        {
            char* cp;
            *slash=0;

            cp=resume_file;
            if (!cp[0])
                cp="/";

            if (playlist_create(cp, slash+1) != -1)
            {
                if (global_settings.playlist_shuffle)
                    playlist_shuffle(seed, -1);
                started = true;
            }
            *slash='/';
        }
    }
    else
    {
        /* Directory playback */
        lastdir[0]='\0';
        if (playlist_create(resume_file, NULL) != -1)
        {
            char filename_buf[MAX_PATH + 1];
            const char* peek_filename;
            resume_directory(resume_file);
            if (global_settings.playlist_shuffle)
                playlist_shuffle(seed, -1);

            /* Check if the file is at the same spot in the directory,
               else search for it */
            int amt = playlist_amount();
            for ( i=0; i < amt; i++ )
            {
                int modidx = (i + index) % amt;
                peek_filename = playlist_peek(modidx, filename_buf,
                    sizeof(filename_buf));

                if (peek_filename == NULL)
                {
                    if (index == 0) /* searched every entry didn't find a match */
                        return false;
                    /* playlist has shrunk, search from the top */
                    i = 0;
                    amt = index;
                    index = 0;
                }
                else if (!strcmp(strrchr(peek_filename, '/') + 1, filename))
                {
                    started = true;
                    index = modidx;
                    break;
                }
            }
        }
    }

    if (started)
    {
        playlist_start(index, elapsed, offset);
        start_wps = true;
    }
    return started;
}

static void say_filetype(int attr)
{
    talk_id(filetype_get_voiceclip(attr), true);
}

static int browser_play_dirname(char* name)
{
    int vol = path_get_volume_id(name);
    if (talk_volume_id(vol))
        return 1;

    return talk_file(tc.currdir, name, dir_thumbnail_name, NULL,
                     global_settings.talk_filetype ?
                     TALK_IDARRAY(VOICE_DIR) : NULL,
                     false);
}

static int browser_play_filename(char *dir, char *file, int attr)
{
    if (strlen(file) >= strlen(file_thumbnail_ext)
        && strcasecmp(&file[strlen(file) - strlen(file_thumbnail_ext)],
                      file_thumbnail_ext))
        /* file has no .talk extension */
        return talk_file(dir, NULL, file, file_thumbnail_ext,
                         TALK_IDARRAY(filetype_get_voiceclip(attr)), false);

    /* it already is a .talk file, play this directly, but prefix it. */
    return talk_file(dir, NULL, file, NULL,
                     TALK_IDARRAY(LANG_VOICE_DIR_HOVER), false);
}

/* True while this cable session's dircache suspend is outstanding.
 *
 * dircache_suspend() nests, and browser_flush()/browser_restore() are called as
 * a pair per USB screen -- which a mid-connect blip runs more than once for a
 * single cable session. Tracking it here makes the suspend one per session
 * instead: without that, either the count climbs by one per session and the
 * cache never returns, or the blip releases it and rebuilds the tree while the
 * host is about to take the disk back. */
static bool dircache_suspended_for_usb = false;

/* These two functions are called by the USB and shutdown handlers */
void browser_flush(void)
{
     tc.is_browsing = false;/* clear browse to prevent reentry to a possibly missing file */
    tagcache_shutdown();

    tagcache_unload_ramcache();

    int old_val = global_status.dircache_size;

    if (!global_settings.dircache)
    {
        global_status.dircache_size = 0;
    }
    else if (!dircache_suspended_for_usb)
    {
        dircache_suspend();
        dircache_suspended_for_usb = true;

        struct dircache_info info;
        dircache_get_info(&info);

        global_status.dircache_size = info.last_size;
    }

    if (old_val != global_status.dircache_size)
        status_save(true);

}

/* A rescan is owed: the host changed the disk, but the cable was still in the
 * last time we looked. Survives any number of mid-connect blips and collapses
 * them into one scan. */
static bool rescan_pending = false;

#ifdef HAVE_HOTSWAP_STORAGE_AS_MAIN
/* The card may have been changed in another device, so the directory cache
 * is rebuilt and the library updated. */
void browser_card_returned(void)
{
    if (dircache_suspended_for_usb)
    {
        dircache_resume();
        dircache_suspended_for_usb = false;
    }
    tagcache_reinstate_ramcache();
    tagcache_update();
}
#endif

void browser_restore(void)
{

    /* Only a write can have changed anything; after a read-only session the disk
     * is byte-for-byte as we left it. */
    if (usb_core_host_wrote_storage())
        rescan_pending = true;

    /* Not yet, if the cable is still in. Windows unconfigures and reconfigures
     * us mid-connect (SET_CONFIG(0) ~1.7s in, SET_CONFIG(1) 300ms later), and
     * that arrives here as a disconnect although the cable never moved.
     * Scanning then is both wasted and actively harmful: the reconnect lands
     * 300ms later with the tagcache thread deep in a scan, and it then takes
     * 3.4s to acknowledge the storage handover -- measured, and the largest
     * single delay in mounting.
     *
     * usb_state stays USB_INSERTED for the whole of such a blip, so this is a
     * reliable test for it. A real extraction sets USB_EXTRACTED a moment after
     * the disconnect broadcast, so in principle we can look too early and defer
     * a rescan we should have run; the request simply stays pending and the next
     * disconnect picks it up. Erring that way is deliberate -- a briefly stale
     * database costs the user nothing they will notice, and a spurious rescan
     * costs three and a half seconds of every single connect. A host that
     * ejected the disk has finished with it, cable or not. */
    if (usb_inserted() && !usb_storage_is_ejected())
        return;

    /* The cable really is out, so release this session's suspend. Always --
     * left standing, it keeps the directory cache empty and every listing on
     * the disk for the rest of the run. */
    int dircache_rc = 0;
    if (dircache_suspended_for_usb)
    {
        dircache_rc = dircache_resume();
        dircache_suspended_for_usb = false;
    }

    if (!rescan_pending)
    {
        /* Nothing was written, so the database files are byte-for-byte what
         * they were and the RAM copy of them is still correct. browser_flush()
         * only cleared the flag, so handing the searches back is free -- and
         * without it the rest of the session reads every album name off the
         * disk, which is the difference between a tag browser that opens
         * instantly and one that does not. */
        tagcache_reload_ramcache();
        return;
    }

    rescan_pending = false;

    if (dircache_rc > 0)
    {
        /* Scanning the disk is background work, so it shows in the status bar
         * rather than over the screen. */
        ui_set_working(true);
        dircache_wait();
        ui_set_working(false);
    }

    /* The host wrote, but almost always music rather than the database
     * files: then the RAM copy is still right, and the scan below can use it
     * instead of waiting for a reload. */
    tagcache_reinstate_ramcache();
    tagcache_start_scan();
}
