/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The database as the API names and writes it: ids to table rows, an
 * album's tracks in order, and the album, artist and track objects. RAM
 * only; callable from the stack's thread and the worker, each with its own
 * track buffer.
 ****************************************************************************/
#ifndef NET_API_DB_H
#define NET_API_DB_H

#include <stdbool.h>
#include <stdint.h>
#include "database/tagcache.h"

#define API_NAME_MAX            256
#define API_ALBUM_TRACKS_MAX    512

/* The row of the album or artist with that id, or -1 */
int api_album_row(unsigned int id, struct tagcache_album *al);
int api_artist_row(unsigned int id, struct tagcache_artist *ar);

struct api_track_row {
    int idx;
    long order;
};

/* Album row n's tracks into rows[], in disc and track order; their count */
int api_album_tracks(int n, const struct tagcache_album *al,
                     struct api_track_row *rows, int max);

/* The name a string tag's seek names, "" for <Untagged> */
const char *api_seek_name(char *buf, int tag, long seek);
/* A genre's id, which is its name's hash */
unsigned int api_genre_id(const char *name);

/* The objects, left open for the caller's own fields and the closing } */
void api_json_album(const struct tagcache_album *al);
/* The same as another shelf's object: a book's or a podcast's */
void api_json_album_as(const struct tagcache_album *al, const char *type,
                       const char *coll);
void api_json_artist(const struct tagcache_artist *ar, int albums);
/* Database entry idx; `full` adds every tag and the play figures */
void api_json_track(int idx, bool full);
/* A track by its file, closed: the library's object when it holds the
 * file, otherwise its name and path */
void api_json_file(const char *path);

/* A track id as written: 16 hex digits */
void api_track_id(char *out, uint64_t key);

#endif
