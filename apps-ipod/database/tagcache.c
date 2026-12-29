/***************************************************************************
 * Original code from RockBox
 * was: apps/tagcache.c
 * Copyright (C) 2005 by Miika Pekkarinen
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The tag database itself: builds and loads the on-disk index, and answers
 * searches over it. The largest file in apps/.
 *
 * The diagram below is the component view; this is where those components
 * live in the file, in order:
 *   - on-disk structs, byte-swapping, and the typed read/write helpers
 *   - opening the master and per-tag database files
 *   - the temporary buffer used during commit, and the yield helper
 *   - lookup: finding an entry by filename, through the path index in RAM
 *     or by scanning the filename file on disk
 *   - search: running a query's clauses and retrieving matching tags
 *   - modification: writing tags back, and deleting entries
 *   - the builder: scanning the tree into a temporary DB
 *   - commit: sorting, uniquing and writing the real index
 *   - the RAM DB loader, and the control thread that drives build/commit
 *
 * Things that shape the whole file:
 *   - There is one file per tag plus a master index. A "seek" in a search
 *     result is a byte offset into one of those files, not a record number.
 *   - Everything on disk is written in the target's native byte order and
 *     swapped on read if the header says otherwise, which is why the typed
 *     read and write helpers exist rather than plain read() and write().
 *   - Building the database is long and must not block playback, so it runs
 *     on its own thread and calls do_timed_yield() throughout. Anything added
 *     to the build or commit path needs to keep doing that.
 *   - The RAM DB is optional: when it is loaded, lookups go through memory
 *     (find_entry_ram) and otherwise through the files (find_entry_disk).
 *     Most search code has to work either way.
 ****************************************************************************/

/*
 *                    TagCache API
 *
 *       ----------x---------x------------------x-----
 *                 |         |                  |              External
 * +---------------x-------+ |       TagCache   |              Libraries
 * | Modification routines | |         Core     |
 * +-x---------x-----------+ |                  |
 *   | (R/W)   |             |                  |           |
 *   |  +------x-------------x-+  +-------------x-----+     |
 *   |  |                      x==x Filters & clauses |     |
 *   |  | Search routines      |  +-------------------+     |
 *   |  |                      x============================x DirCache
 *   |  +-x--------------------+                            | (optional)
 *   |    | (R)                                             |
 *   |    | +-------------------------------+  +---------+  |
 *   |    | | DB Commit (sort,unique,index) |  |         |  |
 *   |    | +-x--------------------------x--+  | Control |  |
 *   |    |   | (R/W)                    | (R) | Thread  |  |
 *   |    |   | +----------------------+ |     |         |  |
 *   |    |   | | TagCache DB Builder  | |     +---------+  |
 *   |    |   | +-x-------------x------+ |                  |
 *   |    |   |   | (R)         | (W)    |                  |
 *   |    |   |   |          +--x--------x---------+        |
 *   |    |   |   |          | Temporary Commit DB |        |
 *   |    |   |   |          +---------------------+        |
 * +-x----x-------x--+                                      |
 * | TagCache RAM DB x==\(W) +-----------------+            |
 * +-----------------+   \===x                 |            |
 *   |    |   |   |      (R) |  Ram DB Loader  x============x DirCache
 * +-x----x---x---x---+   /==x                 |            | (optional)
 * | Tagcache Disk DB x==/   +-----------------+            |
 * +------------------+                                     |
 *
 */


/*#define LOGF_ENABLE*/
/*#define LOGF_CLAUSES define to enable logf clause matching (LOGF_ENABLE req'd) */

#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <ctype.h>
#include "config.h"
#include "system/library_files.h"
#include "database/libfile.h"
#include "ata_idle_notify.h"
#include "thread.h"
#include "kernel.h"
#include "system.h"
#include "logf.h"
#include "string-extra.h"
#include "usb.h"
#include "metadata.h"
#include "tagcache.h"
#include "database/path_key.h"
#include "database/scan_skip.h"
#include "database/sound_index.h"
#include "database/unreadable.h"
#include "db_spoken.h"
#include "db_names.h"
#include "db_featured.h"            /* DB_FEATURED_MAX_GUESTS */
#include "database/db_episode.h"
#include "metadata/art_cache.h"   /* art_cache_dir_hash */
#include "metadata/art_name.h"    /* art_name_hash */
#include "core_alloc.h"
#include "audio.h"
#include "crc32.h"
#include "system/strutil.h"
#include "settings/settings.h"
#include "system/debug_log.h"
#include "dir.h"
#include "pathfuncs.h"
#include "debug.h"
#include "dircache.h"
#include "errno.h"

#include "lang.h"
#include "widgets/splash.h"
#include "system/collate.h"
#include "eeprom_settings.h"
/* Whether the commit in progress should give up. It is honoured up to the
 * swap: until then the merge writes only .new files and the filename file's
 * tail, which commit() cuts back, so a cancel leaves the database as it was
 * and TAGCACHE_FILE_TEMP stays for the retry. Past the swap the commit
 * finishes, cancel or not. */
static bool usr_cancel(void);
#define USR_CANCEL usr_cancel()
/*
 * Define this to support non-native endian tagcache files.
 * Databases are always written in native endian so this is
 * basically only necessary to support databases generated
 * by the PC database tool.
 *
 * Adds around 0.5-1.0k of code.
 */
#define TAGCACHE_SUPPORT_FOREIGN_ENDIAN

/* Allow a little drift to the filename ordering (should not be too high/low). */
#define POS_HISTORY_COUNT 4

/* How much to pre-load entries while committing to prevent seeking. */
#define IDX_BUF_DEPTH 64

/* Tag Cache Header version 'TCHxx'. Increment when changing internal structures. */
#define TAGCACHE_MAGIC  0x54434810

/* How much to allocate extra space for ramcache. */
#define TAGCACHE_RESERVE 32768

/* Minimum memory to leave free for the audio buffer when allocating
 * tagcache tempbuf or ramcache. Prevents OOM panics in playback. */
#define TAGCACHE_MIN_AUDIO_RESERVE (1024 * 1024) /* 1 MB */

/*
 * Define how long one entry must be at least (longer -> less memory at commit).
 * Must be at least 4 bytes in length for correct alignment.
 */
#define TAGFILE_ENTRY_CHUNK_LENGTH   8

/* Used to guess the necessary buffer size at commit. */
#define TAGFILE_ENTRY_AVG_LENGTH   16

/* Max events in the internal tagcache command queue. */
#define TAGCACHE_COMMAND_QUEUE_LENGTH 32

/* Idle time before committing events in the command queue. */
#define TAGCACHE_COMMAND_QUEUE_COMMIT_DELAY  HZ*2

/* Dont commit database_tmp data. */
#define TAGCACHE_FILE_NOCOMMIT  "database_commit.ignore"

/* Temporary database containing new tags to be committed to the main db. */
#define TAGCACHE_FILE_TEMP       "database_tmp.tcd"

/* Leads the stamp a commit writes past the temp file's last entry: the
 * commit id its merge produces. */
#define TAGCACHE_TEMP_STAMP      0x54435354

/* The main database master index and numeric data. */
#define TAGCACHE_FILE_MASTER     "database_idx.tcd"

/* The main database string data. */
#define TAGCACHE_FILE_INDEX      "database_%d.tcd"

/* Present while a commit's .new files are being renamed into place */
#define TAGCACHE_FILE_SWAP       "database_swap.tcd"

/* Present while a rebuild runs: the database it replaces waits beside it,
 * each file under its own name plus TAGCACHE_OLD, until the new one is
 * whole. See rebuild_settle(). */
#define TAGCACHE_FILE_REBUILD    "database_rebuild.tcd"
#define TAGCACHE_OLD             ".old"

/* Present from a rebuild made for a database that would not load, until a
 * load succeeds or the owner asks for a rebuild. While it is, a failed load
 * asks for no rebuild. */
#define TAGCACHE_FILE_LOAD_REBUILT "database_load_rebuilt.tcd"


/* Flags */
#define FLAG_DELETED     0x0001  /* Entry has been removed from db */
#define FLAG_DIRTYNUM    0x0004  /* Numeric data has been modified */
#define FLAG_TRKNUMGEN   0x0008  /* Track number has been generated  */
#define FLAG_RESURRECTED 0x0010  /* Statistics data has been resurrected */
/* The top half holds the track's series_part (series_part.h), 0 for none */
#define FLAG_SERIES_SHIFT 16
#define FLAG_SERIES(flag) ((uint32_t)(flag) >> FLAG_SERIES_SHIFT)


#ifdef DBTOOL
/* database_pb builds its progress line and -v output from these */
#define DB_LOG(kind, msg) debug_log(DEBUG_LOG_TAGCACHE, kind ": %s", msg)
#else
/* On the player only a file the scan could not take is logged, with its
 * path: a line for every file walked fills the log's five files in a minute,
 * and the scan's own summary says how many were added */
#define DB_LOG(kind, msg) \
    do { \
        if (!strcmp(kind, "error")) \
            debug_log(DEBUG_LOG_TAGCACHE, "error: %s: %s", msg, path); \
    } while (0)
#endif

/* Tag Cache thread. */
static struct event_queue tagcache_queue SHAREDBSS_ATTR;
static long tagcache_stack[(DEFAULT_STACK_SIZE + 0x4000)/sizeof(long)];
static const char tagcache_thread_name[] = "tagcache";

/* Previous path when scanning directory tree recursively. */
static char curpath[TAGCACHE_BUFSZ];
/* Shared buffer for several build_index fns to reduce stack usage */
static char build_idx_buf[TAGCACHE_BUFSZ];
static const long build_idx_bufsz = sizeof(build_idx_buf);
/* Used when removing duplicates. */
static char *tempbuf;     /* Allocated when needed. */
static long tempbufidx;   /* Current location in buffer. */
static size_t tempbuf_size; /* Buffer size (TEMPBUF_SIZE). */
static long tempbuf_left; /* Buffer space left. */
static long tempbuf_pos;
static int tempbuf_handle;

#define SORTED_TAGS_COUNT 9
#define TAGCACHE_IS_UNIQUE(tag) (BIT_N(tag) & TAGCACHE_UNIQUE_TAGS)
#define TAGCACHE_IS_SORTED(tag) (BIT_N(tag) & TAGCACHE_SORTED_TAGS)
#define TAGCACHE_IS_NUMERIC_OR_NONUNIQUE(tag) \
    (BIT_N(tag) & (TAGCACHE_NUMERIC_TAGS | ~TAGCACHE_UNIQUE_TAGS))
/* Tags we want to get sorted (loaded to the tempbuf). */
#define TAGCACHE_SORTED_TAGS ((1LU << tag_artist) | (1LU << tag_album) | \
    (1LU << tag_genre) | (1LU << tag_composer) | (1LU << tag_comment) | \
    (1LU << tag_albumartist) | (1LU << tag_grouping) | (1LU << tag_title) | \
    (1LU << tag_virt_canonicalartist))

/* Uniqued tags (we can use these tags with filters and conditional clauses). */
#define TAGCACHE_UNIQUE_TAGS ((1LU << tag_artist) | (1LU << tag_album) | \
    (1LU << tag_genre) | (1LU << tag_composer) | (1LU << tag_comment) | \
    (1LU << tag_albumartist) | (1LU << tag_grouping) | \
    (1LU << tag_virt_canonicalartist))

/* String presentation of the tags defined in tagcache.h. Must be in correct order! */
static const char * const tags_str[] = { "artist", "album", "genre", "title",
    "filename", "composer", "comment", "albumartist", "grouping", "year",
    "discnumber", "tracknumber", "canonicalartist", "bitrate", "length",
    "playcount", "rating", "playtime", "lastplayed", "commitid", "mtime",
    "lastelapsed", "lastoffset"
#if !defined(LOGF_ENABLE) || !defined(LOGF_CLAUSES)
};
#define logf_clauses(...) do { } while(0)
#else /* strings for logf debugging */
    "tag_virt_basename", "tag_virt_length_min", "tag_virt_length_sec",
    "tag_virt_playtime_min", "tag_virt_playtime_sec",
    "tag_virt_entryage", "tag_virt_autoscore", "tag_virt_spoken",
    "tag_virt_episode"
};
/* more debug strings */
static const char * const tag_type_str[] = {
    [clause_none] = "clause_none", [clause_is] = "clause_is",
    [clause_is_not] = "clause_is_not", [clause_gt] = "clause_gt",
    [clause_gteq] = "clause_gteq", [clause_lt] = "clause_lt",
    [clause_lteq] = "clause_lteq", [clause_contains] = "clause_contains",
    [clause_not_contains] = "clause_not_contains",
    [clause_begins_with] = "clause_begins_with",
    [clause_not_begins_with] = "clause_not_begins_with",
    [clause_ends_with] = "clause_ends_with",
    [clause_not_ends_with] = "clause_not_ends_with",
    [clause_oneof] = "clause_oneof",
    [clause_contains_oneof] = "clause_contains_oneof",
    [clause_begins_oneof] = "clause_begins_oneof",
    [clause_ends_oneof] = "clause_ends_oneof",
    [clause_not_oneof] = "clause_not_oneof",
    [clause_not_contains_oneof] = "clause_not_contains_oneof",
    [clause_not_begins_oneof] = "clause_not_begins_oneof",
    [clause_not_ends_oneof] = "clause_not_ends_oneof",
    [clause_logical_or] = "clause_logical_or"
 };
#define logf_clauses logf
#endif /* !defined(LOGF_ENABLE) || !defined(LOGF_CLAUSES) */


/* Status information of the tagcache. */
static struct tagcache_stat tc_stat;

/* Queue commands. */
enum tagcache_queue {
    Q_STOP_SCAN = 0,
    Q_START_SCAN,
    Q_IMPORT_CHANGELOG,
    Q_UPDATE,
    Q_REBUILD,
    Q_RELOAD_RAMCACHE,

    /* Internal tagcache command queue. */
    CMD_UPDATE_MASTER_HEADER,
    CMD_UPDATE_NUMERIC,
};

struct tagcache_command_entry {
    int32_t command;
    int32_t idx_id;
    int32_t tag;
    int32_t data;
};

static struct tagcache_command_entry command_queue[TAGCACHE_COMMAND_QUEUE_LENGTH];
static volatile int command_queue_widx = 0;
static volatile int command_queue_ridx = 0;
static struct mutex command_queue_mutex SHAREDBSS_ATTR;

/* Moves whenever entry numbers stop meaning what they did: remove_files()
 * and tagcache_reinstate_ramcache() bump it. */
static volatile uint32_t db_generation;
/* Set once boot has loaded the skins; the boot scan waits for it. */
static volatile bool boot_finished;
/* A load found a tag file that disagrees with the master: the database is
 * rebuilt once the boot has finished. Once only, so a library that will not
 * load even rebuilt is not rebuilt at every boot: TAGCACHE_FILE_LOAD_REBUILT
 * carries rebuilt_for_load across boots, and load_marker says it is there. */
static bool rebuild_owed, rebuilt_for_load, load_marker;

/* Tag database structures. */

/* Variable-length tag entry in tag files. */
struct tagfile_entry {
    int32_t tag_length;  /* Length of the data in bytes including '\0' */
    int32_t idx_id;      /* Corresponding entry location in index file of not unique tags */
    char tag_data[0];  /* Begin of the tag data */
};

/* Fixed-size tag entry in master db index. */
struct index_entry {
    int32_t tag_seek[TAG_COUNT]; /* Location of tag data or numeric tag data */
    int32_t flag;                /* Status flags */
};

/* Header is the same in every file. */
struct tagcache_header {
    int32_t magic;       /* Header version number */
    int32_t datasize;    /* Data size in bytes */
    int32_t entry_count; /* Number of entries in this file */
};

struct master_header {
    struct tagcache_header tch;
    int32_t serial; /* Increasing counting number */
    int32_t commitid; /* Number of commits so far */
    int32_t dirty;
};

static struct master_header current_tcmh;


#define TC_ALIGN_PTR(p, type, gap_out_p) \
    ({ typeof (p) __p = (p);                                  \
       typeof (p) __palgn = ALIGN_UP(__p, __alignof__(type)); \
       *(gap_out_p) = (char *)__palgn - (char *)__p;          \
       __palgn; })

/* One live entry of the path index: path_key() of its filename, split so the
 * slot is 12 bytes rather than padded to 16. */
struct path_slot {
    uint32_t key_lo;
    uint32_t key_hi;
    int32_t  idx_id;
};

/* Header is created when loading database to ram. */
struct ramcache_header {
    char *tags[TAG_COUNT];       /* Tag file content; tag_filename's header only */
    int entry_count[TAG_COUNT];  /* Number of entries in the indices. */
    long tag_size[TAG_COUNT];    /* Bytes in each tags[], to bound a seek */
    int path_count;              /* Slots in the path index */
    int path_first;              /* Its byte offset from this header */
    int album_count;             /* Rows in the album table, 0 for none */
    int album_first;             /* Its byte offset from this header */
    int artist_count;
    int artist_first;
    struct index_entry indices[0]; /* Master index file content */
};

/* The path index, sorted by key. An offset rather than a pointer so a move of
 * the allocation needs nothing fixing. */
#define tcrc_path_slots \
    ((struct path_slot *)((char *)tcramcache.hdr + tcramcache.hdr->path_first))


/* In-RAM ramcache structure (not persisted) */
static struct tcramcache
{
    struct ramcache_header *hdr;      /* allocated ramcache_header */
    int handle;                       /* buffer handle */
    bool current;   /* holds the files as they are; a merge clears it */
} tcramcache;

static inline void tcrc_buffer_lock(void)
{
    core_pin(tcramcache.handle);
}

static inline void tcrc_buffer_unlock(void)
{
    core_unpin(tcramcache.handle);
}


/**
 * Full tag entries stored in a temporary file waiting
 * for commit to the cache. */
struct temp_file_entry {
    int32_t tag_offset[TAG_COUNT];
    int16_t tag_length[TAG_COUNT];
    int32_t flag;
    int32_t data_length;
};

struct tempbuf_id_list {
    long id;
    struct tempbuf_id_list *next;
};

struct tempbuf_searchidx {
    long idx_id;
    char *str;
    int seek;
    struct tempbuf_id_list idlist;
};

/* Lookup buffer for fixing messed up index while after sorting. */
static long commit_entry_count;

/* What build_index() leaves for merge_master(), which writes the master once
 * for every tag instead of each tag rewriting it in turn. For each sorted tag,
 * old seek / TAGFILE_ENTRY_CHUNK_LENGTH -> the seek in the new file (-1 for a
 * string no longer there); for every string tag, new entry i -> its seek.
 * Carved from the front of tempbuf for the length of a commit. */
static struct
{
    int32_t *remap[TAG_COUNT];
    long remap_len[TAG_COUNT];
    int32_t *newseek[TAG_COUNT];
} merge;
static long lookup_buffer_depth;
static struct tempbuf_searchidx **lookup;

/* Hash table over the strings in the commit buffer, so that tempbuf_insert()
 * finds a duplicate without comparing against every string inserted so far.
 * Chains run through tempbuf_hash_next[], indexed like the search index. A
 * mask of 0 means the table didn't fit and the search is linear. */
static int32_t *tempbuf_hash_heads;
static int32_t *tempbuf_hash_next;
static unsigned long tempbuf_hash_mask;

/* Used when building the temporary file. */
static int cachefd = -1, filenametag_fd;
static int total_entry_count = 0;
static int data_size = 0;
static int processed_dir_count;
/* A short write to the temp file, which on a full disk would otherwise leave
 * a header promising entries the file does not hold */
static bool cache_write_failed;

/* Thread safe locking. write_lock counts open searches and an import;
 * read_lock is a commit's, taken only once write_lock is clear. */
static volatile int write_lock;
static volatile int read_lock;
/* An import is writing the master: what a shutdown waits for besides a
 * commit. Open searches only read, and are not waited for. */
static volatile bool importing;

/* Sticky for the length of one commit. Trap: USR_CANCEL is asked again at the
 * guard around the master header update, long after the loops have fallen out.
 * Answered live it could read false there and write the header over an
 * incomplete index. */
static bool commit_cancelled;

static bool delete_entry(long idx_id);
static bool flush_deleted_tags(void);

static inline void str_setlen(char *buf, size_t len)
{
    buf[len] = '\0';
}

const char* tagcache_tag_to_str(int tag)
{
    return tags_str[tag];
}

static void swap_tagfile_entry(struct tagfile_entry *buf)
{
    if (tc_stat.econ)
    {
        buf->tag_length = swap32(buf->tag_length);
        buf->idx_id = swap32(buf->idx_id);
    }
}

static void swap_index_entry(struct index_entry *buf)
{
    if (tc_stat.econ)
    {
        for (int i = 0; i < TAG_COUNT; ++i)
            buf->tag_seek[i] = swap32(buf->tag_seek[i]);
        buf->flag = swap32(buf->flag);
    }
}

static void swap_tagcache_header(struct tagcache_header *buf)
{
    if (tc_stat.econ)
    {
        buf->magic = swap32(buf->magic);
        buf->datasize = swap32(buf->datasize);
        buf->entry_count = swap32(buf->entry_count);
    }
}

static void swap_master_header(struct master_header *buf)
{
    if (tc_stat.econ)
    {
        swap_tagcache_header(&buf->tch);
        buf->serial = swap32(buf->serial);
        buf->commitid = swap32(buf->commitid);
        buf->dirty = swap32(buf->dirty);
    }
}

static ssize_t read_tagfile_entry(int fd, struct tagfile_entry *buf)
{
    ssize_t ret = read(fd, buf, sizeof(*buf));
    if (ret == sizeof(*buf) && tc_stat.econ)
        swap_tagfile_entry(buf);

    return ret;
}

static ssize_t write_tagfile_entry(int fd, struct tagfile_entry *buf)
{
    struct tagfile_entry e = *buf;

    swap_tagfile_entry(&e);

    return write(fd, &e, sizeof(e));
}

enum e_read_errors {
    e_SUCCESS = 0,
    e_SUCCESS_LEN_ZERO = 1,
    e_ENTRY_SIZEMISMATCH,
    e_TAG_TOOLONG,
    e_TAG_SIZEMISMATCH
};

static enum e_read_errors
read_tagfile_entry_and_tag(int fd, struct tagfile_entry *tfe,
                           char* buf, int bufsz)
{
    if (read_tagfile_entry(fd, tfe) != sizeof(struct tagfile_entry))
        return e_ENTRY_SIZEMISMATCH;

    long tag_length = tfe->tag_length;
    if (tag_length < 0 || tag_length >= bufsz)
        return e_TAG_TOOLONG;

    if (tag_length > 0 && read(fd, buf, tag_length) != tag_length)
        return e_TAG_SIZEMISMATCH;

    str_setlen(buf, tag_length);
    return (tag_length > 0 && *buf) ? e_SUCCESS : e_SUCCESS_LEN_ZERO;
}

static ssize_t read_index_entries(int fd, struct index_entry *buf, size_t count)
{
    ssize_t ret = read(fd, buf, sizeof(*buf) * count);
    for (ssize_t i = 0; i < ret; i += sizeof(*buf))
        swap_index_entry(buf++);

    return ret;
}

static ssize_t write_index_entries(int fd, struct index_entry *buf, size_t count)
{
    /* One write for the batch. Through the one-sector file cache, a write
     * per 96-byte entry turns every sector into a read and a write of its
     * own; a batch goes out as whole sectors. */
    if (!tc_stat.econ)
        return write(fd, buf, sizeof(*buf) * count);

    ssize_t ret = 0;
    for (; count > 0; count--)
    {
        struct index_entry e = *buf++;
        swap_index_entry(&e);

        ssize_t rc = write(fd, &e, sizeof(e));
        if (rc < 0)
            return rc;
        ret += rc;
    }

    return ret;
}

static ssize_t read_tagcache_header(int fd, struct tagcache_header *buf)
{
    ssize_t ret = read(fd, buf, sizeof(*buf));
    if (ret == sizeof(*buf))
        swap_tagcache_header(buf);

    return ret;
}

static ssize_t write_tagcache_header(int fd, struct tagcache_header *buf)
{
    struct tagcache_header e = *buf;
    swap_tagcache_header(&e);
    return write(fd, &e, sizeof(e));
}

static ssize_t read_master_header(int fd, struct master_header *buf)
{
    ssize_t ret = read(fd, buf, sizeof(*buf));
    if (ret == sizeof(*buf))
        swap_master_header(buf);

    return ret;
}

static ssize_t write_master_header(int fd, struct master_header *buf)
{
    struct master_header e = *buf;
    swap_master_header(&e);
    return write(fd, &e, sizeof(e));
}

/*
 * open_db_fd and remove_db_file are noinline to minimize stack usage
 */
static int NO_INLINE open_db_fd(const char* filename, int mode)
{
    char buf[MAX_PATH];

    if(mode & O_CREAT)
    {
        if (mkdir(tc_stat.db_path) < 0 && errno != EEXIST)
            return -1;
    }

    return open_pathfmt(buf, sizeof(buf), mode, "%s/%s",
                        tc_stat.db_path, filename);
}

static int NO_INLINE remove_db_file(const char* filename)
{
    char buf[MAX_PATH];

    snprintf(buf, sizeof(buf), "%s/%s",
             tc_stat.db_path, filename);

    return remove(buf);
}

static bool NO_INLINE rename_db_file(const char *from, const char *to)
{
    char src[MAX_PATH];
    char dst[MAX_PATH];

    snprintf(src, sizeof(src), "%s/%s", tc_stat.db_path, from);
    snprintf(dst, sizeof(dst), "%s/%s", tc_stat.db_path, to);

    return rename(src, dst) == 0;
}

static int open_tag_fd(struct tagcache_header *hdr, int tag, bool write)
{
    int fd;
    char fname[MAX_PATH];

    if (TAGCACHE_IS_NUMERIC(tag) || tag < 0 || tag >= TAG_COUNT)
        return -1;

    fd = open_pathfmt(fname, sizeof(fname),
                      write ? O_RDWR : O_RDONLY, "%s/" TAGCACHE_FILE_INDEX,
                      tc_stat.db_path, tag);
    if (fd < 0)
    {
        logf("%s failed: tag=%d write=%d file= " TAGCACHE_FILE_INDEX,
             __func__, tag, write, tag);
        tc_stat.ready = false;
        return fd;
    }

    /* Check the header. */
    if (read_tagcache_header(fd, hdr) != sizeof(struct tagcache_header) ||
        hdr->magic != TAGCACHE_MAGIC)
    {
        logf("header error");
        tc_stat.ready = false;
        close(fd);
        return -2;
    }

    return fd;
}

static int open_master_file(const char *name, struct master_header *hdr,
                            bool write)
{
    int fd;
    int rc;

    fd = open_db_fd(name, write ? O_RDWR : O_RDONLY);
    if (fd < 0)
    {
        logf("master file open failed for R/W");
        /* Only the live master's loss makes the database not ready. A
         * commit's master.new failing is the commit's to report, and its
         * error path needs ready to restore the live master's header. */
        if (!strcmp(name, TAGCACHE_FILE_MASTER))
            tc_stat.ready = false;
        return fd;
    }

    rc = read(fd, hdr, sizeof(struct master_header));
    if (rc != sizeof(struct master_header))
    {
        logf("master file read failed");
        close(fd);
        return -1;
    }

    /* Tagcache files can have either endianness. A device will always
     * create files in its native endianness, but we accept non-native
     * endian files for compatibility reasons. */
    if (hdr->tch.magic == TAGCACHE_MAGIC)
        tc_stat.econ = false;
    else if (hdr->tch.magic == swap32(TAGCACHE_MAGIC))
    {
        tc_stat.econ = true;
        swap_master_header(hdr);
    }
    else
    {
        logf("master file bad magic: %08lx\n", (unsigned long)hdr->tch.magic);
        close(fd);
        return -2;
    }

    return fd;
}

static int open_master_fd(struct master_header *hdr, bool write)
{
    return open_master_file(TAGCACHE_FILE_MASTER, hdr, write);
}

static void merge_discard(void);
static bool db_file_exists(const char *filename);

/* Set when rebuild_settle() puts the old database back, cleared as a rebuild
 * starts */
static bool rebuild_restored;

/* Each file a rebuild replaces, by name: the master, then the string tags'
 * files. fn(name) for each. */
static void for_each_db_file(void (*fn)(const char *name))
{
    char name[32];

    fn(TAGCACHE_FILE_MASTER);
    for (int i = 0; i < TAG_COUNT; i++)
    {
        if (TAGCACHE_IS_NUMERIC(i))
            continue;
        snprintf(name, sizeof(name), TAGCACHE_FILE_INDEX, i);
        fn(name);
    }
}

static void set_aside(const char *name)
{
    char old[32];

    snprintf(old, sizeof(old), "%s" TAGCACHE_OLD, name);
    remove_db_file(old);
    if (!db_file_exists(name) || rename_db_file(name, old))
        return;
    debug_log(DEBUG_LOG_TAGCACHE, "rebuild: %s not set aside, removed", name);
    remove_db_file(name);
    if (db_file_exists(name))
        debug_log(DEBUG_LOG_TAGCACHE, "rebuild: %s would not go", name);
}

static void put_back(const char *name)
{
    char old[32];

    snprintf(old, sizeof(old), "%s" TAGCACHE_OLD, name);
    remove_db_file(name);
    rename_db_file(old, name);
}

static void drop_old(const char *name)
{
    char old[32];

    snprintf(old, sizeof(old), "%s" TAGCACHE_OLD, name);
    remove_db_file(old);
    if (db_file_exists(old))
        debug_log(DEBUG_LOG_TAGCACHE, "rebuild: %s would not go", old);
}

static void drop_new(const char *name)
{
    remove_db_file(name);
}

static void remove_files(void)
{
    int fd;
    logf("%s", __func__);

    rebuild_restored = false;
    tc_stat.ready = false;
    tc_stat.ramcache = false;
    tc_stat.econ = false;
    db_generation++;
    /* A failed swap's files too, or the rebuild's commit would finish that
     * swap over the new database. The marker first, so a cut between the two
     * leaves only .new files, which no swap is waiting on. */
    remove_db_file(TAGCACHE_FILE_SWAP);
    merge_discard();
    /* A rebuild tries every file again */
    unreadable_forget();
    /* The marker before the first rename, so a cut anywhere after it is
     * settled by putting the old files back. A marker already present is an
     * earlier rebuild's, whose old files are still the last whole database. */
    if (db_file_exists(TAGCACHE_FILE_REBUILD))
    {
        for_each_db_file(drop_new);
        return;
    }
    fd = open_db_fd(TAGCACHE_FILE_REBUILD, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0)
    {
        close(fd);
        for_each_db_file(set_aside);
    }
    else
        for_each_db_file(drop_new);
}

/* The entries in the master, or -1 when there is none to read */
static long master_entries(void)
{
    struct master_header hdr;
    int fd = open_master_fd(&hdr, false);

    if (fd < 0)
        return -1;
    close(fd);
    return hdr.tch.entry_count;
}

/* Ends a rebuild, at boot or as one stops. A temp file still waiting means
 * its commit has yet to run, and that decides nothing. Otherwise a master
 * with entries in it is the new database, and the old one goes; anything
 * less and the old one comes back whole. Old files with no marker are a
 * finished rebuild's that the cleanup did not reach. */
static void rebuild_settle(void)
{
    if (!db_file_exists(TAGCACHE_FILE_REBUILD))
    {
        for_each_db_file(drop_old);
        return;
    }
    if (db_file_exists(TAGCACHE_FILE_TEMP))
        return;

    if (master_entries() > 0 ||
        !db_file_exists(TAGCACHE_FILE_MASTER TAGCACHE_OLD))
    {
        debug_log(DEBUG_LOG_TAGCACHE, "rebuild: done, old database dropped");
        remove_db_file(TAGCACHE_FILE_REBUILD);
        for_each_db_file(drop_old);
        return;
    }

    debug_log(DEBUG_LOG_TAGCACHE, "rebuild: cut short, old database back");
    remove_db_file(TAGCACHE_FILE_SWAP);
    merge_discard();
    for_each_db_file(put_back);
    remove_db_file(TAGCACHE_FILE_REBUILD);
    rebuild_restored = true;
}

