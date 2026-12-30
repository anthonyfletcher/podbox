/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A source: the one shape the API takes wherever it is given tracks to
 * play, queue or save. {"type":...} with an id, ids or a playlist.
 ****************************************************************************/
#ifndef NET_API_SOURCE_H
#define NET_API_SOURCE_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "fs_defines.h"

#define API_SOURCE_KEYS_MAX     256

enum api_source_type {
    SOURCE_ALBUM, SOURCE_ARTIST, SOURCE_GENRE, SOURCE_YEAR, SOURCE_DECADE,
    SOURCE_TRACK, SOURCE_TRACKS, SOURCE_PLAYLIST, SOURCE_LIBRARY,
    SOURCE_QUEUE, SOURCE_MOOD, SOURCE_JOURNEY, SOURCE_STATION,
    SOURCE_ON_REPEAT, SOURCE_MIX, SOURCE_WIND_DOWN, SOURCE_DECADE_MIX,
    SOURCE_GENRE_MIX,
};

struct api_source {
    enum api_source_type type;
    unsigned int id;            /* album, artist, genre; the year or
                                   decade; a mood, or a journey's first;
                                   a station's preset; a wind-down's
                                   minutes; a decade or genre playlist's
                                   list slot */
    int to;                     /* a journey's last mood */
    int n_keys;                 /* track and tracks; a mix's or wind-down's
                                   seed, none for the playing track */
    uint64_t keys[API_SOURCE_KEYS_MAX];
    char path[MAX_PATH];        /* playlist */
};

/* From the request body's "source" object; false, with a reason in
 * `detail`, when it names nothing playable. On the stack's thread. */
bool api_source_parse(const char *body, struct api_source *s,
                      const char **detail);

/* Whether its tracks can be listed, to add or save: a station's, a mix's and
 * a wind-down's cannot, as each is built as it starts */
bool api_source_listable(const struct api_source *s);

/* On the worker: the file of a mix's or wind-down's seed, the playing
 * track's when it names none, into `out`; false when there is none */
bool api_source_seed_path(const struct api_source *s, char *out, int size);

/* The moods by the words the API names them with: the mood, or -1 */
int api_mood_find(const char *slug);
const char *api_mood_slug(int mood);

/* On the worker: calls `fn` with each of the source's files in order and
 * the track's path key (0 for a file the library does not hold), until it
 * returns false. False when the database could not be searched. */
bool api_source_each(const struct api_source *s,
                     bool (*fn)(const char *path, uint64_t key, void *data),
                     void *data);

#endif
