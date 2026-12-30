/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to decade_genre.c: playlists of one decade or one genre.
 ****************************************************************************/

#ifndef _DECADE_GENRE_H
#define _DECADE_GENRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "database/sound_mix.h"

#define DECADE_GENRE_DECADES 0
#define DECADE_GENRE_GENRES  1
/* Every track of music, for All Music: a kind with nothing to choose */
#define DECADE_GENRE_ALL     2

/* Whether the library has a decade, or a genre, with enough music by enough
 * artists to make a playlist of. Works it out from the database in RAM the
 * first time, and again after the database changes; false while the database
 * is not in RAM. */
bool decade_genre_offered(int kind);

/* The list of decades or genres, and playing the one chosen. Returns the
 * GO_TO_* the playlist catalogue should take. */
int decade_genre_pick(int kind);

/* What a station needs. 'which' is a decade's number, counted from the
 * 1900s, or a genre's slot, which lasts only until the database changes; the
 * id is what a station keeps instead: the decade's number again, or the
 * genre's text folded and hashed. */
uint32_t decade_genre_id(int kind, int which);
/* The 'which' of an id, or -1 for a genre the library no longer holds */
int decade_genre_which(int kind, uint32_t id);
bool decade_genre_name(int kind, int which, char *buf, size_t size);
int decade_genre_first_year(int which);

/* The decades or genres that can fill a playlist, as the lists show them,
 * and the tracks it took to qualify */
int decade_genre_offer_count(int kind);
int decade_genre_offer_at(int kind, int n);
int decade_genre_least(void);

/* Whether the track at idx_id is music these playlists may hold, and if so
 * its decade and genre slot, each -1 where it has none */
bool decade_genre_track(int idx_id, int *decade, int *genre);

/* Choose up to 'want' tracks of one decade, one genre or all the music for a
 * station, into 'out', refusing what it refuses. Returns how many. Callable
 * from any thread. */
int decade_genre_station(int kind, int which, int want,
                         struct sound_mix_out *out);

/* What the list slot 'which' of 'kind' plays when chosen in its list, into
 * keys[SOUND_MIX_MAX] in running order, its artists into who[SOUND_MIX_MAX]:
 * how many. Callable from any thread. */
int decade_genre_keys(int kind, int which, uint64_t *keys, uint32_t *who);
/* The same from the tracks whose keys are in set[], sorted ascending: a
 * playlist's, every one of them, whatever its length or genre */
int decade_genre_station_set(const uint64_t *set, int set_count, int want,
                             struct sound_mix_out *out);

#endif /* _DECADE_GENRE_H */