static bool check_all_headers(void)
{
    struct master_header myhdr;
    struct tagcache_header tch;
    int tag;
    int fd;

    if ( (fd = open_master_fd(&myhdr, false)) < 0)
        return false;

    close(fd);
    if (myhdr.dirty)
    {
        logf("tagcache is dirty!");
        return false;
    }

    memcpy(&current_tcmh, &myhdr, sizeof(struct master_header));

    for (tag = 0; tag < TAG_COUNT; tag++)
    {
        if (TAGCACHE_IS_NUMERIC(tag))
            continue;

        if ( (fd = open_tag_fd(&tch, tag, false)) < 0)
            return false;

        close(fd);
    }

    return true;
}

static bool update_master_header(void)
{
    struct master_header myhdr;
    int fd;

    if (!tc_stat.ready)
        return false;

    if ( (fd = open_master_fd(&myhdr, true)) < 0)
        return false;

    myhdr.serial = current_tcmh.serial;
    myhdr.commitid = current_tcmh.commitid;
    myhdr.dirty = current_tcmh.dirty;

    /* Write it back */
    lseek(fd, 0, SEEK_SET);
    write_master_header(fd, &myhdr);
    close(fd);

    return true;
}

static bool do_timed_yield(void)
{
    /* Sorting can lock up for quite a while, so yield occasionally */
    static long wakeup_tick = 0;
    if (TIME_AFTER(current_tick, wakeup_tick))
    {
        yield();
        wakeup_tick = current_tick + (HZ/25);
        return true;
    }
    return false;
}

static void allocate_tempbuf(void)
{
    /* Yeah, malloc would be really nice now :) */
    size_t size;
    tempbuf_size = 0;

    /* Need to pass dummy ops to prevent the buffer being moved
     * out from under us, since we yield during the tagcache commit.
     *
     * Don't grab ALL memory -- leave a reserve so audio_reset_buffer()
     * can still allocate if playback starts during a commit. Without
     * this, core_alloc_maximum() + buflib_ops_locked starves the audio
     * buffer and causes an OOM panic. */
    size = core_allocatable();
    if (size > TAGCACHE_MIN_AUDIO_RESERVE)
    {
        size -= TAGCACHE_MIN_AUDIO_RESERVE;
        tempbuf_handle = core_alloc_ex(size, &buflib_ops_locked);
        if (tempbuf_handle > 0)
        {
            tempbuf = core_get_data(tempbuf_handle);
            tempbuf_size = size;
        }
    }

}

static void free_tempbuf(void)
{
    if (tempbuf_size == 0)
        return ;

    tempbuf_handle = core_free(tempbuf_handle);
    tempbuf = NULL;
    tempbuf_size = 0;
}

/* Path index lookups since boot, for the database info screen. */
static volatile int path_found, path_missed;

static int path_slot_cmp(const void *a, const void *b)
{
    const struct path_slot *x = a, *y = b;

    if (x->key_hi != y->key_hi)
        return x->key_hi < y->key_hi ? -1 : 1;
    if (x->key_lo != y->key_lo)
        return x->key_lo < y->key_lo ? -1 : 1;
    return x->idx_id - y->idx_id;
}

/* ------------------------------------------------------------------ *
 * the album and artist tables                                        *
 * ------------------------------------------------------------------ */

#define tcrc_albums \
    ((struct tagcache_album *)((char *)tcramcache.hdr \
                               + tcramcache.hdr->album_first))
#define tcrc_artists \
    ((struct tagcache_artist *)((char *)tcramcache.hdr \
                                + tcramcache.hdr->artist_first))

/* Rows the tables may need, for sizing the RAM copy: an album per album
 * name, and one more per album artist for names they share, never more than
 * the tracks */
static size_t album_tables_size(int entries)
{
    struct tagcache_header h;
    int albums = 0, artists = 0;
    int fd;

    if ((fd = open_tag_fd(&h, tag_album, false)) >= 0)
    {
        albums = h.entry_count;
        close(fd);
    }
    if ((fd = open_tag_fd(&h, tag_albumartist, false)) >= 0)
    {
        artists = h.entry_count;
        close(fd);
    }
    return MIN(entries, albums + artists) * sizeof(struct tagcache_album)
           + artists * sizeof(struct tagcache_artist) + 16;
}

static int album_entry_cmp(const void *a, const void *b)
{
    const struct index_entry *x = &tcramcache.hdr->indices[*(const int32_t *)a];
    const struct index_entry *y = &tcramcache.hdr->indices[*(const int32_t *)b];

    if (x->tag_seek[tag_album] != y->tag_seek[tag_album])
        return x->tag_seek[tag_album] < y->tag_seek[tag_album] ? -1 : 1;
    if (x->tag_seek[tag_albumartist] != y->tag_seek[tag_albumartist])
        return x->tag_seek[tag_albumartist] < y->tag_seek[tag_albumartist]
               ? -1 : 1;
    return *(const int32_t *)a - *(const int32_t *)b;
}

static int seek_cmp(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;

    return x < y ? -1 : x > y;
}

