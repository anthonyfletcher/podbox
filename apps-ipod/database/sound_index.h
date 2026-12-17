/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to sound_index.c: the per-track measurements on disk.
 ****************************************************************************/

#ifndef _SOUND_INDEX_H
#define _SOUND_INDEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "audio/beat_probe.h"

/* One track, as it sits in the file. Written verbatim, so every field is
 * naturally aligned and the tail is padded explicitly -- the header carries
 * the size and a reader refuses a file whose records are a different length,
 * which is what catches a struct that grew without the version moving.
 *
 * Deliberately not tagcache numeric tags. Those would have cost the last free
 * index in the 32-bit TAGCACHE_NUMERIC_TAGS mask (see tagcache.h) and a
 * header-version bump, which rebuilds every player's database. This file is
 * the fork's own and answers to nothing. */
struct sound_record
{
    uint64_t key;            /* path_key() of the track's path */

    /* What makes a record stale. Two of them, because neither is enough on
     * its own and because they are not equally available.
     *
     * mtime is the database's, which is the FAT directory time read as local
     * time -- a value the player produces and a desktop tool cannot reliably
     * reproduce across timezones. So a tool that cannot supply it writes
     * zero, and zero means "unknown" rather than "ancient".
     *
     * size both sides compute identically, and it catches the case that
     * actually matters: a file replaced or re-encoded. Between them a record
     * is stale when the size differs, or when both mtimes are known and
     * disagree. */
    uint32_t mtime;          /* 0 = not known */
    uint32_t size;           /* Low 32 bits of the file length */

    uint32_t genre_key;      /* sound_index_genre_key(), 0 for no genre */
    uint16_t year;
    uint16_t period_ms;      /* 0 = never locked. Raw, unfolded */
    int16_t  loudness_db10;  /* dBFS x10 */
    uint8_t  confidence;
    uint8_t  tempo_spread;   /* ms across the agreeing run, capped -- see
                                struct track_sound. Trap: a record written
                                before this measured the whole window and
                                reads several times wider, so an update,
                                which leaves existing records alone, gives
                                an index where the field means two different
                                things. Rebuild instead */
    uint8_t  crest_db;       /* Peak over RMS, whole dB */
    uint8_t  width;
    uint8_t  level_spread;
    uint8_t  level[3];       /* low, mid, high */
    uint8_t  rate10[3];      /* Onsets a second in tenths, capped at 25.5 */
    uint8_t  strength;
    uint8_t  peakiness;
    uint8_t  analysed_s;     /* Audio the measurement covers, capped at 255 */
    uint8_t  flags;

    /* Pitch. The twelve classes are kept whole and not just the key derived
     * from them: two tracks in neighbouring keys share most of their notes,
     * which a reader comparing these can see and a key name cannot. Twelve
     * bytes against a scan that costs a night is a cheap thing to have and an
     * expensive one to add later. */
    uint8_t  pitch[12];
    uint8_t  tonic;          /* 0 = C .. 11 = B */
    uint8_t  mode;           /* 0 = major, 1 = minor */
    uint8_t  mode_margin;    /* Below CHROMA_MARGIN_MIN the mode means
                                nothing; SOUND_F_NO_MODE says so too */
    uint8_t  tonal_clarity;
    uint8_t  harmonic_change;

    uint8_t  pad[6];
};

#define SOUND_F_SETTLED  0x01  /* The tempo met beat_probe_settled() */
#define SOUND_F_NO_LOCK  0x02  /* No tempo; period_ms is 0 and means nothing */
#define SOUND_F_SHORT    0x04  /* The file ended before the window did */
#define SOUND_F_FAILED   0x08  /* The decode failed. Kept so the file is not
                                  read again during the run that failed on it;
                                  an update retries it unless it is also
                                  SOUND_F_FAULTED. See sound_index.c */
#define SOUND_F_NO_MODE  0x10  /* Pitch content did not settle on a mode --
                                  common, and not a fault. See chroma.h */
#define SOUND_F_WIDE     0x20  /* Measured with a 16-bit codec's samples
                                  widened. Such a codec's record without it
                                  read them as 32-bit, and is stale */
#define SOUND_F_FAULTED  0x40  /* With SOUND_F_FAILED: the decoder crashed or
                                  hung on it. Kept across updates, unlike a
                                  plain failure, until the file changes. A
                                  reader that does not know the bit sees a
                                  failure, so no version moves for it */

