/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video index: what each video on the player is, its title, show,
 * season, episode, length and poster, for the Videos shelf and the art
 * cache.
 *
 * As the book index does for books (book_index.c), the documents walk
 * (file_index.c) opens each video once and the answers are kept here; a
 * video whose directory entry has the size and time it had last time is
 * copied across from the old index unopened. An MP4's tags are read
 * (get_mp4_metadata()); a Matroska file's are not yet, so it is placed by
 * its folders and name alone (video_class.c). An .mp4 is a video only if
 * it holds a picture: one of audio alone is kept as VIDEO_KIND_NONE, so it
 * is not opened again. So is a video the player would refuse, judged by the
 * player's own check (video_format_supported()), so the shelf lists only
 * what plays.
 *
 * Parts, in order:
 *   - the record, and reading the file
 *   - the walk's side: begin, each video, end
 ****************************************************************************/

#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "core_alloc.h"
#include "string-extra.h"
#include "metadata.h"
#include "metadata_parsers.h"
#include "database/libfile.h"
#include "database/path_key.h"
#include "system/library_files.h"
#include "video_index.h"
#include "videos.h"
/* The desktop tools only read the index, so only the player probes */
#if defined(HAVE_VIDEO_PLAYER) && !defined(DBTOOL)
#define VIDEO_INDEX_PROBE
#include "viewers/video_viewer/video_format.h"
#endif

#define VIDEO_INDEX_FILE LIB_VIDEO_INDEX_FILE
/* Videos remembered from the old index while the walk runs. Past it, a
 * video is opened again whatever its stamp. */
#define VIDEO_INDEX_MAX  1024

/* ------------------------------------------------------------------ *
 * the record, and reading the file                                   *
 * ------------------------------------------------------------------ */

/* One video; its path, title, show and artist follow it, unterminated */
struct video_rec
{
    uint64_t key;               /* path_key() of the path */
    uint32_t size, mtime;       /* the directory entry it was read from */
    uint32_t length_ms;
    int32_t  cover_at;
    uint32_t cover_size;
    uint16_t season, episode, year;
    uint8_t  kind, cover_type;
    uint16_t path_len, title_len, show_len, artist_len;
};

/* video_index_count()'s answer, -1 until read */
static int video_count = -1;

static bool count_cb(const struct video_entry *e, void *data)
{
    (void)e;
    (*(int *)data)++;
    return true;
}

int video_index_count(void)
{
    static struct video_index_text text;
    int n = 0;

    if (video_count < 0)
    {
        video_index_each(count_cb, &n, &text);
        video_count = n;
    }
    return video_count;
}

bool video_index_has_videos(void)
{
    return video_index_count() > 0;
}

bool video_index_stale(void)
{
    struct libfile_header h;
    int fd;

    if (!file_exists(VIDEO_INDEX_FILE))
        return false;
    fd = libfile_open(VIDEO_INDEX_FILE, LIB_VIDEO_INDEX_MAGIC,
                      LIB_VIDEO_INDEX_VERSION, 1, &h, NULL);
    if (fd < 0)
        return true;
    close(fd);
    return false;
}

static bool ext_is(const char *path, const char *ext)
{
    const char *dot = strrchr(path, '.');

    return dot != NULL && strcasecmp(dot, ext) == 0;
}

static bool is_mp4_family(const char *path)
{
    return ext_is(path, ".m4v") || ext_is(path, ".mov")
           || ext_is(path, ".mp4") || ext_is(path, ".3gp")
           || ext_is(path, ".3g2");
}

bool video_index_may_be_video(const char *path)
{
    return is_mp4_family(path) || ext_is(path, ".mkv") ||
           ext_is(path, ".avi");
}

void video_index_each(video_index_fn fn, void *data,
                      struct video_index_text *text)
{
    struct video_entry e = { .path = text->path, .title = text->title,
                             .show = text->show, .artist = text->artist };
    struct libfile_header h;
    struct video_rec r;
    int fd = libfile_open(VIDEO_INDEX_FILE, LIB_VIDEO_INDEX_MAGIC,
                          LIB_VIDEO_INDEX_VERSION, 1, &h, NULL);

