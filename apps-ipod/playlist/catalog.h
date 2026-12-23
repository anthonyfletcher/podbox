/***************************************************************************
 * Original code from RockBox
 * was: apps/playlist_catalog.h
 * Copyright (C) 2006 Sebastian Henriksen, Hardeep Sidhu
 * GNU General Public License (version 2+)
 *
 * Interface to catalog.c.
 ****************************************************************************/
#ifndef _PLAYLIST_CATALOG_H_
#define _PLAYLIST_CATALOG_H_

/* Gets the configured playlist catalog dir */
void catalog_get_directory(char* dirbuf, size_t dirbuf_sz);

/* Set the playlist catalog dir */
void catalog_set_directory(const char* directory);

/* View list of playlists in catalog: GO_TO_WPS when something was played, a
 * screen a row asked for (the radio's Go to Album, a shortcut), else
 * GO_TO_ROOT */
int catalog_view_playlists(void);

bool catalog_pick_new_playlist_name(const char *title, char *pl_name,
                                    size_t buf_size,
                                    const char* curr_pl_name);

/* Adds 'sel' (a track, a playlist or a folder) to 'playlist', leaving out
 * the tracks already in it. A single track already there is added again if
 * the user says so; several left out are counted on a splash. Quietly does
 * neither, for a caller adding one item of many. */
int catalog_insert_into(const char* playlist, bool new_playlist,
                        const char* sel, int sel_attr);
int catalog_insert_quietly(const char* playlist, bool new_playlist,
                           const char* sel, int sel_attr);

/* For a caller writing a saved playlist itself, or adding several items
 * quietly: count from zero, begin with each open file, ask of each track
 * whether it is new to the playlist, end before closing it, and report how
 * many were left out once all are written. */
void catalog_seen_count_from_zero(void);
void catalog_seen_begin(int fd, const char *playlist, bool new_playlist);
bool catalog_seen_new(const char *path);
void catalog_seen_end(int fd);
/* After a write that failed: the tracks counted as written are not */
void catalog_seen_failed(void);
void catalog_seen_report(void);

/*
 * Add something to a playlist (new or select from list of playlists in
 * catalog).
 *  sel          : the path of the music file, playlist or directory to add
 *  sel_attr     : the attributes that tell what type of file we're adding
 *  new_playlist : whether we want to create a new playlist or add to an
 *                 existing one.
 *  m3u8name     : NULL, or filename to show in keyboard picker (include the extension!)
 *  add_to_pl_cb : can be NULL, or a function responsible for handling the
 *                 insert operations itself, in case the caller wants full
 *                 control over how and what files are actually added.
 *  ret          : true if the file was successfully added
 */
bool catalog_add_to_a_playlist(const char* sel, int sel_attr,
                               bool new_playlist, char* m3u8name,
                               void (*add_to_pl_cb));

#endif
