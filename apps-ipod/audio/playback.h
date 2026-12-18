/***************************************************************************
 * Original code from RockBox
 * was: apps/playback.h
 * Copyright (C) 2005 Miika Pekkarinen
 * GNU General Public License (version 2+)
 *
 * Interface to playback.c.
 ****************************************************************************/

#ifndef _PLAYBACK_H
#define _PLAYBACK_H

#include <stdbool.h>
#include <stdlib.h>
#include "config.h"

/* Including the code for fast previews is entirely optional since it
   does add two more mp3entry's - for certain targets it may be less
   beneficial such as flash-only storage */
#define AUDIO_FAST_SKIP_PREVIEW


#include "draw/bmp.h"
#include "metadata.h"
/*
 * Returns the handle id of the buffered albumart for the given slot id
 **/
int playback_current_aa_hid(int slot);
/* The current track's art is loading: playback_current_aa_hid() still gives
 * the last track's */
bool playback_art_pending(void);
/* For a screen that draws no art and wants the music heard first, the radio:
 * the current track's art waits ART_FILL_LATE past its codec's start rather
 * than for the first audio. False again lets waiting art in at once. */
void playback_art_late(bool late);
#ifdef USB_ENABLE_AUDIO
/* Album art for Now Playing's Line In: the picture while show, else none */
void audio_show_line_in_art(bool show);
/* The picture asked for has loaded, or failed to */
bool audio_line_in_art_loaded(void);
#endif

/*
 * Hands out an albumart slot for buffering albumart using the size
 * int the passed dim struct, it copies the data of dim in order to
 * be safe to be reused for other code
 *
 * The slot may be reused if other code calls this with the same dimensions
 * in dim, so if you change dim release and claim a new slot
 *
 * Save to call from other threads */
int playback_claim_aa_slot(struct dim *dim);

/*
 * As playback_claim_aa_slot(), which passes key 0, but a slot is shared only
 * by claims of the same size and key. Key 0 is the art as loaded. A caller
 * that rewrites the buffered pixels in place passes a nonzero key naming
 * what it does to them, so nobody else draws the result. */
int playback_claim_aa_slot_keyed(struct dim *dim, uint32_t key);

/*
 * As playback_claim_aa_slot_keyed(), for a caller that scales the art itself:
 * it shares the smallest claimed slot of the same key at least `dim` in both
 * directions, and otherwise claims `dim`, or failing that the largest claimed
 * slot of the key. */
int playback_claim_aa_slot_covering(struct dim *dim, uint32_t key);

/*
 * Releases the albumart slot with given id
 *
 * Save to call from other threads */
void playback_release_aa_slot(int slot);

/*
 * Tells playback to sync buffered album art dimensions
 *
 * Save to call from other threads */
void playback_update_aa_dims(void);

struct bufopen_bitmap_data {
    struct dim *dim;
    struct mp3_albumart *embedded_albumart;
};


/* Functions */
unsigned int audio_track_count(void);
long audio_filebufused(void);
void audio_pre_ff_rewind(void);
void audio_skip(int direction);
/* Sleep Timer's End of Chapter: pause where the playing chapter ends, once */
void audio_pause_at_chapter_end(bool on);
bool audio_pausing_at_chapter_end(void);

void audio_set_cuesheet(void);
void audio_set_crossfade(int enable);
void audio_set_playback_frequency(unsigned int sample_rate_hz);
void set_albumart_mode(int setting);

size_t audio_get_filebuflen(void);
/* From buffering, which has found a damaged handle list: rebuild the buffer.
   Safe from any thread and with the list lock held -- it only posts. */
void audio_buffer_damaged(void);
/* audio_hard_stop() without stopping the PCM sink, for a caller that only
   needs the memory back. */
void audio_release_buffer(void);
/* audio_peek_track() that reads only the buffer: safe on a small stack. */
bool audio_peek_buffered_track(struct mp3entry *id3, int offset);

unsigned int playback_status(void);

/* While set, nothing that plays is recorded as having played: no playcount,
   resume point, playback log or scrobble. For playback that is not listening
   -- the Music Quiz's clips. Set and cleared with playback stopped. */
void audio_set_unrecorded(bool unrecorded);
bool audio_is_unrecorded(void);

void allocate_playback_log(void);
void add_playbacklog(struct mp3entry *id3);
/* Write the buffered log lines to their file now. Safe from any thread. */
void playback_log_flush(void);

#endif /* _PLAYBACK_H */