    if (fd < 0)
        return;
    while (read(fd, &r, sizeof(r)) == (ssize_t)sizeof(r))
    {
        if (r.path_len >= sizeof(text->path)
            || r.title_len >= sizeof(text->title)
            || r.show_len >= sizeof(text->show)
            || r.artist_len >= sizeof(text->artist)
            || read(fd, text->path, r.path_len) != r.path_len
            || read(fd, text->title, r.title_len) != r.title_len
            || read(fd, text->show, r.show_len) != r.show_len
            || read(fd, text->artist, r.artist_len) != r.artist_len)
            break;
        if (r.kind == VIDEO_KIND_NONE)
            continue;
        text->path[r.path_len] = '\0';
        text->title[r.title_len] = '\0';
        text->show[r.show_len] = '\0';
        text->artist[r.artist_len] = '\0';
        e.kind = r.kind;
        e.season = r.season;
        e.episode = r.episode;
        e.year = r.year;
        e.length_ms = r.length_ms;
        e.cover_at = r.cover_at;
        e.cover_size = r.cover_size;
        e.cover_type = r.cover_type;
        if (!fn(&e, data))
            break;
    }
    close(fd);
}

/* ------------------------------------------------------------------ *
 * the walk's side                                                    *
 * ------------------------------------------------------------------ */

/* An old entry, found again by its key */
struct video_old
{
    uint64_t key;
    uint32_t size, mtime;
    uint32_t at;                /* where its record starts in the old file */
    uint16_t len;               /* its record's length, strings and all */
    bool copied;
};

/* The walk's working memory: the old entries, a record's copy, the tags
 * and what they make */
struct video_work
{
    struct video_old old[VIDEO_INDEX_MAX];
    uint8_t copy[sizeof(struct video_rec) + MAX_PATH + VIDEO_CLASS_TITLE
                 + VIDEO_CLASS_SHOW + VIDEO_CLASS_ARTIST];
    struct mp3entry id3;
    struct video_class_out class;
#ifdef VIDEO_INDEX_PROBE
    struct mp4v_demux_res demux;
    uint32_t probe_sample, probe_chunk, probe_sync;
#endif
};

static int work_handle;
static struct video_work *work;
static int old_count;
static int old_fd = -1;
static bool old_capped;         /* the old file holds more than old[] */
static struct libfile_writer writer;
static bool writing, changed;

/* The old file's entries, by key and place */
static void load_old(void)
{
    struct libfile_header h;
    struct video_rec r;
    off_t at;

    old_count = 0;
    old_capped = false;
    old_fd = libfile_open(VIDEO_INDEX_FILE, LIB_VIDEO_INDEX_MAGIC,
                          LIB_VIDEO_INDEX_VERSION, 1, &h, NULL);
    if (old_fd < 0)
        return;
    at = lseek(old_fd, 0, SEEK_CUR);
    while (old_count < VIDEO_INDEX_MAX
           && read(old_fd, &r, sizeof(r)) == (ssize_t)sizeof(r))
    {
        size_t len = sizeof(r) + r.path_len + r.title_len + r.show_len
                     + r.artist_len;
        struct video_old *o;

        if (len > sizeof(work->copy))
            break;
        o = &work->old[old_count++];
        o->key = r.key;
        o->size = r.size;
        o->mtime = r.mtime;
        o->at = (uint32_t)at;
        o->len = (uint16_t)len;
        o->copied = false;
        at += len;
        lseek(old_fd, at, SEEK_SET);
    }
    old_capped = old_count == VIDEO_INDEX_MAX
                 && read(old_fd, &r, sizeof(r)) == (ssize_t)sizeof(r);
}

static bool copy_old(struct video_old *o)
{
    o->copied = true;
    return lseek(old_fd, o->at, SEEK_SET) == (off_t)o->at
           && read(old_fd, work->copy, o->len) == o->len
           && libfile_write(&writer, work->copy, o->len, o->len);
}

void video_index_begin(void)
{
    writing = changed = false;
    work_handle = core_alloc(sizeof(struct video_work));
    if (work_handle <= 0)
    {
        work_handle = 0;
        return;
    }
    core_pin(work_handle);
    work = core_get_data(work_handle);
    load_old();
    writing = libfile_begin(&writer, VIDEO_INDEX_FILE, LIB_VIDEO_INDEX_MAGIC,
                            LIB_VIDEO_INDEX_VERSION, 1, NULL);
}

/* The MP4's tags into work->id3; whether it holds a picture */
static bool read_tags(const char *path)
{
    struct mp3entry *id3 = &work->id3;
    int fd;

    wipe_mp3entry(id3);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    /* false for a video with no audio track, the tags read all the same */
    get_mp4_metadata(fd, id3);
    close(fd);
    return id3->has_video;
}

