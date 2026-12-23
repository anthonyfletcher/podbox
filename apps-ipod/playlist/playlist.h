/***************************************************************************
 * Original code from RockBox
 * was: apps/playlist.h
 * Copyright (C) 2002 by wavey@wavey.org
 * GNU General Public License (version 2+)
 *
 * Interface to playlist.c and the playlist_info type every playlist caller
 * passes around.
 ****************************************************************************/

#ifndef __PLAYLIST_H__
#define __PLAYLIST_H__

#include <stdbool.h>
#include "config.h"
#include "file.h"
#include "kernel.h"
#include "metadata.h"
#include "rbpaths.h"
#include "chunk_alloc.h"

#define PLAYLIST_ATTR_QUEUED    0x01
#define PLAYLIST_ATTR_INSERTED  0x02
#define PLAYLIST_ATTR_SKIPPED   0x04
#define PLAYLIST_ATTR_RETRIEVE_ID3_ATTEMPTED   0x08
#define PLAYLIST_ATTR_RETRIEVE_ID3_SUCCEEDED   0x10

#define PLAYLIST_DISPLAY_COUNT  10

/* The name a new playlist is offered, cased as the wheel keyboard types:
 * capitals alone unless Capitalise Words is on, so a letter retyped in it
 * matches the rest. Its users include settings/settings.h. */
#define PLAYLIST_UNTITLED_PREFIX \
    (global_settings.capitalise_words ? "Playlist " : "PLAYLIST ")

#define PLAYLIST_FLAG_MODIFIED (1u << 0) /* playlist was manually modified */
#define PLAYLIST_FLAG_DIRPLAY  (1u << 1) /* enable directory skipping */

enum playlist_command {
    PLAYLIST_COMMAND_PLAYLIST,
    PLAYLIST_COMMAND_ADD,
    PLAYLIST_COMMAND_QUEUE,
    PLAYLIST_COMMAND_DELETE,
    PLAYLIST_COMMAND_SHUFFLE,
    PLAYLIST_COMMAND_UNSHUFFLE,
    PLAYLIST_COMMAND_RESET,
    PLAYLIST_COMMAND_FLAGS,
    PLAYLIST_COMMAND_COMMENT,
    PLAYLIST_COMMAND_ERROR = PLAYLIST_COMMAND_COMMENT + 1 /* Internal */
};

enum {
    PLAYLIST_PREPEND = -1,
    PLAYLIST_INSERT = -2,
    PLAYLIST_INSERT_LAST = -3,
    PLAYLIST_INSERT_FIRST = -4,
    PLAYLIST_INSERT_SHUFFLED = -5,
    PLAYLIST_REPLACE = -6,
    PLAYLIST_INSERT_LAST_SHUFFLED = -7,
    PLAYLIST_INSERT_LAST_ROTATED = -8
};

struct playlist_info
{
    /* stamped on creation; part of the signature %pX uses to notice that the
     * playlist it measured has been replaced */
    unsigned long created_tick;
    /* bumped under the lock once any change to the track order or contents
     * is complete, so a holder of an index can tell it has gone stale */
    unsigned int changes;
    bool utf8;           /* playlist is in .m3u8 format             */
    bool control_created; /* has control file been created?         */
    /* what the last load found in the file that a save would not write
     * back: tracks past max_playlist_size, and '#' lines (#EXTINF) */
    bool load_cut_short;
    bool load_had_comments;
    unsigned int flags;  /* flags for misc. state */
    int  fd;             /* descriptor of the open playlist file    */
    int  control_fd;     /* descriptor of the open control file     */
    int  max_playlist_size; /* Max number of files in playlist. Mirror of
                              global_settings.max_files_in_playlist */
    unsigned long *indices; /* array of indices            */

    int  index;          /* index of current playing track          */
    int  first_index;    /* index of first song in playlist         */
    int  amount;         /* number of tracks in the index           */
    int  last_insert_pos; /* last position we inserted a track      */
    bool started;       /* has playlist been started?               */
    int last_shuffled_start; /* number of tracks when insert last
                                    shuffled command start */
    int  seed;           /* shuffle seed                            */
    struct mutex mutex; /* mutex for control file access    */
    int dcfrefs_handle;
    int  dirlen;         /* Length of the path to the playlist file */
    char filename[MAX_PATH];  /* path name of m3u playlist on disk  */
    /* full path of control file (with extra room for extensions) */
    char control_filename[sizeof(PLAYLIST_CONTROL_FILE) + 8];
};

struct playlist_track_info
{
    char filename[MAX_PATH]; /* path name of mp3 file               */
    int  attr;               /* playlist attributes for track       */
    int  index;              /* index of track in playlist          */
    int  display_index;      /* index of track for display          */
};

struct playlist_insert_context {
    struct playlist_info* playlist;
    int position;
    bool queue;
    bool progress;
    bool initialized;
    int count;
    int32_t count_langid;
    unsigned long created_tick; /* the playlist's, so add() can refuse once
                                   another thread has replaced it */
};

/* Exported functions only for current playlist. */
void playlist_init(void) INIT_ATTR;
void playlist_shutdown(void);
int playlist_create(const char *dir, const char *file);
int playlist_resume(void);
/* Put the current playlist's control file to one side, leaving no current
   playlist, so a throwaway one can be built and played without losing it.
   Playback must be stopped. False if there was nothing to set aside.
   playlist_bring_back() discards the throwaway and restores it, ready for
   playlist_resume(); true if there was one to restore. A power cut between
   the two is undone by playlist_init() at the next boot. */