/* The window both front ends measure. A record measured over a different
 * span is not comparable with one measured over this, and the player and the
 * desktop tool write the same file: past the intro, and long enough for the
 * tempo envelope to fill and then hold. */
#define SOUND_START_PCT      15
#define SOUND_START_MIN_MS   5000
#define SOUND_START_MAX_MS   30000
#define SOUND_WINDOW_MS      40000

/* Tracks too short to measure. The tempo envelope alone wants seventeen
 * seconds and the window starts after the intro. */
#define SOUND_MIN_LENGTH_MS  25000

/* Where the window starts in a track of this length. */
unsigned long sound_index_window_start(unsigned long length_ms);

/* How far the tempo may wander and still be usable. Two bounds in two units,
 * because each is dominated by something different.
 *
 * Matching and the moods ask how far the beat moves against itself, so their
 * bound is a share of the period: 30ms of wander at a 1200ms beat is 2.5% and
 * musically tight, 22ms at a 340ms beat is 6.5% and audibly loose. Measured
 * over a 3464-record index it admits the same share of the library as the
 * absolute equivalent, 89.2% against 88.6%, but spreads it evenly instead of
 * refusing slow music -- 98% of 40-60 BPM tracks against 87%.
 *
 * The phase bound is milliseconds because that far in the spread is the
 * tracker's own time resolution rather than the music: absolute it is flat
 * across the tempo range, relative it slopes from 87% to 58%. Anything that
 * must hold beat phase takes it -- a 5% error has walked a whole beat inside
 * twenty of them, so the matching tolerance is no use to play along to. */
#define SOUND_TEMPO_MATCH_PER_MILLE  52   /* of the beat period */
#define SOUND_TEMPO_PHASE_MS         10

/* Errors, matching db_summary's convention. */
#define SOUND_OK          0
#define SOUND_ERR_IO     -1
#define SOUND_ERR_MEM    -2
#define SOUND_ERR_NONE   -3   /* No index, and this call does not build one */

/* Whether a record carries a measurement at all.
 *
 * A decode that failed is written anyway, so a broken file is not retried on
 * every run, and what is written is zeroed. Zero is not neutral in any of
 * these fields -- a loudness of zero is full scale -- so a reader that treats
 * such a record as data gets a track that looks maximally loud and maximally
 * compressed, and nothing sounds like it. Ask here instead of testing the
 * flag, which is one bit of a rule with two halves. */
bool sound_record_usable(const struct sound_record *r);

/* The first genre a field names, folded and hashed to 32 bits. */
uint32_t sound_index_genre_key(const char *genre);

/* The genre the database's RAM copy holds for a path key; false when it is
 * not loaded, the file is not in it, or the genre is <Untagged>. Set by the
 * database. The desktop tool builds this file without one and leaves it
 * NULL. */
extern bool (*sound_index_genre_of)(uint64_t key, char *buf, size_t size);

/* Fill a record from one measurement. */
void sound_index_fill(struct sound_record *out, uint64_t key, uint32_t mtime,
                      uint32_t size, uint32_t genre_key, int year,
                      const struct track_sound *s, int decode_rc);

/* Fill the record of a track whose decode never came back. */
void sound_index_fill_faulted(struct sound_record *out, uint64_t key,
                              uint32_t mtime, uint32_t size);

/* ---- writing ---- */

/* Open the scan's working file and learn what is already in it.
 *
 * 'capacity' is how many tracks the caller expects to write, used to size the
 * table of what is done -- whatever an existing index carries in is added to
 * it here, so the caller counts only its own library and never has to know
 * what is already on disk. 'fresh' discards any working file rather than
 * resuming it -- which is the *only* way to start over, because an unfinished
 * file otherwise always resumes. A scan that took eight hours and stopped at
 * ninety percent must not be restartable only from the beginning.
 *
 * SOUND_OK, or an error. */
int sound_index_begin(int capacity, bool fresh);

/* As sound_index_begin(.., false) for a run that writes nothing: what is
 * done is read from the working file, or else the finished index, and
 * neither is opened for writing. sound_index_add() refuses until closed. */
int sound_index_begin_dry(int capacity);

/* Whether this track is already measured and still current -- the staleness
 * rule described on the record above, in one place so the two front ends
 * cannot disagree about it. Pass 0 for an mtime that is not known. 'afmt'
 * is the file's probe_file_format(): see SOUND_F_WIDE. */