static int album_row(long album_seek, long artist_seek)
{
    int lo = 0, hi = tcramcache.hdr->album_count - 1;

    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        const struct tagcache_album *r = &tcrc_albums[mid];

        if (r->album_seek == album_seek && r->artist_seek == artist_seek)
            return mid;
        if (r->album_seek < album_seek
            || (r->album_seek == album_seek && r->artist_seek < artist_seek))
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static int artist_row(long seek)
{
    int lo = 0, hi = tcramcache.hdr->artist_count - 1;

    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;

        if (tcrc_artists[mid].seek == seek)
            return mid;
        if (tcrc_artists[mid].seek < seek)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static int entry_album_row(int idx_id)
{
    const struct index_entry *e = &tcramcache.hdr->indices[idx_id];

    return album_row(e->tag_seek[tag_album], e->tag_seek[tag_albumartist]);
}

/* The track numbers an album is checked for repeats of */
#define TRACKS_SEEN 1024

/* During a load, once the master index is in: the album rows and the artist
 * rows, from the master alone, placed at *pp. scratch has room for a word per
 * entry and is free until the filename pass. False, with no tables, when
 * they do not fit; the RAM copy loads without them. */
static bool albums_group(int32_t *scratch, int entries, char **pp,
                         ssize_t *bytesleft)
{
    struct ramcache_header *hdr = tcramcache.hdr;
    struct tagcache_album *rows;
    struct tagcache_artist *arts;
    uint8_t tracks_seen[TRACKS_SEEN / 8];
    ssize_t gap;
    char *p;
    int n = 0, nrows = 0, nart = 0;

    hdr->album_count = 0;
    hdr->artist_count = 0;

    for (int i = 0; i < entries; i++)
    {
        if (!(hdr->indices[i].flag & FLAG_DELETED))
            scratch[n++] = i;
    }
    qsort(scratch, n, sizeof(*scratch), album_entry_cmp);
    for (int i = 0; i < n; i++)
    {
        const struct index_entry *a = i ? &hdr->indices[scratch[i - 1]]
                                        : NULL;
        const struct index_entry *b = &hdr->indices[scratch[i]];

        if (!a || a->tag_seek[tag_album] != b->tag_seek[tag_album]
            || a->tag_seek[tag_albumartist] != b->tag_seek[tag_albumartist])
            nrows++;
    }

    p = TC_ALIGN_PTR(*pp, struct tagcache_album, &gap);
    if (*bytesleft < gap + (ssize_t)(nrows * sizeof(*rows)))
        return false;
    rows = (struct tagcache_album *)p;
    memset(rows, 0, nrows * sizeof(*rows));

    for (int i = 0, r = -1; i < n; i++)
    {
        const struct index_entry *e = &hdr->indices[scratch[i]];
        long plays = e->tag_seek[tag_playcount];
        long track = e->tag_seek[tag_tracknumber];
        uint32_t series = FLAG_SERIES(e->flag);

        if (r < 0 || rows[r].album_seek != e->tag_seek[tag_album]
            || rows[r].artist_seek != e->tag_seek[tag_albumartist])
        {
            /* Repeats are looked for across an album name's rows, which
             * are adjacent: a podcast show is its album, and its artists
             * can differ by episode */
            if (r < 0 || rows[r].album_seek != e->tag_seek[tag_album])
                memset(tracks_seen, 0, sizeof(tracks_seen));
            r++;
            rows[r].album_seek = e->tag_seek[tag_album];
            rows[r].artist_seek = e->tag_seek[tag_albumartist];
            rows[r].first = scratch[i];
        }
        rows[r].last = scratch[i];
        rows[r].tracks++;
        if (track >= 1 && track <= TRACKS_SEEN)
        {
            uint8_t bit = 1u << ((track - 1) & 7);
            uint8_t *seen = &tracks_seen[(track - 1) >> 3];

            if (*seen & bit)
                rows[r].track_repeats = true;
            *seen |= bit;
        }
        if (e->tag_seek[tag_year] > rows[r].year)
            rows[r].year = e->tag_seek[tag_year];
        if (series && (!rows[r].series_part || series < rows[r].series_part))
            rows[r].series_part = series;
        if (plays > 0)
        {
            rows[r].playcount += plays;
            if (e->tag_seek[tag_lastplayed] > rows[r].lastplayed)
                rows[r].lastplayed = e->tag_seek[tag_lastplayed];
        }
    }

    /* The artists: the distinct album artists of the albums */
    for (int r = 0; r < nrows; r++)
        scratch[r] = rows[r].artist_seek;
    qsort(scratch, nrows, sizeof(*scratch), seek_cmp);
    for (int r = 0; r < nrows; r++)
    {
        if (r == 0 || scratch[r] != scratch[nart - 1])
            scratch[nart++] = scratch[r];
    }

    p += nrows * sizeof(*rows);
    p = TC_ALIGN_PTR(p, struct tagcache_artist, &gap);
    if (*bytesleft < (ssize_t)((char *)p - *pp)
                     + (ssize_t)(nart * sizeof(*arts)))
        return false;
    arts = (struct tagcache_artist *)p;
    memset(arts, 0, nart * sizeof(*arts));
    for (int a = 0; a < nart; a++)
    {
        arts[a].seek = scratch[a];
    }
    p += nart * sizeof(*arts);

    hdr->album_first = (char *)rows - (char *)hdr;
    hdr->album_count = nrows;
    hdr->artist_first = (char *)arts - (char *)hdr;
    hdr->artist_count = nart;
    *bytesleft -= p - *pp;
    *pp = p;
    return true;
}

/* During the filename pass: an album's art keys, from its first track */
static void albums_note_path(int idx_id, const char *filename)
{
    static char dir[TAGCACHE_BUFSZ];
    struct tagcache_album *r;
    uint64_t key;
    char *sep;
    int n;

    if (tcramcache.hdr->album_count == 0
        || (n = entry_album_row(idx_id)) < 0)
        return;
    r = &tcrc_albums[n];
    if (r->first != idx_id)
        return;

    r->file_art_hash = art_cache_dir_hash(filename);
    strmemccpy(dir, filename, sizeof(dir));
    sep = strrchr(dir, '/');
    if (!sep || sep == dir)
        return;
    *sep = '\0';                     /* track file -> album folder */
    r->art_hash = art_cache_dir_hash(dir);
    key = path_key(dir);
    r->dir_key_lo = (uint32_t)key;
    r->dir_key_hi = (uint32_t)(key >> 32);
}

/* The name at 'seek' in the RAM copy of tag file 'tag', or NULL for none or
 * <Untagged> */
static const char *row_name(int tag, long seek)
{
    const struct ramcache_header *hdr = tcramcache.hdr;
    const char *name;

    if (seek < 0
        || seek > hdr->tag_size[tag] - (long)sizeof(struct tagfile_entry))
        return NULL;
    name = ((const struct tagfile_entry *)&hdr->tags[tag][seek])->tag_data;
    return strcmp(name, UNTAGGED) ? name : NULL;
}

/* An artist's cover is its latest album's with art, the first on a tie */
static void take_cover(struct tagcache_artist *ar,
                       const struct tagcache_album *al)
{
    if (al->art_hash && (!ar->cover_hash || al->year > ar->cover_year))
    {
        ar->cover_hash = al->art_hash;
        ar->cover_year = al->year;
    }
}

/* Once every tag is in: what needs the genres, and the artists' figures */
static void albums_finish(int entries)
{
    struct ramcache_header *hdr = tcramcache.hdr;

    if (hdr->album_count == 0)
        return;

    for (int i = 0; i < entries; i++)
    {
        const struct index_entry *e = &hdr->indices[i];
        const struct tagfile_entry *g;
        int n;

        if ((e->flag & FLAG_DELETED) || e->tag_seek[tag_genre] < 0
            || e->tag_seek[tag_genre] >= hdr->tag_size[tag_genre])
            continue;
        g = (const struct tagfile_entry *)&hdr->tags[tag_genre]
                                                 [e->tag_seek[tag_genre]];
        if (db_spoken_is_spoken_genre(g->tag_data)
            && (n = entry_album_row(i)) >= 0)
        {
            tcrc_albums[n].spoken++;
            if (db_spoken_is_podcast_genre(g->tag_data))
                tcrc_albums[n].podcast++;
        }
    }

    for (int r = 0; r < hdr->album_count; r++)
    {
        struct tagcache_album *al = &tcrc_albums[r];
        int a = artist_row(al->artist_seek);

        /* A book's art is its first file's, and an album's its names':
         * one folder may hold several of either. An album with no name
         * keeps its first track's folder. */
        if (db_spoken_album_kind(al) == 1 && al->file_art_hash)
            al->art_hash = al->file_art_hash;
        else
        {
            const char *album = row_name(tag_album, al->album_seek);
            const char *artist = row_name(tag_albumartist, al->artist_seek);
            unsigned int key = album ? art_name_album_hash(artist, album) : 0;

            if (key)
                al->art_hash = key;
        }
        struct tagcache_artist *ar;

        if (a < 0)
            continue;
        ar = &tcrc_artists[a];
        ar->albums++;
        if (al->spoken == al->tracks)
            ar->spoken_albums++;
        if (al->podcast == al->tracks)
            ar->podcast_albums++;
        ar->playcount += al->playcount;
        if (al->lastplayed > ar->lastplayed)
            ar->lastplayed = al->lastplayed;
        if (ar->art_hash == 0)
            ar->art_hash = art_name_hash(row_name(tag_albumartist, ar->seek));
        al->artist_art_hash = ar->art_hash;
        if (db_spoken_album_kind(al) == 0)
            take_cover(ar, al);
    }

    /* A book or podcast is an artist's cover only where no music is */
    for (int r = 0; r < hdr->album_count; r++)
    {
        struct tagcache_album *al = &tcrc_albums[r];
        int a = artist_row(al->artist_seek);

        if (a >= 0 && db_spoken_album_kind(al) != 0
            && tcrc_artists[a].albums == tcrc_artists[a].spoken_albums)
            take_cover(&tcrc_artists[a], al);
    }
}

int tagcache_album_count(void)
{
    return tc_stat.ramcache ? tcramcache.hdr->album_count : 0;
}

bool tagcache_album_get(int n, struct tagcache_album *out)
{
    if (n < 0 || n >= tagcache_album_count())
        return false;
    *out = tcrc_albums[n];
    return true;
}

int tagcache_album_find(long album_seek, long artist_seek)
{
    /* A split album artist's album is under any string naming them. Rows
     * of one album name are adjacent, by artist seek. An album name under
     * two of their strings is two rows, and neither is the whole album, so
     * it has none, as a name shared by two albums has none. */
    if (db_names_is_handle(artist_seek))
    {
        int n = tagcache_album_find_name(album_seek);
        int found = -1;

        for (; n >= 0 && n < tagcache_album_count()
               && tcrc_albums[n].album_seek == album_seek; n++)
            if (db_names_match(artist_seek, tcrc_albums[n].artist_seek))
            {
                if (found >= 0)
                    return -1;
                found = n;
            }
        return found;
    }
    return tagcache_album_count() ? album_row(album_seek, artist_seek) : -1;
}

int tagcache_album_find_name(long album_seek)
{
    int lo = 0, hi = tagcache_album_count() - 1, found = -1;

    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;

        if (tcrc_albums[mid].album_seek < album_seek)
            lo = mid + 1;
        else
        {
            if (tcrc_albums[mid].album_seek == album_seek)
                found = mid;
            hi = mid - 1;
        }
    }
    return found;
}

int tagcache_album_of(int idx_id)
{
    if (!tagcache_album_count() || idx_id < 0
        || idx_id >= current_tcmh.tch.entry_count
        || (tcramcache.hdr->indices[idx_id].flag & FLAG_DELETED))
        return -1;
    return entry_album_row(idx_id);
}

int tagcache_artist_count(void)
{
    return tc_stat.ramcache ? tcramcache.hdr->artist_count : 0;
}

bool tagcache_artist_get(int n, struct tagcache_artist *out)
{
    if (n < 0 || n >= tagcache_artist_count())
        return false;
    *out = tcrc_artists[n];
    return true;
}

int tagcache_artist_find(long seek)
{
    return tagcache_artist_count() ? artist_row(seek) : -1;
}

void tagcache_album_played(int idx_id, long serial)
{
    int n = tagcache_album_of(idx_id);
    int a;

    if (n < 0)
        return;
    tcrc_albums[n].playcount++;
    if (serial > tcrc_albums[n].lastplayed)
        tcrc_albums[n].lastplayed = serial;
    a = artist_row(tcrc_albums[n].artist_seek);
    if (a >= 0)
    {
        tcrc_artists[a].playcount++;
        if (serial > tcrc_artists[a].lastplayed)
            tcrc_artists[a].lastplayed = serial;
    }
}

/* The albums' and artists' play figures totalled again from their entries,
 * once saved figures are folded into a RAM copy that totalled them before */
static void albums_retotal(void)
{
    int albums = tagcache_album_count();
    int artists = tagcache_artist_count();

    for (int r = 0; r < albums; r++)
        tcrc_albums[r].playcount = tcrc_albums[r].lastplayed = 0;
    for (int a = 0; a < artists; a++)
        tcrc_artists[a].playcount = tcrc_artists[a].lastplayed = 0;
    if (albums == 0)
        return;

    for (int i = 0; i < current_tcmh.tch.entry_count; i++)
    {
        const struct index_entry *e = &tcramcache.hdr->indices[i];
        long plays = e->tag_seek[tag_playcount];
        int n;

        if ((e->flag & FLAG_DELETED) || plays <= 0
            || (n = entry_album_row(i)) < 0)
            continue;
        tcrc_albums[n].playcount += plays;
        if (e->tag_seek[tag_lastplayed] > tcrc_albums[n].lastplayed)
            tcrc_albums[n].lastplayed = e->tag_seek[tag_lastplayed];
    }

    for (int r = 0; r < albums; r++)
    {
        const struct tagcache_album *al = &tcrc_albums[r];
        int a = artist_row(al->artist_seek);

        if (a < 0)
            continue;
        tcrc_artists[a].playcount += al->playcount;
        if (al->lastplayed > tcrc_artists[a].lastplayed)
            tcrc_artists[a].lastplayed = al->lastplayed;
    }
}

/* The live entry whose filename has this path_key(), or -1. Refuses unless
 * the RAM copy is in use, which is exactly when the index describes the
 * database: load_tagcache() builds it, and a commit turns the RAM copy off
 * before it writes.
 *
 * Nothing here yields, so the allocation cannot move under it. Where two
 * slots share a key -- the same file entered twice -- the first one not
 * deleted since the load is the answer. */
static int path_index_find(uint64_t key)
{
    const uint32_t hi = (uint32_t)(key >> 32), lo = (uint32_t)key;
    const struct path_slot *s;
    int first = 0, last;

    if (!tc_stat.ramcache)
        return -1;

    s = tcrc_path_slots;
    last = tcramcache.hdr->path_count;
    while (first < last)
    {
        int mid = first + (last - first) / 2;

        if (s[mid].key_hi < hi || (s[mid].key_hi == hi && s[mid].key_lo < lo))
            first = mid + 1;
        else
            last = mid;
    }

    for (; first < tcramcache.hdr->path_count
           && s[first].key_hi == hi && s[first].key_lo == lo; first++)
    {
        int idx_id = s[first].idx_id;

        /* A buffer commit() borrowed and USB then switched back on holds
         * scratch here, not entries */
        if (idx_id < 0 || idx_id >= current_tcmh.tch.entry_count)
            continue;
        if (!(tcramcache.hdr->indices[idx_id].flag & FLAG_DELETED))
        {
            path_found++;
            return idx_id;
        }
    }

    path_missed++;
    return -1;
}

/* The RAM copy's entry for a file, through the path index. Works under On and
 * Quick alike: the index needs no dircache. -1 when the file is not in the
 * database or the RAM copy is not in use; find_index() tells the two apart. */
static long find_entry_ram(const char *filename)
{
    return path_index_find(path_key(filename));
}

/* Longer than any "/<volume>" prefix a stored filename can carry */
#define FIND_VOLUME_SLACK 16

static long find_entry_disk(const char *filename_raw, bool localfd)
{
    struct tagfile_entry tfe;
    struct tagcache_header tch;
    static long last_pos = -1;
    long pos_history[POS_HISTORY_COUNT];
    unsigned int pos_history_idx = 0;
    unsigned int i;

    char buf[TAGCACHE_BUFSZ];
    const long bufsz = sizeof(buf);

    int fd;
    int pos = -1;
    long idx = -1;

    bool found = false;

    /* Matched as path_key() matches: without a volume specifier, and
     * ignoring case, as FAT does. */
    const char *filename = path_key_strip(filename_raw);

    /* The scan (!localfd) still looks, or a dirty database would have every
     * file added again. */
    if (!tc_stat.ready && localfd)
        return -2;

    fd = filenametag_fd;
    if (fd < 0 || localfd)
    {
        last_pos = -1;
        if ( (fd = open_tag_fd(&tch, tag_filename, false)) < 0)
            return -1;
    }

    check_again:

    if (last_pos > 0) /* pos gets cached to prevent reading from beginning */
        pos = lseek(fd, last_pos, SEEK_SET);
    else /* start back at beginning */
        pos = lseek(fd, sizeof(struct tagcache_header), SEEK_SET);

    long tag_length = strlen(filename) + 1; /* include NULL */

    if (tag_length < bufsz)
    {
        while (true)
        {
            for (i = pos_history_idx-1; i < pos_history_idx; i--)
                pos_history[i+1] = pos_history[i];
            pos_history[0] = pos;

            if (read_tagfile_entry(fd, &tfe) != sizeof(struct tagfile_entry))
            {
                logf("size mismatch find entry");
                break;
            }
            /* A damaged length of zero or less would step back over the
             * entry and read it again for ever: end the search here. */
            else if (tfe.tag_length <= 0)
            {
                logf("bad length find entry");
                break;
            }
            else
            {
                pos += sizeof(struct tagfile_entry) + tfe.tag_length;
                /* Read only an entry the name could be: the stored name
                 * keeps the volume the one sought was stripped of
                 * ("/<HDD0>/Music/x" for "/Music/x"), so it is that much
                 * longer. Trap: an exact length match never finds a stored
                 * path with a volume in it. */
                if (tfe.tag_length >= tag_length
                    && tfe.tag_length <= tag_length + FIND_VOLUME_SLACK
                    && tfe.tag_length < bufsz)
                {
                    if(read(fd, buf, tfe.tag_length) != tfe.tag_length)
                    {
                        logf("read error #2");
                        close(fd);
                        if (!localfd)
                            filenametag_fd = -1;
                        last_pos = -1;
                        return -3;
                    }
                    buf[tfe.tag_length] = '\0';
                    if (!strcasecmp(filename, path_key_strip(buf)))
                    {
                        last_pos = pos_history[pos_history_idx];
                        found = true;
                        idx = tfe.idx_id;
                        break ;
                    }
                }
                else
                    lseek(fd, pos, SEEK_SET);

            }
        }
        if (pos_history_idx < POS_HISTORY_COUNT - 1)
            pos_history_idx++;
    }

    /* Not found? */
    if (!found)
    {
        if (last_pos > 0) /* start back at the beginning */
        {
            last_pos = -1;
            logf("seek again");
            goto check_again;
        }

        idx = -4;
    }

    if (fd != filenametag_fd || localfd)
        close(fd);

    return idx;
}

/* A miss in a loaded path index is final. Falling through to the disk would
 * read the whole filename file only to agree with it. */
static int find_index(const char *filename)
{
    if (tc_stat.ramcache)
        return find_entry_ram(filename);

    return find_entry_disk(filename, true);
}

bool tagcache_find_index(struct tagcache_search *tcs, const char *filename)
{
    /* NOTE: on ret==true you need to call tagcache_search_finish(tcs) yourself */
    int idx_id;

    if (!tc_stat.ready)
        return false;

    idx_id = find_index(filename);
    if (idx_id < 0)
        return false;

    if (!tagcache_search(tcs, tag_filename))
        return false;

    tcs->entry_count = 0;
    tcs->idx_id = idx_id;

    return true;
}

static bool get_index(int masterfd, int idxid,
                      struct index_entry *idx, bool use_ram)
{
    bool localfd = false;

    if (idxid < 0)
    {
        logf("Incorrect idxid: %d", idxid);
        return false;
    }

    if (tc_stat.ramcache && use_ram)
    {
        /* the id may come from a game's script, not the database */
        if (idxid >= current_tcmh.tch.entry_count)
            return false;
        if (tcramcache.hdr->indices[idxid].flag & FLAG_DELETED)
            return false;

        *idx = tcramcache.hdr->indices[idxid];
        return true;
    }

    if (masterfd < 0)
    {
        struct master_header tcmh;

        localfd = true;
        masterfd = open_master_fd(&tcmh, false);
        if (masterfd < 0)
            return false;
    }

    lseek(masterfd, idxid * sizeof(struct index_entry)
          + sizeof(struct master_header), SEEK_SET);
    if (read_index_entries(masterfd, idx, 1) != sizeof(struct index_entry))
    {
        logf("read error #3");
        if (localfd)
            close(masterfd);

        return false;
    }

    if (localfd)
        close(masterfd);

    if (idx->flag & FLAG_DELETED)
        return false;

    return true;

    (void)use_ram;
}


static bool write_index(int masterfd, int idxid, struct index_entry *idx)
{
    /* Only the numeric data: the RAM copy's string seeks already match */
    if (tc_stat.ramcache)
    {
        struct index_entry *idx_ram = &tcramcache.hdr->indices[idxid];

        for (int tag = 0; tag < TAG_COUNT; tag++)
        {
            if (TAGCACHE_IS_NUMERIC(tag))
            {
                idx_ram->tag_seek[tag] = idx->tag_seek[tag];
            }
        }

        /* Don't touch the attributes. */
        idx_ram->flag = (idx->flag & 0x0000ffff)
            | (idx_ram->flag & 0xffff0000);
    }

    lseek(masterfd, idxid * sizeof(struct index_entry)
          + sizeof(struct master_header), SEEK_SET);
    if (write_index_entries(masterfd, idx, 1) != sizeof(struct index_entry))
    {
        logf("write error #3");
        logf("idxid: %d", idxid);
        return false;
    }

    return true;
}


static bool open_files(struct tagcache_search *tcs, int tag)
{
    if (tcs->idxfd[tag] < 0)
    {
        char fname[MAX_PATH];
        tcs->idxfd[tag] = open_pathfmt(fname, sizeof(fname),
                                       O_RDONLY, "%s/" TAGCACHE_FILE_INDEX,
                                       tc_stat.db_path, tag);
        if (tcs->idxfd[tag] < 0)
        {
            logf("File not open!");
            return false;
        }
    }

    return true;
}

static bool retrieve(struct tagcache_search *tcs, struct index_entry *idx,
                     int tag, char *buf, long bufsz)
{
    bool success = false;
    bool is_basename = false;
    struct tagfile_entry tfe;
    long seek;

    if (tag == tag_virt_basename)
    {
        tag = tag_filename;
        is_basename = true;
    }

    if (TAGCACHE_IS_NUMERIC(tag))
        goto failure;

    /* a deleted entry's tag_seek[] holds a CRC tombstone, not an offset */
    if (idx->flag & FLAG_DELETED)
    {
        logf("entry flagged as deleted");
        goto failure;
    }

    seek = idx->tag_seek[tag];
    if (seek < 0)
    {
        logf("Retrieve failed");
        goto failure;
    }

    /* Filenames are never held in RAM */
    if (tcs->ramsearch && tag != tag_filename)
    {
        struct tagfile_entry *ep =
            (struct tagfile_entry *)&tcramcache.hdr->tags[tag][seek];
        strmemccpy(buf, ep->tag_data, bufsz);
        success = true;
    }

    if (!success && open_files(tcs, tag))
    {
        lseek(tcs->idxfd[tag], seek, SEEK_SET);
        switch (read_tagfile_entry_and_tag(tcs->idxfd[tag], &tfe, buf, bufsz))
        {
            case e_ENTRY_SIZEMISMATCH:
                logf("read error #5");
                break;
            case e_TAG_TOOLONG:
                logf("too long tag #5");
                break;
            case e_TAG_SIZEMISMATCH:
                logf("read error #6");
                break;
            default:
                logf("unknown_error");
                break;
            case e_SUCCESS_LEN_ZERO:
            case e_SUCCESS:
                success = true;
                break;
        }
    }

    if (success)
    {
        if (is_basename)
        {
            char* basename = strrchr(buf, '/');
            if (basename != NULL)
                memmove(buf, basename + 1, strlen(basename)); /* includes NULL */
        }
        else if (tag == tag_title
                 && db_episode_shown_len(buf, strlen(buf)) != (int)strlen(buf)
                 && db_spoken_kind_seek(idx->tag_seek[tag_genre]) == 2)
            str_setlen(buf, db_episode_shown_len(buf, strlen(buf)));
        return true;
    }

failure:
    str_setlen(buf, 0);
    return false;
}

#define COMMAND_QUEUE_IS_EMPTY (command_queue_ridx == command_queue_widx)

static long tc_find_tag(int tag, int idx_id, const struct index_entry *idx)
{
    if (! COMMAND_QUEUE_IS_EMPTY && TAGCACHE_IS_NUMERIC(tag))
    {
        /* Attempt to find tag data through store-to-load forwarding in
           command queue */
        long result = -1;

        mutex_lock(&command_queue_mutex);

        int ridx = command_queue_widx;

        while (ridx != command_queue_ridx)
        {
            if (--ridx < 0)
                ridx = TAGCACHE_COMMAND_QUEUE_LENGTH - 1;

            if (command_queue[ridx].command == CMD_UPDATE_NUMERIC
                && command_queue[ridx].idx_id == idx_id
                && command_queue[ridx].tag == tag)
            {
                result = command_queue[ridx].data;
                break;
            }
        }

        mutex_unlock(&command_queue_mutex);

        if (result >= 0)
        {
            logf("tc_find_tag: Recovered tag %d value %lX from write queue",
                 tag, (unsigned long) result);
            return result;
        }
    }

    return idx->tag_seek[tag];
}

static inline long sec_in_ms(long ms)
{
    return (ms/1000) % 60;
}

static inline long min_in_ms(long ms)
{
    return (ms/1000) / 60;
}

static bool is_podcast(int idx_id, const struct index_entry *idx)
{
    return db_spoken_kind_seek(tc_find_tag(tag_genre, idx_id, idx)) == 2;
}

/* tag_virt_episode: 0 for anything but a podcast episode. The title is read
 * from RAM where the database is loaded, else from its file. The track
 * number counts only where no two of the show's episodes share one -- many
 * podcast apps number every episode 1 -- and so only with the album table,
 * which knows the show. */
static long episode_key(int idx_id, const struct index_entry *idx)
{
    long seek = idx->tag_seek[tag_title];
    long track = 0;
    char buf[256];
    const char *title = buf;
    struct tagcache_header hdr;
    struct tagfile_entry tfe;
    int fd;

    if ((idx->flag & FLAG_DELETED) || !is_podcast(idx_id, idx))
        return 0;

    if (tc_stat.ramcache)
    {
        long album = idx->tag_seek[tag_album];
        int row = tagcache_album_find_name(album);
        bool repeats = row < 0;

        title = ((struct tagfile_entry *)
                 &tcramcache.hdr->tags[tag_title][seek])->tag_data;
        for (; !repeats && row < tagcache_album_count()
               && tcrc_albums[row].album_seek == album; row++)
            repeats = tcrc_albums[row].track_repeats;
        if (!repeats)
            track = idx->tag_seek[tag_tracknumber];
    }
    else
    {
        fd = open_tag_fd(&hdr, tag_title, false);
        if (fd < 0)
            return 0;
        lseek(fd, seek, SEEK_SET);
        if (read_tagfile_entry_and_tag(fd, &tfe, buf, sizeof(buf))
            != e_SUCCESS)
            buf[0] = '\0';
        close(fd);
    }

    return db_episode_key(title, track, idx->tag_seek[tag_mtime]);
}

/* The length of a title as lists show it: a podcast episode's without the
 * date the scan put after it */
static int shown_title_len(int idx_id, const char *title, int len)
{
    struct index_entry idx;
    int shown = db_episode_shown_len(title, len);

    if (shown == len || !get_index(-1, idx_id, &idx, true)
        || !is_podcast(idx_id, &idx))
        return len;
    return shown;
}

static long check_virtual_tags(int tag, int idx_id,
                               const struct index_entry *idx)
{
    long data = 0;

    switch (tag)
    {
        case tag_virt_length_sec:
            data = sec_in_ms(tc_find_tag(tag_length, idx_id, idx));
            break;

        case tag_virt_length_min:
            data = min_in_ms(tc_find_tag(tag_length, idx_id, idx));
            break;

        case tag_virt_playtime_sec:
            data = sec_in_ms(tc_find_tag(tag_playtime, idx_id, idx));
            break;

        case tag_virt_playtime_min:
            data = min_in_ms(tc_find_tag(tag_playtime, idx_id, idx));
            break;

        case tag_virt_autoscore:
            if (tc_find_tag(tag_length, idx_id, idx) == 0
                || tc_find_tag(tag_playcount, idx_id, idx) == 0)
            {
                data = 0;
            }
            else
            {
                /* A straight calculus gives:
                     autoscore = 100 * playtime / length / playcout (1)
                   Now, consider the euclidian division of playtime by length:
                     playtime = alpha * length + beta
                   With:
                     0 <= beta < length
                   Now, (1) becomes:
                     autoscore = 100 * (alpha / playcout + beta / length / playcount)
                   Both terms should be small enough to avoid any overflow
                */
                long playtime = tc_find_tag(tag_playtime, idx_id, idx);
                long length = tc_find_tag(tag_length, idx_id, idx);
                long playcount = tc_find_tag(tag_playcount, idx_id, idx);
                data = 100 * (playtime / length) + (100 * (playtime % length)) / length;
                data /= playcount;
            }
            break;

        case tag_virt_spoken:
            data = db_spoken_kind_seek(tc_find_tag(tag_genre, idx_id, idx));
            break;

        case tag_virt_episode:
            data = episode_key(idx_id, idx);
            break;

        /* How many commits before the file has been added to the DB. */
        case tag_virt_entryage:
            data = current_tcmh.commitid
                   - tc_find_tag(tag_commitid, idx_id, idx) - 1;
            break;

        case tag_virt_basename:
            tag = tag_filename; /* return filename; caller handles basename */
            /* FALLTHRU */

        default:
            data = tc_find_tag(tag, idx_id, idx);
    }

    return data;
}

long tagcache_get_numeric(const struct tagcache_search *tcs, int tag)
{
    struct index_entry idx;

    if (!tc_stat.ready)
        return false;

    if (!TAGCACHE_IS_NUMERIC(tag))
        return -1;

    if (!get_index(tcs->masterfd, tcs->idx_id, &idx, true))
        return -2;

    return check_virtual_tags(tag, tcs->idx_id, &idx);
}

/* Several tags of the track under the cursor from one read of its index
 * entry, where tagcache_get_numeric() reads the entry again for each. A string
 * tag gives its seek, the value tagcache_search_add_filter() compares. */
bool tagcache_get_values(const struct tagcache_search *tcs,
                         const int *tags, long *out, int count)
{
    struct index_entry idx;
    int i;

    if (!tc_stat.ready || !get_index(tcs->masterfd, tcs->idx_id, &idx, true))
        return false;

    for (i = 0; i < count; i++)
        out[i] = check_virtual_tags(tags[i], tcs->idx_id, &idx);

    return true;
}

inline static bool str_ends_with(const char *str1, const char *str2)
{
    logf_clauses("%s %s %s", str1, __func__, str2);
    int str_len = strlen(str1);
    int clause_len = strlen(str2);

    if (clause_len > str_len)
        return false;

    return !strcasecmp(&str1[str_len - clause_len], str2);
}

inline static bool str_oneof(const char *str, const char *list)
{
    logf_clauses("%s %s %s", str, __func__, list);
    const char *sep;
    int l, len = strlen(str);

    while (*list)
    {
        sep = strchr(list, '|');
        l = sep ? (intptr_t)sep - (intptr_t)list : (int)strlen(list);
        if ((l==len) && !strncasecmp(str, list, len))
            return true;
        list += sep ? l + 1 : l;
    }

    return false;
}

inline static bool str_begins_ends_oneof(const char *str, const char *list, bool begins)
{
    logf_clauses("%s %s (%s) %s", str, __func__, begins ? "begins" : "ends", list);
    const char *sep;
    int l, len = strlen(str);

    while (*list)
    {
        sep = strchr(list, '|');
        l = sep ? (intptr_t)sep - (intptr_t)list : (int)strlen(list);
        if (begins ? collate_begins(str, list, l)
                   : l <= len && !strncasecmp(&str[len - l], list, l))
            return true;
        list += sep ? l + 1 : l;
    }

    return false;
}

inline static bool str_contains_oneof(const char *str, char *list)
{
    logf_clauses("%s %s %s", str, __func__, list);
	const char *sep;
	int l, len = strlen(str);
	
	while (*list)
	{
		sep = strchr(list, '|');
		l = sep ? (intptr_t)sep - (intptr_t)list : (int)strlen(list);
		list[l] = '\0';
		if (l <= len && strcasestr(str, list) != NULL) {
			if (sep) list[l] = '|';
			return true;
		}
		if (sep) list[l] = '|';
		list += sep ? l + 1 : l;
	}
	
	return false;
}

/* An article is skipped only with something after it: "The The" sorts as
 * "The", and a band called "A" stays under A. */
const char *tagcache_skip_article(const char *name)
{
    static const char * const articles[] = { "the ", "a ", "an " };

    for (size_t i = 0; i < ARRAYLEN(articles); i++)
    {
        size_t len = strlen(articles[i]);

        if (!strncasecmp(name, articles[i], len) && name[len] != '\0')
            return name + len;
    }

    return name;
}

const char *tagcache_sort_name(const char *name)
{
    return global_settings.sort_ignore_articles
        ? tagcache_skip_article(name) : name;
}

bool tagcache_tag_skips_articles(int tag)
{
    return tag == tag_artist || tag == tag_album || tag == tag_albumartist
        || tag == tag_virt_canonicalartist;
}

static bool check_against_clause(long numeric, const char *str,
                                 const struct tagcache_search_clause *clause)
{
    if (clause->numeric)
    {
        switch (clause->type)
        {
            case clause_is:
                return numeric == clause->numeric_data;
            case clause_is_not:
                return numeric != clause->numeric_data;
            case clause_gt:
                return numeric > clause->numeric_data;
            case clause_gteq:
                return numeric >= clause->numeric_data;
            case clause_lt:
                return numeric < clause->numeric_data;
            case clause_lteq:
                return numeric <= clause->numeric_data;
            default:
                logf("Incorrect numeric tag: %d", clause->type);
        }
    }
    else
    {
        int type = clause->type & ~CLAUSE_SORT_NAME;

        if (clause->type & CLAUSE_SORT_NAME)
            str = tagcache_sort_name(str);

        switch (type)
        {
            case clause_is:
                return !strcasecmp(clause->str, str);
            case clause_is_not:
                return strcasecmp(clause->str, str);
            case clause_gt:
                return 0>strcasecmp(clause->str, str);
            case clause_gteq:
                return 0>=strcasecmp(clause->str, str);
            case clause_lt:
                return 0<strcasecmp(clause->str, str);
            case clause_lteq:
                return 0<=strcasecmp(clause->str, str);
            case clause_contains:
                return (strcasestr(str, clause->str) != NULL);
            case clause_not_contains:
                return (strcasestr(str, clause->str) == NULL);
            case clause_begins_with:
                return collate_begins(str, clause->str, strlen(clause->str));
            case clause_not_begins_with:
                return !collate_begins(str, clause->str,
                                       strlen(clause->str));
            case clause_ends_with:
                return str_ends_with(str, clause->str);
            case clause_not_ends_with:
                return !str_ends_with(str, clause->str);
            case clause_oneof:
                return str_oneof(str, clause->str);
            case clause_not_oneof:
                return !str_oneof(str, clause->str);
            case clause_ends_oneof:
                /* Fall-Through */
            case clause_begins_oneof:
                return str_begins_ends_oneof(str, clause->str,
                                             type == clause_begins_oneof);
            case clause_not_ends_oneof:
                /* Fall-Through */
            case clause_not_begins_oneof:
                return !str_begins_ends_oneof(str, clause->str,
                                            type == clause_not_begins_oneof);
			case clause_contains_oneof:
				return str_contains_oneof(str, clause->str);
			case clause_not_contains_oneof:
				return !str_contains_oneof(str, clause->str);
            default:
                logf("Incorrect tag: %d", clause->type);
        }
    }

    return false;
}

/* check_against_clause(), and under Split Album Artists an album-artist
 * clause passes a joint string when one of the artists it names would */
static bool clause_passes(long seek, const char *str,
                          const struct tagcache_search_clause *clause)
{
    int parts[DB_FEATURED_MAX_GUESTS];
    int n;

    if (check_against_clause(seek, str, clause))
        return true;
    if (clause->tag != tag_albumartist || clause->numeric
        || !db_names_active())
        return false;
    n = db_names_joint_parts(seek, parts, ARRAYLEN(parts));
    for (int i = 0; i < n; i++)
        if (check_against_clause(seek, db_names_name(parts[i]), clause))
            return true;
    return false;
}

bool tagcache_name_passes(const struct tagcache_search *tcs, int tag,
                          const char *name)
{
    bool group = true;

    for (int i = 0; i < tcs->clause_count; i++)
    {
        const struct tagcache_search_clause *clause = tcs->clause[i];

        if (clause->type == clause_logical_or)
        {
            if (group)
                return true;
            group = true;
        }
        else if (clause->tag == tag && !clause->numeric
                 && !check_against_clause(0, name, clause))
            group = false;
    }
    return group;
}

static bool check_clauses(struct tagcache_search *tcs,
                          struct index_entry *idx,
                          struct tagcache_search_clause **clauses, int count)
{
    int i;

    /* Go through all conditional clauses. */
    for (i = 0; i < count; i++)
    {
        int seek;
        char buf[256];
        const int bufsz = sizeof(buf);
        char *str = buf;
        struct tagcache_search_clause *clause = clauses[i];

        logf_clauses("%s clause %d %s %s [%ld] %s",
            "Checking",  i, tag_type_str[clause->type & ~CLAUSE_SORT_NAME],
            tags_str[clause->tag],  clause->numeric_data,
            (clause->numeric || clause->str == NULL) ? "[NUMERIC?]" : clause->str);

        if (clause->type == clause_logical_or)
        {
            logf_clauses("Bailing");
            break; /* all conditions before logical-or satisfied --
                      stop processing clauses */
        }
        seek = check_virtual_tags(clause->tag, tcs->idx_id, idx);

        if (tcs->ramsearch)
        {
            struct tagfile_entry *tfe;

            if (!TAGCACHE_IS_NUMERIC(clause->tag))
            {
                if (clause->tag == tag_filename
                    || clause->tag == tag_virt_basename)
                {
                    /* The RAM copy keeps no filenames, so this is a disk
                     * read per entry, the RAM copy pinned throughout: a
                     * filename or basename clause over a large library
                     * takes seconds. */
                    if (!retrieve(tcs, idx,
                                  clause->tag, buf, bufsz))
                    {
                        tcs->failed = true;
                        return false;
                    }
                }
                else
                {
                    tfe = (struct tagfile_entry *)
                                        &tcramcache.hdr->tags[clause->tag][seek];
                    /* str points to movable data, but no locking required here,
                     * as no yield() is following */
                    str = tfe->tag_data;
                }
            }
        }
        else
        {
            struct tagfile_entry tfe;

            if (!TAGCACHE_IS_NUMERIC(clause->tag))
            {
                int tag = clause->tag;
                if (tag == tag_virt_basename)
                    tag = tag_filename;

                int fd = tcs->idxfd[tag];
                lseek(fd, seek, SEEK_SET);

                switch (read_tagfile_entry_and_tag(fd, &tfe, str, bufsz))
                {
                    case e_SUCCESS_LEN_ZERO: /* Check if entry has been deleted. */
                        return false;
                    case e_SUCCESS:
                        if (clause->tag == tag_virt_basename)
                        {
                            char *basename = strrchr(str, '/');
                            if (basename)
                                str = basename + 1;
                        }
                        break;
                    case e_ENTRY_SIZEMISMATCH:
                        logf("read error #15");
                        tcs->failed = true;
                        return false;
                    case e_TAG_TOOLONG:
                        logf("too long tag #6");
                        return false;
                    case e_TAG_SIZEMISMATCH:
                        logf("read error #16");
                        tcs->failed = true;
                        return false;
                    default:
                        logf("unknown_error");
                        break;;
                }
            }
        }

        if (!clause_passes(seek, str, clause))
        {
            /* Clause failed -- try finding a logical-or clause */
            while (++i < count)
            {
                if (clauses[i]->type == clause_logical_or)
                    break;
            }

            if (i < count)        /* Found logical-or? */
                continue;         /* Check clauses after logical-or */

            return false;
        }

        logf_clauses("%s clause %d %s %s [%ld] %s",
            "Found",  i, tag_type_str[clause->type & ~CLAUSE_SORT_NAME],
            tags_str[clause->tag],  clause->numeric_data,
            (clause->numeric || clause->str == NULL) ? "[NUMERIC?]" : clause->str);
    }

    return true;
}

bool tagcache_check_clauses(struct tagcache_search *tcs,
                            struct tagcache_search_clause **clause, int count)
{
    struct index_entry idx;

    if (count == 0)
        return true;

    if (!get_index(tcs->masterfd, tcs->idx_id, &idx, true))
        return false;

    return check_clauses(tcs, &idx, clause, count);
}

static bool add_uniqbuf(struct tagcache_search *tcs, uint32_t id)
{
    int i;

    /* If uniq buffer is not defined we must return true for search to work. */
    if (tcs->unique_list == NULL || (!TAGCACHE_IS_UNIQUE(tcs->type)
                                     && !TAGCACHE_IS_NUMERIC(tcs->type)))
    {
        return true;
    }

    /* An open-addressed hash set in the caller's buffer, so a level costs
     * its rows rather than rows x distinct values. A slot of 0 is empty, so
     * the key is id + 1; once full, duplicates are let through. */
    uint32_t cap = tcs->unique_list_capacity;
    uint32_t key = id + 1;

    if (cap == 0)
        return true;

    i = (key * 2654435761u) % cap;
    for (uint32_t n = 0; n < cap; n++)
    {
        if (tcs->unique_list[i] == key)
            return false;
        if (tcs->unique_list[i] == 0)
        {
            tcs->unique_list[i] = key;
            tcs->unique_list_count++;
            return true;
        }
        if (++i == (int)cap)
            i = 0;
    }

    return true;
}

/* Whether 'entry' passes filter j: its seek, or under Split Album Artists a
 * part's handle, which every album-artist string naming that part passes */
static inline bool filter_matches(const struct tagcache_search *tcs, int j,
                                  const struct index_entry *entry)
{
    int32_t have = entry->tag_seek[tcs->filter_tag[j]];
    int32_t want = tcs->filter_seek[j];

    return have == want
           || (tcs->filter_tag[j] == tag_albumartist
               && db_names_is_handle(want) && db_names_match(want, have));
}

static bool build_lookup_list(struct tagcache_search *tcs)
{
    struct index_entry entry;
    int i, j;

    tcs->seek_list_count = 0;

    if (tcs->ramsearch)
    {
        tcrc_buffer_lock(); /* lock because below makes a pointer to movable data */

        int end = MIN(tcs->seek_end, current_tcmh.tch.entry_count);
        int pos;

        /* With an id list, seek_pos counts through the list rather than the
         * index. */
        if (tcs->id_list)
            end = tcs->id_count;

        for (pos = tcs->seek_pos; pos < end; pos++)
        {
            struct tagcache_seeklist_entry *seeklist;
            struct index_entry *idx;

            if (tcs->seek_list_count == SEEK_LIST_SIZE)
                break ;

            i = tcs->id_list ? tcs->id_list[pos] : pos;
            if (i < 0 || i >= current_tcmh.tch.entry_count)
                continue;

            /* idx points to movable data, don't yield or reload */
            idx = &tcramcache.hdr->indices[i];

            /* Skip deleted files. */
            if (idx->flag & FLAG_DELETED)
                continue;

            /* Go through all filters.. */
            for (j = 0; j < tcs->filter_count; j++)
            {
                if (!filter_matches(tcs, j, idx))
                {
                    break ;
                }
            }

            if (j < tcs->filter_count)
                continue ;

            /* Check for conditions. */
            if (!check_clauses(tcs, idx, tcs->clause, tcs->clause_count))
            {
                if (tcs->failed)
                {
                    tcrc_buffer_unlock();
                    return false;
                }
                continue;
            }
            /* Add to the seek list if not already in uniq buffer (doesn't yield)*/
            if (!add_uniqbuf(tcs, idx->tag_seek[tcs->type]))
                continue;

            /* Lets add it. */
            seeklist = &tcs->seeklist[tcs->seek_list_count];
            seeklist->seek = idx->tag_seek[tcs->type];
            seeklist->flag = idx->flag;
            seeklist->idx_id = i;
            tcs->seek_list_count++;
        }

        tcrc_buffer_unlock();

        tcs->seek_pos = pos;

        return tcs->seek_list_count > 0;
    }

    if (tcs->masterfd < 0)
    {
        struct master_header tcmh;
        tcs->masterfd = open_master_fd(&tcmh, false);
        if (tcs->masterfd < 0)
        {
            tcs->failed = true;
            return false;
        }
        tcs->master_entry_count = tcmh.tch.entry_count;
    }

    if (lseek(tcs->masterfd, tcs->seek_pos * sizeof(struct index_entry) +
              sizeof(struct master_header), SEEK_SET) < 0)
    {
        tcs->failed = true;
        return false;
    }

    /* Bounded by the count the master header declares, so that a read
     * returning short is a truncated file rather than the end of one. Ending
     * the loop on the read instead cannot tell those apart, and answers a
     * partial list as though it were the whole answer. */
    while (tcs->seek_pos < MIN(tcs->seek_end, tcs->master_entry_count))
    {
        struct tagcache_seeklist_entry *seeklist;

        if (tcs->seek_list_count == SEEK_LIST_SIZE)
            break ;

        if (read_index_entries(tcs->masterfd, &entry, 1)
                != sizeof(struct index_entry))
        {
            tcs->failed = true;
            return false;
        }

        i = tcs->seek_pos;
        tcs->seek_pos++;

        /* Check if entry has been deleted. */
        if (entry.flag & FLAG_DELETED)
            continue;

        /* Go through all filters.. */
        for (j = 0; j < tcs->filter_count; j++)
        {
            if (!filter_matches(tcs, j, &entry))
                break ;
        }

        if (j < tcs->filter_count)
            continue ;

        /* Check for conditions. */
        if (!check_clauses(tcs, &entry, tcs->clause, tcs->clause_count))
        {
            if (tcs->failed)
                return false;
            continue;
        }

        /* Add to the seek list if not already in uniq buffer. */
        if (!add_uniqbuf(tcs, entry.tag_seek[tcs->type]))
            continue;

        /* Lets add it. */
        seeklist = &tcs->seeklist[tcs->seek_list_count];
        seeklist->seek = entry.tag_seek[tcs->type];
        seeklist->flag = entry.flag;
        seeklist->idx_id = i;
        tcs->seek_list_count++;

        yield();
    }

    return tcs->seek_list_count > 0;
}


/* The genre seeks tag_virt_spoken answers from hold good only for the commit
 * they were read at -- a commit re-sorts the tag files and moves every seek in
 * them. Refreshed as a search starts because that is the one point every
 * clause check is downstream of, and there is no other moment both late enough
 * to have a database and early enough to be before the question.
 *
 * Four things the flag and the captured commitid are each load-bearing for:
 *
 * db_spoken_build() runs a search of its own and so arrives back here. Without
 * the flag that is unbounded recursion rather than a wasted rebuild.
 *
 * The build's searches are refused while a commit holds the read lock, and a
 * commit can land between them. Recording the commitid read *before* it means
 * such a build is rebuilt next time rather than standing as current.
 *
 * A build that could not read the database records nothing, so it is retried
 * rather than leaving an empty table looking authoritative.
 *
 * A search starting while a build is in progress skips the update and reads
 * however much of the table is filled, so for the length of one rebuild it
 * may call an audiobook music. A lock would trade that for blocking a UI
 * search behind a background one, which is the worse of the two. */
static int32_t spoken_commitid = -1;
static uint32_t spoken_generation;
static bool spoken_building;

static void spoken_table_update(void)
{
    int32_t built_at;
    uint32_t built_gen;

    /* The generation too: a rebuild can leave commitid where it was. */
    if (spoken_building || (spoken_commitid == current_tcmh.commitid
                            && spoken_generation == db_generation))
        return;

    built_at = current_tcmh.commitid;
    built_gen = db_generation;

    spoken_building = true;
    if (db_spoken_build())
    {
        spoken_commitid = built_at;
        spoken_generation = built_gen;
    }
    spoken_building = false;
}

bool tagcache_search(struct tagcache_search *tcs, int tag)
{
    /* NOTE: call tagcache_search_finish(&tcs) when finished or BAD things may happen (TM) */
    struct tagcache_header tag_hdr;
    struct master_header   master_hdr;
    int i;

    /* Refused, not waited for, while a commit holds read_lock: that is the
     * commit's whole length, and the caller -- the UI, the audio thread, a
     * car's request -- would stop with it. Every caller treats false as the
     * database being busy. */
    memset(tcs, 0, sizeof(struct tagcache_search));
    if (read_lock || tc_stat.commit_step > 0 || !tc_stat.ready)
        return false;

    /* Before write_lock++ below, so the rebuild's own search is an ordinary
     * one rather than one nested inside a half-built search. */
    spoken_table_update();

    tcs->position = sizeof(struct tagcache_header);
    tcs->type = tag;
    tcs->seek_pos = 0;
    tcs->seek_end = INT_MAX;
    tcs->list_position = 0;
    tcs->seek_list_count = 0;
    tcs->filter_count = 0;
    tcs->masterfd = -1;

    for (i = 0; i < TAG_COUNT; i++)
        tcs->idxfd[i] = -1;

    tcs->ramsearch = tc_stat.ramcache;
    if (tcs->ramsearch)
    {
        tcs->entry_count = tcramcache.hdr->entry_count[tcs->type];
    }
    else
    {
        /* Always open as R/W so we can pass tcs to functions that modify data also
         * without failing. */
        tcs->masterfd = open_master_fd(&master_hdr, true);
        if (tcs->masterfd < 0)
            return false;

        tcs->master_entry_count = master_hdr.tch.entry_count;

        if (!TAGCACHE_IS_NUMERIC(tcs->type))
        {
            tcs->idxfd[tcs->type] = open_tag_fd(&tag_hdr, tcs->type, false);
            if (tcs->idxfd[tcs->type] < 0)
            {
                close(tcs->masterfd);
                tcs->masterfd = -1;
                return false;
            }

            tcs->entry_count = tag_hdr.entry_count;
        }
        else
        {
            tcs->entry_count = master_hdr.tch.entry_count;
        }
    }

    tcs->valid = true;
    tcs->initialized = true;
    write_lock++;

    return true;
}

void tagcache_search_set_uniqbuf(struct tagcache_search *tcs,
                                 void *buffer, long length)
{
    tcs->unique_list = (uint32_t *)buffer;
    tcs->unique_list_capacity = length / sizeof(*tcs->unique_list);
    tcs->unique_list_count = 0;
    memset(tcs->unique_list, 0,
           tcs->unique_list_capacity * sizeof(*tcs->unique_list));
}

void tagcache_search_set_range(struct tagcache_search *tcs, int first, int last)
{
    tcs->seek_pos = first;
    tcs->seek_end = last + 1;
}

bool tagcache_search_set_ids(struct tagcache_search *tcs,
                             const int *ids, int count)
{
    if (!tcs->ramsearch)
        return false;

    tcs->id_list = ids;
    tcs->id_count = count;
    tcs->seek_pos = 0;
    return true;
}

bool tagcache_search_add_filter(struct tagcache_search *tcs,
                                int tag, int seek)
{
    if (tcs->filter_count == TAGCACHE_MAX_FILTERS)
        return false;

    if (TAGCACHE_IS_NUMERIC_OR_NONUNIQUE(tag))
        return false;

    if (tag == tag_albumartist && db_names_is_handle(seek))
        db_names_wait();

    tcs->filter_tag[tcs->filter_count] = tag;
    tcs->filter_seek[tcs->filter_count] = seek;
    tcs->filter_count++;

    return true;
}

bool tagcache_search_add_clause(struct tagcache_search *tcs,
                                struct tagcache_search_clause *clause)
{
    int i;
    int clause_count = tcs->clause_count;

    if (clause_count >= TAGCACHE_MAX_CLAUSES)
    {
        logf("Too many clauses");
        return false;
    }

    if (clause->type != clause_logical_or)
    {
        /* BUGFIX OR'd clauses seem to be mishandled once made into a filter */
        if (clause_count <= 1 || tcs->clause[clause_count - 1]->type != clause_logical_or)
        {
            /* Check if there is already a similar filter in present (filters are
             * much faster than clauses).
             */
            for (i = 0; i < tcs->filter_count; i++)
            {
                if (tcs->filter_tag[i] == clause->tag)
                {
                    return true;
                }
            }
        }

        /* A basename clause reads the filenames' file, as check_clauses()
         * does: tag_virt_basename is TAG_COUNT, one past idxfd[]. */
        const int tag = clause->tag == tag_virt_basename ? tag_filename
                                                         : clause->tag;
        if (!TAGCACHE_IS_NUMERIC(tag) && tcs->idxfd[tag] < 0)
        {
            char fname[MAX_PATH];
            tcs->idxfd[tag] = open_pathfmt(fname, sizeof(fname), O_RDONLY,
                                           "%s/" TAGCACHE_FILE_INDEX,
                                           tc_stat.db_path, tag);
        }
    }

    tcs->clause[tcs->clause_count] = clause;
    tcs->clause_count++;

    return true;
}

/* A title result as lists show it */
static void shown_title(struct tagcache_search *tcs, char *buf)
{
    /* Not result_len: read from disk, that counts the padding after the
     * string as well */
    int len = shown_title_len(tcs->idx_id, buf, strlen(buf));

    str_setlen(buf, len);
    tcs->result_len = len + 1;
}

static bool get_next(struct tagcache_search *tcs, bool is_numeric, char *buf, long bufsz)
{
    struct tagfile_entry entry;

    if (tcs->idxfd[tcs->type] < 0 && !is_numeric
        && !tcs->ramsearch
        )
        return false;

    /* Relative fetch. */
    if (tcs->filter_count > 0 || tcs->clause_count > 0 || is_numeric
        || tcs->id_list
        /* RAM holds no filenames: the index walk reads them from disk and
         * skips deleted entries */
        || (tcs->ramsearch && tcs->type == tag_filename)
        )
    {
        struct tagcache_seeklist_entry *seeklist;

        /* Check for end of list. */
        if (tcs->list_position == tcs->seek_list_count)
        {
            tcs->list_position = 0;

            /* Try to fetch more. */
            if (!build_lookup_list(tcs))
            {
                tcs->valid = false;
                return false;
            }
        }

        seeklist = &tcs->seeklist[tcs->list_position];
        tcs->position = seeklist->seek;
        tcs->idx_id = seeklist->idx_id;
        tcs->list_position++;
    }
    else
    {
        if (tcs->entry_count == 0)
        {
            tcs->valid = false;
            return false;
        }

        tcs->entry_count--;
    }

    tcs->result_seek = tcs->position;

    if (is_numeric)
    {
        itoa_buf(buf, bufsz, tcs->position);
        tcs->result = buf;
        tcs->result_len = strlen(buf) + 1;
        return true;
    }

    /* Direct fetch. */
    if (tcs->ramsearch)
    {
        if (tcs->type != tag_filename)
        {
            struct tagfile_entry *ep;

            ep = (struct tagfile_entry *)&tcramcache.hdr->tags[tcs->type][tcs->position];
            /* don't return ep->tag_data directly as it may move */
            tcs->result_len = strlcpy(buf, ep->tag_data, bufsz) + 1;
            tcs->result = buf;
            tcs->idx_id = ep->idx_id;
            tcs->ramresult = false; /* was true before we copied to buf too */
            if (tcs->type == tag_title)
                shown_title(tcs, buf);

            /* Increase position for the next run. This may get overwritten. */
            tcs->position += sizeof(struct tagfile_entry) + ep->tag_length;

            return true;
        }
    }

    if (!open_files(tcs, tcs->type))
    {
        tcs->valid = false;
        tcs->failed = true;
        return false;
    }

    /* Seek stream to the correct position and continue to direct fetch. */
    lseek(tcs->idxfd[tcs->type], tcs->position, SEEK_SET);

    enum e_read_errors rc = read_tagfile_entry_and_tag(tcs->idxfd[tcs->type],
                                                       &entry, buf, bufsz);
    switch (rc)
    {
        case e_SUCCESS_LEN_ZERO:
        case e_SUCCESS:
             break;
        case e_ENTRY_SIZEMISMATCH:
            logf("read error #5");
            tcs->valid = false;
            tcs->failed = true;
            return false;
        case e_TAG_TOOLONG:
            tcs->valid = false;
            tcs->failed = true;
            logf("too long tag #2");
            logf("P:%lX/%" PRIX32, (unsigned long) tcs->position, entry.tag_length);
            return false;
        case e_TAG_SIZEMISMATCH:
            tcs->valid = false;
            tcs->failed = true;
            logf("read error #4");
            return false;
    }

    /**
     Update the position for the next read (this may be overridden
     if filters or clauses are being used).
     */
    tcs->position += sizeof(struct tagfile_entry) + entry.tag_length;

    tcs->result = buf;
    /* flush_deleted_tags() blanks a tag no longer used by writing '\0'
     * over its first byte, but keeps its length: report it as empty so
     * tagcache_get_next() skips it, as the RAM cache path does. */
    tcs->result_len = (rc == e_SUCCESS_LEN_ZERO) ? 1 : entry.tag_length + 1;
    tcs->idx_id = entry.idx_id;
    tcs->ramresult = false;
    if (tcs->type == tag_title)
        shown_title(tcs, buf);

    return true;
}

bool tagcache_get_next(struct tagcache_search *tcs, char *buf, long size)
{
    if (tcs->valid && tagcache_is_usable())
    {
        bool is_numeric = TAGCACHE_IS_NUMERIC(tcs->type);
        while (get_next(tcs, is_numeric, buf, size))
        {
            if (tcs->result_len > 1)
                return true;
        }
    }
    else if (tcs->valid)
        tcs->failed = true;     /* the database went away mid-search */
#ifdef LOGF_ENABLE
    if (tcs->unique_list_count > 0)
        logf(" uniqbuf: %d used / %d avail", tcs->unique_list_count, tcs->unique_list_capacity);
#endif

    return false;
}

bool tagcache_retrieve(struct tagcache_search *tcs, int idxid,
                       int tag, char *buf, long size)
{
    struct index_entry idx;

    *buf = '\0';
    if (!get_index(tcs->masterfd, idxid, &idx, true))
        return false;

    return retrieve(tcs, &idx, tag, buf, size);
}

bool tagcache_retrieve_two(struct tagcache_search *tcs, int idxid,
                           int tag_a, char *buf_a, long size_a,
                           int tag_b, char *buf_b, long size_b)
{
    struct index_entry idx;
    bool a, b;

    *buf_a = *buf_b = '\0';
    if (!get_index(tcs->masterfd, idxid, &idx, true))
        return false;
    a = retrieve(tcs, &idx, tag_a, buf_a, size_a);
    b = retrieve(tcs, &idx, tag_b, buf_b, size_b);
    return a && b;
}

void tagcache_search_finish(struct tagcache_search *tcs)
{
    int i;

    if (!tcs->initialized)
        return;

    if (tcs->masterfd >= 0)
    {
        close(tcs->masterfd);
        tcs->masterfd = -1;
    }

    for (i = 0; i < TAG_COUNT; i++)
    {
        if (tcs->idxfd[i] >= 0)
        {
            close(tcs->idxfd[i]);
            tcs->idxfd[i] = -1;
        }
    }

    tcs->ramsearch = false;
    tcs->valid = false;
    tcs->initialized = 0;
    if (write_lock > 0)
        write_lock--;
}

static struct tagfile_entry *get_tag(const struct index_entry *entry, int tag)
{
    return (struct tagfile_entry *)&tcramcache.hdr->tags[tag][entry->tag_seek[tag]];
}

static long get_tag_numeric(const struct index_entry *entry, int tag, int idx_id)
{
    return check_virtual_tags(tag, idx_id, entry);
}

static char* get_tag_string(const struct index_entry *entry, int tag)
{
    char* s = get_tag(entry, tag)->tag_data;
    return strcmp(s, UNTAGGED) ? s : NULL;
}

bool tagcache_fill_tags(struct mp3entry *id3, const char *filename)
{
    struct index_entry *entry;
    int idx_id;

    if (!tc_stat.ready || !tc_stat.ramcache)
        return false;

    /* Find the corresponding entry in tagcache. */

    if (filename != NULL)
        memset(id3, 0, sizeof(struct mp3entry));
    else /* Note: caller clears id3 prior to call */
        filename = id3->path;

    idx_id = find_entry_ram(filename);
    if (idx_id < 0)
        return false;

    /* The path, and nothing that makes the entry valid_mp3entry(): it is
     * tags without a file behind them, so no codec type and no size. Callers
     * cache a filled entry by its path, and a play is counted only for a
     * valid one. */
    if (filename != id3->path)
        strmemccpy(id3->path, filename, sizeof(id3->path));

    entry = &tcramcache.hdr->indices[idx_id];

    char* buf = id3->id3v2buf;
    ssize_t remaining = sizeof(id3->id3v2buf);

    /* this macro sets id3 strings by copying to the id3v2buf */
#define SET(x, y) do                                                           \
    {                                                                          \
        if (remaining > 0)                                                     \
        {                                                                      \
            x          = NULL; /* initialize with null if tag doesn't exist */ \
            char* src = get_tag_string(entry, y);                              \
            if (src)                                                           \
            {                                                                  \
                x = buf;                                                       \
                size_t len = strlcpy(buf, src, remaining) +1;                  \
                buf += len; remaining -= len;                                  \
            }                                                                  \
        }                                                                      \
    } while(0)


    SET(id3->title,         tag_title);
    SET(id3->artist,        tag_artist);
    SET(id3->album,         tag_album);
    SET(id3->genre_string,  tag_genre);
    SET(id3->composer,      tag_composer);
    SET(id3->comment,       tag_comment);
    SET(id3->albumartist,   tag_albumartist);
    SET(id3->grouping,      tag_grouping);

    id3->length     = get_tag_numeric(entry, tag_length, idx_id);
    id3->playcount  = get_tag_numeric(entry, tag_playcount, idx_id);
    id3->rating     = get_tag_numeric(entry, tag_rating, idx_id);
    id3->lastplayed = get_tag_numeric(entry, tag_lastplayed, idx_id);
    id3->score      = get_tag_numeric(entry, tag_virt_autoscore, idx_id) / 10;
    id3->year       = get_tag_numeric(entry, tag_year, idx_id);

    id3->discnum = get_tag_numeric(entry, tag_discnumber, idx_id);
    id3->tracknum = get_tag_numeric(entry, tag_tracknumber, idx_id);
    id3->bitrate = get_tag_numeric(entry, tag_bitrate, idx_id);
    if (id3->bitrate == 0)
        id3->bitrate = 1;

    if (global_settings.autoresume_enable
        || db_spoken_is_episode(id3->genre_string))
    {
        id3->elapsed = get_tag_numeric(entry, tag_lastelapsed, idx_id);
        logf("tagcache_fill_tags: Set elapsed for %s to %lX\n",
             id3->title, id3->elapsed);

        id3->offset = get_tag_numeric(entry, tag_lastoffset, idx_id);
        logf("tagcache_fill_tags: Set offset for %s to %lX\n",
             id3->title, id3->offset);
    }

    return true;
}

int tagcache_find_path(const char *path)
{
    return path_index_find(path_key(path));
}

int tagcache_find_key(uint64_t key)
{
    return path_index_find(key);
}

bool tagcache_path_slot(int n, uint64_t *key, int *idx_id)
{
    if (!tc_stat.ramcache || n < 0 || n >= tcramcache.hdr->path_count)
        return false;

    const struct path_slot *s = &tcrc_path_slots[n];
    *key = (uint64_t)s->key_hi << 32 | s->key_lo;
    *idx_id = tcramcache.hdr->indices[s->idx_id].flag & FLAG_DELETED
              ? -1 : s->idx_id;
    return true;
}

/* Linear: the index is sorted by key, not by idx_id. Nothing here yields. */
uint64_t tagcache_entry_key(int idx_id)
{
    if (!tc_stat.ramcache || idx_id < 0
        || idx_id >= current_tcmh.tch.entry_count)
        return 0;

    const struct path_slot *s = tcrc_path_slots;
    for (int n = tcramcache.hdr->path_count; n > 0; n--, s++)
        if (s->idx_id == idx_id)
            return (uint64_t)s->key_hi << 32 | s->key_lo;
    return 0;
}

int tagcache_path_slots(void)
{
    return tc_stat.ramcache ? tcramcache.hdr->path_count : 0;
}

int32_t tagcache_commit_id(void)
{
    return current_tcmh.commitid;
}

/* The RAM copy's entry, if it is live. A deleted entry's string seeks hold a
 * CRC of the text rather than a position (see delete_entry()), so they must
 * not be followed. */
static const struct index_entry *ram_entry(int idx_id)
{
    const struct index_entry *entry;

    if (!tc_stat.ramcache || idx_id < 0
        || idx_id >= current_tcmh.tch.entry_count)
        return NULL;

    entry = &tcramcache.hdr->indices[idx_id];
    return (entry->flag & FLAG_DELETED) ? NULL : entry;
}

bool tagcache_entry_string(int idx_id, int tag, char *buf, size_t size)
{
    const struct index_entry *entry = ram_entry(idx_id);
    const char *s;

    /* The RAM copy keeps no filenames, only their keys. */
    if (!entry || tag < 0 || tag >= TAG_COUNT || TAGCACHE_IS_NUMERIC(tag)
        || tag == tag_filename)
        return false;

    s = get_tag_string(entry, tag);
    if (!s)
        return false;

    strmemccpy(buf, s, size);
    return true;
}

/* sound_index_genre_of(), for the sound index's update to refold its
 * records' genre keys. */
static bool genre_by_key(uint64_t key, char *buf, size_t size)
{
    return tagcache_entry_string(path_index_find(key), tag_genre, buf, size);
}

bool tagcache_seek_string(int tag, long seek, char *buf, size_t size)
{
    const struct tagfile_entry *ep;
    int part;

    /* A part of a split album artist names itself */
    if (tag == tag_albumartist && (part = db_names_index(seek)) >= 0)
    {
        strmemccpy(buf, db_names_name(part), size);
        return true;
    }

    if (!tc_stat.ramcache || tag < 0 || tag >= TAG_COUNT
        || TAGCACHE_IS_NUMERIC(tag) || tag == tag_filename || seek < 0
        || seek > tcramcache.hdr->tag_size[tag]
                  - (long)sizeof(struct tagfile_entry))
        return false;

    ep = (const struct tagfile_entry *)&tcramcache.hdr->tags[tag][seek];
    if (!strcmp(ep->tag_data, UNTAGGED))
        return false;

    strmemccpy(buf, ep->tag_data, size);
    return true;
}

bool tagcache_entry_numeric(int idx_id, int tag, long *value)
{
    const struct index_entry *entry = ram_entry(idx_id);

    if (!entry || (unsigned)tag >= 32 || !TAGCACHE_IS_NUMERIC(tag))
        return false;

    *value = get_tag_numeric(entry, tag, idx_id);
    return true;
}

long tagcache_entry_seek(int idx_id, int tag)
{
    const struct index_entry *entry = ram_entry(idx_id);

    if (!entry || tag < 0 || tag >= TAG_COUNT || TAGCACHE_IS_NUMERIC(tag)
        || tag == tag_filename)
        return -1;
    return entry->tag_seek[tag];
}

bool tagcache_path_index_info(int *slots, int *found, int *missed)
{
    *found = path_found;
    *missed = path_missed;
    *slots = tc_stat.ramcache ? tcramcache.hdr->path_count : 0;
    return tc_stat.ramcache;
}

static inline void write_item(const char *item)
{
    int len = strlen(item) + 1;

    data_size += len;
    if (write(cachefd, item, len) != len)
        cache_write_failed = true;
}

static int check_if_empty(char **tag)
{
    int length;

    if (*tag == NULL || **tag == '\0')
    {
        *tag = UNTAGGED;
        return sizeof(UNTAGGED); /* Tag length */
    }

    length = strlen(*tag);
    if (length > TAG_MAXLEN)
    {
        logf("over length tag: %s", *tag);
        length = TAG_MAXLEN;
        str_setlen((*tag), length);
    }

    return length + 1;
}


/* GCC 3.4.6 for Coldfire can choose to inline this function. Not a good
 * idea, as it uses lots of stack and is called from a recursive function
 * (check_dir).
 */
/* The year a folder name starts with, as in "1998 - Album", or 0: four digits
 * from 1900 to 2099, then anything but a fifth digit. 'end' is the '/' after
 * the name. */
static int name_year(const char *start, const char *end)
{
    int year = 0;

    if (end - start < 4)
        return 0;
    for (int i = 0; i < 4; i++)
    {
        if (!isdigit((unsigned char)start[i]))
            return 0;
        year = year * 10 + (start[i] - '0');
    }
    if (isdigit((unsigned char)start[4]))
        return 0;

    return (year >= 1900 && year <= 2099) ? year : 0;
}

/* The year of the album a track's folder belongs to, or 0: the folder's own
 * name, or for a disc folder, the name of the folder above it. Only a disc
 * folder looks up -- above an album is usually the artist, and a band named
 * "1990s" is not a year. */
static int folder_name_year(const char *path)
{
    const char *end = strrchr(path, '/');
    const char *start = end;
    int year;

    if (end == NULL)
        return 0;
    while (start > path && start[-1] != '/')
        start--;

    year = name_year(start, end);
    if (year == 0 && start > path && is_disc_folder(start, end))
    {
        end = start - 1;
        start = end;
        while (start > path && start[-1] != '/')
            start--;
        year = name_year(start, end);
    }

    return year;
}

/* The entries the walk found, one bit each. After a walk that completed,
 * every live entry left unmarked is deleted before the commit -- a file that
 * has gone, or one outside the scan paths or under a database.ignore -- which
 * is also what lets a moved file keep its figures. Static, so it costs no
 * allocation; a larger library, or a database that is not ready, falls back
 * to check_deleted_files(). */
#define WALK_SEEN_MAX 65536
static uint32_t walk_seen[WALK_SEEN_MAX / 32];
static long walk_seen_count;
/* Set when the walk skipped a folder or could not look a file up, so an
 * unmarked entry may still exist: deletions are checked on storage instead. */
static bool walk_incomplete;
/* The walk started with a filename file to look files up in. Without one --
 * a first build, or a rebuild, which sets the database aside -- every file is
 * new, and failing to look one up loses nothing. */
static bool walk_had_names;
/* The folders the walk could not open or read to the end. Storage cannot
 * answer for the files under them either, so their entries are kept; past
 * WALK_UNREAD_MAX the storage check is skipped altogether. */
#define WALK_UNREAD_MAX 4
static char walk_unread[WALK_UNREAD_MAX][MAX_PATH];
static int walk_unread_count;

static void walk_note_unread(const char *dirname)
{
    if (walk_unread_count < WALK_UNREAD_MAX)
    {
        char *p = walk_unread[walk_unread_count];
        size_t len = strlcpy(p, dirname, MAX_PATH);

        /* A search root may end in '/'; the test below adds its own */
        if (len > 1 && len < MAX_PATH && p[len - 1] == '/')
            p[len - 1] = '\0';
    }
    if (walk_unread_count <= WALK_UNREAD_MAX)
        walk_unread_count++;
}

/* Compared without the volume, as find_entry_*() compare: a stored path and
 * the walk's can differ in it. A root -- "/" or a bare volume -- holds
 * everything. */
static bool walk_unread_holds(const char *path)
{
    path = path_key_strip(path);
    for (int i = 0; i < MIN(walk_unread_count, WALK_UNREAD_MAX); i++)
    {
        const char *dir = path_key_strip(walk_unread[i]);
        size_t len = strlen(dir);

        if (len <= 1 || (dir[1] == '<' && !strchr(dir + 1, '/')))
            return true;
        if (!strncasecmp(path, dir, len) && path[len] == '/')
            return true;
    }
    return false;
}

static bool walk_checks_deletions(void)
{
    return tc_stat.ready && current_tcmh.tch.entry_count <= WALK_SEEN_MAX;
}

/* A podcast episode's title with its date after it, and its description
 * (db_episode.c) */
static char episode_title[256];
static char episode_comment[TAG_MAXLEN - 32];

static void NO_INLINE add_tagcache(char *path, unsigned long mtime)
{
    #define ADD_TAG(entry, tag, data) \
        /* Adding tag */                              \
        entry.tag_length[tag] = check_if_empty(data); \
        entry.tag_offset[tag] = offset;               \
        offset += entry.tag_length[tag]

    struct mp3entry id3;
    struct temp_file_entry entry;
    bool ret;
    int fd;
    int idx_id = -1;
    char tracknumfix[3];
    int offset = 0;
    int path_length = strlen(path);
    bool has_artist;

    DB_LOG("file", path);

    if (cachefd < 0)
        return ;

    /* Check for overlength file path. */
    if (path_length > MAX_PATH || path_length > TAG_MAXLEN)
    {
        /* Path can't be shortened. */
        logf("Too long path: %s", path);
        DB_LOG("error", "path too long");
        return ;
    }

    /* Check if the file is supported. */
    if (probe_file_format(path) == AFMT_UNKNOWN)
        return ;

    /* Check if the file is already cached. A miss in the RAM copy's path
     * index is final; only without one does the disk have to be asked, at
     * the cost of a scan of the filename file for every file not found. */
    if (tc_stat.ramcache)
        idx_id = find_entry_ram(path);
    else if (filenametag_fd >= 0)
        idx_id = find_entry_disk(path, false);

    /* find_entry_disk() drops the descriptor on a read error. */
    if (!tc_stat.ramcache && walk_had_names && filenametag_fd < 0)
        walk_incomplete = true;

    if (idx_id >= 0 && idx_id < walk_seen_count)
        walk_seen[idx_id / 32] |= 1u << (idx_id % 32);

    /* Check if file has been modified. */
    if (idx_id >= 0)
    {
        struct index_entry idx;

        /* TODO: Mark that the index exists (for fast reverse scan) */
        /* found_idx[idx_id/8] |= idx_id%8; */

        if (!get_index(-1, idx_id, &idx, true))
        {
            logf("failed to retrieve index entry");
            DB_LOG("error", "failed to retrieve index entry");
            return ;
        }

        if ((unsigned long)idx.tag_seek[tag_mtime] == mtime)
        {
            /* No changes to file. */
            return ;
        }

        /* Metadata might have been changed. Delete the entry. */
        logf("Re-adding: %s", path);
        DB_LOG("info", "re-adding");
        if (!delete_entry(idx_id))
        {
            logf("delete_entry failed: %d", idx_id);
            DB_LOG("error", "delete entry failed");
            return ;
        }
    }

    /* Refused before and unchanged since: not parsed again */
    if (unreadable_known(path, mtime))
    {
        DB_LOG("error", "unreadable before");
        tc_stat.scan_unreadable++;
        return ;
    }

    /* Opened here so a file that cannot be opened -- every descriptor in use,
     * a read error -- is tried again next walk rather than remembered as one
     * the parser refused. */
    fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        logf("open failed: %s", path);
        DB_LOG("error", "open failed");
        return ;
    }

    /*memset(&id3, 0, sizeof(struct mp3entry)); -- get_metadata does this for us */
    memset(&entry, 0, sizeof(struct temp_file_entry));
    memset(&tracknumfix, 0, sizeof(tracknumfix));
    ret = get_metadata_ex(&id3, fd, path,
                          METADATA_EXCLUDE_ID3_PATH | METADATA_CLOSE_FD_ON_EXIT);

    if (!ret)
    {
        logf("get_metadata failed: %s", path);
        DB_LOG("error", "get_metadata failed");
        tc_stat.scan_unreadable++;
        unreadable_add(path, mtime);
        return ;
    }

    /* Skip files with video tracks (e.g. music videos in MP4 containers) */
    if (id3.has_video)
        return ;

    logf("-> %s", path);

    if (id3.tracknum < 0)              /* Track number missing? */
    {
        id3.tracknum = -1;
    }

    /* Numeric tags */
    entry.tag_offset[tag_year] = id3.year;
    if (global_settings.year_from_folder)
    {
        int year = folder_name_year(path);

        if (year > 0)
            entry.tag_offset[tag_year] = year;
    }
    entry.tag_offset[tag_discnumber] = id3.discnum;
    entry.tag_offset[tag_tracknumber] = id3.tracknum;
    entry.tag_offset[tag_length] = id3.length;
    entry.tag_offset[tag_bitrate] = id3.bitrate;
    entry.tag_offset[tag_mtime] = mtime;
    entry.flag = (uint32_t)id3.series_part << FLAG_SERIES_SHIFT;

    /* String tags. */
    has_artist = id3.artist != NULL
        && strlen(id3.artist) > 0;

    /* No album artist is the artist's own album, so every view grouped by
     * album artist finds the track under its artist, not under <Untagged>. */
    if (has_artist && (id3.albumartist == NULL || id3.albumartist[0] == '\0'))
        id3.albumartist = id3.artist;

    if (id3.genre_string && db_spoken_is_podcast_genre(id3.genre_string))
    {
        id3.title = (char *)db_episode_title(id3.title, id3.year_string, path,
                                             episode_title,
                                             sizeof(episode_title));
        if (db_episode_comment(path, episode_comment, sizeof(episode_comment)))
            id3.comment = episode_comment;
    }

    ADD_TAG(entry, tag_filename, &path);
    ADD_TAG(entry, tag_title, &id3.title);
    ADD_TAG(entry, tag_artist, &id3.artist);
    ADD_TAG(entry, tag_album, &id3.album);
    ADD_TAG(entry, tag_genre, &id3.genre_string);
    ADD_TAG(entry, tag_composer, &id3.composer);
    ADD_TAG(entry, tag_comment, &id3.comment);
    ADD_TAG(entry, tag_albumartist, &id3.albumartist);
    if (has_artist)
    {
        ADD_TAG(entry, tag_virt_canonicalartist, &id3.artist);
    }
    else
    {
        ADD_TAG(entry, tag_virt_canonicalartist, &id3.albumartist);
    }
    /* Grouping as tagged, <Untagged> when it is not -- never a copy of the
     * title, which made it a second sorted file of every title for each
     * commit to rewrite, read by nothing. */
    ADD_TAG(entry, tag_grouping, &id3.grouping);
    entry.data_length = offset;

    /* Write the header */
    if (write(cachefd, &entry, sizeof(struct temp_file_entry))
        != (ssize_t)sizeof(struct temp_file_entry))
        cache_write_failed = true;

    /* And tags also... Correct order is critical */
    write_item(path);
    write_item(id3.title);
    write_item(id3.artist);
    write_item(id3.album);
    write_item(id3.genre_string);
    write_item(id3.composer);
    write_item(id3.comment);
    write_item(id3.albumartist);
    if (has_artist)
    {
        write_item(id3.artist);
    }
    else
    {
        write_item(id3.albumartist);
    }
    write_item(id3.grouping);

    total_entry_count++;
    if (idx_id >= 0)
        tc_stat.scan_changed++;
    else
    {
        tc_stat.scan_added++;
        DB_LOG("info", "added");
    }

    #undef ADD_TAG
}