bool playlist_set_aside(void);
bool playlist_bring_back(void);
int playlist_shuffle(int random_seed, int start_index);
unsigned int playlist_get_filename_crc32(struct playlist_info *playlist,
                                         int index);
void playlist_resume_track(int start_index, unsigned int crc,
                           unsigned long elapsed, unsigned long offset);
void playlist_start(int start_index, unsigned long elapsed,
                    unsigned long offset);
bool playlist_check(int steps);
const char *playlist_peek(int steps, char* buf, size_t buf_size);
int playlist_next(int steps);
bool playlist_next_dir(int direction);
int playlist_get_resume_info(int *resume_index);
int playlist_update_resume_info(const struct mp3entry* id3);
int playlist_get_display_index(void);
/* The repeat mode playback follows: Repeat's setting, but Off while a radio
 * station plays, which keeps its own order and goes on of itself */
int playlist_repeat_mode(void);
int playlist_amount(void);
void playlist_set_last_shuffled_start(void);
void playlist_forget_inserts(void);
struct playlist_info *playlist_get_current(void);
bool playlist_dynamic_only(void);

/* Was the current playlist built from a browse path that came through an
 * artist level (an artist menu, or Artist Portraits)? Set by whoever builds
 * the playlist and read by the artwork loader for the "auto" WPS art source.
 * Cleared by playlist_create(), so a playlist built any other way -- file
 * browser, saved .m3u, dir play -- reads false. Not saved, so a playlist
 * resumed after a reboot reads false too. */
void playlist_set_from_artist(bool from_artist);
bool playlist_is_from_artist(void);

/* Exported functions for all playlists.  Pass NULL for playlist_info
   structure to work with current playlist. */
size_t playlist_get_index_bufsz(size_t max_sz);
struct playlist_info* playlist_load(const char* dir, const char* file,
                                    void* index_buffer, int index_buffer_size,
                                    void* temp_buffer, int temp_buffer_size);
int playlist_set_current(struct playlist_info* playlist);
void playlist_close(struct playlist_info* playlist);
void playlist_sync(struct playlist_info* playlist);
/* Holds back the calling thread's syncs of the current playlist, and the .old
 * copy of its control file, while on: for one created and started where the
 * wheel waits on each write, as the radio's tune does. playlist_sync()
 * afterwards writes what was held back. One thread at a time. */
void playlist_defer_sync(bool defer);
int playlist_insert_track(struct playlist_info* playlist, const char *filename,
                          int position, bool queue, bool sync);
int playlist_insert_context_create(struct playlist_info* playlist,
                                   struct playlist_insert_context *context,
                                   int position, bool queue, bool progress);
int playlist_insert_context_add(struct playlist_insert_context *context,
                                const char *filename);
void playlist_insert_context_yield(struct playlist_insert_context *context);
void playlist_insert_context_release(struct playlist_insert_context *context);
int playlist_insert_directory(struct playlist_info* playlist,
                              const char *dirname, int position, bool queue,
                              bool recurse, struct playlist_insert_context *context);
int playlist_insert_playlist(struct playlist_info* playlist, const char *filename,
                             int position, bool queue);
bool playlist_entries_iterate(const char *filename,
                              struct playlist_insert_context *pl_context,
                              bool (*action_cb)(const char *file_name));
ssize_t playlist_line_path(const char *playlist, char *line, char *dest,
                           int size);
void playlist_skip_entry(struct playlist_info *playlist, int steps);
int playlist_delete(struct playlist_info* playlist, int index);
int playlist_move(struct playlist_info* playlist, int index, int new_index);
int playlist_move_tracks(struct playlist_info* playlist, const int *from,
                         const int *to, int n);
int playlist_delete_tracks(struct playlist_info* playlist, const int *index,
                           int n);

/* The longest playlist playlist_reorder() will take. The caller holds one
 * struct sound_axes per track to work the order out (see sound_mix_chain()),
 * so the ceiling is really that array's; it is stated here because this is
 * where a playlist is refused for being over it. */
#define PLAYLIST_REORDER_MAX  100

int playlist_reorder(struct playlist_info* playlist, const int16_t *order,
                     int n);
int playlist_randomise(struct playlist_info* playlist, unsigned int seed,
                       bool start_current);
int playlist_sort(struct playlist_info* playlist, bool start_current);
bool playlist_modified(const struct playlist_info* playlist);
void playlist_set_modified(struct playlist_info* playlist, bool modified);
bool playlist_allow_dirplay(const struct playlist_info* playlist);
int playlist_get_first_index(const struct playlist_info* playlist);
int playlist_get_seed(const struct playlist_info* playlist);
int playlist_amount_ex(const struct playlist_info* playlist);
char *playlist_name(const struct playlist_info* playlist, char *buf,
                    int buf_size);
char *playlist_get_name(const struct playlist_info* playlist, char *buf,
                        int buf_size);
int playlist_get_track_info(struct playlist_info* playlist, int index,
                            struct playlist_track_info* info);
int playlist_save(struct playlist_info* playlist, char *filename);
int playlist_directory_tracksearch(const char* dirname, bool recurse,
                                   int (*callback)(char*, void*),
                                   void* context);
int playlist_remove_all_tracks(struct playlist_info *playlist);

#endif /* __PLAYLIST_H__ */