bool sound_index_done(uint64_t key, uint32_t mtime, uint32_t size,
                      unsigned int afmt);

/* Add one record, replacing any the file already holds for the same key.
 * Replacing rather than appending is what stops an update leaving two
 * readings of a re-measured track, one of which the reader would then pick
 * between arbitrarily.
 *
 * False if it could not be written. A new record that fails is cut off again,
 * so the file keeps its length: records have no markers and a reader steps
 * through them at a fixed stride, so half a record would put every record
 * after it at the wrong offset with nothing to resynchronise from. A failed
 * replacement keeps the stride but can leave that one record torn, part old
 * and part new. */
bool sound_index_add(const struct sound_record *r);

/* Say which track is about to be decoded, before decoding it. A fault record
 * for it goes to the disk past the working file's count; the next add()
 * replaces it and sound_index_close() removes it, so only a run that never
 * got that far -- a decoder that crashed or hung -- leaves it, and the next
 * sound_index_begin() records the track as faulted rather than reaching it
 * and faulting again. Flushed, at one write a measured track. */
void sound_index_attempt(uint64_t key, uint32_t mtime, uint32_t size);

/* Records written into the working file so far, across resumes. */
int sound_index_count(void);

/* Say that the run reached this track, whatever it then decided to do about
 * it -- measured, already current, or too short to measure. It is the reaching
 * that matters: it is what sound_index_finish(true) keeps a record for.
 *
 * A key with no record yet needs no call; adding one counts as reaching it. */
void sound_index_seen(uint64_t key);

/* Sort by key and put the finished index in place.
 *
 * 'prune' drops every record sound_index_seen() was not called for, which is
 * how a track that has left the player stops occupying the index -- and stops
 * taking a candidate slot from a track that is still there.
 *
 * Pass it ONLY on proof that the walk reached every track in the library, and
 * proof means a count, not the walk having ended: tagcache_get_next() returns
 * false at the end of a walk and also when the database becomes unreadable
 * underneath one, and the two are indistinguishable from here. A caller that
 * cannot count what it should have seen passes false and leaves the index
 * alone; that is the safe answer and it is why the desktop tool, which walks
 * folders rather than the database, never prunes. */
int sound_index_finish(bool prune);

/* Stop, keeping the working file so the next run resumes from it. */
void sound_index_close(void);

/* Whether a scan is part-finished, how many tracks this run has measured,
 * and whether it is an update -- one seeded from a finished index -- rather
 * than a rebuild. For the screen that offers to continue or start again. */
bool sound_index_partial(int *done, bool *update);

/* Throw away a part-finished scan, so the next sound_index_begin() starts
 * over. sound_index_begin(.., true) does this too, and also skips the seed. */
void sound_index_discard_part(void);

/* Whether there is a finished index to read. Cheap enough for a menu item to
 * ask on every draw, which is what it is for: the disk is asked once and the
 * answer kept until a scan finishes or sound_index_file_changed(). */
bool sound_index_exists(void);

/* The disk was the computer's, which may have added or deleted the index:
 * the next sound_index_exists() looks again. */
void sound_index_file_changed(void);

/* ---- reading ---- */

/* A reader holds the file open and seeks to what it is asked for, rather than
 * loading the lot: twenty thousand tracks is 1.28 MB, and taking that from core
 * stops playback to get it (see db_summary.h). */
struct sound_index_reader
{
    int fd;
    int count;
    int next;       /* Record the file position already sits at, or -1 */
    struct sound_record *buf;   /* sound_index_reader_buffer()'s, or NULL */
    int buf_size, buf_first, buf_n;
};

int  sound_index_reader_open(struct sound_index_reader *r);
void sound_index_reader_close(struct sound_index_reader *r);

/* For a walk over every record: reads 'size' records at a time into 'buf',
 * the caller's, rather than one. Each read() costs far more than the
 * sixty-four bytes it brings, so a walk one record at a time spends seconds
 * on a library a buffered one reads in a fraction of that. */
void sound_index_reader_buffer(struct sound_index_reader *r,
                               struct sound_record *buf, int size);

/* Record n of r->count. */
bool sound_index_read(struct sound_index_reader *r, int n,
                      struct sound_record *out);

/* The record for one key, by binary search -- the file is sorted by key. */
bool sound_index_find(struct sound_index_reader *r, uint64_t key,
                      struct sound_record *out);

#endif /* _SOUND_INDEX_H */