static bool tempbuf_insert(char *str, int id, int idx_id, bool unique)
{
    struct tempbuf_searchidx *index = (struct tempbuf_searchidx *)tempbuf;
    int len = strlen(str)+1;
    int i;
    unsigned *crcbuf = (unsigned *)&tempbuf[tempbuf_size-4];
    /* FNV-1a over the string folded to lower case, as strcasecmp() compares */
    unsigned hash = 2166136261u;
    for (i = 0; i < len - 1; i++)
        hash = (hash ^ (unsigned char)tolower(str[i])) * 16777619u;

    if (unique)
    {
        /* A different hash means a different string. On several matches
         * take the oldest, as a linear search from the start would. */
        long found = -1;

        if (tempbuf_hash_mask)
        {
            for (i = tempbuf_hash_heads[hash & tempbuf_hash_mask]; i >= 0;
                 i = tempbuf_hash_next[i])
            {
                if (crcbuf[-i] == hash && !strcasecmp(str, index[i].str))
                    found = i;
            }
        }
        else
        {
            for (i = 0; i < tempbufidx; i++)
            {
                if (crcbuf[-i] == hash && !strcasecmp(str, index[i].str))
                {
                    found = i;
                    break;
                }
            }
        }

        if (found >= 0)
        {
            if (id < 0 || id >= lookup_buffer_depth)
            {
                logf("lookup buf overf.: %d", id);
                return false;
            }

            lookup[id] = &index[found];
            return true;
        }
    }

    /* Insert to the hash buffer. */
    crcbuf[-tempbufidx] = hash;
    tempbuf_left -= 4;

    /* Insert it to the buffer. */
    tempbuf_left -= len;
    if (tempbuf_left - 4 < 0 || tempbufidx >= commit_entry_count)
    {
        logf("temp buf error rem: %ld idx: %ld / %ld",
             tempbuf_left, tempbufidx, commit_entry_count-1);
        return false;
    }
    if (id >= lookup_buffer_depth)
    {
        logf("lookup buf overf. #2: %d", id);
        return false;
    }

    if (id >= 0)
    {
        lookup[id] = &index[tempbufidx];
        index[tempbufidx].idlist.id = id;
    }
    else
        index[tempbufidx].idlist.id = -1;

    index[tempbufidx].idlist.next = NULL;
    index[tempbufidx].idx_id = idx_id;
    index[tempbufidx].seek = -1;
    index[tempbufidx].str = &tempbuf[tempbuf_pos];
    memcpy(index[tempbufidx].str, str, len);
    tempbuf_pos += len;

    if (tempbuf_hash_mask)
    {
        unsigned long bucket = hash & tempbuf_hash_mask;
        tempbuf_hash_next[tempbufidx] = tempbuf_hash_heads[bucket];
        tempbuf_hash_heads[bucket] = tempbufidx;
    }

    tempbufidx++;

    return true;
}

static int compare(const void *p1, const void *p2)
{
    do_timed_yield();

    struct tempbuf_searchidx *e1 = (struct tempbuf_searchidx *)p1;
    struct tempbuf_searchidx *e2 = (struct tempbuf_searchidx *)p2;

    if (strcmp(e1->str, UNTAGGED) == 0)
    {
        if (strcmp(e2->str, UNTAGGED) == 0)
            return 0;
        return -1;
    }
    else if (strcmp(e2->str, UNTAGGED) == 0)
        return 1;

    return collate_cmp(e1->str, e2->str);
}

/* Writes go through this, a few sectors at a time: tempbuf_sort() produces a
 * tag file as a header, a string and padding per entry, and three writes an
 * entry through the one-sector file cache cost a disk operation each. */
static char sort_wbuf[2048];
static int sort_wlen;

static bool sort_flush(int fd)
{
    bool ok = sort_wlen == 0 || write(fd, sort_wbuf, sort_wlen) == sort_wlen;
    sort_wlen = 0;
    return ok;
}

static bool sort_write(int fd, const void *data, int len)
{
    const char *p = data;

    while (len > 0)
    {
        int n = MIN(len, (int)sizeof(sort_wbuf) - sort_wlen);
        memcpy(&sort_wbuf[sort_wlen], p, n);
        sort_wlen += n;
        p += n;
        len -= n;
        if (sort_wlen == (int)sizeof(sort_wbuf) && !sort_flush(fd))
            return false;
    }
    return true;
}

static int tempbuf_sort(int fd)
{
    struct tempbuf_searchidx *index = (struct tempbuf_searchidx *)tempbuf;
    struct tagfile_entry fe;
    int i;
    int length;
    off_t pos = lseek(fd, 0, SEEK_CUR);

    /* Generate reverse lookup entries. Each id goes in just after the list's
       head: the only reader below visits every node whatever their order, so
       walking to the tail would make a value shared by many tracks quadratic. */
    for (i = 0; i < lookup_buffer_depth; i++)
    {
        struct tempbuf_id_list *head, *idlist;

        if (!lookup[i])
            continue;

        if (lookup[i]->idlist.id == i)
            continue;

        head = &lookup[i]->idlist;

        ALIGN_BUFFER(tempbuf_pos, tempbuf_left, alignof(struct tempbuf_id_list));
        tempbuf_left -= sizeof(struct tempbuf_id_list);
        if (tempbuf_left < 0)
            return -1;

        idlist = (struct tempbuf_id_list *)&tempbuf[tempbuf_pos];
        tempbuf_pos += sizeof(struct tempbuf_id_list);

        idlist->id = i;
        idlist->next = head->next;
        head->next = idlist;

        do_timed_yield();
    }

    qsort(index, tempbufidx, sizeof(struct tempbuf_searchidx), compare);
    memset(lookup, 0, lookup_buffer_depth * sizeof(struct tempbuf_searchidx **));

    sort_wlen = 0;
    for (i = 0; i < tempbufidx; i++)
    {
        struct tempbuf_id_list *idlist = &index[i].idlist;

        /* Fix the lookup list. */
        while (idlist != NULL)
        {
            if (idlist->id >= 0)
                lookup[idlist->id] = &index[i];
            idlist = idlist->next;
        }

        index[i].seek = pos;
        length = strlen(index[i].str) + 1;
        fe.tag_length = length;
        fe.idx_id = index[i].idx_id;

        /* Check the chunk alignment. */
        if ((fe.tag_length + sizeof(struct tagfile_entry))
            % TAGFILE_ENTRY_CHUNK_LENGTH)
        {
            fe.tag_length += TAGFILE_ENTRY_CHUNK_LENGTH -
                ((fe.tag_length + sizeof(struct tagfile_entry))
                 % TAGFILE_ENTRY_CHUNK_LENGTH);
        }
        pos += sizeof(struct tagfile_entry) + fe.tag_length;

        int padding = fe.tag_length - length;
        swap_tagfile_entry(&fe);
        if (!sort_write(fd, &fe, sizeof(fe))
            || !sort_write(fd, index[i].str, length)
            || (padding > 0 && !sort_write(fd, "XXXXXXXX", padding)))
        {
            logf("tempbuf_sort: write error");
            return -1;
        }
    }

    if (!sort_flush(fd))
        return -1;

    return i;
}

inline static struct tempbuf_searchidx* tempbuf_locate(int id)
{
    if (id < 0 || id >= lookup_buffer_depth)
        return NULL;

    return lookup[id];
}


inline static int tempbuf_find_location(int id)
{
    struct tempbuf_searchidx *entry;

    entry = tempbuf_locate(id);
    if (entry == NULL)
        return -1;

    return entry->seek;
}

/* Whether an entry read back from the temp file can be what add_tagcache()
 * wrote: every string inside the entry's data and short enough for
 * build_idx_buf. The file is the player's own, but a sector of it can come
 * back as something else (an iFlash has returned 512 bytes of another file
 * in the middle of one), and a length taken on trust from that is negative
 * as often as not: read() then takes it for gigabytes and fills memory from
 * build_idx_buf on. */
static bool temp_entry_ok(const struct temp_file_entry *e)
{
    if (e->data_length < 0
        || e->data_length > (int32_t)(TAG_COUNT * TAGCACHE_BUFSZ))
        return false;

    for (int tag = 0; tag < TAG_COUNT; tag++)
    {
        if (TAGCACHE_IS_NUMERIC(tag))
            continue;
        if (e->tag_length[tag] < 0
            || e->tag_length[tag] >= build_idx_bufsz
            || e->tag_offset[tag] < 0
            || e->tag_offset[tag] > e->data_length - e->tag_length[tag])
            return false;
    }
    return true;
}

/* build_index()'s answer for a temp file temp_entry_ok() turned down */
#define BUILD_INDEX_TEMP_CORRUPT (-4)