#ifdef VIDEO_INDEX_PROBE
/* Whether the player would play it: the first pass of its own parse, which
 * reads the video track's header and no tables */
static bool plays(const char *path)
{
    struct mp4v_demux_res *d = &work->demux;
    const char *why;

    memset(d, 0, sizeof(*d));
    return mp4v_demux_open(path, d, &work->probe_sample, 1,
                           &work->probe_chunk, 1, NULL, 0,
                           &work->probe_sync, 1, NULL, 0, NULL, 0) == 0
           && video_format_supported(d, &why);
}
#endif

/* The video at `path`, read afresh */
static bool write_new(const char *path, uint64_t key, unsigned long size,
                      unsigned long mtime)
{
    struct mp3entry *id3 = &work->id3;
    struct video_class_out *c = &work->class;
    struct video_class_in in = { .path = path };
    struct video_rec r;
    bool mp4 = is_mp4_family(path);

    memset(&r, 0, sizeof r);
    r.cover_at = -1;
    if (!mp4 || read_tags(path))
    {
        if (mp4)
        {
            in.title = id3->title;
            in.album = id3->album;
            in.artist = id3->artist;
            in.tv_show = id3->tv_show;
            in.stik = id3->stik;
            in.tv_season = id3->tv_season;
            in.tv_episode = id3->tv_episode;
            in.year = id3->year;
            r.length_ms = id3->length;
#ifdef HAVE_ALBUMART
            if (id3->has_embedded_albumart)
            {
                r.cover_at = id3->albumart.pos;
                r.cover_size = id3->albumart.size;
                r.cover_type = id3->albumart.type;
            }
#endif
        }
        video_class(&in, c);
    }
    else
    {
        memset(c, 0, sizeof(*c));     /* audio alone: kept, not read again */
        c->kind = VIDEO_KIND_NONE;
    }
#ifdef VIDEO_INDEX_PROBE
    if (c->kind != VIDEO_KIND_NONE && !plays(path))
        c->kind = VIDEO_KIND_NONE;
#endif

    r.key = key;
    r.size = size;
    r.mtime = mtime;
    r.kind = c->kind;
    r.season = (uint16_t)MIN(MAX(c->season, 0), UINT16_MAX);
    r.episode = (uint16_t)MIN(MAX(c->episode, 0), UINT16_MAX);
    r.year = (uint16_t)MIN(MAX(c->year, 0), UINT16_MAX);
    r.path_len = strlen(path);
    r.title_len = strlen(c->title);
    r.show_len = strlen(c->show);
    r.artist_len = strlen(c->artist);
    return libfile_write(&writer, &r, sizeof(r), sizeof(r))
           && libfile_write(&writer, path, r.path_len, r.path_len)
           && libfile_write(&writer, c->title, r.title_len, r.title_len)
           && libfile_write(&writer, c->show, r.show_len, r.show_len)
           && libfile_write(&writer, c->artist, r.artist_len, r.artist_len);
}

void video_index_found(const char *path, unsigned long size,
                       unsigned long mtime)
{
    uint64_t key;
    int i;

    if (!writing || !video_index_may_be_video(path))
        return;
    key = path_key(path);
    for (i = 0; i < old_count; i++)
    {
        struct video_old *o = &work->old[i];

        if (o->key != key || o->copied)
            continue;
        if (o->size == size && o->mtime == mtime)
        {
            writing = copy_old(o);
            return;
        }
        o->copied = true;           /* changed: replaced below */
        break;
    }
    changed = true;
    writing = write_new(path, key, size, mtime);
}

bool video_index_end(bool completed)
{
    int i;

    if (work_handle <= 0)
        return false;
    /* A stopped walk carries over only the old videos in old[], so past
     * the cap it would lose the rest: the old file stays instead */
    if (!completed && old_capped)
        writing = false;
    for (i = 0; i < old_count && writing; i++)
    {
        if (work->old[i].copied)
            continue;
        if (completed)
            changed = true;         /* gone from the disk */
        else
            writing = copy_old(&work->old[i]);
    }
    if (old_fd >= 0)
        close(old_fd);
    old_fd = -1;
    libfile_finish(&writer, writing);
    video_count = -1;
    core_unpin(work_handle);
    core_free(work_handle);
    work_handle = 0;
    work = NULL;
    return writing && changed;
}
