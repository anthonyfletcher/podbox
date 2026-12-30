/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to art_cache.c.
 ****************************************************************************/

#ifndef _ART_CACHE_H_
#define _ART_CACHE_H_

#include <stdbool.h>
#include <stdint.h>
#include "system/bg_task.h"
#include "draw/img_filter.h"  /* struct img_filter, the caller-supplied chain */
#include "art_sizes.h"       /* enum art_layout, named by the file header */
#include "draw/palette_extract.h" /* struct found_palette */

struct bitmap;

/* On-disk thumbnail file format: this header, followed by width*height native
 * (fb_data) pixels in the order the header's 'layout' names. Exposed so
 * consumers (e.g. Cover Flow) can read a cached thumbnail directly. */
#define ART_CACHE_MAGIC          0x5441u  /* 'AT' */
/* Bump whenever the cached pixels' meaning changes (format, geometry, fit rule).
 * aa_check_format_version() purges the thumbnails when this moves, so a stale
 * cache regenerates instead of being skipped by the generator (bare file_exists)
 * while the reader rejects it as the wrong version.
 *   1 -> 2: AA_FIT_COVER implemented; "coverflow" thumbs are now centre-cropped
 *           squares rather than letterboxed CONTAIN fits.
 *   2 -> 3: added the 300px "wps" size.
 *   3 -> 4: coverflow 128 -> 140; single podboxnoart placeholder.
 *   4 -> 5: list 48 -> 46.
 *   5 -> 6: list 46 -> 44 (fits 4 rows of 46px).
 *   6 -> 7: coverflow back to 128 (140 tore the angled slides).
 *   7 -> 8: header gained 'layout'; coverflow thumbs are stored column-major so
 *           the carousel can read one straight into a slide.
 * A screen whose carousel is not 128px wide caches other pixels under the
 * same names, so its coverflow size goes in the top byte: a library moved
 * between players of different screens regenerates rather than loading
 * thumbnails the carousel refuses. Such a screen's list size differs too,
 * and its low byte is 9 from when it did not.
 *   8 -> 9 (other screens only): list follows the screen. */
#define ART_CACHE_VERSION_FOR(dim) ((dim) == 128 ? 8 : (9 | (dim) << 8))
#ifdef DBTOOL
#define ART_CACHE_FORMAT_VERSION \
    ART_CACHE_VERSION_FOR(art_cache_size_dim(art_cache_size_index("coverflow")))
#else
#define ART_CACHE_FORMAT_VERSION ART_CACHE_VERSION_FOR(ART_CACHE_COVERFLOW_DIM)
#endif

struct art_cache_header
{
    uint16_t magic;
    uint16_t version;
    uint16_t width;
    uint16_t height;
    uint16_t layout;   /* enum art_layout, as stored */
    uint16_t pad;      /* keeps the pixel data 4-byte aligned */
};

/* Background, database-driven album-art thumbnail cache.
 *
 * A dedicated low-priority thread walks the tagcache once the database is
 * ready and idle, resolves each album folder's cover art, and renders it to
 * a set of square thumbnails (see metadata/art_sizes.h) under
 * library/cache/art/<sizename>/<hash>.aat. Thumbnails are keyed by a hash
 * of the album's folder path, and a person's by art_name_hash() of their name
 * (art_name.h), so keys stay valid across database rebuilds.
 * Each folder also has a stamp of the image its thumbnails came from -- its
 * path, size and modification time -- so a pass regenerates a folder whose
 * image was replaced and deletes the thumbnails of one whose image is gone. */

/* Start the background cache thread. Call once at startup, after tagcache. */
void art_cache_init(void);

#ifdef DBTOOL
/* tools/artcache_pb: one caching pass with no thread, recording the
 * database's marks when it completes; 'rebuild' purges first. */
enum bg_result art_cache_tool_run(bool rebuild);
/* Sizes the thumbnails for the screen of the player in hand; before any pass */
void art_cache_tool_screen(int width, int height);
/* After a pass that failed: whether a thumbnail or its record could not be
 * written, rather than the database not read to the end */