static bool build_numeric_indices(struct tagcache_header *h, int tmpfd)
{
    struct master_header tcmh;
    struct index_entry idxbuf[IDX_BUF_DEPTH];
    int masterfd;
    int masterfd_pos;
    struct temp_file_entry *entrybuf = (struct temp_file_entry *)tempbuf;
    int max_entries;
    int entries_processed = 0;
    int i, j, k, n;

    max_entries = tempbuf_size / sizeof(struct temp_file_entry) - 1;

    logf("Building numeric indices...");
    lseek(tmpfd, sizeof(struct tagcache_header), SEEK_SET);

    masterfd = open_master_file(TAGCACHE_FILE_MASTER ".new", &tcmh, true);
    if (masterfd < 0)
        return false;

    masterfd_pos = lseek(masterfd, tcmh.tch.entry_count * sizeof(struct index_entry),
                         SEEK_CUR);
    if (masterfd_pos < 0)
    {
        logf("we can't append!");
        close(masterfd);
        return false;
    }

    /* Into the master's .new file, before the swap: the resurrected flags
     * and the figures they gave reach the database together or not at all.
     * Marked in the live master, a cut part way would leave entries marked
     * whose figures a retry then copies to nothing. */
    while (entries_processed < h->entry_count)
    {
        int count = MIN(h->entry_count - entries_processed, max_entries);

        /* Read in as many entries as possible. */
        for (i = 0; i < count; i++)
        {
            struct temp_file_entry *tfe = &entrybuf[i];
            int datastart;

            /* Read in numeric data. */
            if (read(tmpfd, tfe, sizeof(struct temp_file_entry)) !=
                sizeof(struct temp_file_entry))
            {
                logf("read fail #1");
                close(masterfd);
                return false;
            }
            if (!temp_entry_ok(tfe))
            {
                logf("corrupt temp entry");
                close(masterfd);
                return false;
            }

            datastart = lseek(tmpfd, 0, SEEK_CUR);

            /**
             * Read string data from the following tags:
             * - tag_filename
             * - tag_artist
             * - tag_album
             * - tag_title
             *
             * A crc32 hash is calculated from the read data
             * and stored back to the data offset field kept in memory.
             */
#define tmpdb_read_string_tag(tag) \
    lseek(tmpfd, tfe->tag_offset[tag], SEEK_CUR); \
    if ((unsigned long)tfe->tag_length[tag] > (unsigned long)build_idx_bufsz) \
    { \
        logf("read fail: buffer overflow"); \
        close(masterfd); \
        return false; \
    } \
    \
    if (read(tmpfd, build_idx_buf, tfe->tag_length[tag]) != \
        tfe->tag_length[tag]) \
    { \
        logf("read fail #2"); \
        close(masterfd); \
        return false; \
    } \
    str_setlen(build_idx_buf, tfe->tag_length[tag]); \
    \
    tfe->tag_offset[tag] = crc_32(build_idx_buf, strlen(build_idx_buf), 0xffffffff); \
    lseek(tmpfd, datastart, SEEK_SET)

            tmpdb_read_string_tag(tag_filename);
            tmpdb_read_string_tag(tag_artist);
            tmpdb_read_string_tag(tag_album);
            tmpdb_read_string_tag(tag_title);

            /* Seek to the end of the string data. */
            lseek(tmpfd, tfe->data_length, SEEK_CUR);
        }

        /* Backup the master index position. */
        masterfd_pos = lseek(masterfd, 0, SEEK_CUR);
        lseek(masterfd, sizeof(struct master_header), SEEK_SET);

        /* Check if we can resurrect some deleted runtime statistics data. */
        for (i = 0; i < tcmh.tch.entry_count; i += n)
        {
            off_t loc = lseek(masterfd, 0, SEEK_CUR);
            bool changed = false;

            n = MIN(tcmh.tch.entry_count - i, IDX_BUF_DEPTH);
            if (read_index_entries(masterfd, idxbuf, n)
                != (ssize_t)sizeof(struct index_entry) * n)
            {
                logf("read fail #3");
                close(masterfd);
                return false;
            }

            for (k = 0; k < n; k++)
            {
                struct index_entry *idx = &idxbuf[k];

                /**
                 * Skip unless the entry is marked as being deleted
                 * or the data has already been resurrected.
                 */
                if (!(idx->flag & FLAG_DELETED)
                    || (idx->flag & FLAG_RESURRECTED))
                    continue;

                /* Now try to match the entry. */
                /**
                 * To succesfully match a song, the following conditions
                 * must apply:
                 *
                 * For numeric fields: tag_length
                 * - Full identical match is required
                 *
                 * If tag_filename matches, no further checking necessary.
                 *
                 * For string hashes: tag_artist, tag_album, tag_title
                 * - All three of these must match
                 *
                 * The same album in two folders matches on all three, so a
                 * filename match anywhere in the batch is taken over a tag
                 * match earlier in it.
                 */
                struct temp_file_entry *tfe = NULL;

                for (j = 0; j < count; j++)
                {
                    struct temp_file_entry *e = &entrybuf[j];

                    if (e->tag_offset[tag_length] != idx->tag_seek[tag_length])
                        continue;

                    if (e->tag_offset[tag_filename]
                        == idx->tag_seek[tag_filename])
                    {
                        tfe = e;
                        break;
                    }

                    if (tfe == NULL
                        && e->tag_offset[tag_artist] == idx->tag_seek[tag_artist]
                        && e->tag_offset[tag_album] == idx->tag_seek[tag_album]
                        && e->tag_offset[tag_title] == idx->tag_seek[tag_title])
                        tfe = e;
                }

                if (tfe == NULL)
                    continue;

                /* Two deleted entries can match one new entry -- the one this
                 * update removed, and an older one for the same file that was
                 * never resurrected. The figures last played win, then the
                 * larger count; either way the loser is spent. Trap: taking
                 * them in index order instead lets a later empty entry
                 * overwrite a track's real figures with zeros. */
                long new_lp = idx->tag_seek[tag_lastplayed];
                long new_pc = idx->tag_seek[tag_playcount];
                long have_lp = tfe->tag_offset[tag_lastplayed];
                long have_pc = tfe->tag_offset[tag_playcount];

                if (new_lp > have_lp
                    || (new_lp == have_lp && new_pc >= have_pc))
                {
#define tmpdb_copy_tag(tag) \
    tfe->tag_offset[tag] = idx->tag_seek[tag]

                    tmpdb_copy_tag(tag_playcount);
                    tmpdb_copy_tag(tag_rating);
                    tmpdb_copy_tag(tag_playtime);
                    tmpdb_copy_tag(tag_lastplayed);
                    tmpdb_copy_tag(tag_commitid);
                    tmpdb_copy_tag(tag_lastelapsed);
                    tmpdb_copy_tag(tag_lastoffset);
                    logf("Entry resurrected");
                }

                /* Not processed again: one deleted entry gives its figures
                 * to one new entry at most. */
                idx->flag |= FLAG_RESURRECTED;
                changed = true;
            }

            if (changed)
            {
                lseek(masterfd, loc, SEEK_SET);
                if (write_index_entries(masterfd, idxbuf, n)
                    != (ssize_t)sizeof(struct index_entry) * n)
                {
                    logf("masterfd writeback fail #1");
                    close(masterfd);
                    return false;
                }
            }
        }


        /* Restore the master index position. */
        lseek(masterfd, masterfd_pos, SEEK_SET);

        /* Commit the data to the index. */
        for (i = 0; i < count; i += n)
        {
            off_t loc = lseek(masterfd, 0, SEEK_CUR);

            n = MIN(count - i, IDX_BUF_DEPTH);
            if (read_index_entries(masterfd, idxbuf, n)
                != (ssize_t)sizeof(struct index_entry) * n)
            {
                logf("read fail #3");
                close(masterfd);
                return false;
            }

            for (k = 0; k < n; k++)
            {
                struct index_entry *idx = &idxbuf[k];

                for (j = 0; j < TAG_COUNT; j++)
                {
                    if (!TAGCACHE_IS_NUMERIC(j))
                        continue;

                    idx->tag_seek[j] = entrybuf[i + k].tag_offset[j];
                }
                idx->flag = entrybuf[i + k].flag;

                if (idx->tag_seek[tag_commitid])
                {
                    /* Data has been resurrected. */
                    idx->flag |= FLAG_DIRTYNUM;
                }
                else if (tc_stat.ready && current_tcmh.commitid > 0)
                {
                    idx->tag_seek[tag_commitid] = current_tcmh.commitid;
                    idx->flag |= FLAG_DIRTYNUM;
                }
            }

            /* Write back the updated index. */
            lseek(masterfd, loc, SEEK_SET);
            if (write_index_entries(masterfd, idxbuf, n)
                != (ssize_t)sizeof(struct index_entry) * n)
            {
                logf("write fail");
                close(masterfd);
                return false;
            }
        }

        entries_processed += count;
        logf("%d/%" PRId32 " entries processed", entries_processed, h->entry_count);
    }

    close(masterfd);

    return true;
}

/**
 * Return values:
 *     > 0   success
 *    == 0   temporary failure
 *     < 0   fatal error
 */
/* One string tag of a commit. A sorted tag is merged with the new strings,
 * sorted and written whole to <file>.new, leaving the original untouched;
 * the filename tag is appended to in place, its old entries unchanged. Either
 * way, the seeks the master needs are left in `merge` for merge_master().
 *
 * Return values: 1 done (or a cancel noticed before anything was written),
 * 0 the buffer is too small, below 0 an error. */
static int build_index(int index_type, struct tagcache_header *h, int tmpfd)
{
    int i;
    struct tagcache_header tch;
    struct master_header   tcmh;
    int fd = -1, outfd = -1;
    bool error = false;
    bool temp_corrupt = false;
    long master_count = 0;
    bool sorted = TAGCACHE_IS_SORTED(index_type);

    logf("Building index: %d", index_type);

    /* Check the number of entries we need to allocate ram for. */
    commit_entry_count = h->entry_count + 1;

    fd = open_master_fd(&tcmh, false);
    if (fd >= 0)
    {
        master_count = tcmh.tch.entry_count;
        commit_entry_count += master_count;
        close(fd);

        /* Open the index file, which contains the tag names. Without a
         * master there are no old entries, and any tag file is a leftover. */
        fd = open_tag_fd(&tch, index_type, !sorted);
    }
    else
        fd = -1;

    if (fd >= 0)
    {
        logf("tch.datasize=%" PRId32, tch.datasize);
        lookup_buffer_depth = 1 +
        /* First part */ commit_entry_count +
        /* Second part */ (tch.datasize / TAGFILE_ENTRY_CHUNK_LENGTH);
    }
    else
    {
        lookup_buffer_depth = 1 +
        /* First part */ commit_entry_count +
        /* Second part */ 0;
    }

    logf("lookup_buffer_depth=%ld", lookup_buffer_depth);
    logf("commit_entry_count=%ld", commit_entry_count);

    /* Allocate buffer for all index entries from both old and new
     * tag files. */
    tempbufidx = 0;
    tempbuf_pos = commit_entry_count * sizeof(struct tempbuf_searchidx);

    /* Check that the index, the lookup buffer below and the tag data
     * (estimated) fit before writing anything to the buffer: with a
     * big library and little RAM they can reach past its end. */
    if (tempbuf_pos + lookup_buffer_depth * (long)sizeof(void **) + 8
        + TAGFILE_ENTRY_AVG_LENGTH * commit_entry_count > (long)tempbuf_size)
    {
        logf("Buffer way too small!");
        if (fd >= 0)
            close(fd);
        return 0;
    }

    /* Allocate lookup buffer. The first portion of commit_entry_count
     * contains the new tags in the temporary file and the second
     * part for locating entries already in the db.
     *
     *  New tags  Old tags
     * +---------+---------------------------+
     * |  index  | position/ENTRY_CHUNK_SIZE |  lookup buffer
     * +---------+---------------------------+
     *
     * Old tags are inserted to a temporary buffer with position:
     *     tempbuf_insert(position/ENTRY_CHUNK_SIZE, ...);
     * And new tags with index:
     *     tempbuf_insert(idx, ...);
     *
     * The buffer is sorted and written into the new tag file, after which
     *     new_seek = tempbuf_find_location(old_seek, ...);
     * for old tags and
     *     new_seek = tempbuf_find_location(idx);
     * for new ones fill `merge` for the master.
     */
    lookup = (struct tempbuf_searchidx **)&tempbuf[tempbuf_pos];
    tempbuf_pos += lookup_buffer_depth * sizeof(void **);
    memset(lookup, 0, lookup_buffer_depth * sizeof(void **));

    /* Hash table for finding duplicates of unique tags, if it fits beside
     * the tag data: a bucket for every two entries, a link for each. */
    tempbuf_hash_mask = 0;
    if (TAGCACHE_IS_UNIQUE(index_type))
    {
        unsigned long buckets = 64;
        while (buckets * 2 < (unsigned long)commit_entry_count)
            buckets <<= 1;

        long bytes = (buckets + commit_entry_count) * sizeof(int32_t);
        if (tempbuf_pos + bytes + 8
            + TAGFILE_ENTRY_AVG_LENGTH * commit_entry_count
            <= (long)tempbuf_size)
        {
            tempbuf_hash_heads = (int32_t *)&tempbuf[tempbuf_pos];
            tempbuf_hash_next = tempbuf_hash_heads + buckets;
            memset(tempbuf_hash_heads, 0xff, buckets * sizeof(int32_t));
            tempbuf_pos += bytes;
            tempbuf_hash_mask = buckets - 1;
        }
    }

    /* And calculate the remaining data space used mainly for storing
     * tag data (strings). */
    tempbuf_left = (long)tempbuf_size - tempbuf_pos - 8;

    if (fd >= 0 && sorted)
    {
        /**
         * A sorted tag file is loaded entirely into memory so it can be
         * resorted with the new strings.
         */
        logf("loading tags...");
        for (i = 0; i < tch.entry_count && !USR_CANCEL; i++)
        {
            struct tagfile_entry entry;
            int loc = lseek(fd, 0, SEEK_CUR);
            bool ret;
            switch (read_tagfile_entry_and_tag(fd, &entry, build_idx_buf, build_idx_bufsz))
            {
                case e_SUCCESS_LEN_ZERO: /* Skip deleted entries. */
                    continue;
                case e_SUCCESS:
                     break;
                case e_ENTRY_SIZEMISMATCH:
                    logf("read error #7");
                    close(fd);
                    return -2;
                case e_TAG_TOOLONG:
                    logf("too long tag #3");
                    close(fd);
                    return -2;
                case e_TAG_SIZEMISMATCH:
                    logf("read error #8");
                    close(fd);
                    return -2;
            }

            /* An interrupted commit already merged this entry for a new
             * track; it is inserted again from the temp file below. */
            if (!TAGCACHE_IS_UNIQUE(index_type)
                && entry.idx_id >= master_count)
                continue;

            /**
             * Save the tag and tag id in the memory buffer. Tag id
             * is saved so we can later reindex the master lookup
             * table when the index gets resorted.
             */
            ret = tempbuf_insert(build_idx_buf, loc/TAGFILE_ENTRY_CHUNK_LENGTH
                                 + commit_entry_count, entry.idx_id,
                                 TAGCACHE_IS_UNIQUE(index_type));
            if (!ret)
            {
                close(fd);
                return -3;
            }
            do_timed_yield();
        }
        logf("done");
        close(fd);
        fd = -1;
    }
    else if (fd >= 0)
    {
        tempbufidx = tch.entry_count;
        /* Entries past the master's count were appended by an interrupted
         * commit, and are appended again below. The file holds one entry
         * per master entry, in order. */
        if (tch.entry_count > master_count)
        {
            off_t pos = sizeof(struct tagcache_header);
            for (i = 0; i < master_count; i++)
            {
                struct tagfile_entry entry;
                lseek(fd, pos, SEEK_SET);
                if (read_tagfile_entry(fd, &entry)
                    != (ssize_t)sizeof(entry))
                {
                    logf("read error #9");
                    close(fd);
                    return -2;
                }
                pos += sizeof(entry) + entry.tag_length;
            }
            ftruncate(fd, pos);
            tempbufidx = master_count;
        }
    }
    else if (!sorted)
    {
        logf("Create New Index: %d", index_type);
        /* The filename file starts afresh with the master. The database path
         * already exists by this point, so no mkdir is required. */
        fd = open_pathfmt(build_idx_buf, build_idx_bufsz,
                          O_RDWR | O_CREAT | O_TRUNC,
                          "%s/" TAGCACHE_FILE_INDEX,
                          tc_stat.db_path, index_type);
        if (fd < 0)
        {
            logf(TAGCACHE_FILE_INDEX " open fail", index_type);
            return -2;
        }

        tch.magic = TAGCACHE_MAGIC;
        tch.entry_count = 0;
        tch.datasize = 0;

        if (write_tagcache_header(fd, &tch) != sizeof(struct tagcache_header))
        {
            logf("header write failed");
            close(fd);
            return -2;
        }
    }

    if (sorted)
    {
        /**
         * Load new unique tags in memory to be sorted later and added
         * to the master lookup file.
         */
        lseek(tmpfd, sizeof(struct tagcache_header), SEEK_SET);
        /* h is the header of the temporary file containing new tags. */
        logf("inserting new tags...");
        for (i = 0; i < h->entry_count && !USR_CANCEL; i++)
        {
            struct temp_file_entry entry;

            if (read(tmpfd, &entry, sizeof(struct temp_file_entry)) !=
                sizeof(struct temp_file_entry))
            {
                logf("read fail #3");
                return -2;
            }

            /* Read data. */
            if (!temp_entry_ok(&entry))
            {
                logf("corrupt temp entry");
                return BUILD_INDEX_TEMP_CORRUPT;
            }

            lseek(tmpfd, entry.tag_offset[index_type], SEEK_CUR);
            if (read(tmpfd, build_idx_buf, entry.tag_length[index_type]) !=
                entry.tag_length[index_type])
            {
                logf("read fail #4");
                return -2;
            }
            str_setlen(build_idx_buf, entry.tag_length[index_type]);

            if (TAGCACHE_IS_UNIQUE(index_type))
                error = !tempbuf_insert(build_idx_buf, i, -1, true);
            else
                error = !tempbuf_insert(build_idx_buf, i,
                                        master_count + i, false);

            if (error)
            {
                logf("insert error");
                return -2;
            }
            /* Skip to next. */
            lseek(tmpfd, entry.data_length - entry.tag_offset[index_type] -
                    entry.tag_length[index_type], SEEK_CUR);
            do_timed_yield();
        }
        logf("done");

        if (commit_cancelled)
            return 1;

        /* Sort the buffer data and write it to the new index file. */
        outfd = open_pathfmt(build_idx_buf, build_idx_bufsz,
                             O_WRONLY | O_CREAT | O_TRUNC,
                             "%s/" TAGCACHE_FILE_INDEX ".new",
                             tc_stat.db_path, index_type);
        if (outfd < 0)
            return -2;

        tch.magic = TAGCACHE_MAGIC;
        tch.entry_count = 0;
        tch.datasize = 0;
        if (write_tagcache_header(outfd, &tch) != sizeof(struct tagcache_header)
            || (i = tempbuf_sort(outfd)) < 0)
        {
            close(outfd);
            return -2;
        }
        logf("sorted %d tags", i);

        /* Where every old and new string now is, for the master. */
        for (i = 0; i < merge.remap_len[index_type]; i++)
            merge.remap[index_type][i] =
                tempbuf_find_location(i + commit_entry_count);

        for (i = 0; i < h->entry_count; i++)
        {
            merge.newseek[index_type][i] = tempbuf_find_location(i);
            if (merge.newseek[index_type][i] < 0)
            {
                logf("entry not found (%d)", i);
                close(outfd);
                return -2;
            }
        }

        tch.entry_count = tempbufidx;
        tch.datasize = lseek(outfd, 0, SEEK_END)
                       - sizeof(struct tagcache_header);
        lseek(outfd, 0, SEEK_SET);
        write_tagcache_header(outfd, &tch);
        close(outfd);

        h->datasize += tch.datasize;
        logf("s:%d/%" PRId32 "/%" PRId32, index_type, tch.datasize, h->datasize);
        return 1;
    }

    /* The filename tag: appended in place, which old entries do not see. */
    if (commit_cancelled)
    {
        close(fd);
        return 1;
    }

    logf("appending new entries...");
    lseek(tmpfd, sizeof(struct tagcache_header), SEEK_SET);
    lseek(fd, 0, SEEK_END);
    for (i = 0; i < h->entry_count && !error; i++)
    {
        struct temp_file_entry entry;
        struct tagfile_entry fe;

        if (read(tmpfd, &entry, sizeof(struct temp_file_entry)) !=
            sizeof(struct temp_file_entry))
        {
            logf("read fail #7");
            error = true;
            break;
        }

        if (!temp_entry_ok(&entry))
        {
            logf("corrupt temp entry");
            temp_corrupt = true;
            error = true;
            break;
        }

        lseek(tmpfd, entry.tag_offset[index_type], SEEK_CUR);
        if (read(tmpfd, build_idx_buf, entry.tag_length[index_type]) !=
            entry.tag_length[index_type])
        {
            logf("read fail #8");
            error = true;
            break;
        }

        merge.newseek[index_type][i] = lseek(fd, 0, SEEK_CUR);
        fe.tag_length = entry.tag_length[index_type];
        fe.idx_id = master_count + i;
        if (write_tagfile_entry(fd, &fe) != sizeof(fe)
            || write(fd, build_idx_buf, fe.tag_length) != fe.tag_length)
        {
            logf("tagcache: write fail #4");
            error = true;
            break;
        }
        tempbufidx++;

        /* Skip to next. */
        lseek(tmpfd, entry.data_length - entry.tag_offset[index_type] -
              entry.tag_length[index_type], SEEK_CUR);
        do_timed_yield();
    }

    if (!error)
    {
        tch.magic = TAGCACHE_MAGIC;
        tch.entry_count = tempbufidx;
        tch.datasize = lseek(fd, 0, SEEK_END) - sizeof(struct tagcache_header);
        lseek(fd, 0, SEEK_SET);
        write_tagcache_header(fd, &tch);
    }
    close(fd);

    if (temp_corrupt)
        return BUILD_INDEX_TEMP_CORRUPT;
    return error ? -2 : 1;
}

/* After every tag is built: write the master once, with every old entry's
 * sorted seeks moved to where build_index() put their strings and every new
 * entry's seeks filled in, to TAGCACHE_FILE_MASTER ".new". The numeric pass
 * then fills the new entries' figures into the same file, before the swap. */
static bool merge_master(const struct tagcache_header *h)
{
    struct master_header tcmh;
    struct index_entry idxbuf[IDX_BUF_DEPTH];
    int oldfd, outfd;
    long i, n, k;
    int t;
    bool ok = true;

    oldfd = open_master_fd(&tcmh, false);
    if (oldfd < 0)
    {
        memset(&tcmh, 0, sizeof(struct master_header));
        tcmh.tch = *h;
        tcmh.tch.entry_count = 0;
        tcmh.tch.datasize = 0;
    }
    tcmh.dirty = true;

    outfd = open_db_fd(TAGCACHE_FILE_MASTER ".new",
                       O_WRONLY | O_CREAT | O_TRUNC);
    if (outfd < 0)
    {
        if (oldfd >= 0)
            close(oldfd);
        return false;
    }

    if (write_master_header(outfd, &tcmh) != sizeof(struct master_header))
        ok = false;

    for (i = 0; ok && i < tcmh.tch.entry_count; i += n)
    {
        n = MIN(tcmh.tch.entry_count - i, IDX_BUF_DEPTH);
        if (read_index_entries(oldfd, idxbuf, n)
            != (ssize_t)sizeof(struct index_entry) * n)
        {
            logf("read fail #5");
            ok = false;
            break;
        }

        for (k = 0; ok && k < n; k++)
        {
            /* A deleted entry's string seeks hold CRCs; it keeps them. */
            if (idxbuf[k].flag & FLAG_DELETED)
                continue;

            for (t = 0; t < TAG_COUNT; t++)
            {
                if (!TAGCACHE_IS_SORTED(t))
                    continue;

                long chunk = idxbuf[k].tag_seek[t] / TAGFILE_ENTRY_CHUNK_LENGTH;
                int32_t seek = chunk >= 0 && chunk < merge.remap_len[t]
                               ? merge.remap[t][chunk] : -1;
                if (seek < 0)
                {
                    logf("update error: %" PRId32 "/%ld/%d",
                         idxbuf[k].flag, i + k, t);
                    ok = false;
                    break;
                }
                idxbuf[k].tag_seek[t] = seek;
            }
            do_timed_yield();
        }

        if (ok && write_index_entries(outfd, idxbuf, n)
                  != (ssize_t)sizeof(struct index_entry) * n)
            ok = false;
    }

    for (i = 0; ok && i < h->entry_count; i += n)
    {
        n = MIN(h->entry_count - i, IDX_BUF_DEPTH);
        memset(idxbuf, 0, sizeof(struct index_entry) * n);
        for (k = 0; k < n; k++)
            for (t = 0; t < TAG_COUNT; t++)
                if (!TAGCACHE_IS_NUMERIC(t))
                    idxbuf[k].tag_seek[t] = merge.newseek[t][i + k];

        if (write_index_entries(outfd, idxbuf, n)
            != (ssize_t)sizeof(struct index_entry) * n)
            ok = false;
        do_timed_yield();
    }

    if (oldfd >= 0)
        close(oldfd);
    close(outfd);
    return ok;
}

/* Drop the .new files of a commit that did not finish. */
static void merge_discard(void)
{
    char name[32];

    for (int t = 0; t < TAG_COUNT; t++)
    {
        if (!TAGCACHE_IS_SORTED(t))
            continue;
        snprintf(name, sizeof(name), TAGCACHE_FILE_INDEX ".new", t);
        remove_db_file(name);
    }
    remove_db_file(TAGCACHE_FILE_MASTER ".new");
}

static bool db_file_exists(const char *filename);

/* The renames of a swap: every .new file still there over its real one */
static bool swap_renames(void)
{
    char name[32];
    char real[32];
    bool ok = true;

    for (int t = 0; t < TAG_COUNT; t++)
    {
        if (!TAGCACHE_IS_SORTED(t))
            continue;
        snprintf(name, sizeof(name), TAGCACHE_FILE_INDEX ".new", t);
        snprintf(real, sizeof(real), TAGCACHE_FILE_INDEX, t);
        if (db_file_exists(name))
            ok &= rename_db_file(name, real);
    }
    if (db_file_exists(TAGCACHE_FILE_MASTER ".new"))
        ok &= rename_db_file(TAGCACHE_FILE_MASTER ".new", TAGCACHE_FILE_MASTER);
    return ok;
}

/* Put the new files in place: the tag files, then the master. Each rename
 * replaces its target whole, but a cut between two would pair new tag files
 * with the old master. So the marker goes down first, once every .new file
 * is complete, and finish_interrupted_swap() completes a swap it finds at
 * the next boot. Returns 1 when done, 0 when a rename failed part way, and
 * -1 when the marker could not be made and nothing was renamed. */
static int merge_swap(void)
{
    int fd = open_db_fd(TAGCACHE_FILE_SWAP, O_WRONLY | O_CREAT | O_TRUNC);

    if (fd < 0)
        return -1;
    close(fd);
    if (!swap_renames())
        return 0;
    remove_db_file(TAGCACHE_FILE_SWAP);
    return 1;
}

/* At boot, before anything opens the database: a swap that was cut short is
 * carried through, its .new files having been complete when it began. */
static void finish_interrupted_swap(void)
{
    if (!db_file_exists(TAGCACHE_FILE_SWAP))
        return;
    debug_log(DEBUG_LOG_TAGCACHE, "swap: finishing one cut short");
    if (swap_renames())
        remove_db_file(TAGCACHE_FILE_SWAP);
}

/* Lay out `merge` at the front of tempbuf: a remap table per sorted tag,
 * sized from its file, and a seek per new entry for every string tag.
 * Returns the bytes taken, or 0 when tempbuf will not hold them. */
static size_t merge_layout(const struct tagcache_header *h)
{
    struct master_header mhdr;
    struct tagcache_header thdr;
    size_t need = 0;
    int32_t *p;
    bool master = false;
    int fd;

    fd = open_master_fd(&mhdr, false);
    if (fd >= 0)
    {
        master = true;
        close(fd);
    }

    for (int t = 0; t < TAG_COUNT; t++)
    {
        merge.remap_len[t] = 0;
        if (TAGCACHE_IS_NUMERIC(t))
            continue;
        if (master && TAGCACHE_IS_SORTED(t)
            && (fd = open_tag_fd(&thdr, t, false)) >= 0)
        {
            merge.remap_len[t] = (sizeof(struct tagcache_header)
                                  + thdr.datasize)
                                 / TAGFILE_ENTRY_CHUNK_LENGTH + 1;
            close(fd);
        }
        need += (merge.remap_len[t] + h->entry_count) * sizeof(int32_t);
    }

    need = ALIGN_UP(need, sizeof(void *));
    if (need >= tempbuf_size)
        return 0;

    p = (int32_t *)tempbuf;
    for (int t = 0; t < TAG_COUNT; t++)
    {
        merge.remap[t] = NULL;
        merge.newseek[t] = NULL;
        if (TAGCACHE_IS_NUMERIC(t))
            continue;
        merge.remap[t] = p;
        p += merge.remap_len[t];
        merge.newseek[t] = p;
        p += h->entry_count;
    }

    tempbuf += need;
    tempbuf_size -= need;
    return need;
}

/* A generous estimate of the buffer a merge needs: build_index()'s index and
 * lookup tables for every entry, old and new, and the largest sorted tag file
 * twice over, plus the new tag data. */
static size_t commit_need(const struct tagcache_header *tmp)
{
    struct master_header mhdr;
    struct tagcache_header thdr;
    size_t biggest = 0;
    long count = tmp->entry_count + 1;
    int fd;

    fd = open_master_fd(&mhdr, false);
    if (fd >= 0)
    {
        count += mhdr.tch.entry_count;
        close(fd);
    }

    for (int tag = 0; tag < TAG_COUNT; tag++)
    {
        if (!TAGCACHE_IS_SORTED(tag))
            continue;
        fd = open_tag_fd(&thdr, tag, false);
        if (fd >= 0)
        {
            biggest = MAX(biggest, (size_t)thdr.datasize);
            close(fd);
        }
    }

    return count * (sizeof(struct tempbuf_searchidx) + sizeof(void *))
           + 2 * biggest + tmp->datasize + 65536
           + (biggest / 2 + tmp->entry_count * 4) * TAG_COUNT;
}

/* The commit id stamped past the temp file's last entry, at `end`, or -1
 * for an unstamped file. Every reader of the file stops at its last entry,
 * so the stamp is invisible to them. */
static int32_t temp_stamp_read(int tmpfd, off_t end)
{
    int32_t stamp[2];

    if (lseek(tmpfd, end, SEEK_SET) != end
        || read(tmpfd, stamp, sizeof(stamp)) != (ssize_t)sizeof(stamp)
        || stamp[0] != TAGCACHE_TEMP_STAMP)
        return -1;
    return stamp[1];
}

/* Unstamped on failure, which costs only the guard: a cut between the swap
 * and removing the file then merges it twice. */
static void temp_stamp_write(off_t end, int32_t commitid)
{
    int32_t stamp[2] = { TAGCACHE_TEMP_STAMP, commitid };
    int fd = open_db_fd(TAGCACHE_FILE_TEMP, O_WRONLY);

    if (fd < 0)
        return;
    if (lseek(fd, end, SEEK_SET) == end)
        write(fd, stamp, sizeof(stamp));
    close(fd);
}

