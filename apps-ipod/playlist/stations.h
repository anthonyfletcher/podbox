/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to stations.c: the generated playlists played as radio stations.
 ****************************************************************************/

#ifndef _STATIONS_H
#define _STATIONS_H

#include <stdbool.h>
#include <stddef.h>

/* The band, in tenths of a MHz */
#define STATION_FREQ_LO  875
#define STATION_FREQ_HI  1080

/* The most presets the band holds, and how many a generated line-up has */
#define STATIONS_MAX     20
#define STATIONS_LINEUP  12

enum station_kind
{
    STATION_ALL = 0,     /* All Music */
    STATION_CLOCK,       /* Around the Clock: a mood that follows the hour */
    STATION_MOOD,
    STATION_DECADE,
    STATION_GENRE,
    STATION_PLAYLIST,    /* one of the listener's own, from the catalogue */
};

/* The presets, loaded from their file or worked out from the library the
 * first time, and again after the library changes unless they have been
 * edited. Seconds of reading the first time with the engine on; call where a
 * wait can be shown. Returns how many. */
int stations_load(void);

/* Whether a Radio row should be offered: the database is in RAM */
bool stations_offered(void);

int  stations_count(void);
int  stations_freq(int n);
void stations_name(int n, char *buf, size_t size);

/* The preset nearest 'freq', and how far off it is in tenths */
int  stations_nearest(int freq, int *off);

/* Play preset n, joining it where it would be now. False, with nothing
 * changed, when it has nothing to play. */
bool stations_tune(int n);

/* Have every preset ready to tune to at once, nearest 'freq' first: a batch
 * drawn on the background thread for each with nothing live to join */
void stations_prepare(int freq);

/* Where the needle is, so the stations still to prepare are taken nearest
 * it first */
void stations_needle(int freq);

/* The preset playing, or -1 once anything else has replaced or edited its
 * playlist */
int  stations_playing(void);

/* Remember where the station playing is, for when it is tuned to again */
void stations_save(void);

/* Whether a path is a station's jingle, which is not counted as a play:
 * under the jingles folder while a station plays */
bool stations_is_jingle(const char *path);

/* Editing the band. Once edited, a library change no longer redraws it. */
void stations_remove(int n);
void stations_reset(void);

/* The stations that could be added: everything with music enough that is
 * not on the band, and the playlists in the catalogue. 'n' counts from 0 to
 * stations_addable()-1. */
int  stations_addable(void);
void stations_addable_name(int n, char *buf, size_t size);
bool stations_add(int n);

/* A decade, genre or mood by what it plays: STATION_DECADE's decade,
 * STATION_GENRE's decade_genre_id(), STATION_MOOD's mood. The preset
 * playing it, or -1; and its 'n' among those that could be added, -1 when
 * it is not one, or -2 when the band is full. */
int  stations_find(int kind, uint32_t id);
int  stations_addable_find(int kind, uint32_t id);

/* A playlist of the catalogue's by its file name: the id its station keeps,
 * and the preset playing it, or -1. The second reads only the stations file,
 * never the library, so a menu can ask it as it draws. */
uint32_t stations_playlist_id(const char *file);
int  stations_find_playlist(const char *file);

#endif /* _STATIONS_H */