bool art_cache_tool_write_failed(void);
#endif

/* Load a cached .aat thumbnail from an open fd, area-average downscaled to
 * bm->width x bm->height (bm->data must hold that many fb_data). Returns the
 * pixel byte count, or <= 0 on failure, which includes a non-square
 * thumbnail. Used by the buffering path so the WPS renders the 300px cache
 * instead of re-decoding source art.
 *
 * `filter` is the chain to run on the way out, or NULL for none. It is the
 * caller's rather than this function's, because each consumer treats cached art
 * differently and the buffering path must pass NULL: the bitmap it loads is what
 * the dynamic-colour extractor derives its palette from, and that palette has to
 * describe the album rather than anyone's treatment of it. */
int art_cache_load_aat(int fd, struct bitmap *bm, int max_size,
                       const struct img_filter *filter);

/* Up to ART_CACHE_MULTI_MAX sizes of one thumbnail from a single read of it:
 * each bms[k] as art_cache_load_aat() would make it, unfiltered, its data
 * already holding width x height fb_data. True when all n were made. */
#define ART_CACHE_MULTI_MAX 4
bool art_cache_load_aat_multi(int fd, struct bitmap *const *bms, int n);


/* True while a generation pass is running. Drives the status-bar %lc token. */
bool art_cache_is_busy(void);

/* What the current -- or, once it has finished, the last -- pass covered.
 * "art" counts the folders that ended up with a thumbnail; the difference is
 * the folders that simply have no cover image to find. */
struct art_cache_counts
{
    int albums;
    int album_art;
    int artists;
    int artist_art;
};
void art_cache_get_counts(struct art_cache_counts *out);

/* The folder a running pass is on, or "" when idle. */
const char *art_cache_activity(void);

/* A number that changes whenever any thumbnail is written or deleted, for a
 * reader holding something made from one to tell whether it is still good. */
unsigned int art_cache_generation(void);

/* Check a File's Art: has the art cache's thread make the art of the file at
 * 'path' again -- its album's cover, its book's, and its artist's or
 * author's picture -- as a pass would, writing each step into 'report' as
 * lines. It runs after any pass under way. False, starting nothing, while an
 * earlier check is still to finish; 'report' must last until this one does. */
bool art_cache_check(const char *path, char *report, size_t size);

/* Whether the check has finished, with the tracks its walk has read of
 * 'total' so far */
bool art_cache_check_finished(int *walked, int *total);

/* The caching pass, for the standard triggers.
 *
 * bg_task_rebuild() purges every cached thumbnail and regenerates from
 * scratch. bg_task_update() runs a pass without purging, so artwork added
 * since the last one is picked up -- needed because the thread otherwise idles
 * until the database's track count changes, and adding a folder.jpg does not
 * change it. That pass is cheap, since a folder whose image is unchanged is
 * skipped on its directory entry without reading the image. */
extern struct bg_task art_cache_task;

/* Where album art is taken from: global_settings.art_cache_album_source.
 * Artist art comes from image files whatever this says. */
enum art_album_source
{
    ART_SOURCE_FILES,           /* image files only */
    ART_SOURCE_FILES_FIRST,     /* image files, then a track's embedded art */
    ART_SOURCE_EMBEDDED_FIRST,
    ART_SOURCE_EMBEDDED,        /* embedded art only */
};

/* Banner art in /Notes may have been added, changed or removed: the art
 * cache sweeps it when it next can (art_banner.h) */
void art_cache_banners_changed(void);

/* The setting's callback: a change re-resolves every folder. */
void art_cache_album_source_callback(int source);

/* Split Album Artists' callback: a change re-files the people's pictures
 * and the missing list. */
void art_cache_split_artists_callback(bool on);

/* From settings_apply(): the same for a change a loaded .cfg made, which
 * runs no setting's callback. */