static bool merge_temp(void)
{
    struct tagcache_header tch;
    struct master_header   tcmh;
    int i, len, rc;
    int tmpfd;
    off_t tmp_end;
    int masterfd;
    bool dircache_buffer_stolen = false;
    bool ramcache_buffer_stolen = false;
    size_t merge_bytes = 0;
    bool tempbuf_ours = false;
    struct tagcache_header filename_hdr;
    off_t filename_size = 0;
    bool filename_hdr_ok = false;
    const bool ram_was_on = tc_stat.ramcache;
    const bool ram_was_current = tcramcache.current;
    const bool dirty_before = current_tcmh.dirty;
    bool db_untouched = false;
    int swapped;
    logf("committing tagcache");

    commit_cancelled = false;

    while (write_lock)
        sleep(1);

    /* A swap the marker says is unfinished leaves old and new files mixed;
     * a merge over them would build on the mix. */
    finish_interrupted_swap();
    if (db_file_exists(TAGCACHE_FILE_SWAP))
    {
        logf("swap unfinished, delaying commit");
        tc_stat.commit_delayed = true;
        return false;
    }

    int fd = open_db_fd(TAGCACHE_FILE_NOCOMMIT, O_RDONLY);
    if (fd >= 0)
    {
        logf("canceling commit");
        tc_stat.commit_delayed = true;
        close(fd);
        tmpfd = -1;
    }
    else
    {
        tmpfd = open_db_fd(TAGCACHE_FILE_TEMP, O_RDONLY);
    }
    if (tmpfd < 0)
    {
        logf("nothing to commit");
        return true;
    }


    /* Load the header. */
    len = sizeof(struct tagcache_header);
    rc = read(tmpfd, &tch, len);

    if (tch.magic != TAGCACHE_MAGIC || rc != len)
    {
        logf("incorrect tmpheader");
        close(tmpfd);
        remove_db_file(TAGCACHE_FILE_TEMP);
        return false;
    }

    /* Fully initialize existing headers (if any) before going further. */
    tc_stat.ready = check_all_headers();

    /* A temp file stamped with the master's own commit id was merged by a
     * commit cut short between the swap and removing the file. */
    tmp_end = sizeof(struct tagcache_header)
              + (off_t)tch.entry_count * sizeof(struct temp_file_entry)
              + tch.datasize;
    if (tc_stat.ready
        && temp_stamp_read(tmpfd, tmp_end) == current_tcmh.commitid)
    {
        logf("tmpfile already merged");
        close(tmpfd);
        remove_db_file(TAGCACHE_FILE_TEMP);
        return true;
    }

    if (tch.entry_count == 0 && tc_stat.ready)
    {
        /* Nothing was added, so there is nothing to merge -- and this is the
         * ordinary outcome of a scan rather than an error: add_tagcache()
         * skips every file whose mtime is unchanged, so a library that has
         * not moved produces an empty temp file.
         *
         * Going on would rewrite all ten index files with the contents they
         * already have, and would drop the RAM copy below without asking for
         * it back -- only a commit that added entries starts the scan that
         * reloads it -- and every search would then read the disk, a whole
         * master-index scan each, for the rest of the session.
         *
         * tc_stat.ready is in the test because rewriting those files is also
         * how a dirty database is repaired: check_all_headers() above reports
         * a half-finished commit as not ready, and that one has to go the
         * long way round even with nothing of its own to add. */
        logf("nothing to commit");
        close(tmpfd);
        remove_db_file(TAGCACHE_FILE_TEMP);
        return true;
    }

    /* At first be sure to unload the ramcache! */
    tc_stat.ramcache = false;
    tcramcache.current = false;

    /* Beyond here, jump to commit_error to undo locks and restore dircache */
    rc = false;
    /* read_lock under the queue's mutex, so a flush already writing the
     * master finishes before the merge reads it, and none starts after. The
     * searches are waited for again: one can start between the wait at the
     * top and here, and may be walking the RAM copy lent out below. Trap:
     * read_lock is let go while one is open, or a shutdown waiting for it on
     * the thread holding that search never ends. */
    while (1)
    {
        mutex_lock(&command_queue_mutex);
        read_lock++;
        mutex_unlock(&command_queue_mutex);
        if (!write_lock)
            break;
        read_lock--;
        sleep(1);
    }

    /* Try to steal every buffer we can :) */
    if (tempbuf_size == 0)
    {
        /* Free memory first. Freeing the dircache means rebuilding it after
         * the merge -- seconds on a disk, which the reload then waits out --
         * so it is taken only for a merge free memory will not hold. */
        allocate_tempbuf();
        tempbuf_ours = true;
        if ((size_t)tempbuf_size < commit_need(&tch))
        {
            free_tempbuf();
            dircache_free_buffer();
            dircache_buffer_stolen = true;

            allocate_tempbuf();
        }
    }

    if (tempbuf_size == 0 && tc_stat.ramcache_allocated > 0)
    {
        tcrc_buffer_lock();
        tempbuf = (char *)(tcramcache.hdr + 1);
        tempbuf_size = tc_stat.ramcache_allocated - sizeof(struct ramcache_header) - 128;
        tempbuf_size &= ~0x03;
        ramcache_buffer_stolen = true;
    }


    /* And finally fail if there are no buffers available. */
    if (tempbuf_size == 0)
    {
        logf("delaying commit until next boot");
        tc_stat.commit_delayed = true;
        close(tmpfd);
        db_untouched = true;
        goto commit_error;
    }

    logf("commit %" PRId32 " entries...", tch.entry_count);

    merge_bytes = merge_layout(&tch);
    if (merge_bytes == 0)
    {
        logf("no room for the merge maps");
        tc_stat.commit_delayed = true;
        close(tmpfd);
        db_untouched = true;
        goto commit_error;
    }

    /* The filename file is appended to in place; this is what to cut it back
     * to if the commit does not finish. */
    {
        struct tagcache_header fh;
        int ffd = open_tag_fd(&fh, tag_filename, false);
        filename_hdr_ok = ffd >= 0;
        if (filename_hdr_ok)
        {
            filename_hdr = fh;
            filename_size = ffilesize(ffd);
            close(ffd);
        }
    }

    /* Mark DB dirty so it will stay disabled if commit fails. */
    current_tcmh.dirty = true;
    update_master_header();

    /* Now create the index files. */
    tc_stat.commit_step = 0;
    tch.datasize = 0;
    tc_stat.commit_delayed = false;

    for (i = 0; i < TAG_COUNT && !USR_CANCEL; i++)
    {
        int ret;

        if (TAGCACHE_IS_NUMERIC(i))
            continue;

        tc_stat.commit_step++;
        ret = build_index(i, &tch, tmpfd);
        if (ret <= 0)
        {
            close(tmpfd);
            logf("tagcache failed init");
            if (ret == 0)
                tc_stat.commit_delayed = true;
            if (ret == BUILD_INDEX_TEMP_CORRUPT)
            {
                /* It cannot be merged on any later try either, and while it
                 * waits rebuild_settle() leaves a rebuild's old database set
                 * aside: without it the next scan starts over. */
                debug_log(DEBUG_LOG_TAGCACHE,
                          "commit: temp file is corrupt, dropped");
                remove_db_file(TAGCACHE_FILE_TEMP);
            }

            tc_stat.commit_step = 0;
            goto merge_error;
        }
        do_timed_yield();
    }

    /* Until the swap nothing old has been touched but the filename file's
     * tail, so a cancel or a failure here leaves the database as it was. */
    if (USR_CANCEL || !merge_master(&tch) || USR_CANCEL)
    {
        close(tmpfd);
        tc_stat.commit_step = 0;
        goto merge_error;
    }

    if (!build_numeric_indices(&tch, tmpfd))
    {
        logf("Failure to commit numeric indices");
        close(tmpfd);
        tc_stat.commit_step = 0;
        goto merge_error;
    }

    close(tmpfd);

    /* The master's .new file is finished whole, header included, so the
     * swap alone commits: a cut before it leaves the old database, one
     * after it the new, which the temp file's stamp then identifies. */
    masterfd = open_master_file(TAGCACHE_FILE_MASTER ".new", &tcmh, true);
    if (masterfd < 0)
    {
        tc_stat.commit_step = 0;
        goto merge_error;
    }

    tcmh.tch.entry_count += tch.entry_count;
    tcmh.tch.datasize = sizeof(struct master_header)
        + sizeof(struct index_entry) * tcmh.tch.entry_count
        + tch.datasize;
    tcmh.dirty = false;
    tcmh.commitid++;

    lseek(masterfd, 0, SEEK_SET);
    if (write_master_header(masterfd, &tcmh) != sizeof(struct master_header))
    {
        close(masterfd);
        tc_stat.commit_step = 0;
        goto merge_error;
    }
    close(masterfd);

    temp_stamp_write(tmp_end, tcmh.commitid);

    swapped = merge_swap();
    if (swapped < 0)
    {
        logf("swap marker failed");
        tc_stat.commit_step = 0;
        goto merge_error;
    }
    if (swapped == 0)
    {
        /* Old and new files are mixed until the next boot finishes the
         * swap; nothing may read or write them meanwhile. */
        logf("merge swap failed");
        tc_stat.commit_step = 0;
        tc_stat.ready = false;
        tc_stat.ramcache = false;
        goto commit_error;
    }

    tc_stat.commit_step = 0;

    /* Past the swap the commit finishes, cancel or not. */
    {
        /* Only now: the next boot needs it until the swap is done. */
        remove_db_file(TAGCACHE_FILE_TEMP);

        logf("tagcache committed");
        tagcache_commit_finalize();

        if (ramcache_buffer_stolen)
        {
            /* Nothing left to give the merge maps back to */
            tempbuf = NULL;
            tempbuf_size = 0;
            merge_bytes = 0;
            ramcache_buffer_stolen = false;
            tcrc_buffer_unlock();
        }

        /* Ask for the RAM copy back: this rewrote the index files under it.
         * A reload only -- the scan that led here has already walked the disk
         * and checked for deletions, and a second scan would do both again. */
        if (tc_stat.ramcache_allocated > 0)
            queue_post(&tagcache_queue, Q_RELOAD_RAMCACHE, 0);

        rc = true;
    }
    goto commit_error;  /* success shares the cleanup below */

merge_error:
    merge_discard();
    if (filename_hdr_ok)
    {
        char name[32];
        snprintf(name, sizeof(name), TAGCACHE_FILE_INDEX, tag_filename);
        int ffd = open_db_fd(name, O_RDWR);
        if (ffd >= 0)
        {
            ftruncate(ffd, filename_size);
            write_tagcache_header(ffd, &filename_hdr);
            close(ffd);
            db_untouched = true;
        }
    }
    else
        db_untouched = true;

    /* The database is as it was before the commit, so it is clean again. */
    if (db_untouched)
    {
        current_tcmh.dirty = dirty_before;
        update_master_header();
    }

commit_error:
    if (merge_bytes)
    {
        tempbuf -= merge_bytes;
        tempbuf_size += merge_bytes;
    }

    if (ramcache_buffer_stolen)
    {
        tempbuf = NULL;
        tempbuf_size = 0;
        tcrc_buffer_unlock();
    }

    read_lock--;

    /* A buffer allocated here is freed here, whether or not the dircache
     * was given up for it. */
    if (tempbuf_ours)
        free_tempbuf();

    /* Resume the dircache, if we stole the buffer. */
    if (dircache_buffer_stolen)
        dircache_resume();

    /* A commit that changed nothing hands back the RAM copy it switched off,
     * or reloads it when its buffer served as scratch. */
    if (db_untouched && ram_was_current)
    {
        if (!ramcache_buffer_stolen)
        {
            tcramcache.current = true;
            tc_stat.ramcache = ram_was_on;
        }
        else if (ram_was_on && tc_stat.ramcache_allocated > 0)
            queue_post(&tagcache_queue, Q_RELOAD_RAMCACHE, 0);
    }

    return rc;
}

/* The merge, as the Background Task Log shows it beside the other passes */
static bool commit(void)
{
    long started = current_tick;
    bool ok;

    /* Before the merge rewrites the tag files the batch's seeks point into */
    flush_deleted_tags();

    debug_log(DEBUG_LOG_TASKS, "database: merge started");
    ok = merge_temp();
    debug_log(DEBUG_LOG_TASKS, "database: merge %s after %ld s",
              ok ? "done" : "not done", (long)(current_tick - started) / HZ);
    return ok;
}

void tagcache_commit_finalize(void)
{
    tc_stat.ready = check_all_headers();
    tc_stat.readyvalid = true;
}


static bool modify_numeric_entry(int masterfd, int idx_id, int tag, long data)
{
    struct index_entry idx;

    if (!tc_stat.ready)
        return false;

    if (!TAGCACHE_IS_NUMERIC(tag))
        return false;

    if (!get_index(masterfd, idx_id, &idx, false))
        return false;

    idx.tag_seek[tag] = data;
    idx.flag |= FLAG_DIRTYNUM;

    return write_index(masterfd, idx_id, &idx);
}


static bool command_queue_is_full(void)
{
    int next;

    next = command_queue_widx + 1;
    if (next >= TAGCACHE_COMMAND_QUEUE_LENGTH)
        next = 0;

    return (next == command_queue_ridx);
}

static bool usb_stamp_changed(void);
static void usb_restamp(void);

static void command_queue_sync_callback(void)
{
    struct master_header myhdr;
    int masterfd;

    mutex_lock(&command_queue_mutex);

    /* While a USB stamp is held, a host's change is looked for before this
     * writes, and the stamp moves past this write after. A changed database
     * has no entries these name. */
    if (usb_stamp_changed())
    {
        command_queue_ridx = command_queue_widx;
        tc_stat.queue_length = 0;
        mutex_unlock(&command_queue_mutex);
        return;
    }

    /* A commit rewriting the master would write over these, so they wait for
     * the next flush; so does a missing master, which a rebuild deletes until
     * its merge. The mutex is left free for whoever queues meanwhile. */
    if (read_lock || (masterfd = open_master_fd(&myhdr, true)) < 0)
    {
        mutex_unlock(&command_queue_mutex);
        return;
    }

    while (command_queue_ridx != command_queue_widx)
    {
        struct tagcache_command_entry *ce = &command_queue[command_queue_ridx];

        switch (ce->command)
        {
            case CMD_UPDATE_MASTER_HEADER:
            {
                close(masterfd);
                update_master_header();

                /* Re-open the masterfd. */
                if ( (masterfd = open_master_fd(&myhdr, true)) < 0)
                {
                    usb_restamp();
                    mutex_unlock(&command_queue_mutex);
                    return;
                }

                break;
            }
            case CMD_UPDATE_NUMERIC:
            {
                modify_numeric_entry(masterfd, ce->idx_id, ce->tag, ce->data);
                break;
            }
        }

        if (++command_queue_ridx >= TAGCACHE_COMMAND_QUEUE_LENGTH)
            command_queue_ridx = 0;
    }

    close(masterfd);
    usb_restamp();

    tc_stat.queue_length = 0;
    mutex_unlock(&command_queue_mutex);
}

static void run_command_queue(bool force)
{
    if (COMMAND_QUEUE_IS_EMPTY)
        return;

    if (force || command_queue_is_full())
        command_queue_sync_callback();
    else
        register_storage_idle_func(command_queue_sync_callback);
}

static void queue_command(int cmd, long idx_id, int tag, long data)
{
    while (1)
    {
        int next;

        mutex_lock(&command_queue_mutex);

        /* A header write stores the header as it is when flushed, so one
         * queued is enough. */
        if (cmd == CMD_UPDATE_MASTER_HEADER)
        {
            int ridx;
            for (ridx = command_queue_ridx; ridx != command_queue_widx;
                 ridx = (ridx + 1) % TAGCACHE_COMMAND_QUEUE_LENGTH)
            {
                if (command_queue[ridx].command == CMD_UPDATE_MASTER_HEADER)
                {
                    mutex_unlock(&command_queue_mutex);
                    return;
                }
            }
        }

        next = command_queue_widx + 1;
        if (next >= TAGCACHE_COMMAND_QUEUE_LENGTH)
            next = 0;

        /* Make sure queue is not full. */
        if (next != command_queue_ridx)
        {
            struct tagcache_command_entry *ce = &command_queue[command_queue_widx];

            ce->command = cmd;
            ce->idx_id = idx_id;
            ce->tag = tag;
            ce->data = data;

            command_queue_widx = next;

            tc_stat.queue_length++;

            mutex_unlock(&command_queue_mutex);
            break;
        }

        /* Full during a commit: nothing flushes until the merge ends, minutes
         * on a large library, and the caller is the audio thread at a track
         * change. The change is dropped rather than stopping playback. */
        if (read_lock)
        {
            mutex_unlock(&command_queue_mutex);
            logf("command queue full during commit, dropped %d", cmd);
            return;
        }

        /* Full outside a commit: flush it here rather than wait for a thread
         * that may not flush until a scan ends, and wait only if that could
         * not drain it. */
        mutex_unlock(&command_queue_mutex);
        command_queue_sync_callback();
        if (command_queue_is_full())
            sleep(1);
    }
}

long tagcache_increase_serial(void)
{
    long old;

    if (!tc_stat.ready)
        return -2;

    /* No wait for a commit: the audio thread calls this at every track end.
     * A commit rereads the header as it finishes, so an increment made during
     * one can be lost and two plays share a serial -- a tie in "recently
     * played", nothing worse. */
    old = current_tcmh.serial++;
    queue_command(CMD_UPDATE_MASTER_HEADER, 0, 0, 0);

    return old;
}

/* Dropped while the database is not ready: an index taken before a rebuild
 * would land on whichever track holds that number afterwards. */
void tagcache_update_numeric(int idx_id, int tag, long data)
{
    if (!tc_stat.ready)
        return;
    queue_command(CMD_UPDATE_NUMERIC, idx_id, tag, data);
}

uint32_t tagcache_generation(void)
{
    return db_generation;
}

static bool write_tag(int fd, const char *tagstr, const char *datastr)
{
    char buf[512];
    const int bufsz = sizeof(buf);
    int i;

    snprintf(buf, bufsz, "%s=\"", tagstr);

    for (i = strlen(buf); i < (long)sizeof(buf)-4; i++)
    {
        if (*datastr == '\0')
            break;

        if (*datastr == '"' || *datastr == '\\')
            buf[i++] = '\\';

        else if (*datastr == '\n')
        {
            buf[i++] = '\\';
            buf[i] = 'n';
            datastr++;
            continue;
        }

        buf[i] = *(datastr++);
    }

    str_setlen(buf, bufsz - 1);
    strmemccpy(&buf[i], "\" ", (bufsz - i - 1));

    return write(fd, buf, i + 2) == i + 2;
}


static bool read_tag(char *dest, long size,
                     const char *src, const char *tagstr)
{
    int pos;
    char current_tag[32];

    while (*src != '\0')
    {
        /* Skip all whitespace */
        while (*src == ' ')
            src++;

        if (*src == '\0')
            break;

        pos = 0;
        /* Read in tag name */
        while (*src != '=' && *src != ' ')
        {
            current_tag[pos] = *src;
            src++;
            pos++;

            if (*src == '\0' || pos >= (int) sizeof(current_tag))
                return false;
        }

        str_setlen(current_tag, pos);

        /* Read in tag data */

        /* Find the start. */
        while (*src != '"' && *src != '\0')
            src++;

        if (*src == '\0' || *(++src) == '\0')
            return false;

        /* Read the data, leaving room for the terminator. */
        for (pos = 0; pos < size - 1; pos++)
        {
            if (*src == '\0')
                break;

            if (*src == '\\')
            {
                src++;
                if (*src == '\0')
                    break;
                if (*src == 'n')
                    dest[pos] = '\n';
                else
                    dest[pos] = *src;

                src++;
                continue;
            }

            if (*src == '\0')
                break;

            if (*src == '"')
            {
                src++;
                break;
            }

            dest[pos] = *(src++);
        }

        str_setlen(dest, pos);

        if (!strcasecmp(tagstr, current_tag))
            return true;
    }

    return false;
}

/* The runtime figures, in the order both saved forms carry them */
static const int runtime_tags[] = {
    tag_playcount, tag_rating, tag_playtime, tag_lastplayed, tag_commitid,
    tag_lastelapsed, tag_lastoffset
};
#define RUNTIME_TAGS ((int)ARRAYLEN(runtime_tags))

/* One entry of plays.dat: the figures, then the filename's length; the
 * filename follows it, unterminated. */
struct runtime_rec {
    int32_t  data[RUNTIME_TAGS];
    uint16_t name_len;
} __attribute__((packed));

/* Folds one file's figures into the database, a negative one meaning none.
 * An entry already changed since is left as it is. False only when the
 * master could not be written. */
static bool import_one(int masterfd, const char *filename, const long *data)
{
    struct index_entry idx;
    int idx_id = find_index(filename);

    if (idx_id < 0 || !get_index(masterfd, idx_id, &idx, false)
        || (idx.flag & FLAG_DIRTYNUM))
        return true;

    idx.flag |= FLAG_DIRTYNUM;
    for (int i = 0; i < RUNTIME_TAGS; i++)
    {
        int tag = runtime_tags[i];

        if (data[i] < 0)
            continue;
        idx.tag_seek[tag] = data[i];
        if (tag == tag_lastplayed && data[i] >= current_tcmh.serial)
            current_tcmh.serial = data[i] + 1;
        else if (tag == tag_commitid && data[i] >= current_tcmh.commitid)
            current_tcmh.commitid = data[i] + 1;
    }

    return write_index(masterfd, idx_id, &idx);
}

/* One line of an export: tag="value" pairs, the filename among them */
static int parse_changelog_line(int line_n, char *buf, void *parameters)
{
    char tag_data[TAGCACHE_BUFSZ];
    char filename[TAGCACHE_BUFSZ];
    long data[RUNTIME_TAGS];
    long masterfd = (long)(intptr_t)parameters;
    (void)line_n;

    if (*buf == '#')
        return 0;
    if (!read_tag(filename, sizeof filename, buf, "filename"))
        return 0;

    for (int i = 0; i < RUNTIME_TAGS; i++)
    {
        data[i] = -1;
        if (read_tag(tag_data, sizeof tag_data, buf,
                     tagcache_tag_to_str(runtime_tags[i])))
            data[i] = atoi(tag_data);
    }

    return import_one(masterfd, filename, data) ? 0 : -5;
}

/* Every entry of plays.dat */
static bool import_runtime_records(int fd, int masterfd)
{
    struct runtime_rec rec;
    char filename[TAGCACHE_BUFSZ];
    long data[RUNTIME_TAGS];

    while (read(fd, &rec, sizeof(rec)) == (ssize_t)sizeof(rec))
    {
        if (rec.name_len >= sizeof(filename)
            || read(fd, filename, rec.name_len) != rec.name_len)
            return false;
        filename[rec.name_len] = '\0';
        for (int i = 0; i < RUNTIME_TAGS; i++)
            data[i] = rec.data[i];
        if (!import_one(masterfd, filename, data))
            return false;
        do_timed_yield();
    }
    return true;
}

/* Folds saved figures back in: from plays.dat after a rebuild, or from an
 * export the owner asked for. */
static bool import_runtime_data(bool from_export)
{
    struct master_header myhdr;
    struct libfile_header lh;
    int fd;
    long masterfd;
    char buf[2048];

    if (!tc_stat.ready)
        return false;

    while (read_lock)
        sleep(1);

    if (from_export)
        fd = open(LIB_EXPORT_FILE, O_RDONLY);
    else
        fd = libfile_open(LIB_PLAYS_FILE, LIB_PLAYS_MAGIC, LIB_PLAYS_VERSION,
                          1, &lh, NULL);
    if (fd < 0)
    {
        logf("no runtime data to import");
        return false;
    }

    if ( (masterfd = open_master_fd(&myhdr, true)) < 0)
    {
        close(fd);
        return false;
    }

    write_lock++;
    importing = true;

    /* Trap: filenametag_fd belongs to a scan that may be running on the
     * tagcache thread. find_index() opens its own descriptor. */
    if (from_export)
        fast_readline(fd, buf, sizeof(buf), (void *)(intptr_t)masterfd,
                      parse_changelog_line);
    else
        import_runtime_records(fd, masterfd);

    close(fd);
    close(masterfd);

    write_lock--;

    update_master_header();
    importing = false;
    albums_retotal();

    return true;
}

bool tagcache_import_changelog(void)
{
    return import_runtime_data(true);
}

/* The runtime figures live only in the master index, which a rebuild deletes:
 * play count, rating, play time, last played, the commit an entry arrived in,
 * and its resume point. A rebuild saves them to plays.dat, which the import
 * queued after its commit reads back; Export Modifications writes the same
 * figures as Rockbox's text changelog instead.
 *
 * Read from the files directly rather than through a search, so it works on a
 * database that is not ready -- the state an interrupted merge leaves, and the
 * one the automatic rebuild starts from. Returns 1 when saved. A master that
 * cannot be read returns -1 and leaves an earlier file as it was. A file that
 * cannot be written returns 0, and a Rebuild stops there rather than import
 * the older copy over a newer library. */
static int save_runtime_data(bool as_export)
{
    struct master_header hdr;
    struct tagcache_header tch;
    struct index_entry idx;
    struct tagfile_entry tfe;
    struct libfile_writer w;
    char buf[TAGCACHE_BUFSZ];
    char num[16];
    int masterfd, fnfd, clfd = -1;
    bool ok = true;
    bool unreadable = false;
    long i;
    int t;

    /* Plays still queued are not in the master yet. */
    run_command_queue(true);

    masterfd = open_master_fd(&hdr, false);
    if (masterfd < 0)
        return -1;

    fnfd = open_tag_fd(&tch, tag_filename, false);
    if (fnfd < 0)
    {
        close(masterfd);
        return -1;
    }

    if (as_export)
    {
        clfd = open(LIB_EXPORT_FILE ".new", O_WRONLY | O_CREAT | O_TRUNC,
                    0666);
        ok = clfd >= 0 && write(clfd, "## Changelog version 1\n", 23) == 23;
    }
    else
        ok = libfile_begin(&w, LIB_PLAYS_FILE, LIB_PLAYS_MAGIC,
                           LIB_PLAYS_VERSION, 1, NULL);
    if (!ok)
    {
        if (clfd >= 0)
            close(clfd);
        close(fnfd);
        close(masterfd);
        return 0;
    }

    for (i = 0; ok && i < hdr.tch.entry_count; i++)
    {
        if (read_index_entries(masterfd, &idx, 1) != (ssize_t)sizeof(idx))
        {
            ok = false;
            unreadable = true;
            break;
        }

        if (!(idx.flag & FLAG_DIRTYNUM) || (idx.flag & FLAG_DELETED))
            continue;

        if (lseek(fnfd, idx.tag_seek[tag_filename], SEEK_SET) < 0
            || read_tagfile_entry(fnfd, &tfe) != (ssize_t)sizeof(tfe)
            || tfe.tag_length <= 0 || tfe.tag_length > (int)sizeof(buf)
            || read(fnfd, buf, tfe.tag_length) != tfe.tag_length)
            continue;
        buf[tfe.tag_length - 1] = '\0';

        if (as_export)
        {
            ok = write_tag(clfd, "filename", buf);
            for (t = 0; ok && t < RUNTIME_TAGS; t++)
            {
                itoa_buf(num, sizeof num, (int)idx.tag_seek[runtime_tags[t]]);
                ok = write_tag(clfd, tagcache_tag_to_str(runtime_tags[t]),
                               num);
            }
            if (ok)
                ok = write(clfd, "\n", 1) == 1;
        }
        else
        {
            struct runtime_rec rec;

            for (t = 0; t < RUNTIME_TAGS; t++)
                rec.data[t] = idx.tag_seek[runtime_tags[t]];
            rec.name_len = strlen(buf);
            ok = libfile_write(&w, &rec, sizeof(rec), sizeof(rec))
                 && libfile_write(&w, buf, rec.name_len, rec.name_len);
        }

        do_timed_yield();
    }

    close(fnfd);
    close(masterfd);

    if (as_export)
    {
        close(clfd);
        if (ok)
            ok = rename(LIB_EXPORT_FILE ".new", LIB_EXPORT_FILE) == 0;
        if (!ok)
            remove(LIB_EXPORT_FILE ".new");
    }
    else
        ok = libfile_finish(&w, ok);
    debug_log(DEBUG_LOG_TAGCACHE, "runtime data: %s", ok ? "saved" : "failed");
    return ok ? 1 : (unreadable ? -1 : 0);
}

/* Export Modifications */
bool tagcache_create_changelog(struct tagcache_search *tcs)
{
    (void)tcs;
    return save_runtime_data(true) > 0;
}

/* Tags of deleted entries that may no longer be used by any entry. Finding
 * out takes a pass over the whole master index, so it is done for a batch of
 * deletions at once by flush_deleted_tags(), rather than once for each. Every
 * pass that deletes flushes before it ends: a seek kept past a commit would
 * point into the rewritten tag file. */
#define DELETED_TAGS_BATCH 64 /* at most 64: a bit each in flush_deleted_tags() */
static int32_t deleted_tag_seeks[TAG_COUNT][DELETED_TAGS_BATCH];
static int deleted_tags_count;

static int cmp_int32(const void *p1, const void *p2)
{
    int32_t a = *(const int32_t *)p1, b = *(const int32_t *)p2;
    return a < b ? -1 : a > b;
}

/* Blank the strings of the batch's deleted entries that no entry still uses,
 * in RAM and by writing '\0' over their first byte on disk. A cut before
 * this leaves them in place, which costs only space. */
static bool flush_deleted_tags(void)
{
    struct master_header myhdr;
    struct index_entry idxbuf[16];
    uint64_t in_use[TAG_COUNT]; /* a bit for each distinct seek */
    uint64_t all_used[TAG_COUNT];
    int distinct[TAG_COUNT];
    int n = deleted_tags_count;
    int masterfd = -1, fd, tag, i, j, count;
    int unused = 0;
    bool ram = tc_stat.ramcache;
    bool ret = true;

    if (n == 0)
        return true;
    deleted_tags_count = 0;

    /* Sort each tag's seeks and drop repeats: deleted entries often share
     * strings, such as an album or <Untagged>. */
    for (tag = 0; tag < TAG_COUNT; tag++)
    {
        int32_t *seeks = deleted_tag_seeks[tag];
        int m = 0;

        if (TAGCACHE_IS_NUMERIC(tag))
            continue;

        qsort(seeks, n, sizeof(int32_t), cmp_int32);
        for (i = 0; i < n; i++)
        {
            if (m == 0 || seeks[i] != seeks[m - 1])
                seeks[m++] = seeks[i];
        }
        distinct[tag] = m;
        in_use[tag] = 0;
        all_used[tag] = (m == 64) ? ~0ULL : (1ULL << m) - 1;
        unused += m;
    }

    if ((masterfd = open_master_fd(&myhdr, false)) < 0)
        return false;
    if (ram)
        tcrc_buffer_lock();

    /* Find which strings an entry still uses, until all of them are. */
    for (i = 0; i < myhdr.tch.entry_count && unused > 0; i += count)
    {
        struct index_entry *idxp;

        count = MIN(myhdr.tch.entry_count - i, (int)ARRAYLEN(idxbuf));
        if (ram)
            idxp = &tcramcache.hdr->indices[i];
        else if (read_index_entries(masterfd, idxbuf, count) !=
                 (ssize_t)sizeof(struct index_entry) * count)
        {
            logf("flush_deleted_tags(): read error");
            close(masterfd);
            return false;
        }
        else
            idxp = idxbuf;

        for (j = 0; j < count; j++)
        {
            if (idxp[j].flag & FLAG_DELETED)
                continue;

            for (tag = 0; tag < TAG_COUNT; tag++)
            {
                if (TAGCACHE_IS_NUMERIC(tag) || in_use[tag] == all_used[tag])
                    continue;

                int32_t *seeks = deleted_tag_seeks[tag];
                int32_t seek = idxp[j].tag_seek[tag];
                int lo = 0, hi = distinct[tag];
                while (lo < hi)
                {
                    int mid = (lo + hi) / 2;
                    if (seeks[mid] < seek)
                        lo = mid + 1;
                    else
                        hi = mid;
                }

                if (lo < distinct[tag] && seeks[lo] == seek
                    && !(in_use[tag] & (1ULL << lo)))
                {
                    in_use[tag] |= 1ULL << lo;
                    unused--;
                }
            }
        }
        do_timed_yield();
    }
    close(masterfd);

    /* Blank the rest. */
    for (tag = 0; tag < TAG_COUNT && unused > 0; tag++)
    {
        struct tagcache_header tch;
        int32_t *seeks = deleted_tag_seeks[tag];

        if (TAGCACHE_IS_NUMERIC(tag) || in_use[tag] == all_used[tag])
            continue;

        if (ram && tag != tag_filename)
        {
            for (i = 0; i < distinct[tag]; i++)
            {
                if (!(in_use[tag] & (1ULL << i)))
                    str_setlen(((struct tagfile_entry *)
                                &tcramcache.hdr->tags[tag][seeks[i]])
                               ->tag_data, 0);
            }
        }

        if ((fd = open_tag_fd(&tch, tag, true)) < 0)
        {
            ret = false;
            continue;
        }

        for (i = 0; i < distinct[tag]; i++)
        {
            if (in_use[tag] & (1ULL << i))
                continue;

            /* Write first data byte in tag as \0 */
            lseek(fd, seeks[i] + sizeof(struct tagfile_entry), SEEK_SET);
            write(fd, "", 1);
        }
        close(fd);
    }

    if (ram)
        tcrc_buffer_unlock();
    return ret;
}

static bool delete_entry(long idx_id)
{
    int fd = -1;
    int masterfd = -1;
    int tag;
    struct index_entry myidx;
    struct master_header myhdr;
    int32_t old_seek[TAG_COUNT];

    logf("delete_entry(): %ld", idx_id);

    debug_log(DEBUG_LOG_TAGCACHE, "del %ld: enter", idx_id);

    /* At first mark the entry removed from ram cache.
     *
     * Note what this costs if anything below fails: RAM says deleted, the
     * master index on disk does not, and the two disagree until something
     * reloads the RAM copy -- at which point the entry is back. */
    if (tc_stat.ramcache)
        tcramcache.hdr->indices[idx_id].flag |= FLAG_DELETED;

    if ( (masterfd = open_master_fd(&myhdr, true) ) < 0)
    {
        debug_log(DEBUG_LOG_TAGCACHE,
                  "del %ld: master open failed, RAM only", idx_id);
        return false;
    }

    lseek(masterfd, idx_id * sizeof(struct index_entry), SEEK_CUR);
    if (read_index_entries(masterfd, &myidx, 1) != sizeof(struct index_entry))
    {
        logf("delete_entry(): read error");
        goto cleanup;
    }

    if (myidx.flag & FLAG_DELETED)
    {
        logf("delete_entry(): already deleted!");
        goto cleanup;
    }

    /**
     * Replace each tag seek with a hash of the field's string, so the runtime
     * statistics of a moved or altered file can be resurrected. All of them
     * are worked out before anything is written: the flag and the hashes go
     * to disk in one write, since an entry flagged deleted that still holds
     * real seeks is never matched again. A tag that cannot be read keeps its
     * seek, and the flag is written all the same: RAM already says deleted,
     * and a disk that disagrees has the next walk add the file a second time.
     */
    for (tag = 0; tag < TAG_COUNT; tag++)
        old_seek[tag] = myidx.tag_seek[tag];

    for (tag = 0; tag < TAG_COUNT; tag++)
    {
        struct tagcache_header tch;
        enum e_read_errors rc;

        if (TAGCACHE_IS_NUMERIC(tag))
            continue;

        if (tc_stat.ramcache && tag != tag_filename)
        {
            struct tagfile_entry *tfe;

            /* crc_32 is assumed not to yield (why would it...?) */
            tfe = (struct tagfile_entry *)
                    &tcramcache.hdr->tags[tag][old_seek[tag]];
            myidx.tag_seek[tag] = crc_32(tfe->tag_data, strlen(tfe->tag_data),
                                         0xffffffff);
            continue;
        }

        struct tagfile_entry tfe;

        /* Open the index file, which contains the tag names. */
        if ((fd = open_tag_fd(&tch, tag, true)) < 0)
            continue;

        lseek(fd, old_seek[tag], SEEK_SET);
        rc = read_tagfile_entry_and_tag(fd, &tfe,
                                        build_idx_buf, build_idx_bufsz);
        close(fd);
        fd = -1;
        if (rc != e_SUCCESS && rc != e_SUCCESS_LEN_ZERO)
        {
            logf("delete_entry(): read error #3 (%d)", rc);
            continue;
        }

        myidx.tag_seek[tag] = crc_32(build_idx_buf,
                                     strlen(build_idx_buf), 0xffffffff);
    }

    myidx.flag |= FLAG_DELETED;
    lseek(masterfd, sizeof(struct master_header) +
          (idx_id * sizeof(struct index_entry)), SEEK_SET);
    if (write_index_entries(masterfd, &myidx, 1) != sizeof(struct index_entry))
    {
        logf("delete_entry(): write_error #1");
        goto cleanup;
    }

    if (tc_stat.ramcache)
        for (tag = 0; tag < TAG_COUNT; tag++)
            if (!TAGCACHE_IS_NUMERIC(tag) && tag != tag_filename)
                tcramcache.hdr->indices[idx_id].tag_seek[tag] =
                        myidx.tag_seek[tag];

    close(masterfd);

    debug_log(DEBUG_LOG_TAGCACHE, "del %ld: written to disk", idx_id);

    /* Batch up the strings, to blank the ones no other entry uses later. */
    for (tag = 0; tag < TAG_COUNT; tag++)
        deleted_tag_seeks[tag][deleted_tags_count] = old_seek[tag];
    if (++deleted_tags_count == DELETED_TAGS_BATCH)
        return flush_deleted_tags();

    return true;

    cleanup:
    if (fd >= 0)
        close(fd);
    if (masterfd >= 0)
        close(masterfd);

    /* After the closes, not before: debug_log() opens the log to append and
     * gives up silently if it cannot, so a line written while this function
     * still holds handles is a line that may never appear. */
    debug_log(DEBUG_LOG_TAGCACHE, "del %ld: bailed, RAM only", idx_id);
    return false;
}

/**
 * Returns true if there is an event waiting in the queue
 * that requires the current operation to be aborted.
 */
static bool check_event_queue(void)
{
    /* Searched past the head: a commit posts Q_RELOAD_RAMCACHE to this
     * thread's own queue, and it is not drained until the scan returns. */
    static const long stop_events[4][2] =
    {
        { Q_STOP_SCAN, Q_STOP_SCAN },
        { SYS_POWEROFF, SYS_POWEROFF },
        { SYS_REBOOT, SYS_REBOOT },
        { SYS_USB_CONNECTED, SYS_USB_CONNECTED },
    };

    /* An enumerating host counts. Trap: the queue alone is too late for one --
     * nothing arrives on it until SET_CONFIGURATION, by which point a scan
     * holding the CPU has already cost the host SET_ADDRESS. */
    if (usb_host_wants_storage())
        return true;

    /* Count field is filters minus one. */
    return queue_peek_ex(&tagcache_queue, NULL, 3, stop_events);
}


/* The queue alone, for load_tagcache(). It runs at startup, where a player
 * booted on a charger is plugged in throughout; standing down would leave the
 * database on the disk for the whole session. */
static bool check_event_queue_no_usb(void)
{
    struct queue_event ev;

    if(!queue_peek(&tagcache_queue, &ev))
        return false;

    switch (ev.id)
    {
        case Q_STOP_SCAN:
        case SYS_POWEROFF:
        case SYS_REBOOT:
        case SYS_USB_CONNECTED:
            return true;
    }

    return false;
}

/* USR_CANCEL. The host test is a flag read and runs every time round; the
 * queue peek takes a corelock and these loops run once per database entry, so
 * it rides do_timed_yield()'s HZ/25 limit. */
static bool usr_cancel(void)
{
    if (commit_cancelled)
        return true;

    if (usb_host_wants_storage() || (do_timed_yield() && check_event_queue()))
        commit_cancelled = true;

    return commit_cancelled;
}

static void fix_ramcache(void* old_addr, void* new_addr)
{
    ptrdiff_t offpos = new_addr - old_addr;
    for (int i = 0; i < TAG_COUNT; i++)
        tcramcache.hdr->tags[i] += offpos;
}

static int move_cb(int handle, void* current, void* new)
{
    (void)handle;
    fix_ramcache(current, new);
    tcramcache.hdr = new;
    return BUFLIB_CB_OK;
}

static struct buflib_callbacks ops = {
    .move_callback = move_cb,
    .shrink_callback = NULL,
};

/* Bytes the RAM copy of the database on disk needs, alignment slack
 * included, or 0 if there is no database to read. */
static size_t ramcache_size(struct master_header *tcmh)
{
    int fd = open_master_fd(tcmh, false);
    if (fd < 0)
        return 0;

    close(fd);
    if (tcmh->tch.entry_count < 0)
        return 0;

    size_t size = tcmh->tch.datasize + 256 + TAGCACHE_RESERVE +
        sizeof(struct ramcache_header) + TAG_COUNT*sizeof(void *);
    size += tcmh->tch.entry_count*sizeof(struct path_slot);
    size += album_tables_size(tcmh->tch.entry_count);
    return size;
}

/* Set by the last allocate_tagcache() that found no room for the RAM copy,
 * or by a load into the room it found that failed; cleared by the next one
 * that finds room. */
static bool ram_refused;
static bool ram_failed;     /* refused because the load failed */

bool tagcache_ram_refused(void)
{
    return ram_refused;
}

bool tagcache_ram_failed(void)
{
    return ram_refused && ram_failed;
}

static bool allocate_tagcache(void)
{
    tc_stat.ramcache_allocated = 0;
    tcramcache.handle = 0;
    tcramcache.hdr = NULL;

    struct master_header tcmh;
    size_t alloc_size = ramcache_size(&tcmh);
    if (alloc_size == 0)
        return false;

    /* Ensure enough memory remains for the audio buffer after allocation.
     * Without this check, a large database can consume so much RAM that
     * audio_reset_buffer() panics on OOM when playback starts.
     *
     * Only when the allocation would come out of free space, though. Once the
     * audio buffer holds the pool -- which it does the moment playback has run
     * -- core_available() is near zero however much headroom there really is,
     * because the memory this needs comes from shrinking that buffer. Applied
     * then, the test would refuse the RAM copy to every path that runs with
     * the UI up, and a rebuild or update from the menu would leave the
     * database on the disk for the rest of the session.
     *
     * Nothing is lost by standing aside: shrinking is negotiated, and
     * playback's own shrink_callback() refuses below AUDIO_BUFFER_RESERVE.
     *
     * The reserve is for an audio buffer still to be laid out. Once one is,
     * free space is the slack it left, and taking from it costs playback
     * nothing: holding the reserve back would refuse even a small RAM copy
     * after every update made while music plays. */
    size_t available = core_available();
    if (audio_buffer_size() == 0
        && alloc_size <= available
        && alloc_size + TAGCACHE_MIN_AUDIO_RESERVE > available)
    {
        logf("tagcache: ramcache %luKB exceeds budget (%luKB avail)",
             (unsigned long)(alloc_size / 1024),
             (unsigned long)(available / 1024));
        debug_log(DEBUG_LOG_TAGCACHE,
                  "ramcache: %luKB wanted, %luKB free, reserving %luKB",
                  (unsigned long)(alloc_size / 1024),
                  (unsigned long)(available / 1024),
                  (unsigned long)(TAGCACHE_MIN_AUDIO_RESERVE / 1024));
        ram_refused = true;
        ram_failed = false;
        return false;
    }

    int handle = core_alloc_ex(alloc_size, &ops);
    if (handle <= 0)
    {
        debug_log(DEBUG_LOG_TAGCACHE, "ramcache: alloc of %luKB refused",
                  (unsigned long)(alloc_size / 1024));
        ram_refused = true;
        ram_failed = false;
        return false;
    }
    ram_refused = false;

    tcramcache.handle = handle;
    tcramcache.hdr = core_get_data(handle);
    tc_stat.ramcache_allocated = alloc_size;

    memset(tcramcache.hdr, 0, sizeof(struct ramcache_header));
    memcpy(&current_tcmh, &tcmh, sizeof current_tcmh);
    logf("tagcache: %d bytes allocated.", tc_stat.ramcache_allocated);

    return true;
}

/* Bytes the load reads at a time, as buffering.c reads a track: long enough
 * for multi-sector transfers, short enough to yield between */
#define LOAD_CHUNK (32*1024)

/* Up to len bytes from fd's current position into buf, in chunks that end on
 * file offsets LOAD_CHUNK apart, so every read but the first starts on a
 * sector and skips the one-sector file cache. The bytes read, or -1 when an
 * event in the queue stopped it. */
static ssize_t load_read(int fd, char *buf, size_t len)
{
    off_t pos = lseek(fd, 0, SEEK_CUR);
    size_t done = 0;

    while (done < len)
    {
        size_t n = MIN(len - done, LOAD_CHUNK - (pos + done) % LOAD_CHUNK);
        ssize_t rc = read(fd, buf + done, n);

        if (rc > 0)
            done += rc;
        if (rc != (ssize_t)n)
            break;
        if (do_timed_yield() && check_event_queue_no_usb())
            return -1;
    }

    return done;
}

/* Whether entry idx_id of the master, of 'entries', names the tag file entry
 * of tag 'tag' at file offset pos. -1 is no entry, and allowed but for the
 * filename. */
static bool load_entry_ok(int tag, int idx_id, off_t pos, int entries)
{
    if (idx_id == -1 && tag != tag_filename) /* filename NOT optional */
        return true;

    if (idx_id < 0 || idx_id >= entries)
    {
        logf("corrupt tagfile entry:tag=%d:idxid=%d", tag, idx_id);
        rebuild_owed = !rebuilt_for_load;
        return false;
    }

    struct index_entry *idx = &tcramcache.hdr->indices[idx_id];

    /* Not for a deleted entry: delete_entry() replaces tag_seek with a CRC of
     * the tag text, so that runtime statistics survive a file coming back,
     * and a CRC is no file position. Taken as corruption it would abandon the
     * load, keeping the database out of RAM on every boot for one deleted
     * track. Searches skip deleted entries, so nothing reads the hash as a
     * seek. */
    if (!(idx->flag & FLAG_DELETED) && idx->tag_seek[tag] != pos)
    {
        logf("corrupt data structures!:");
        logf("  tag_seek[%d]=%" PRId32 ":pos=%ld", tag,
             idx->tag_seek[tag], (long) pos);
        rebuild_owed = !rebuilt_for_load;
        return false;
    }

    return true;
}

/* For a file read through a window of 'size' bytes at win, of which *have are
 * read and *off used: whether 'need' bytes from *off are there, moving the
 * unused rest to the start and reading after it when they are not. False at
 * the end of the file, or when an event stopped the read. */
static bool load_window(int fd, char *win, size_t size, size_t *have,
                        size_t *off, size_t need)
{
    if (*have - *off >= need)
        return true;

    size_t rest = *have - *off;

    memmove(win, win + *off, rest);
    *off = 0;
    *have = rest;

    ssize_t got = load_read(fd, win + rest, size - rest);
    if (got < 0)
        return false;

    *have += got;
    return *have >= need;
}

static bool load_tagcache(void)
{
    /* DEBUG: After tagcache commit and dircache rebuild, hdr-sturcture
     * may become corrupt. */

    bool ok = false;
    ssize_t bytesleft = tc_stat.ramcache_allocated - sizeof(struct ramcache_header);
    int fd;
    long load_start = current_tick;
    /* Which tag this got to before giving up, for the log at `failure:`. Every
     * exit below reports the same way through logf(), which is compiled out on
     * a release build -- so a load that fails on a device says nothing at all,
     * and the database is silently left on the disk for the session. */
    int failtag = -1;
    /* Nothing here reads the directory cache. A build still under way, as at
     * boot, is held back until the load is done: the two would read the disk
     * at once and each slow the other. Held back, it keeps its buffer and
     * starts again from the top. */
    struct dircache_info dcinfo;
    dircache_get_info(&dcinfo);
    bool dircache_held = global_settings.dircache
                         && dcinfo.status != DIRCACHE_READY;

    if (dircache_held)
        dircache_suspend();

    logf("loading tagcache to ram...");

    tcrc_buffer_lock(); /* lock for the rest of the scan, simpler to handle */

    fd = open_db_fd(TAGCACHE_FILE_MASTER, O_RDONLY);
    if (fd < 0)
    {
        logf("tagcache open failed");
        goto failure;
    }

    struct master_header tcmh;
    if (read_master_header(fd, &tcmh) != sizeof(struct master_header) ||
        tcmh.tch.magic != TAGCACHE_MAGIC || tcmh.tch.entry_count < 0)
    {
        logf("incorrect header");
        goto failure;
    }

    /* Master header copy should already match, this can be redundant to do. */
    current_tcmh = tcmh;

    /* Load the master index table. */
    ssize_t index_size =
        tcmh.tch.entry_count * (ssize_t)sizeof(struct index_entry);

    bytesleft -= index_size;
    if (bytesleft < 0)
    {
        logf("too big tagcache.");
        goto failure;
    }

    if (load_read(fd, (char *)tcramcache.hdr->indices, index_size)
        != index_size)
    {
        logf("read error #10");
        goto failure;
    }

    if (tc_stat.econ)
    {
        for (int i = 0; i < tcmh.tch.entry_count; i++)
            swap_index_entry(&tcramcache.hdr->indices[i]);
    }

    close(fd);
    fd = -1;

    /* The path index next, ahead of the tag blocks: the filename pass that
     * fills it runs in the middle of the tag loop, before the blocks after it
     * have a position. */
    char *p = (char *)&tcramcache.hdr->indices[tcmh.tch.entry_count];
    ssize_t gap;
    struct path_slot *slots;
    int path_n = 0;

    p = TC_ALIGN_PTR(p, struct path_slot, &gap);
    bytesleft -= gap + tcmh.tch.entry_count * (ssize_t)sizeof(struct path_slot);
    if (bytesleft < 0)
    {
        logf("too big tagcache (path index)");
        goto failure;
    }
    slots = (struct path_slot *)p;
    tcramcache.hdr->path_first = p - (char *)tcramcache.hdr;
    tcramcache.hdr->path_count = 0;
    p += tcmh.tch.entry_count * sizeof(struct path_slot);

    /* The album tables next, grouped while the path index is still free to
     * sort in. Without room for them the RAM copy loads all the same. */
    if (!albums_group((int32_t *)slots, tcmh.tch.entry_count, &p, &bytesleft))
        debug_log(DEBUG_LOG_TAGCACHE, "load: no room for the album tables");

    /* Then the tags */
    for (int tag = 0; tag < TAG_COUNT; tag++)
    {
        ssize_t rc;

        if (TAGCACHE_IS_NUMERIC(tag))
            continue;

        failtag = tag;

        p = TC_ALIGN_PTR(p, struct tagcache_header, &rc);
        bytesleft -= rc;
        if (bytesleft < (ssize_t)sizeof(struct tagcache_header))
        {
            logf("Too big tagcache #10.5");
            goto failure;
        }

        tcramcache.hdr->tags[tag] = p;

        /* Load the header */
        struct tagcache_header *tch = (struct tagcache_header *)p;
        p += sizeof(struct tagcache_header);
        bytesleft -= sizeof (struct tagcache_header);

        fd = open_tag_fd(tch, tag, false);
        /* fd, not rc: rc holds an alignment gap here and is never
         * negative. A tag file that will not open leaves *tch as whatever
         * the buffer held, and an entry_count of zero or less there walks
         * past the loop below without a read failing, so the load would
         * report success with this tag block never filled in. */
        if (fd < 0)
            goto failure;

        /* Any tag but the filename: the file as it stands is the block, read
         * whole and then checked. Entries are padded to
         * TAGFILE_ENTRY_CHUNK_LENGTH, so none needs aligning, and the master's
         * seeks are offsets into it. */
        if (tag != tag_filename)
        {
            off_t body = ffilesize(fd) - (off_t)sizeof(struct tagcache_header);
            ssize_t got = load_read(fd, p, body > 0
                                           ? MIN(body, (off_t)bytesleft) : 0);

            if (got < 0)
                goto failure;
            /* Taken now and the unused part handed back below, so a load
             * that fails on the cap reports the buffer as run out */
            bytesleft -= got;
            char *end = p + got;

            for (tcramcache.hdr->entry_count[tag] = 0;
                 tcramcache.hdr->entry_count[tag] < tch->entry_count;
                 tcramcache.hdr->entry_count[tag]++)
            {
                if (do_timed_yield() && check_event_queue_no_usb())
                    goto failure;

                struct tagfile_entry *fe = (struct tagfile_entry *)p;

                if (end - p < (ssize_t)sizeof(*fe))
                {
                    logf("read error #11");
                    goto failure;
                }
                swap_tagfile_entry(fe);
                if (fe->tag_length < 0
                    || fe->tag_length > end - fe->tag_data)
                {
                    logf("read error #13");
                    goto failure;
                }
                if (!load_entry_ok(tag, fe->idx_id,
                                   p - tcramcache.hdr->tags[tag],
                                   tcmh.tch.entry_count))
                    goto failure;

                p = fe->tag_data + fe->tag_length;
            }

            bytesleft += end - p;
            tcramcache.hdr->tag_size[tag] = p - tcramcache.hdr->tags[tag];
            close(fd);
            fd = -1;
            continue;
        }

        /* The filename is not kept: only the tag file's header, and each
         * path's key in the path index. Its file is read a window at a time
         * into the room after the header, which the next tag's block then
         * takes. */
        char *win = p;
        size_t win_size = MIN(bytesleft, (ssize_t)LOAD_CHUNK);
        size_t have = 0, off = 0;
        off_t pos = sizeof(struct tagcache_header);

        if (win_size < sizeof(struct tagfile_entry) + TAGCACHE_BUFSZ)
        {
            logf("Too big tagcache #10.75");
            goto failure;
        }

        for (tcramcache.hdr->entry_count[tag] = 0;
             tcramcache.hdr->entry_count[tag] < tch->entry_count;
             tcramcache.hdr->entry_count[tag]++)
        {
            /* Abort if we got a critical event in queue */
            if (do_timed_yield() && check_event_queue_no_usb())
                goto failure;

            struct tagfile_entry fe;

            if (!load_window(fd, win, win_size, &have, &off, sizeof(fe)))
            {
                /* End of lookup table. */
                logf("read error #11");
                goto failure;
            }
            memcpy(&fe, win + off, sizeof(fe));
            swap_tagfile_entry(&fe);

            if (!load_entry_ok(tag, fe.idx_id, pos, tcmh.tch.entry_count))
                goto failure;

            int idx_id = fe.idx_id;
            char filename[TAGCACHE_BUFSZ];

            if (fe.tag_length < 0 || fe.tag_length >= (long)sizeof(filename)-1)
            {
                logf("too long filename");
                goto failure;
            }

            size_t len = sizeof(fe) + fe.tag_length;

            if (!load_window(fd, win, win_size, &have, &off, len))
            {
                logf("read error #12");
                goto failure;
            }
            const char *name = win + off + sizeof(fe);

            off += len;
            pos += len;

            if (tcramcache.hdr->indices[idx_id].flag & FLAG_DELETED)
                continue;

            memcpy(filename, name, fe.tag_length);
            filename[fe.tag_length] = '\0';

            if (path_n < tcmh.tch.entry_count)
            {
                uint64_t key = path_key(filename);

                slots[path_n].key_lo = (uint32_t)key;
                slots[path_n].key_hi = (uint32_t)(key >> 32);
                slots[path_n].idx_id = idx_id;
                path_n++;
            }
            albums_note_path(idx_id, filename);
        }

        tcramcache.hdr->tag_size[tag] = p - tcramcache.hdr->tags[tag];

        close(fd);
        fd = -1;
    }

    qsort(slots, path_n, sizeof(struct path_slot), path_slot_cmp);
    tcramcache.hdr->path_count = path_n;
    albums_finish(tcmh.tch.entry_count);

    tc_stat.ramcache_used = tc_stat.ramcache_allocated - bytesleft;
    debug_log(DEBUG_LOG_TAGCACHE,
              "load: %d entries, %d paths, %d albums, %d artists, %ld ms%s",
              (int)tcmh.tch.entry_count, path_n,
              tcramcache.hdr->album_count, tcramcache.hdr->artist_count,
              (current_tick - load_start) * 1000 / HZ,
              dircache_held ? ", dircache held back" : "");
    logf("tagcache loaded into ram!");
    logf("utilization: %d%%", 100*tc_stat.ramcache_used / tc_stat.ramcache_allocated);

    ok = true;

failure:
    if (!ok)
    {
        /* bytesleft says which kind of failure this was without needing a
         * message per exit: near zero means the buffer ran out, healthy means
         * the file did not read back as expected. failtag says where. */
        debug_log(DEBUG_LOG_TAGCACHE,
                  "load: failed on tag %d (%s), %ld bytes left of %d",
                  failtag,
                  failtag >= 0 && failtag < (int)ARRAYLEN(tags_str)
                      ? tags_str[failtag] : "master index",
                  (long)bytesleft, tc_stat.ramcache_allocated);
    }

    if (fd >= 0)
        close(fd);

    tcrc_buffer_unlock();

    if (dircache_held)
        dircache_resume();

    return ok;
}

/* Deletes the entries whose files have gone, asking the directory cache and
 * then the disk for each path. Entries under a folder the walk could not open
 * are kept. */
static bool check_deleted_files(void)
{
    int fd;
    bool ret = true;
    char buf[TAGCACHE_BUFSZ];
    const int bufsz = sizeof(buf);
    struct tagfile_entry tfe;
    struct tagcache_header hdr;

    int deleted_ct = 0;

    logf("reverse scan...");

    if (tcramcache.handle > 0)
        tcrc_buffer_lock();
    else
    {
        debug_log(DEBUG_LOG_TAGCACHE, "refs: no ramcache buffer, giving up");
        return false;
    }
    /* Wait for any in-progress dircache build to complete */
    dircache_wait();

    fd = open_tag_fd(&hdr, tag_filename, false); /* open read only*/

    if (fd < 0)
    {
        logf(TAGCACHE_FILE_INDEX " open fail", tag_filename);
        debug_log(DEBUG_LOG_TAGCACHE, "refs: filename tagfile open failed");
        /* The pin above is held from here to wend_finished, and this is
         * the one exit between the two. Left taken it is never dropped:
         * the RAM database is the largest thing in the pool and buflib
         * cannot move a pinned block, so from here on nothing that needs
         * to compact can have it -- the audio buffer included. */
        tcrc_buffer_unlock();
        return false;
    }

    debug_log(DEBUG_LOG_TAGCACHE, "refs: start, entries=%d",
              (int)hdr.entry_count);

    processed_dir_count = 0;

    while (!check_event_queue())
    {
        int res = read_tagfile_entry_and_tag(fd, &tfe, buf, bufsz);
        processed_dir_count++;

        switch (res)
        {
            case e_ENTRY_SIZEMISMATCH:
                logf("size mismatch entry EOF?"); /* likely EOF */
                ret = false;
                goto wend_finished;
            case e_TAG_TOOLONG:
                logf("too long tag");
                ret = false;
                goto wend_finished;
            case e_TAG_SIZEMISMATCH:
                logf("size mismatch tag - read error #14");
                ret = false;
                goto wend_finished;
            case e_SUCCESS:
                break;
            case e_SUCCESS_LEN_ZERO:
                continue;
        }

        int idx_id = tfe.idx_id;

        /* The loader checks this too, but only for the entries the
         * tag file's own header admits to; this walk runs to the end
         * of the file. delete_entry() writes at idx_id, so an entry past
         * that count writes outside the RAM database. */
        if (idx_id < 0 || idx_id >= current_tcmh.tch.entry_count)
        {
            logf("corrupt filename tagfile entry: idxid=%d", idx_id);
            debug_log(DEBUG_LOG_TAGCACHE, "refs: bad idx_id %d", idx_id);
            ret = false;
            goto wend_finished;
        }

        int rc_cache = dircache_search(DCS_STORAGE_PATH, NULL, buf);

        if (rc_cache >= 0)          /* there */
        {;}
        /* Under a folder the walk could not read: storage cannot answer */
        else if (walk_unread_holds(buf))
        {;}
        /* A negative return means the lookup did not succeed; it does not say
         * why. Trap: neither the return value nor errno says "absent" --
         * `rc_cache == ENOENT` compares against 2, a success code taken
         * above, and a missing file comes back rc=-15 with errno left at 0.
         *
         * So ask the filesystem instead of decoding the failure. It costs a
         * stat, only for entries that already failed to resolve, and deleting
         * an entry is destructive enough to be worth confirming directly. */
        else if (!file_exists(buf))
        {
            logf("Entry no longer valid.");
            logf("-> %s / %" PRId32, buf, tfe.tag_length);
            debug_log(DEBUG_LOG_TAGCACHE, "refs: gone %s", buf);
            delete_entry(idx_id);
            deleted_ct++;
            tc_stat.scan_removed++;
        }
        else if (rc_cache < 0)
        {
            /* Did not resolve, but the file is there. Left alone. */
            debug_log(DEBUG_LOG_TAGCACHE, "refs: rc=%d errno=%d %s",
                      rc_cache, errno, buf);
        }

        do_timed_yield();
    }

wend_finished:
    debug_log(DEBUG_LOG_TAGCACHE, "refs: done, scanned=%d deleted=%d",
              processed_dir_count, deleted_ct);


    if (tcramcache.handle > 0)
        tcrc_buffer_unlock();
    close(fd);
    if (!flush_deleted_tags())
        ret = false;
    logf("done");

    return ret;
}

/* Note that this function must not be inlined, otherwise the whole point
 * of having the code in a separate function is lost.
 */
static void NO_INLINE check_ignore(const char *dirname,
    int *ignore, int *unignore)
{
    char newpath[MAX_PATH];
    const int bufsz = sizeof(newpath);

    /* check for a database.ignore file */
    snprintf(newpath, bufsz, "%s/database.ignore", dirname);
    *ignore = file_exists(newpath);
    /* check for a database.unignore file */
    snprintf(newpath, bufsz, "%s/database.unignore", dirname);
    *unignore = file_exists(newpath);
}

/* max roots on native. on application more can be added via malloc() */
#define MAX_STATIC_ROOTS 12

static struct search_roots_ll {
    const char *path;
    struct search_roots_ll * next;
} roots_ll[MAX_STATIC_ROOTS];

/* check if the path is already included in the search roots, by the
 * means that the path itself or one of its parents folders is in the list */
static bool search_root_exists(const char *path)
{
    struct search_roots_ll *this;
    for(this = &roots_ll[0]; this; this = this->next)
    {
        size_t root_len = strlen(this->path);
        /* check if the link target is inside of an existing search root
         * don't add if target is inside, we'll scan it later */
        if (!strncmp(this->path, path, root_len))
            return true;
    }
    return false;
}

#define add_search_root(a) do {} while(0)
#define free_search_roots(a) do {} while(0)

/* Deepest directory nesting the scan will follow. A music library is four or
 * five levels; this is well clear of any real one.
 *
 * Trap: the recursion below has no other bound. Upstream guards recursive
 * SYMLINKS by turning them into search roots, but a FAT directory whose
 * cluster chain has been corrupted into pointing at an ancestor is not a
 * symlink and loops forever -- walking entries without limit, and holding one
 * more DIR handle at every level until none are left. Once they are gone
 * every open() in the firmware fails, including the one debug_log() makes,
 * so the player stops with nothing written anywhere that says why. */
#define TAGCACHE_MAX_DEPTH 16

static bool check_dir(const char *dirname, int add_files, int depth)
{
    int success = false;

    if (depth > TAGCACHE_MAX_DEPTH)
    {
        debug_log(DEBUG_LOG_TAGCACHE, "depth limit at %s", dirname);
        logf("tagcache: depth limit at %s", dirname);
        return false;
    }
    /* The sounds of the click-wheel games iTunes copies to the player:
     * walked past, so an update drops any entries already taken from it */
    if (global_settings.skip_ipod_games
        && !strcasecmp(path_key_strip(dirname), "/iPod_Control/Games_RO"))
        return true;

    DIR *dir = opendir(dirname);
    if (!dir)
    {
        logf("tagcache: opendir(%s) failed", dirname);
        walk_note_unread(dirname);
        return false;
    }

    /* check for a database.ignore and database.unignore */
    int ignore, unignore;
    check_ignore(dirname, &ignore, &unignore);

    /* don't do anything if both ignore and unignore are there */
    if (ignore != unignore)
        add_files = unignore;

    /* Recursively scan the dir. A full disk ends it: the walk is discarded
     * anyway, so parsing the rest of the library would buy nothing. */
    while (!cache_write_failed && !check_event_queue())
    {
        /* A read error ends the folder as its end does, but sets errno */
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (entry == NULL)
        {
            if (errno == 0)
                success = true;
            else
                walk_note_unread(dirname);
            break;
        }

        if (is_dotdir_name(entry->d_name)
            || scan_skips_name(entry->d_name, depth))
            continue;

        struct dirinfo info = dir_get_info(dir, entry);
        size_t len = strlen(curpath);
        path_append(&curpath[len-1], PA_SEP_HARD, entry->d_name,
                    sizeof (curpath) - len);

        processed_dir_count++;
        if (info.attribute & ATTR_DIRECTORY)
        {
            /* don't follow symlinks to dirs, but try to add it as a search root
             * this makes able to avoid looping in recursive symlinks */
            if (info.attribute & ATTR_LINK)
                add_search_root(curpath);
            else if (!check_dir(curpath, add_files, depth + 1))
                walk_incomplete = true;
        }
        else if (add_files)
        {
            tc_stat.curentry = curpath;

            /* Add a new entry to the temporary db file. */
            add_tagcache(curpath, info.mtime);

            /* Wait until current path for debug screen is read and unset. */
            while (tc_stat.syncscreen && tc_stat.curentry != NULL
                   && !check_event_queue())
                yield();

            tc_stat.curentry = NULL;
        }

        str_setlen(curpath, len);
    }

    closedir(dir);

    return success;
}

void tagcache_screensync_event(void)
{
    tc_stat.curentry = NULL;
}

void tagcache_screensync_enable(bool state)
{
    tc_stat.syncscreen = state;
}

/* After a complete walk: delete every live entry it did not find. */
static void delete_unseen_entries(void)
{
    struct master_header hdr;
    struct index_entry idxbuf[IDX_BUF_DEPTH];
    long i, n, k, count;
    int deleted = 0;
    int fd = open_master_fd(&hdr, false);

    if (fd < 0)
        return;

    count = MIN((long)hdr.tch.entry_count, walk_seen_count);
    for (i = 0; i < count; i += n)
    {
        n = MIN(count - i, IDX_BUF_DEPTH);
        if (read_index_entries(fd, idxbuf, n)
            != (ssize_t)sizeof(struct index_entry) * n)
            break;

        for (k = 0; k < n; k++)
        {
            long id = i + k;
            if ((idxbuf[k].flag & FLAG_DELETED)
                || (walk_seen[id / 32] & (1u << (id % 32))))
                continue;
            if (delete_entry(id))
                deleted++;
        }
        do_timed_yield();
    }

    close(fd);
    flush_deleted_tags();
    tc_stat.scan_removed += deleted;
    debug_log(DEBUG_LOG_TAGCACHE, "walk: %d deleted", deleted);
}