void art_cache_settings_applied(void);

/* Resolve the cache-file path for a given album folder and size index.
 * Returns true and fills 'out' if a thumbnail is available, false otherwise.
 * 'dir' is the album's folder path (the directory containing the track), with no
 * trailing slash -- the same key generation uses.
 *
 * When the folder has no real art, the shared placeholder thumbnail is returned
 * instead (if generated), so callers get a valid thumbnail without managing a
 * "missing art" case. 'is_fallback' (may be NULL) is set true in that case, so a
 * caller that wants to prefer another source (e.g. embedded ID3 art) still can. */
bool art_cache_lookup(const char *dir, int size_index,
                           char *out, int out_len, bool *is_fallback);

/* The same lookup keyed by the folder's hash rather than its path, or by any
 * other key a thumbnail is cached by: an album's (tagcache_album.art_hash),
 * a person's or a book's.
 *
 * The hash is all the lookup ever uses, so a caller that resolves the same
 * album repeatedly can keep the key and skip the work of producing it. The
 * carousel does exactly that: the album index carries each album's key.
 *
 * art_cache_dir_hash() produces the key, and returns 0 for a NULL path. Callers
 * use 0 as their "folder not resolved" marker; a real path can hash to 0 too,
 * and the cost of that collision is one folder's art not being found. */
unsigned int art_cache_dir_hash(const char *dir);

/* The key of the cover a track at 'path' is shown with: its album's, as the
 * database's album rows have it -- a book's first file's, an album's names',
 * or for an album with no name its first track's folder -- or, for a track
 * the RAM database does not hold, its own folder's. 0 for a path with no
 * folder. */
unsigned int art_cache_track_key(const char *path);

/* The palette of the coverflow thumbnail under 'key', worked out when the
 * thumbnail was made: no disk, any thread. False when there is none here;
 * *known then says whether that means the key has no art, every thumbnail's
 * palette being kept, or only that this one is not kept yet. */
bool art_cache_palette(unsigned int key, struct found_palette *out,
                       bool *known);
bool art_cache_lookup_hash(unsigned int dir_hash, int size_index,
                           char *out, int out_len, bool *is_fallback);

/* Where a folder's thumbnail would be, said without going near the disk.
 *
 * For a caller that is about to open the file anyway: the lookups above answer
 * "is it there?" by opening it and closing it again, so asking them first and
 * then opening makes two of what should be one. Opening the path this hands
 * back is itself the existence test. */
void art_cache_thumb_path(unsigned int dir_hash, int size_index,
                          char *out, int out_len);

/* The folders the last completed pass over every folder found no art for, as
 * a file of one path per line. Written only when such a pass finishes, so an
 * interrupted one, or one over added tracks alone, leaves the previous list
 * rather than a partial one. Read by the health screen
 * (screens/system/art_health.c); absent until a pass has completed. */
const char *art_cache_noart_list(bool artists);

/* Now Playing's Line In picture, kept beside the placeholder at the "wps"
 * size: its path in 'out', and whether it is there, made from the image
 * 'stamp' names. Not a hash, so the orphan sweep spares it; a purge takes
 * it, and the next Line In makes it again from the shipped image with
 * art_cache_line_in_write(), as it does for a new image. */
bool art_cache_line_in(char *out, int out_len, uint16_t stamp);
bool art_cache_line_in_write(const struct bitmap *bm, uint16_t stamp);

/* Number of configured thumbnail sizes, and accessors for each. */
int         art_cache_num_sizes(void);
int         art_cache_size_dim(int size_index);
/* How a size is stored. A reader that copies pixels straight out wants
 * AA_ROWS; the column-major sizes exist for one consumer that reads them
 * that way and are unusable to anyone else. */
enum art_layout art_cache_size_layout(int size_index);
const char *art_cache_size_name(int size_index);
/* Index of the named size in the table, or -1 if not present. */
int         art_cache_size_index(const char *name);

#endif /* _ART_CACHE_H_ */