/* this is called by the database tool to not pull in global_settings */
static
void do_tagcache_build(const char *path[])
{
    struct tagcache_header header;
    bool ret;
    long walk_started;

    str_setlen(curpath, 0);
    data_size = 0;
    total_entry_count = 0;
    processed_dir_count = 0;

    dircache_wait();

    logf("updating tagcache");

    /* A temp file left by a cancelled commit is committed first. Left
     * waiting, it would stop every scan until the next boot. */
    if (db_file_exists(TAGCACHE_FILE_TEMP))
    {
        commit();
        if (db_file_exists(TAGCACHE_FILE_TEMP))
        {
            logf("skipping, cache already waiting for commit");
            return ;
        }
    }

    cachefd = open_db_fd(TAGCACHE_FILE_TEMP, O_RDWR | O_CREAT | O_TRUNC);
    if (cachefd < 0)
    {
        logf("master file open failed: %s", TAGCACHE_FILE_TEMP);
        return ;
    }

    filenametag_fd = open_tag_fd(&header, tag_filename, false);
    walk_had_names = filenametag_fd >= 0;

    cpu_boost(true);

    logf("Scanning files...");
    /* Scan for new files. */
    memset(&header, 0, sizeof(struct tagcache_header));
    cache_write_failed = write(cachefd, &header, sizeof(struct tagcache_header))
                         != (ssize_t)sizeof(struct tagcache_header);
    unreadable_begin();
    debug_log(DEBUG_LOG_TASKS, "database: walk started");
    walk_started = current_tick;

    ret = true;

    if (path[0] == NULL)
    {
        logf("tagcache path empty, skipping...");
        goto commit;
    }

    roots_ll[0].path = path[0];
    roots_ll[0].next = NULL;

    extern bool ns_volume_is_visible(int volume); /*rb_namespace.c*/
    /* i is for the path vector, j for the roots_ll array */
    int i = 1, j = 1;
    bool added = false;
    char volnamebuf[NUM_VOLUMES][VOL_MAX_LEN + 1];
    /* we can just parse the root directory ('/') and get to any mounted
    * volume but we can also enumerate a volume in the root directory
    * when this occurs it leads to multiple entries since the files can
    * be reached through multiple paths ex, /Foo could also be /SD1/Foo
    * we used to hide the volume that was mapped but then when you switch
    * from the sd to the internal the paths don't map to the right volume
    * instead we will attempt to rewrite the root with any non-hidden volumes
    * failing that just leave the paths alone */
    if (!strcmp(PATH_ROOTSTR, path[0]))
    {
        i = 0;
        j = 0;
    }
    /* path can be skipped , but root_ll entries can't */
    for(; path[i] && j < MAX_STATIC_ROOTS; i++)
    {
        /* check if the link target is inside of an existing search root
         * don't add if target is inside, we'll scan it later */
        if (!added && !strcmp(PATH_ROOTSTR, path[i]))
        {
            for (int v = 0; v < NUM_VOLUMES; v++)
            {
                if (ns_volume_is_visible(v))
                {
                    make_volume_root(v, volnamebuf[v]);
                    roots_ll[j].path = volnamebuf[v];
                    if (j > 0)
                        roots_ll[j-1].next = &roots_ll[j];
                    j++;
                    added = true;
                }
            }
            if(!added)
                j = 1;
            added = true;
            continue;
        }
        if (search_root_exists(path[i])) /* skip this path */
            continue;

        roots_ll[j].path = path[i];
        roots_ll[j-1].next = &roots_ll[j];
        j++;
    }

    walk_seen_count = walk_checks_deletions() ? current_tcmh.tch.entry_count
                                              : 0;
    memset(walk_seen, 0, (walk_seen_count + 31) / 32 * sizeof(walk_seen[0]));
    walk_incomplete = false;
    walk_unread_count = 0;

    struct search_roots_ll * this;
    /* check_dir might add new roots */
    for(this = &roots_ll[0]; this; this = this->next)
    {
        logf("Search root %s", this->path);
        strmemccpy(curpath, this->path, sizeof(curpath));

        if (ret)
        {
            /* A root that is gone loses its entries; one that cannot be
             * read keeps them, as an unread folder's are kept */
            errno = 0;
            if (dir_exists(this->path))
                ret = check_dir(this->path, true, 0);
            else if (errno != 0 && errno != ENOENT && errno != ENOTDIR)
            {
                walk_note_unread(this->path);
                walk_incomplete = true;
            }
            else
                logf("Dir not found %s", this->path);
        }
    }
    free_search_roots(&roots_ll[0]);

commit:
    /* Write the header. */
    header.magic = TAGCACHE_MAGIC;
    header.datasize = data_size;
    header.entry_count = total_entry_count;
    lseek(cachefd, 0, SEEK_SET);
    if (write(cachefd, &header, sizeof(struct tagcache_header))
        != (ssize_t)sizeof(struct tagcache_header))
        cache_write_failed = true;
    close(cachefd);

    if (filenametag_fd >= 0)
    {
        close(filenametag_fd);
        filenametag_fd = -1;
    }

    /* A temp file shorter than its header says would fail every commit, so
     * it goes the way an aborted walk's does */
    if (cache_write_failed)
    {
        debug_log(DEBUG_LOG_TAGCACHE, "walk: temp file write failed");
        ret = false;
    }

    unreadable_end(ret && !walk_incomplete);
    debug_log(DEBUG_LOG_TASKS, "database: walk %s after %ld s, %d files to add",
              !ret ? "stopped" : walk_incomplete ? "incomplete" : "done",
              (long)(current_tick - walk_started) / HZ, total_entry_count);

    if (!ret)
    {
        /* A partial temp file would stop every later scan this session and
         * be committed, incomplete, at the next boot. */
        logf("Aborted.");
        flush_deleted_tags(); /* changed files' entries, deleted on the way */
        walk_seen_count = 0;
        walk_unread_count = 0;
        remove_db_file(TAGCACHE_FILE_TEMP);
        cpu_boost(false);
        return ;
    }

    if (walk_seen_count && !walk_incomplete)
        delete_unseen_entries();
    else if (walk_seen_count && walk_unread_count <= WALK_UNREAD_MAX)
    {
        /* An unmarked entry may still exist, and the Update arms skipped
         * the storage check because the walk was to do it: do it here. */
        debug_log(DEBUG_LOG_TAGCACHE, "walk: incomplete, checking storage");
        check_deleted_files();
    }
    else if (walk_seen_count)
        debug_log(DEBUG_LOG_TAGCACHE, "walk: over %d folders unread, "
                  "no deletions", WALK_UNREAD_MAX);
    walk_seen_count = 0;
    walk_unread_count = 0;

    /* Commit changes to the database. */
    if (commit())
    {
        logf("tagcache built!");
    }

    /* Import runtime statistics if we just initialized the db. */
    if (current_tcmh.serial == 0)
        queue_post(&tagcache_queue, Q_IMPORT_CHANGELOG, 0);

    cpu_boost(false);
}

void tagcache_build(void)
{
    char *vect[MAX_STATIC_ROOTS + 1]; /* +1 to ensure NULL sentinel */
    char str[sizeof(global_settings.tagcache_scan_paths)];
    strmemccpy(str, global_settings.tagcache_scan_paths, sizeof(str));

    int res = split_string(str, ':', vect, MAX_STATIC_ROOTS);
    vect[res] = NULL;

    tc_stat.scanning = true;
    do_tagcache_build((const char**)vect);
    tc_stat.scanning = false;
    /* After any build, not only a rebuild's: an update can commit the temp
     * file a cut-short rebuild left */
    rebuild_settle();
}

static void free_ramcache(void)
{
    tc_stat.ramcache = false;
    tcramcache.current = false;
    tcramcache.hdr = NULL;
    int handle = tcramcache.handle;
    tcramcache.handle = 0;
    core_free(handle);
    /* No buffer means nothing allocated. A size left standing would send
     * commit() down the branch that carves its tempbuf out of the RAM
     * copy, which with a freed one writes through (hdr + 1). */
    tc_stat.ramcache_allocated = 0;
}

/* The size of each file the RAM copy was loaded from: the master first, then
 * the tag files. Only a commit rewrites them, and a commit reloads; so after a
 * USB session the same sizes and master header mean the host left the
 * database alone, and the copy in RAM is still correct. */
static off_t loaded_size[1 + TAG_COUNT];

static off_t db_file_size(int tag)
{
    char buf[MAX_PATH];
    off_t size = -1;
    int fd;

    if (tag < 0)
        snprintf(buf, sizeof(buf), "%s/" TAGCACHE_FILE_MASTER,
                 tc_stat.db_path);
    else
        snprintf(buf, sizeof(buf), "%s/" TAGCACHE_FILE_INDEX,
                 tc_stat.db_path, tag);

    fd = open(buf, O_RDONLY);
    if (fd >= 0)
    {
        size = ffilesize(fd);
        close(fd);
    }
    return size;
}

static void record_loaded_sizes(void)
{
    loaded_size[0] = db_file_size(-1);
    for (int tag = 0; tag < TAG_COUNT; tag++)
        loaded_size[1 + tag] = TAGCACHE_IS_NUMERIC(tag) ? 0
                                                        : db_file_size(tag);
}

static unsigned int stamp_bytes(unsigned int stamp, const void *p, size_t n)
{
    const unsigned char *b = p;

    while (n--)
        stamp = (stamp ^ *b++) * 16777619u;
    return stamp;
}

/* Every file in the database directory -- name, size and time -- hashed. Any
 * write a computer makes there, a desktop update's included, changes it.
 * The master stands in by its header instead of its time: closing the master
 * that tagcache_search() opens read-write sets its time with nothing written,
 * and every commit, a desktop one's included, moves the header. */
static unsigned int db_dir_stamp(void)
{
    unsigned int stamp = 2166136261u;
    DIR *d = opendir(tc_stat.db_path);
    struct dirent *e;

    if (d == NULL)
        return 0;
    while ((e = readdir(d)) != NULL)
    {
        struct dirinfo info = dir_get_info(d, e);

        stamp = stamp_bytes(stamp, e->d_name, strlen(e->d_name));
        stamp = (stamp ^ (unsigned int)info.size) * 16777619u;
        if (strcasecmp(e->d_name, TAGCACHE_FILE_MASTER))
        {
            stamp = (stamp ^ (unsigned int)info.mtime) * 16777619u;
        }
        else
        {
            struct master_header hdr;
            int fd = open_db_fd(TAGCACHE_FILE_MASTER, O_RDONLY);

            if (fd >= 0)
            {
                if (read(fd, &hdr, sizeof hdr) == sizeof hdr)
                    stamp = stamp_bytes(stamp, &hdr, sizeof hdr);
                close(fd);
            }
        }
    }
    closedir(d);
    return stamp;
}

/* Taken by the database thread before it hands the disk over, and held until
 * it has the disk back */
static unsigned int usb_stamp;
static bool usb_stamp_taken;
/* A host changed the database: this run writes nothing more to it, and the
 * UI restarts. Never cleared. */
static bool usb_db_replaced;

/* A change closes the database to this run: its header and track numbers are
 * the old database's. A folder that cannot be read answers nothing -- the
 * UI's test can run after an eject and before the disk is mounted again. */
static bool usb_stamp_changed(void)
{
    unsigned int stamp;

    if (!usb_db_replaced && usb_stamp_taken
        && (stamp = db_dir_stamp()) != 0 && stamp != usb_stamp)
    {
        debug_log(DEBUG_LOG_TAGCACHE, "usb: database changed by the host");
        usb_db_replaced = true;
        tc_stat.ready = false;
        tc_stat.ramcache = false;
    }
    return usb_db_replaced;
}

/* After this run's own write while a stamp is held */
static void usb_restamp(void)
{
    unsigned int stamp;

    if (usb_stamp_taken && (stamp = db_dir_stamp()) != 0)
        usb_stamp = stamp;
}

bool tagcache_changed_over_usb(void)
{
    return usb_stamp_changed();
}

/* After a USB session that wrote to the disk: switch the RAM copy back on if
 * the database files are the ones it was loaded from. A reload would take
 * seconds, and browsing during the scan that follows would be served from
 * disk meanwhile. */
bool tagcache_reinstate_ramcache(void)
{
    struct master_header hdr;
    int fd;

    if (tcramcache.hdr == NULL || tc_stat.ramcache_allocated <= 0
        || !tcramcache.current || !tc_stat.ready)
        return false;

    fd = open_master_fd(&hdr, false);
    if (fd < 0)
        goto replaced;
    close(fd);

    if (hdr.tch.entry_count != current_tcmh.tch.entry_count
        || hdr.commitid != current_tcmh.commitid || hdr.dirty)
        goto replaced;

    if (db_file_size(-1) != loaded_size[0])
        goto replaced;
    for (int tag = 0; tag < TAG_COUNT; tag++)
        if (!TAGCACHE_IS_NUMERIC(tag)
            && db_file_size(tag) != loaded_size[1 + tag])
            goto replaced;

    tc_stat.ramcache = true;
    return true;

replaced:
    /* The host changed the database files, as database_pb does: entry ids
     * held anywhere may now name other tracks, even under an equal commitid */
    db_generation++;
    return false;
}

static void load_ramcache(void)
{
    /* A buffer is sized for the database it was allocated for, with
     * TAGCACHE_RESERVE to spare. An update or rebuild that grows the database
     * past that cannot load into it, so swap it for one that fits. */
    if (tcramcache.hdr)
    {
        struct master_header tcmh;
        size_t need = ramcache_size(&tcmh);

        if (need > (size_t)tc_stat.ramcache_allocated)
        {
            debug_log(DEBUG_LOG_TAGCACHE, "ramcache: %dKB held, %luKB needed",
                      tc_stat.ramcache_allocated / 1024,
                      (unsigned long)(need / 1024));
            free_ramcache();
            if (!allocate_tagcache())
                return ;
        }
    }

    /* Ask for the buffer again if an earlier attempt gave it back. Loading is
     * all-or-nothing -- a load stopped part way is a failure like any other
     * below, because a half-populated buffer must never be left where
     * tagcache_reload_ramcache() would switch it back on -- and a USB connect
     * arriving mid-load stops one. The free below gives the buffer up, so
     * without this one interruption would cost the RAM copy for the rest of
     * the session. */
    if (!tcramcache.hdr && !allocate_tagcache())
        return ;

    cpu_boost(true);

    /* Off while the buffer is rewritten, which can be in place with the RAM
     * copy in use: readers fall back to the disk instead of finding an empty
     * path index and taking every miss as final */
    tc_stat.ramcache = false;
    tc_stat.loading = true;
    tc_stat.ramcache = load_tagcache();
    tc_stat.loading = false;
    tcramcache.current = tc_stat.ramcache;
    if (tc_stat.ramcache)
        record_loaded_sizes();

    /* From the next boot, a load that fails is rebuilt for again */
    if (tc_stat.ramcache && load_marker)
    {
        remove_db_file(TAGCACHE_FILE_LOAD_REBUILT);
        load_marker = false;
    }

    if (!tc_stat.ramcache)
        debug_log(DEBUG_LOG_TAGCACHE, "ramcache: buffer taken but load failed");

    if (!tc_stat.ramcache)
    {
        /* RAM loading failed. Free the allocation and fall back to
         * disk-based access. Do not set tc_stat.ready = false here;
         * the on-disk database may still be valid and usable. */
        free_ramcache();
        ram_refused = true;
        ram_failed = true;
    }

    cpu_boost(false);
}

void tagcache_unload_ramcache(void)
{
    tc_stat.ramcache = false;
}

/* Put the RAM copy back into use.
 *
 * The counterpart to tagcache_unload_ramcache(), which clears a flag and does
 * nothing else -- the buffer stays allocated and stays populated. A commit
 * since the load, which can also have used the buffer as scratch, is refused
 * here; the caller owns the rest: nothing else may have written to the
 * database files in between. Whoever knows
 * that (a USB session the host only read from, say) can hand the searches
 * back to RAM instead of leaving them on the disk for the rest of the run. */
void tagcache_reload_ramcache(void)
{
    if (tcramcache.hdr != NULL && tc_stat.ramcache_allocated > 0
        && tcramcache.current && tc_stat.ready)
    {
        tc_stat.ramcache = true;
    }
}


/*
 * db_file_exists is noinline to minimize stack usage
 */
static bool NO_INLINE db_file_exists(const char* filename)
{
    char buf[MAX_PATH];

    snprintf(buf, sizeof(buf), "%s/%s", tc_stat.db_path, filename);

    return file_exists(buf);
}

static void tagcache_thread(void)
{
    struct queue_event ev;
    bool check_done = false;
    cpu_boost(true);
    finish_interrupted_swap();
    load_marker = rebuilt_for_load = db_file_exists(TAGCACHE_FILE_LOAD_REBUILT);

    /* If the previous cache build/update was interrupted, commit
     * the changes first in foreground. */
    if (db_file_exists(TAGCACHE_FILE_TEMP))
    {
        allocate_tempbuf();
        if (commit() && current_tcmh.serial == 0)
            queue_post(&tagcache_queue, Q_IMPORT_CHANGELOG, 0);
        free_tempbuf();
    }
    /* After that commit, which may be the one finishing a rebuild */
    rebuild_settle();

    /* Allocate space for the tagcache if found on disk. */
    if (!tc_stat.ramcache)
        allocate_tagcache();

    cpu_boost(false);
    tc_stat.initialized = true;

    /* The header check, on this thread rather than holding up boot. Also
     * after a boot commit that set ready and then failed: only
     * tagcache_commit_finalize() sets readyvalid, and until it is set no
     * track keeps its resume point or play count. */
    if (!tc_stat.ready || !tc_stat.readyvalid)
        tagcache_commit_finalize();

    /* The first wait returns at once, so the boot scan and the RAM load start
     * now rather than a second later. */
    bool first_wait = true;

    while (1)
    {
        /* Q_START_SCAN falls through into the SYS_TIMEOUT case below, so
         * without this the two cannot be told apart once inside it. */
        bool asked_to_scan = false;

        run_command_queue(false);

        queue_wait_w_tmo(&tagcache_queue, &ev, first_wait ? 0 : HZ);
        first_wait = false;
        debug_log_take_fat_reports();

        if (rebuild_owed && boot_finished && !usb_db_replaced)
        {
            debug_log(DEBUG_LOG_TAGCACHE,
                      "load: tag file and master disagree, rebuilding");
            rebuild_owed = false;
            rebuilt_for_load = true;
            queue_post(&tagcache_queue, Q_REBUILD, 1);
        }

        /* A database a host replaced is not this run's: a scan of it with
         * ready clear would build it again. Only USB is answered until the
         * UI restarts. */
        if (usb_db_replaced && ev.id != SYS_USB_CONNECTED)
            continue;

        switch (ev.id)
        {
            case Q_RELOAD_RAMCACHE:
                /* Q_UPDATE and Q_REBUILD reload for themselves, and leave
                 * nothing to do here. */
                if (!tc_stat.ramcache)
                    load_ramcache();
                break;

            case Q_IMPORT_CHANGELOG:
                /* A lookup per line: the path index makes it a binary
                 * search, the disk a walk of the filename file. */
                if (!tc_stat.ramcache)
                    load_ramcache();
                import_runtime_data(false);
                break;

            case Q_REBUILD:
                /* The master is the only copy of the figures; a save that
                 * could not write keeps it. Splashed from this thread, as
                 * playlist.c reports its control-file errors. */
                if (save_runtime_data(false) == 0)
                {
                    splashf(HZ*2, "%s %s", str(LANG_TAGCACHE_FORCE_UPDATE),
                            str(LANG_FAILED));
                    break;
                }
                /* ev.data is set for the rebuild a failed load asks for; the
                 * owner's allows that one again */
                if (ev.data)
                {
                    int fd = open_db_fd(TAGCACHE_FILE_LOAD_REBUILT,
                                        O_WRONLY | O_CREAT | O_TRUNC);
                    if (fd >= 0)
                        close(fd);
                    load_marker = true;
                }
                else
                {
                    if (load_marker)
                        remove_db_file(TAGCACHE_FILE_LOAD_REBUILT);
                    load_marker = rebuilt_for_load = false;
                }
                remove_files();
                /* What the save could not flush names entries that no
                 * longer exist. */
                mutex_lock(&command_queue_mutex);
                command_queue_ridx = command_queue_widx;
                tc_stat.queue_length = 0;
                mutex_unlock(&command_queue_mutex);
                remove_db_file(TAGCACHE_FILE_TEMP);
                tagcache_build();
                /* A rebuild cut short has the old database back on the disk,
                 * and the headers read this run may be the new empty one's */
                tagcache_commit_finalize();
                /* Load it back, as Q_UPDATE below does: commit() unloads the
                 * RAM copy before it starts, and unreloaded the database
                 * stays on the disk until the next USB session or reboot --
                 * every search a seek, no album tables, the browser slow,
                 * and get_progress() with no entry count to divide by. No
                 * check_deleted_files() with it: a rebuild regenerates the
                 * whole database from the disk, so nothing is stale. */
                load_ramcache();
                break;

            case Q_UPDATE:
                /* Deletions first: a moved file keeps its play counts only
                 * if its old entry is already deleted when the commit adds
                 * it again. The walk does that itself where it can. */
                if (!walk_checks_deletions())
                    check_deleted_files();
                tagcache_build();
                load_ramcache();
                break ;

            case Q_START_SCAN:
                check_done = false;
                asked_to_scan = true;
                /* fallthrough */
            case SYS_TIMEOUT:
                if (check_done)
                    break ;

                /* Deferred, not abandoned, while a host has hold of us. This
                 * arm reads the whole database into RAM and can rescan the
                 * disk, which on a player booted with the cable in lands
                 * squarely on top of enumeration. check_done stays clear, so
                 * the next tick a second later picks it up.
                 *
                 * Deferring rather than aborting matters: load_ramcache()
                 * treats a stopped load as failure and frees the buffer, so
                 * the next one allocates and reads it all again, which is why
                 * load_tagcache() uses check_event_queue_no_usb() once it is
                 * under way. Not starting costs nothing; stopping costs the
                 * whole load. */
                if (usb_host_wants_storage())
                    break ;

                /* Two different questions, so two different settings.
                 * Something asked for a scan (a USB session wrote to us, or a
                 * commit added entries) -> Auto Update decides. Nobody asked
                 * and this is the once-per-boot check -> Scan on Startup
                 * decides. The library on this player only changes over USB,
                 * and that path has its own rescan, so the boot check is
                 * usually looking for changes that cannot have happened. */
                const bool do_update = asked_to_scan
                        ? global_settings.tagcache_scan_on_eject
                        : global_settings.tagcache_scan_on_startup;

                /* A fresh player has no database yet. Rather than make the
                 * user open the database browser and confirm a prompt to
                 * create one, build it here in the background automatically
                 * -- there's no situation where you wouldn't want one. */
                debug_log(DEBUG_LOG_TAGCACHE,
                          "scan: asked=%d update=%d ready=%d ram=%d",
                          asked_to_scan, do_update, tc_stat.ready,
                          tc_stat.ramcache);

                /* Not before boot has loaded the skins. A commit takes all
                 * but TAGCACHE_MIN_AUDIO_RESERVE as one locked block, and a
                 * small library reaches it within seconds -- the theme's
                 * fonts then fail to load on a fresh player's first boot.
                 * check_done stays clear, so the next tick tries again. */
                if ((!tc_stat.ready || do_update) && !boot_finished)
                    break ;

                if (!tc_stat.ready)
                {
                    tagcache_build();
                    load_ramcache();
                    check_deleted_files();
                    check_done = true;
                    break ;
                }

                if (!tc_stat.ramcache)
                    load_ramcache();

                if (do_update)
                {
                    /* Before the build, as in Q_UPDATE: the walk deletes what
                     * it does not find, where it can, and the storage check
                     * is only the fallback. */
                    if (!walk_checks_deletions())
                        check_deleted_files();
                    tagcache_build();
                }

                logf("tagcache check done");

                check_done = true;
                break ;

            case Q_STOP_SCAN:
                break ;

            case SYS_POWEROFF:
            case SYS_REBOOT:
                break ;

            case SYS_USB_CONNECTED:
                logf("USB: TagCache");
                /* Every round, a mid-connect reconfigure's included: the
                 * disconnect before it compared first, so no host write is
                 * stamped over. A flush after the stamp moves it past
                 * itself. */
                run_command_queue(true);
                usb_stamp = db_dir_stamp();
                usb_stamp_taken = true;
                usb_acknowledge(SYS_USB_CONNECTED_ACK, ev.data);
                usb_wait_for_disconnect(&tagcache_queue);
                /* Here, before this thread can write again, and not only in
                 * the UI: its end-of-session test can run before the cable
                 * is seen to be out. */
                usb_stamp_changed();
                usb_stamp_taken = false;
                break ;
        }
    }
}

/* An open search is not waited for: it only reads, so its files lose nothing
 * by being left open, and the caller can be the thread holding it. */
static bool shutdown_writes_done(void)
{
    return !read_lock && !importing;
}

bool tagcache_prepare_shutdown(void)
{
    if (tagcache_get_commit_step() > 0)
        return false;

    tagcache_stop_scan();
    while (!shutdown_writes_done())
        sleep(1);

    return true;
}

bool tagcache_shutdown_ready(void)
{
    return shutdown_writes_done() && !tagcache_is_busy();
}

void tagcache_shutdown(void)
{
    /* Flush the command queue. */
    run_command_queue(true);

}

static int get_progress(void)
{
    int total_count = -1;

    struct dircache_info dcinfo;
    dircache_get_info(&dcinfo);
    if (dcinfo.status != DIRCACHE_IDLE &&
        ((!tc_stat.ramcache) || current_tcmh.tch.entry_count == 0))
    {
        total_count = dcinfo.entry_count;
    }
    else
    {
        if (tcramcache.hdr && tc_stat.ramcache)
            total_count = current_tcmh.tch.entry_count;
    }

    if (total_count < 0)
        return -1;
    else if (total_count == 0)
        return 0;
    else if (processed_dir_count > total_count)
        return 100;
    else
        return processed_dir_count * 100 / total_count;
}

void tagcache_get_marks(struct tagcache_marks *m)
{
    int i, n = 0;

    m->commitid = current_tcmh.commitid;
    m->serial = current_tcmh.serial;
    m->generation = db_generation;
    m->deleted_ct = -1;

    /* Deletions are only ever marked in the index -- delete_entry() sets the
     * flag and leaves entry_count alone -- so counting the flags is the only
     * way to notice one at all. */
    /* The handle, not just the header: a failed load frees the buffer and
     * clears both, and pinning a handle of 0 below is not something to find
     * out about later. check_deleted_files() guards the same way. */
    if (!tc_stat.ready || !tc_stat.ramcache || tcramcache.handle <= 0)
        return;

    /* Pinned and run straight through, as build_lookup_list() does: the
     * indices are movable, so yielding mid-walk would invalidate the pointer.
     * One flag read per entry is cheap enough not to want the yield. A race
     * with delete_entry() only undercounts, and the caller looks again. */
    tcrc_buffer_lock();

    for (i = 0; i < current_tcmh.tch.entry_count; i++)
    {
        if (tcramcache.hdr->indices[i].flag & FLAG_DELETED)
            n++;
    }

    tcrc_buffer_unlock();
    m->deleted_ct = n;
}

struct tagcache_stat* tagcache_get_stat(void)
{
    tc_stat.total_entries = current_tcmh.tch.entry_count;
    tc_stat.progress = get_progress();
    tc_stat.processed_entries = processed_dir_count;

    return &tc_stat;
}

bool tagcache_is_busy(void)
{
    /* A disk scan (scanning) or a database commit (commit_step) is running.
     * Drives the status-bar %ld indicator so background work needs no splash. */
    return tc_stat.scanning || tc_stat.commit_step > 0;
}

bool tagcache_search_ready(void)
{
    /* read_lock, not tagcache_is_busy(): the two do not agree. A commit holds
     * read_lock from well before commit_step is set to well after it is
     * cleared, and that whole span is what tagcache_search() waits out. */
    return !read_lock;
}

void tagcache_start_scan(void)
{
    queue_post(&tagcache_queue, Q_START_SCAN, 0);
}

bool tagcache_update(void)
{
    queue_post(&tagcache_queue, Q_UPDATE, 0);
    return false;
}

bool tagcache_rebuild(void)
{
    queue_post(&tagcache_queue, Q_REBUILD, 0);
    return false;
}

void tagcache_stop_scan(void)
{
    queue_post(&tagcache_queue, Q_STOP_SCAN, 0);
}



#ifdef DBTOOL
/* What tagcache_init() sets up, without the thread */
static void tool_init(void)
{
    memset(&tc_stat, 0, sizeof(struct tagcache_stat));
    memset(&current_tcmh, 0, sizeof(struct master_header));
    filenametag_fd = -1;
    write_lock = read_lock = 0;
    strmemccpy(tc_stat.db_path, LIB_DB_DIR, sizeof(tc_stat.db_path));
    mutex_init(&command_queue_mutex);
}

/* The desktop art tool's view of the database: read as it stands, and held
 * in RAM as the player holds it, which the deleted count and the art pass's
 * marks need. Nothing is written. */
bool tagcache_tool_open(void)
{
    tool_init();
    tagcache_commit_finalize();
    tc_stat.initialized = true;
    if (!tc_stat.ready)
        return false;
    load_ramcache();
    return tc_stat.ramcache;
}

/* The desktop tool's run, in place of the thread: Q_UPDATE's work, or with
 * 'rebuild' Q_REBUILD's, done once against the mounted player. */
bool tagcache_tool_run(bool rebuild)
{
    struct master_header hdr;
    int fd;

    tool_init();
    /* A master of a kind this build does not know, a later version's say, is
     * not this tool's to finish, update or rebuild over. */
    fd = open_master_fd(&hdr, false);
    if (fd == -2)
        return false;
    if (fd >= 0)
        close(fd);
    finish_interrupted_swap();
    if (db_file_exists(TAGCACHE_FILE_TEMP))
        commit();
    rebuild_settle();
    tagcache_commit_finalize();
    tc_stat.initialized = true;

    if (rebuild)
    {
        /* The master is the only copy of the figures. One that cannot be
         * read has none to save; a save that could not write keeps it. */
        if (save_runtime_data(false) == 0)
            return false;
        remove_files();
        remove_db_file(TAGCACHE_FILE_TEMP);
    }
    else if (tc_stat.ready)
    {
        /* Without the RAM copy's path index each file new to the database
         * costs a read of the whole filename file */
        load_ramcache();
        if (!walk_checks_deletions())
            check_deleted_files();
    }

    tagcache_build();
    tagcache_commit_finalize();
    /* A rebuild that put the old database back has failed */
    if (rebuild && rebuild_restored)
        return false;

    /* A database built new takes back the saved figures, as the thread does
     * on the Q_IMPORT_CHANGELOG do_tagcache_build() posts */
    if (tc_stat.ready && current_tcmh.serial == 0)
        import_runtime_data(false);
    return tc_stat.ready;
}

/* database_pb --export: Export Modifications, run against the mounted
 * player. Nothing else is written. */
bool tagcache_tool_export(void)
{
    tool_init();
    return save_runtime_data(true) > 0;
}
#endif /* DBTOOL */

void tagcache_init(void)
{
    /* Per boot, for the same reason art_cache_init() does it. */
    if (debug_log_enabled(DEBUG_LOG_TAGCACHE))
        debug_log_header(DEBUG_LOG_TAGCACHE, "started");

    memset(&tc_stat, 0, sizeof(struct tagcache_stat));
    memset(&current_tcmh, 0, sizeof(struct master_header));
    filenametag_fd = -1;
    write_lock = read_lock = 0;

    strmemccpy(tc_stat.db_path, LIB_DB_DIR, sizeof(tc_stat.db_path));
    mutex_init(&command_queue_mutex);
    sound_index_genre_of = genre_by_key;
    queue_init(&tagcache_queue, true);
    create_thread(tagcache_thread, tagcache_stack,
                  sizeof(tagcache_stack), 0, tagcache_thread_name
                  IF_PRIO(, PRIORITY_BACKGROUND)
                  IF_COP(, CPU));
}


bool tagcache_is_initialized(void)
{
    return tc_stat.initialized;
}

void tagcache_boot_finished(void)
{
    boot_finished = true;
}
bool tagcache_is_fully_initialized(void)
{
    return tc_stat.readyvalid;
}
bool tagcache_is_usable(void)
{
    return tc_stat.initialized && tc_stat.ready;
}
bool tagcache_is_in_ram(void)
{
    return tc_stat.ramcache;
}

bool tagcache_is_loading(void)
{
    return tc_stat.loading;
}
int tagcache_get_commit_step(void)
{
    return tc_stat.commit_step;
}
int tagcache_get_max_commit_step(void)
{
    return (int)(SORTED_TAGS_COUNT)+1;
}
