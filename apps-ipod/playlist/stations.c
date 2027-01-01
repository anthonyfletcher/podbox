/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Stations: the generated playlists played as radio.
 *
 * A station is a preset on an FM-like band -- All Music, Around the Clock, a
 * mood, a decade, a genre or one of the listener's own playlists, shuffled --
 * and plays as a playlist that never ends: about
 * BATCH tracks at a time, the next batch added on the track change two
 * tracks from the end, so it carries on without the stop a Continue Playing
 * extension has. Entries more than a batch behind are trimmed, so the
 * playlist stays at about two batches.
 *
 * Stations are live. Each preset remembers the tracks it had coming and when
 * the one playing began, so tuning back after ten minutes lands ten minutes
 * on. Away longer than LIVE_SECS, or past what it had coming, it starts a
 * new batch, joined part-way into the first track as a station heard
 * mid-song would be. Opening Radio draws those batches ahead, on the
 * background thread, so tuning in never waits for one.
 *
 * Stations are fresh. A track played within Station Memory is refused, read
 * from the database's play serial: CHECKPOINTS record the serial each day a
 * station is used, which is how "a week ago" becomes a serial. A track
 * skipped out of early is refused for as long as the preset lasts.
 *
 * A station owns the playlist it made, and knows it by the tick the playlist
 * was created on and its count of changes; anything that replaces or edits
 * it ends the station without having to say so.
 *
 * Stations play jingles: the listener's own files, from a folder named for
 * the station under JINGLES_DIR or from JINGLES_ALL there, one every few
 * tracks of a batch. A jingle is in the playlist like a track, but has no
 * key: it is not remembered, so tuning back never replays it.
 *
 * Parts, in order:
 *   - the presets, the file and the memory checkpoints
 *   - the line-up: which stations, on which frequencies
 *   - building a batch, a playlist station's from its file
 *   - jingles
 *   - tuning, live joining and keeping a station going
 *   - editing the band
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "general.h"
#include "file.h"
#include "lang.h"
#include "audio.h"
#include "metadata.h"
#include "timefuncs.h"
#include "rbpaths.h"
#include "settings/settings.h"
#include "system/appevents.h"
#include "system/bg_task.h"
#include "database/path_key.h"
#include "database/tagcache.h"
#include "database/sound_index.h"
#include "database/sound_mix.h"
#include "database/sound_mood.h"
#include "playlist/playlist.h"
#include "playlist/decade_genre.h"
#include "playlist/stations.h"
#include "playlist/station_silence.h"
#include "playlist/catalog.h"
#include "files/filetypes.h"
#include "system/strutil.h"
#include "audio/pcmbuf.h"
#include "dir.h"
#include "usb.h"

#define STATIONS_FILE  ROCKBOX_DIR "/stations.dat"
#define STATIONS_MAGIC 0x53544e31   /* "STN1" */
/* Bumped by any change to the file's layout: a file of another is rebuilt */
#define STATIONS_VERSION 0

/* Tracks added at a time, and how near the end the next batch is added */
#define BATCH          10
#define BATCH_AHEAD    2

/* What a preset remembers of where it was */
#define LIVE_MAX       12
#define LIVE_SECS      (30 * 60)

/* Tracks skipped out of early, refused for the preset's life */
#define SKIPS_MAX      8
#define SKIP_MS        20000

/* A new batch joins its first track somewhere in this part of it, percent */
#define JOIN_FROM      10
#define JOIN_TO        90

/* Jingles: the folder, the one every station shares within it, and the
 * tracks between one and the next */
#define JINGLES_DIR    "/Stations"
#define JINGLES_ALL    "all"
#define JINGLE_GAP_MIN 4
#define JINGLE_GAP_MAX 6
#define JINGLES_MAX    ((BATCH + JINGLE_GAP_MIN - 1) / JINGLE_GAP_MIN)
#define JINGLE_KEY     0           /* a jingle's in the mirror: no track's */

/* The playlist a station keeps, mirrored: entry i is playlist index i */
#define QUEUE_MAX      (BATCH * 3 + LIVE_MAX + 3 * JINGLES_MAX)

/* Days of play serials kept, for Station Memory's longest */
#define CHECKPOINTS    32
#define DAY_SECS       86400UL

/* Line-up thresholds: the same as the Decades and Genres lists use, so a
 * station is never thinner than the playlist of the same name */
#define LINEUP_BITS    64
#define MOOD_BIT0      0
#define DECADE_BIT0    MOOD_COUNT                 /* 1950s to 2020s */
#define DECADE_FIRST   5                          /* the 1950s, from 1900 */
#define DECADE_COUNT   8
#define GENRE_BIT0     (DECADE_BIT0 + DECADE_COUNT)
#define GENRE_COUNT    (LINEUP_BITS - GENRE_BIT0)
#define MIN_ARTISTS    6

/* A same-kind discount and the overlap past which a candidate is redundant,
 * in hundredths */
#define SAME_KIND_PCT  75
#define OVERLAP_PCT    50

struct live
{
    uint32_t began;            /* RTC seconds the first of keys[] began */
    uint8_t  n;
    uint64_t keys[LIVE_MAX];
    int32_t  len[LIVE_MAX];
};

struct preset
{
    uint8_t  kind;             /* enum station_kind */
    uint8_t  pad;
    uint16_t freq;             /* tenths of a MHz */
    uint32_t id;               /* a mood's number, a decade's, a genre's hash */
    char     name[32];         /* a genre's text, as it was when added */
    struct live live;
    uint8_t  n_skips;
    uint64_t skips[SKIPS_MAX];
};

static struct
{
    uint32_t magic;
    uint8_t  edited;           /* the band is the listener's: keep it */
    uint8_t  engine;           /* the engine was on when it was drawn */
    uint8_t  count;
    uint8_t  version;          /* STATIONS_VERSION */
    int32_t  commit;           /* the database it was drawn from */
    int32_t  index_count;      /* and the sound index */
    uint16_t cp_day[CHECKPOINTS];
    int32_t  cp_serial[CHECKPOINTS];
    struct preset p[STATIONS_MAX];
} band;

static bool loaded;

/* The station playing: its preset, the tick its playlist was created on, and
 * the playlist mirrored */
static int active = -1;
static unsigned long active_tick;
static uint64_t q_key[QUEUE_MAX];
static int32_t q_len[QUEUE_MAX];
static int q_n;
/* What a tune drew, and of it the rest still to be added */
static uint64_t tune_keys[LIVE_MAX + BATCH];
static int32_t tune_len[LIVE_MAX + BATCH];
static int rest_from, rest_to;

static struct mutex st_mutex;
/* The playlist stations' buffers: taken after st_mutex, never before */
static struct mutex pl_mutex;

/** The presets, the file and the memory checkpoints **/

static unsigned long now_secs(void)
{
    struct tm *tm = get_time();

    return valid_time(tm) ? (unsigned long)mktime(tm) : 0;
}

/* The stations file is owed a save the background task will make */
static bool held_dirty;

/* The file's writes: taken after st_mutex or alone, never before it. Each
 * save is numbered under st_mutex, and one older than the file is dropped,
 * so a copy written late never replaces a newer band. */
static struct mutex sv_mutex;
static unsigned int save_serial, saved_serial;

/* Written whole beside the file and renamed over it: until the rename the
 * old file stands. False when the file is left older than this save. */
static bool write_band(const void *data, unsigned int serial)
{
    static const char tmp[] = STATIONS_FILE ".new";
    bool ok = true;
    int fd;

    mutex_lock(&sv_mutex);
    if ((int)(serial - saved_serial) > 0)
    {
        fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        ok = fd >= 0
             && write(fd, data, sizeof(band)) == (ssize_t)sizeof(band);
        if (fd >= 0 && close(fd) < 0)
            ok = false;
        ok = ok && rename(tmp, STATIONS_FILE) == 0;
        if (ok)
            saved_serial = serial;
        else if (fd >= 0)
            remove(tmp);
    }
    mutex_unlock(&sv_mutex);
    return ok;
}

/* st_mutex held */
static void save_held(void)
{
    band.magic = STATIONS_MAGIC;
    band.version = STATIONS_VERSION;
    held_dirty = !write_band(&band, ++save_serial);
}

/* The save owed, made from a copy taken under the lock and written outside
 * it, so a tune does not wait on the card. Background thread. */
static void save_owed(void)
{
    static unsigned char copy[sizeof(band)];
    unsigned int serial;

    mutex_lock(&st_mutex);
    if (!held_dirty)
    {
        mutex_unlock(&st_mutex);
        return;
    }
    held_dirty = false;
    band.magic = STATIONS_MAGIC;
    band.version = STATIONS_VERSION;
    memcpy(copy, &band, sizeof(band));
    serial = ++save_serial;
    mutex_unlock(&st_mutex);
    /* Owed again, for the next save to make */
    if (!write_band(copy, serial))
    {
        mutex_lock(&st_mutex);
        held_dirty = true;
        mutex_unlock(&st_mutex);
    }
}

/* Whether a preset read from the file is safe to use: each count within its
 * array, and a mood's or decade's number within its table */
static bool preset_ok(const struct preset *p)
{
    if (p->live.n > LIVE_MAX || p->n_skips > SKIPS_MAX
        || p->name[sizeof(p->name) - 1] != '\0')
        return false;
    switch (p->kind)
    {
    case STATION_MOOD:
        return p->id < MOOD_COUNT;
    case STATION_DECADE:
        return p->id >= DECADE_FIRST && p->id < DECADE_FIRST + DECADE_COUNT;
    default:
        return p->kind <= STATION_PLAYLIST;
    }
}

static bool read_file(void)
{
    int fd = open(STATIONS_FILE, O_RDONLY);
    bool ok;
    int i;

    if (fd < 0)
        return false;
    ok = read(fd, &band, sizeof(band)) == (ssize_t)sizeof(band)
         && band.magic == STATIONS_MAGIC && band.version == STATIONS_VERSION
         && band.count <= STATIONS_MAX;
    for (i = 0; ok && i < band.count; i++)
        ok = preset_ok(&band.p[i]);
    close(fd);
    if (!ok)
        memset(&band, 0, sizeof(band));
    return ok;
}

/* Note today's play serial, once a day */
static void checkpoint(void)
{
    struct tagcache_marks m;
    unsigned long now = now_secs();
    uint16_t day;
    int i;

    if (now == 0)
        return;
    day = (uint16_t)(now / DAY_SECS);
    if (band.cp_day[0] == day)
        return;
    tagcache_get_marks(&m);
    memmove(&band.cp_day[1], &band.cp_day[0],
            (CHECKPOINTS - 1) * sizeof(band.cp_day[0]));
    memmove(&band.cp_serial[1], &band.cp_serial[0],
            (CHECKPOINTS - 1) * sizeof(band.cp_serial[0]));
    band.cp_day[0] = day;
    band.cp_serial[0] = m.serial;
    for (i = 1; i < CHECKPOINTS; i++)
        if (band.cp_day[i] == 0)
            band.cp_serial[i] = 0;
}

/* The play serial Station Memory reaches back to: a track played after it
 * is refused. The newest checkpoint at least that old; with none, the oldest
 * there is, so a station used for less than the memory refuses what has
 * played since it was first used. */
static long played_floor(void)
{
    static const uint8_t days[] = { 0, 1, 3, 7, 14, 30 };
    int setting = global_settings.station_memory;
    unsigned long now = now_secs();
    long floor = LONG_MAX;
    int i;

    if (setting <= 0 || setting >= (int)ARRAYLEN(days) || now == 0)
        return LONG_MAX;
    for (i = 0; i < CHECKPOINTS && band.cp_day[i] != 0; i++)
    {
        floor = band.cp_serial[i];
        if (band.cp_day[i] + days[setting] <= now / DAY_SECS)
            break;
    }
    return floor;
}

/** The line-up **/

static uint16_t co[LINEUP_BITS][LINEUP_BITS];   /* tracks in both */
static long artists[LINEUP_BITS][MIN_ARTISTS];  /* distinct, the first few */
static uint8_t n_artists[LINEUP_BITS];
static int16_t genre_of_bit[GENRE_COUNT];       /* decade_genre slot */
static int n_genre_bits;

static int bit_of_genre(int slot)
{
    int i;

    for (i = 0; i < n_genre_bits; i++)
        if (genre_of_bit[i] == slot)
            return GENRE_BIT0 + i;
    return -1;
}

static void count_track(uint64_t mask, long artist)
{
    int i, j, a;

    for (i = 0; i < LINEUP_BITS; i++)
    {
        if (!(mask & (1ULL << i)))
            continue;
        for (j = 0; j < LINEUP_BITS; j++)
            if ((mask & (1ULL << j)) && co[i][j] < UINT16_MAX)
                co[i][j]++;
        if (n_artists[i] < MIN_ARTISTS)
        {
            for (a = 0; a < n_artists[i] && artists[i][a] != artist; a++)
                ;
            if (a == n_artists[i])
                artists[i][n_artists[i]++] = artist;
        }
    }
}

static uint64_t tag_mask(int idx_id, bool *music)
{
    int decade, genre, bit;
    uint64_t mask = 0;

    *music = decade_genre_track(idx_id, &decade, &genre);
    if (!*music)
        return 0;
    if (decade >= DECADE_FIRST && decade < DECADE_FIRST + DECADE_COUNT)
        mask |= 1ULL << (DECADE_BIT0 + decade - DECADE_FIRST);
    if (genre >= 0 && (bit = bit_of_genre(genre)) >= 0)
        mask |= 1ULL << bit;
    return mask;
}

/* One pass, filling the co-occurrence table: over the sound index with the
 * engine on, so the moods count; over the database without it */
static void count_library(bool engine)
{
    struct sound_index_reader r;
    struct sound_record rec;
    struct sound_axes ax;
    uint64_t key, mask;
    bool music;
    int n, i, idx_id;

    memset(co, 0, sizeof(co));
    memset(n_artists, 0, sizeof(n_artists));

    /* The genres that can be stations: those the Genres list offers */
    n_genre_bits = MIN(decade_genre_offer_count(DECADE_GENRE_GENRES),
                       GENRE_COUNT);
    for (i = 0; i < n_genre_bits; i++)
        genre_of_bit[i] = decade_genre_offer_at(DECADE_GENRE_GENRES, i);

    cpu_boost(true);
    if (engine && sound_index_reader_open(&r) == SOUND_OK)
    {
        for (n = 0; n < r.count; n++)
        {
            if ((n & 63) == 0)
                yield();
            if (!sound_index_read(&r, n, &rec))
                break;
            if (!sound_record_usable(&rec)
                || (idx_id = tagcache_find_key(rec.key)) < 0)
                continue;
            mask = tag_mask(idx_id, &music);
            if (!music)
                continue;
            sound_mix_axes(&rec, &ax);
            for (i = 0; i < MOOD_COUNT; i++)
            {
                int d = sound_mood_score(&ax, i);

                if (d >= 0 && d <= MIX_MAX_DISTANCE)
                    mask |= 1ULL << (MOOD_BIT0 + i);
            }
            count_track(mask, tagcache_entry_seek(idx_id, tag_artist));
        }
        band.index_count = r.count;
        sound_index_reader_close(&r);
    }
    else
    {
        int slots = tagcache_path_slots();

        for (n = 0; n < slots; n++)
        {
            if ((n & 255) == 0)
                yield();
            if (!tagcache_path_slot(n, &key, &idx_id) || idx_id < 0)
                continue;
            mask = tag_mask(idx_id, &music);
            if (music)
                count_track(mask, tagcache_entry_seek(idx_id, tag_artist));
        }
        band.index_count = 0;
    }
    cpu_boost(false);
}

static int bit_kind(int bit)
{
    return bit < DECADE_BIT0 ? STATION_MOOD
           : bit < GENRE_BIT0 ? STATION_DECADE : STATION_GENRE;
}

/* Where a station sits: each kind has a region, so a station keeps its place
 * as the line-up changes around it. The moods are packed 0.4 MHz apart, the
 * closest freq_free() allows, to end below the 1950s; a decade sits at 9x.0
 * for the x0s, 100.0 for the 2000s. Genres and playlists take the first free
 * place on a half-MHz grid. */
static int natural_freq(int kind, uint32_t id)
{
    switch (kind)
    {
    case STATION_ALL:
        return 875;
    case STATION_CLOCK:
        return 881;
    case STATION_MOOD:
        return 886 + (int)id * 4;
    case STATION_DECADE:
        return 900 + (int)id * 10;
    case STATION_PLAYLIST:
        return 1050;
    default:
        return 1025;
    }
}

static bool freq_free(int freq, int count)
{
    int i;

    for (i = 0; i < count; i++)
        if (abs(band.p[i].freq - freq) < 4)
            return false;
    return true;
}

static int place(int kind, uint32_t id, int count)
{
    int f = natural_freq(kind, id);

    if (kind == STATION_GENRE || kind == STATION_PLAYLIST)
    {
        for (; f <= STATION_FREQ_HI - 5 && !freq_free(f, count); f += 5)
            ;
        if (kind == STATION_GENRE || freq_free(f, count))
            return f;
        /* No half-MHz place left: a playlist takes the first free tenth */
        f = natural_freq(STATION_GENRE, 0);
    }
    /* A decade or mood sits on its own frequency; a hand-added one whose
     * place is taken moves up to the nearest free tenth */
    while (!freq_free(f, count) && f < STATION_FREQ_HI)
        f++;
    return f;
}

static void preset_set(struct preset *p, int kind, uint32_t id, int count)
{
    memset(p, 0, sizeof(*p));
    p->kind = (uint8_t)kind;
    p->id = id;
    if (kind == STATION_GENRE)
    {
        int which = decade_genre_which(DECADE_GENRE_GENRES, id);

        if (which >= 0)
            decade_genre_name(DECADE_GENRE_GENRES, which, p->name,
                              sizeof(p->name));
    }
    p->freq = (uint16_t)place(kind, id, count);
}

static uint32_t bit_id(int bit)
{
    switch (bit_kind(bit))
    {
    case STATION_MOOD:
        return (uint32_t)(bit - MOOD_BIT0);
    case STATION_DECADE:
        return (uint32_t)(bit - DECADE_BIT0 + DECADE_FIRST);
    default:
        return decade_genre_id(DECADE_GENRE_GENRES,
                               genre_of_bit[bit - GENRE_BIT0]);
    }
}

static int compare_freq(const void *a, const void *b)
{
    return ((const struct preset *)a)->freq - ((const struct preset *)b)->freq;
}

/* Where kind and id are among the first n of set, or -1 */
static int find_in(const struct preset *set, int n, int kind, uint32_t id)
{
    int i;

    for (i = 0; i < n; i++)
        if (set[i].kind == kind && set[i].id == id)
            return i;
    return -1;
}

/* Twelve stations, largest first, each kind discounted by a quarter for
 * every station of that kind already chosen, skipping any that is mostly
 * one already chosen */
static void lineup(void)
{
    bool engine = global_settings.playlist_engine && sound_index_exists();
    static struct preset old[STATIONS_MAX];
    int least;
    int old_count = band.count;
    int chosen[STATIONS_LINEUP];
    uint8_t kinds[STATIONS_LINEUP];
    uint32_t ids[STATIONS_LINEUP];
    int per_kind[STATION_GENRE + 1] = { 0 };
    int n_chosen = 0, n = 0, count = 0, i, j;

    memcpy(old, band.p, sizeof(old));
    count_library(engine);
    least = decade_genre_least();

    kinds[n] = STATION_ALL;
    ids[n++] = 0;
    if (engine)
    {
        kinds[n] = STATION_CLOCK;
        ids[n++] = 0;
    }

    while (n < STATIONS_LINEUP)
    {
        long best_score = 0;
        int best = -1;

        for (i = 0; i < LINEUP_BITS; i++)
        {
            long score = co[i][i];
            bool redundant = false;

            if (co[i][i] < least || n_artists[i] < MIN_ARTISTS
                || (bit_kind(i) == STATION_GENRE
                    && i - GENRE_BIT0 >= n_genre_bits))
                continue;
            for (j = 0; j < n_chosen; j++)
            {
                if (chosen[j] == i)
                    break;
                if (co[i][chosen[j]] * 100
                    > OVERLAP_PCT * MIN(co[i][i], co[chosen[j]][chosen[j]]))
                    redundant = true;
            }
            if (j < n_chosen || redundant)
                continue;
            for (j = 0; j < per_kind[bit_kind(i)]; j++)
                score = score * SAME_KIND_PCT / 100;
            if (score > best_score)
            {
                best_score = score;
                best = i;
            }
        }
        if (best < 0)
            break;
        chosen[n_chosen++] = best;
        per_kind[bit_kind(best)]++;
        kinds[n] = (uint8_t)bit_kind(best);
        ids[n++] = bit_id(best);
    }

    /* A station that survives keeps its place and where it was; the new ones
     * are placed after, around them */
    for (i = 0; i < n; i++)
        if ((j = find_in(old, old_count, kinds[i], ids[i])) >= 0)
            band.p[count++] = old[j];
    for (i = 0; i < n; i++)
        if (find_in(old, old_count, kinds[i], ids[i]) < 0)
        {
            preset_set(&band.p[count], kinds[i], ids[i], count);
            count++;
        }
    band.count = (uint8_t)count;

    qsort(band.p, count, sizeof(band.p[0]), compare_freq);
    band.engine = engine;
    band.commit = tagcache_commit_id();
}

/* Whether the generated line-up no longer describes the library */
static bool lineup_stale(void)
{
    struct sound_index_reader r;
    bool engine = global_settings.playlist_engine && sound_index_exists();
    int index_count = 0;

    if (band.count == 0)
        return true;
    if (band.edited)
        return false;
    if (engine && sound_index_reader_open(&r) == SOUND_OK)
    {
        index_count = r.count;
        sound_index_reader_close(&r);
    }
    return band.engine != engine || band.commit != tagcache_commit_id()
           || (engine && band.index_count != index_count);
}

/* The preset playing is known by what it is, so the band can be redrawn,
 * added to or sorted under it */
static void refind_active(int kind, uint32_t id)
{
    int i;

    active = -1;
    for (i = 0; i < band.count; i++)
        if (band.p[i].kind == kind && band.p[i].id == id)
            active = i;
}

static bool ready;
static bool owned(void);
static void track_changed(unsigned short id, void *data);
static void track_skipped(unsigned short id, void *data);
static void drop_lost_playlists(void);

/* Once, the first time Radio is opened: nothing here matters before a
 * station has played */
static void init_once(void)
{
    if (ready)
        return;
    mutex_init(&st_mutex);
    mutex_init(&pl_mutex);
    mutex_init(&sv_mutex);
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, track_changed);
    add_event(PLAYBACK_EVENT_TRACK_SKIP, track_skipped);
    station_silence_init();
    ready = true;
}

/* The stations file, read the first time it is wanted. st_mutex held. */
static void load_held(void)
{
    if (!loaded)
    {
        read_file();
        loaded = true;
    }
}

int stations_load(void)
{
    init_once();
    mutex_lock(&st_mutex);
    load_held();
    if (tagcache_is_in_ram() && lineup_stale())
    {
        int kind = active >= 0 ? band.p[active].kind : -1;
        uint32_t id = active >= 0 ? band.p[active].id : 0;

        lineup();
        refind_active(kind, id);
        save_held();
    }
    drop_lost_playlists();
    mutex_unlock(&st_mutex);
    return band.count;
}

bool stations_offered(void)
{
    return tagcache_is_in_ram();
}

int stations_count(void)
{
    return band.count;
}

int stations_freq(int n)
{
    return band.p[n].freq;
}

/* Around the Clock's mood for the hour */
static int clock_mood(void)
{
    static const uint8_t by_hour[24] = {
        MOOD_CALM, MOOD_CALM, MOOD_CALM, MOOD_CALM, MOOD_CALM, MOOD_CALM,
        MOOD_BRIGHT, MOOD_BRIGHT, MOOD_BRIGHT,
        MOOD_UPLIFTING, MOOD_UPLIFTING, MOOD_UPLIFTING,
        MOOD_ENERGETIC, MOOD_ENERGETIC, MOOD_ENERGETIC,
        MOOD_PUNCHY, MOOD_PUNCHY, MOOD_PUNCHY,
        MOOD_WARM, MOOD_WARM, MOOD_WARM,
        MOOD_SMOOTH, MOOD_SMOOTH, MOOD_SMOOTH,
    };
    struct tm *tm = get_time();

    return valid_time(tm) ? by_hour[tm->tm_hour % 24] : MOOD_CALM;
}

static void kind_name(int kind, uint32_t id, const char *genre, char *buf,
                      size_t size)
{
    switch (kind)
    {
    case STATION_ALL:
        strmemccpy(buf, str(LANG_ALL_MUSIC), size);
        break;
    case STATION_CLOCK:
        strmemccpy(buf, str(LANG_AROUND_THE_CLOCK), size);
        break;
    case STATION_MOOD:
        strmemccpy(buf, str(sound_mood_name((int)id)), size);
        break;
    case STATION_DECADE:
        decade_genre_name(DECADE_GENRE_DECADES, (int)id, buf, size);
        break;
    default:
        strmemccpy(buf, genre, size);
        break;
    }
}

void stations_name(int n, char *buf, size_t size)
{
    kind_name(band.p[n].kind, band.p[n].id, band.p[n].name, buf, size);
}

int stations_nearest(int freq, int *off)
{
    int i, best = -1, best_off = 0;

    for (i = 0; i < band.count; i++)
    {
        int d = abs(band.p[i].freq - freq);

        if (best < 0 || d < best_off)
        {
            best = i;
            best_off = d;
        }
    }
    *off = best_off;
    return best;
}

/** Building a batch **/

/* What a preset refuses besides Station Memory: what it has coming and has
 * just played, and its skips */
static int refusals(const struct preset *p, uint64_t *excl, int max)
{
    int n = 0, i;

    for (i = 0; i < q_n && n < max; i++)
        excl[n++] = q_key[i];
    for (i = 0; i < p->live.n && n < max; i++)
        excl[n++] = p->live.keys[i];
    for (i = 0; i < p->n_skips && n < max; i++)
        excl[n++] = p->skips[i];
    return n;
}

/* A playlist station is known by its file's name in the playlist catalogue,
 * hashed, and plays the tracks of that file the library holds, read again
 * for each batch so an edit to the playlist is heard. The buffers are shared
 * by the threads that draw batches and the Add Station list: pl_mutex. */
#define PLAYLIST_KEYS  2000
#define PLAYLISTS_MAX  32

static char pl_dir[MAX_PATH], pl_path[MAX_PATH];
static char pl_line[MAX_PATH], pl_track[MAX_PATH];
static uint64_t pl_keys[PLAYLIST_KEYS];

static uint32_t playlist_id(const char *file)
{
    uint32_t id = (uint32_t)path_key_fold_hash(file);

    return id != 0 ? id : 1;
}

/* A playlist's file name as its station's: no extension, and short enough
 * for a preset's name, cut where a character begins */
static void station_name_of(const char *file, char *buf, size_t size)
{
    size_t len, k;

    strmemccpy(buf, file, size);
    if (strlen(file) < size)
    {
        *strrchr(buf, '.') = '\0';
        return;
    }
    len = strlen(buf);
    for (k = len; k > 0 && ((unsigned char)buf[k - 1] & 0xc0) == 0x80; k--)
        ;
    if (k > 0 && ((unsigned char)buf[k - 1] & 0x80))
    {
        unsigned char lead = (unsigned char)buf[k - 1];
        size_t need = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : 2;

        if (k - 1 + need > len)
            buf[k - 1] = '\0';
    }
}

/* Each playlist file in the catalogue, by 'each' with its file name; stops
 * when 'each' returns false. pl_mutex held. */
static void playlists_each(bool (*each)(const char *file, void *data),
                           void *data)
{
    DIR *dir;
    struct dirent *e;

    catalog_get_directory(pl_dir, sizeof(pl_dir));
    dir = opendir(pl_dir);
    if (dir == NULL)
        return;
    while ((e = readdir(dir)) != NULL)
    {
        if ((dir_get_info(dir, e).attribute & ATTR_DIRECTORY)
            || filetype_get_attr((const char *)e->d_name) != FILE_ATTR_M3U)
            continue;
        if (!each((const char *)e->d_name, data))
            break;
    }
    closedir(dir);
}

static bool find_one(const char *file, void *data)
{
    if (playlist_id(file) != *(uint32_t *)data)
        return true;
    snprintf(pl_path, sizeof(pl_path), "%s/%s", pl_dir, file);
    *(uint32_t *)data = 0;
    return false;
}

/* The catalogue's playlist with this id into pl_path: false when it is gone.
 * pl_mutex held. */
static bool playlist_find(uint32_t id)
{
    playlists_each(find_one, &id);
    return id == 0;
}

static int compare_key(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

    return x < y ? -1 : x > y;
}

/* The keys of pl_path's tracks into pl_keys, sorted, each once: how many.
 * pl_mutex held. */
static int playlist_read(void)
{
    int fd = open_utf8(pl_path, O_RDONLY);
    int n = 0, i, kept = 0;

    if (fd < 0)
        return 0;
    while (n < PLAYLIST_KEYS && read_line(fd, pl_line, sizeof(pl_line)) > 0)
    {
        if (pl_line[0] == '#' || pl_line[0] == '\0'
            || playlist_line_path(pl_path, pl_line, pl_track,
                                  sizeof(pl_track)) < 0)
            continue;
        pl_keys[n++] = path_key(pl_track);
    }
    close(fd);
    qsort(pl_keys, n, sizeof(pl_keys[0]), compare_key);
    for (i = 0; i < n; i++)
        if (kept == 0 || pl_keys[i] != pl_keys[kept - 1])
            pl_keys[kept++] = pl_keys[i];
    return kept;
}

static int playlist_station(uint32_t id, int want, struct sound_mix_out *out)
{
    int n = 0;

    mutex_lock(&pl_mutex);
    if (playlist_find(id))
        n = playlist_read();
    if (n > 0)
        n = decade_genre_station_set(pl_keys, n, want, out);
    mutex_unlock(&pl_mutex);
    return n;
}

static int build_once(const struct preset *p, struct sound_mix_out *out,
                      int want)
{
    int which;

    switch (p->kind)
    {
    case STATION_PLAYLIST:
        return playlist_station(p->id, want, out);
    case STATION_CLOCK:
        return sound_mix_station(clock_mood(), want, out);
    case STATION_MOOD:
        return sound_mix_station((int)p->id, want, out);
    case STATION_DECADE:
        return decade_genre_station(DECADE_GENRE_DECADES, (int)p->id, want,
                                    out);
    case STATION_GENRE:
        which = decade_genre_which(DECADE_GENRE_GENRES, p->id);
        return which < 0 ? 0 : decade_genre_station(DECADE_GENRE_GENRES,
                                                     which, want, out);
    default:
        return decade_genre_station(DECADE_GENRE_ALL, 0, want, out);
    }
}

#define EXCL_MAX (QUEUE_MAX + LIVE_MAX + SKIPS_MAX)

/* Up to BATCH tracks for preset p, with the caller's scratch: excl[EXCL_MAX]
 * and who[BATCH]. A station that Station Memory would leave short plays what
 * it has rather than go quiet. */
static int build_with(const struct preset *p, uint64_t *keys, int32_t *len,
                      uint64_t *excl, uint32_t *who)
{
    struct sound_mix_out out;
    int n;

    out.excl = excl;
    out.n_excl = refusals(p, excl, EXCL_MAX);
    out.played_floor = played_floor();
    out.keys = keys;
    out.len_ms = len;
    out.who = who;

    n = build_once(p, &out, BATCH);
    if (n < BATCH / 2 && out.played_floor != LONG_MAX)
    {
        out.played_floor = LONG_MAX;
        n = build_once(p, &out, BATCH);
    }
    /* A short playlist runs out of tracks it has not just played: it plays
     * them again rather than go quiet */
    if (n <= 0 && p->kind == STATION_PLAYLIST && out.n_excl > 0)
    {
        out.n_excl = 0;
        n = build_once(p, &out, BATCH);
    }
    return n < 0 ? 0 : n;
}

static int build(const struct preset *p, uint64_t *keys, int32_t *len)
{
    static uint64_t excl[EXCL_MAX];
    static uint32_t who[BATCH];

    return build_with(p, keys, len, excl, who);
}

/* The background thread's batch and the preset it is drawn for, shared by
 * its handlers, which run one at a time. A tune runs on the UI thread and
 * uses build()'s own. */
static uint64_t bg_keys[BATCH], bg_excl[EXCL_MAX];
static int32_t bg_len[BATCH];
static uint32_t bg_who[BATCH];
static struct preset bg_copy;

/** Jingles **/

/* The tracks still to play before the next jingle, under st_mutex, and the
 * jingles a batch is given, picked before it is added */
static int jingle_gap;
static char jingles[JINGLES_MAX][MAX_PATH];
static char jingle_dirs[2][MAX_PATH];

/* Only while a station plays: a file under JINGLES_DIR played from Files is
 * music like any other */
bool stations_is_jingle(const char *path)
{
    return path != NULL && owned()
           && !strncasecmp(path, JINGLES_DIR "/", sizeof(JINGLES_DIR));
}

static void next_gap(void)
{
    jingle_gap = JINGLE_GAP_MIN + rand() % (JINGLE_GAP_MAX - JINGLE_GAP_MIN + 1);
}

/* A station's folder: its name, with what a FAT name cannot hold as _ */
static void jingle_folder(const struct preset *p, char *buf, size_t size)
{
    char name[64];
    char *c;

    kind_name(p->kind, p->id, p->name, name, sizeof(name));
    for (c = name; *c; c++)
        if (strchr("/\\:*?\"<>|", *c))
            *c = '_';
    snprintf(buf, size, JINGLES_DIR "/%s", name);
}

/* The audio files in a folder: how many, or with 'pick' 0 or more, that one
 * of them into 'out', counting no further */
static int jingle_scan(const char *dir, int pick, char *out)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;

    if (d == NULL)
        return 0;
    while ((e = readdir(d)) != NULL)
    {
        const char *name = (const char *)e->d_name;

        if (name[0] == '.' || (dir_get_info(d, e).attribute & ATTR_DIRECTORY)
            || probe_file_format(name) == AFMT_UNKNOWN)
            continue;
        if (n++ == pick)
        {
            snprintf(out, MAX_PATH, "%s/%s", dir, name);
            break;
        }
    }
    closedir(d);
    return n;
}

/* Jingles for preset p into jingles[]: each at random from its own folder
 * and the shared one together, never the same twice running. How many.
 * Background thread: it reads the card. */
static int pick_jingles(const struct preset *p)
{
    static char last[MAX_PATH];
    int count[2], total, i, r, tries;

    jingle_folder(p, jingle_dirs[0], MAX_PATH);
    strmemccpy(jingle_dirs[1], JINGLES_DIR "/" JINGLES_ALL, MAX_PATH);
    count[0] = jingle_scan(jingle_dirs[0], -1, NULL);
    count[1] = jingle_scan(jingle_dirs[1], -1, NULL);
    total = count[0] + count[1];
    for (i = 0; i < JINGLES_MAX && total > 0; i++)
    {
        r = rand() % total;
        for (tries = 0; tries < total; tries++, r = (r + 1) % total)
        {
            jingles[i][0] = '\0';
            if (r < count[0])
                jingle_scan(jingle_dirs[0], r, jingles[i]);
            else
                jingle_scan(jingle_dirs[1], r - count[0], jingles[i]);
            if (jingles[i][0] && (total == 1 || strcasecmp(jingles[i], last)))
                break;
        }
        if (tries == total)
            break;
        strmemccpy(last, jingles[i], MAX_PATH);
    }
    return i;
}

/** Tuning, live joining and keeping a station going **/

/* Each unique on the thread, and prompt: a tune or the station playing is
 * waiting on it, so a long pass on the thread stands down for it */
#define STATIONS_EVENT_EXTEND  (BG_EVENT_PROMPT + 0)
#define STATIONS_EVENT_PREPARE (BG_EVENT_PROMPT + 1)
#define STATIONS_EVENT_REST    (BG_EVENT_PROMPT + 2)
#define STATIONS_EVENT_SYNC    (BG_EVENT_PROMPT + 3)

static struct bg_task stations_task;

/* The playlist's change count after the station's own last edit. Any other
 * edit -- Play Next, a row removed or moved in the viewer -- moves it and
 * puts the mirror out of step, which ends the station. While q_editing, the
 * station's own edit is under way, under st_mutex, and counts each change it
 * makes here: one made by another thread while it yields is not adopted. */
static unsigned int q_changes;
static bool q_editing;

static bool owned(void)
{
    struct playlist_info *pl = playlist_get_current();

    return active >= 0 && pl != NULL && pl->created_tick == active_tick
           && (q_editing || pl->changes == q_changes)
           && playlist_amount() > 0;
}

int stations_playing(void)
{
    return owned() ? active : -1;
}

/* Where the playlist is: the index of the track playing */
static int playing_index(void)
{
    return playlist_get_display_index() - 1;
}

/* Remember what the station has coming, from the track playing, id3, which
 * may be NULL. Called at each track change, and on leaving. On a jingle, the
 * first song remembered begins when the jingle ends. */
static void remember(const struct mp3entry *id3)
{
    struct live *l;
    long ms = id3 != NULL ? (long)id3->elapsed : 0;
    int cur, i;

    if (!owned())
        return;
    l = &band.p[active].live;
    cur = playing_index();
    if (cur < 0 || cur >= q_n)
        return;
    if (q_key[cur] == JINGLE_KEY && id3 != NULL)
        ms -= (long)id3->length;
    l->n = 0;
    for (i = cur; i < q_n && l->n < LIVE_MAX; i++)
    {
        if (q_key[i] == JINGLE_KEY)
            continue;
        l->keys[l->n] = q_key[i];
        l->len[l->n++] = q_len[i];
    }
    for (i = rest_from; i < rest_to && l->n < LIVE_MAX; i++, l->n++)
    {
        l->keys[l->n] = tune_keys[i];
        l->len[l->n] = tune_len[i];
    }
    l->began = (uint32_t)((long)now_secs() - ms / 1000);
    held_dirty = true;
}

void stations_save(void)
{
    mutex_lock(&st_mutex);
    remember(audio_current_track());
    save_held();
    mutex_unlock(&st_mutex);
}

/* The paths of what each station plays next, looked up by the background
 * task, so a tune adds its first tracks without asking the database */
#define AHEAD_EACH  3       /* a tune's first few */
#define AHEAD_PATHS (STATIONS_MAX * AHEAD_EACH)
static struct
{
    uint64_t key;
    char path[MAX_PATH];
} ahead[AHEAD_PATHS];

static const char *ahead_path(uint64_t key)
{
    int i;

    for (i = 0; i < AHEAD_PATHS; i++)
        if (ahead[i].key == key)
            return ahead[i].path;
    return NULL;
}

/* A key's path into 'path', from those looked up ahead or the database,
 * which the search is opened on the first time it is asked */
static bool key_path(uint64_t key, struct tagcache_search *tcs, bool *open,
                     char *path)
{
    const char *found = ahead_path(key);
    int idx_id;

    if (found)
    {
        strmemccpy(path, found, MAX_PATH);
        return true;
    }
    if (!*open && !(*open = tagcache_search(tcs, tag_filename)))
        return false;
    idx_id = tagcache_find_key(key);
    return idx_id >= 0
           && tagcache_retrieve(tcs, idx_id, tag_filename, path, MAX_PATH);
}

/* The search and path of the two below, which run under st_mutex: kept off
 * the stack of the UI thread that tunes */
static struct tagcache_search held_tcs;
static char held_path[MAX_PATH];

/* Whether any of the keys has a file to play */
static bool any_found(const uint64_t *keys, int n)
{
    bool open = false, found = false;
    int i;

    for (i = 0; i < n && !found; i++)
        found = key_path(keys[i], &held_tcs, &open, held_path);
    if (open)
        tagcache_search_finish(&held_tcs);
    return found;
}

/* Add keys to the playlist, from its end, with the first 'n_jingles' of
 * jingles[] between them as jingle_gap falls due. Returns how many tracks
 * went in. */
static int append(const uint64_t *keys, const int32_t *len, int n,
                  int n_jingles)
{
    struct playlist_insert_context context;
    bool open = false;
    int i, j = 0, added = 0;

    if (playlist_insert_context_create(NULL, &context, PLAYLIST_INSERT_LAST,
                                       false, false) >= 0)
    {
        for (i = 0; i < n && q_n < QUEUE_MAX; i++)
        {
            if (jingle_gap <= 0 && j < n_jingles && q_n < QUEUE_MAX - 1
                && playlist_insert_context_add(&context, jingles[j++]) >= 0)
            {
                q_changes++;
                q_key[q_n] = JINGLE_KEY;
                q_len[q_n++] = 0;
                next_gap();
            }
            if (!key_path(keys[i], &held_tcs, &open, held_path)
                || playlist_insert_context_add(&context, held_path) < 0)
                continue;
            q_changes++;
            q_key[q_n] = keys[i];
            q_len[q_n++] = len[i];
            added++;
            jingle_gap--;
        }
    }
    /* create() keeps the playlist lock even when it fails */
    playlist_insert_context_release(&context);
    if (open)
        tagcache_search_finish(&held_tcs);
    return added;
}

/* Where preset p would be now: the first of its remembered tracks still
 * playing, and how far into it. -1 when it has been away too long or
 * further than it remembered. */
static int live_point(const struct preset *p, unsigned long *into_ms)
{
    unsigned long now = now_secs();
    unsigned long t;
    int i;

    if (p->live.n == 0 || now == 0)
        return -1;
    /* Remembered on a jingle: its first track is still to begin */
    if (now < p->live.began)
    {
        *into_ms = 0;
        return 0;
    }
    if (now - p->live.began > LIVE_SECS + (unsigned long)
                              (p->live.len[0] / 1000))
        return -1;
    t = (now - p->live.began) * 1000;
    for (i = 0; i < p->live.n; i++)
    {
        if (t < (unsigned long)p->live.len[i])
        {
            *into_ms = t;
            return i;
        }
        t -= p->live.len[i];
    }
    return -1;
}

/* The background work stands aside for a while after each tune: the disk
 * is the new track's while it fills the buffer */
#define QUIET_TICKS (HZ * 2)
static long quiet_until;

static void stand_aside(void)
{
    while (TIME_BEFORE(current_tick, quiet_until) && !usb_host_wants_storage())
        sleep(HZ / 10);
}

/* What a tune plays: the first TUNE_FIRST added before it starts, the rest
 * by add_rest() on the background thread once the station has been listened
 * to for SETTLE_TICKS, then the next batch if that leaves it near the end.
 * Done while the needle still moves, that work holds up the next tune and
 * takes the disk from it; sooner if what is added runs out first. */
#define TUNE_FIRST   2
#define SETTLE_TICKS (HZ * 8)
static struct timeout settle_tmo;

static int settled(struct timeout *tmo)
{
    (void)tmo;
    bg_task_post(&stations_task, STATIONS_EVENT_REST);
    return 0;
}

static bool tune_held(int n)
{
    uint64_t *keys = tune_keys;
    int32_t *len = tune_len;
    struct preset *p = &band.p[n];
    struct live *l = &p->live;
    unsigned long into = 0;
    long left = 0;
    int from, count = 0, first, i;

    checkpoint();

    /* Live: what it had coming, from where it would be now */
    from = live_point(p, &into);
    if (from >= 0)
    {
        for (i = from; i < p->live.n; i++, count++)
        {
            keys[count] = p->live.keys[i];
            len[count] = p->live.len[i];
        }
    }
    else
    {
        /* Drawn without refusing what the station playing has coming, which
         * a failure leaves as it was */
        int playing_n = q_n;

        q_n = 0;
        count = build(p, keys, len);
        q_n = playing_n;
        if (count == 0)
            return false;
        into = (unsigned long)len[0] / 100
               * (JOIN_FROM + rand() % (JOIN_TO - JOIN_FROM));
    }

    /* The playlist playing is replaced only once there is a track to put in
     * its place */
    if (!any_found(keys, count) || playlist_create(NULL, NULL) < 0)
        return false;
    timeout_cancel(&settle_tmo);
    active = n;
    active_tick = playlist_get_current()->created_tick;
    q_changes = playlist_get_current()->changes;
    q_n = 0;
    rest_from = rest_to = 0;
    next_gap();
    /* The rest goes in now only when none of the first could */
    first = MIN(count, TUNE_FIRST);
    if (append(keys, len, first, 0) == 0)
    {
        if (append(keys + first, len + first, count - first, 0) == 0)
        {
            active = -1;
            return false;
        }
        first = count;
    }
    /* Set before the start, whose track change asks what is to come */
    rest_from = first;
    rest_to = count;
    pcmbuf_quick_start();
    playlist_start(0, into, 0);
    /* What it has coming: what is added so far and the rest to come */
    l->n = 0;
    for (i = 0; i < q_n && l->n < LIVE_MAX; i++, l->n++)
    {
        l->keys[l->n] = q_key[i];
        l->len[l->n] = q_len[i];
    }
    for (i = first; i < count && l->n < LIVE_MAX; i++, l->n++)
    {
        l->keys[l->n] = keys[i];
        l->len[l->n] = len[i];
    }
    l->began = (uint32_t)(now_secs() - into / 1000);
    held_dirty = true;
    /* Joined near the end of what it had coming, the next batch comes then
     * too: the track change that would add it may be the playlist's last */
    if (first < count || q_n <= BATCH_AHEAD + 1)
    {
        for (i = 0; i < q_n; i++)
            left += q_len[i];
        left = (left - (long)into) * HZ / 2000;
        timeout_register(&settle_tmo, settled,
                         MAX(HZ / 2, MIN(left, SETTLE_TICKS)), 0);
    }
    return true;
}

/* Each station's next tracks' paths, as ahead[] keeps them: those still
 * wanted stay, the rest are looked up into the slots left over */
static void look_ahead(void)
{
    static uint64_t want[AHEAD_PATHS];
    static char path[MAX_PATH];
    static bool keep[AHEAD_PATHS];
    struct tagcache_search tcs;
    unsigned long into;
    bool open = false;
    int i, k, from, n = 0, slot = 0;

    mutex_lock(&st_mutex);
    for (i = 0; i < band.count; i++)
    {
        from = live_point(&band.p[i], &into);
        for (k = from; from >= 0 && k < band.p[i].live.n
                       && k < from + AHEAD_EACH; k++)
            want[n++] = band.p[i].live.keys[k];
    }
    mutex_unlock(&st_mutex);

    memset(keep, 0, sizeof(keep));
    for (k = 0; k < n; k++)
        for (i = 0; i < AHEAD_PATHS; i++)
            if (ahead[i].key == want[k])
            {
                keep[i] = true;
                want[k] = 0;
                break;
            }
    for (k = 0; k < n && !usb_host_wants_storage(); k++)
    {
        if (want[k] == 0)
            continue;
        while (slot < AHEAD_PATHS && keep[slot])
            slot++;
        if (slot == AHEAD_PATHS)
            break;
        stand_aside();
        if (!key_path(want[k], &tcs, &open, path))
            continue;
        /* Nothing between here and the key yields: a tune reading it sees
         * a whole path */
        strmemccpy(ahead[slot].path, path, MAX_PATH);
        ahead[slot].key = want[k];
        keep[slot++] = true;
    }
    for (i = 0; i < AHEAD_PATHS; i++)
        if (!keep[i])
            ahead[i].key = 0;
    if (open)
        tagcache_search_finish(&tcs);
}

/* After a tune, what it left for later: the playlist's syncs, the stations
 * file and the next tracks' paths */
static void after_tune(void)
{
    stand_aside();
    playlist_sync(NULL);
    save_owed();
    look_ahead();
}

bool stations_tune(int n)
{
    bool ok;

    if (n < 0 || n >= band.count)
        return false;
    station_silence_stop();
    mutex_lock(&st_mutex);
    /* Where the one playing was, for when it is tuned back to */
    if (owned() && active != n)
        remember(audio_current_track());
    srand(prng_newseed());
    playlist_defer_sync(true);
    q_editing = true;
    ok = tune_held(n);
    q_editing = false;
    playlist_defer_sync(false);
    quiet_until = current_tick + QUIET_TICKS;
    mutex_unlock(&st_mutex);
    if (ok)
        bg_task_post(&stations_task, STATIONS_EVENT_SYNC);
    return ok;
}

/* The next batch, on the background thread: added at the end, with what is
 * more than a batch behind taken from the front. Drawn from a copy outside
 * the lock, so a tune never waits on it, and kept only if the same playlist
 * still plays. */
static void extend(void)
{
    unsigned long tick;
    int count, cur, drop, n_jingles = 0;

    stand_aside();

    mutex_lock(&st_mutex);
    if (!owned() || q_n - (playing_index() + 1) > BATCH_AHEAD)
    {
        mutex_unlock(&st_mutex);
        return;
    }
    checkpoint();
    bg_copy = band.p[active];
    tick = active_tick;
    mutex_unlock(&st_mutex);

    count = build_with(&bg_copy, bg_keys, bg_len, bg_excl, bg_who);
    /* Read unlocked: at worst a batch goes without the jingle it was due */
    if (count > 0 && jingle_gap <= count)
        n_jingles = pick_jingles(&bg_copy);

    mutex_lock(&st_mutex);
    playlist_defer_sync(true);
    if (owned() && active_tick == tick)
    {
        q_editing = true;
        if (count > 0)
            append(bg_keys, bg_len, count, n_jingles);
        cur = playing_index();
        drop = cur - BATCH;
        while (drop-- > 0 && owned() && q_n > 0)
        {
            if (playlist_delete(NULL, 0) < 0)
                break;
            q_changes++;
            memmove(&q_key[0], &q_key[1], (q_n - 1) * sizeof(q_key[0]));
            memmove(&q_len[0], &q_len[1], (q_n - 1) * sizeof(q_len[0]));
            q_n--;
        }
        q_editing = false;
        held_dirty = true;
    }
    playlist_defer_sync(false);
    mutex_unlock(&st_mutex);
    playlist_sync(NULL);
    save_owed();
}

/* The tune's rest, with the jingles it is due, then the next batch. The
 * jingles are picked unlocked from a copy, and kept only if the same tune
 * still plays. */
static void add_rest(void)
{
    unsigned long tick;
    int n_jingles = 0;
    bool due, jingles_due;

    mutex_lock(&st_mutex);
    due = rest_from < rest_to && owned();
    jingles_due = due && jingle_gap <= rest_to - rest_from;
    if (jingles_due)
        bg_copy = band.p[active];
    tick = active_tick;
    mutex_unlock(&st_mutex);
    if (jingles_due)
        n_jingles = pick_jingles(&bg_copy);

    mutex_lock(&st_mutex);
    playlist_defer_sync(true);
    if (due && rest_from < rest_to && owned() && active_tick == tick)
    {
        q_editing = true;
        append(tune_keys + rest_from, tune_len + rest_from,
               rest_to - rest_from, n_jingles);
        rest_from = rest_to = 0;
        q_editing = false;
    }
    playlist_defer_sync(false);
    mutex_unlock(&st_mutex);
    playlist_sync(NULL);
    extend();
}

/* A batch for each preset with nothing live to join, joined part-way into
 * its first track and kept as what it had coming, so tuning in plays it
 * without drawing one then. Nearest the needle first, drawn from a copy outside
 * the lock so a tune never waits on it, and kept only if the preset is still
 * there and still waiting. Stopped for a computer taking the disk. */
static int prepare_from;

static void prepare(void)
{
    uint32_t tried = 0;
    unsigned long into;

    /* The moods' pools first, which make each mood's batch quick to draw:
     * nothing when they are current */
    sound_mix_pools_make();
    while (!usb_host_wants_storage())
    {
        struct preset *p;
        int i, best = -1, count, freq;

        stand_aside();
        freq = prepare_from;
        mutex_lock(&st_mutex);
        for (i = 0; i < band.count; i++)
            if (!(tried & (1u << i)) && i != active
                && live_point(&band.p[i], &into) < 0
                && (best < 0 || abs(band.p[i].freq - freq)
                                < abs(band.p[best].freq - freq)))
                best = i;
        if (best < 0 || now_secs() == 0)
        {
            save_held();
            mutex_unlock(&st_mutex);
            look_ahead();
            return;
        }
        tried |= 1u << best;
        checkpoint();
        bg_copy = band.p[best];
        mutex_unlock(&st_mutex);

        count = build_with(&bg_copy, bg_keys, bg_len, bg_excl, bg_who);

        mutex_lock(&st_mutex);
        p = &band.p[best];
        if (count > 0 && best < band.count && best != active
            && p->kind == bg_copy.kind && p->id == bg_copy.id
            && live_point(p, &into) < 0)
        {
            p->live.n = MIN(count, LIVE_MAX);
            memcpy(p->live.keys, bg_keys, p->live.n * sizeof(bg_keys[0]));
            memcpy(p->live.len, bg_len, p->live.n * sizeof(bg_len[0]));
            into = (unsigned long)bg_len[0] / 100
                   * (JOIN_FROM + rand() % (JOIN_TO - JOIN_FROM));
            p->live.began = (uint32_t)(now_secs() - into / 1000);
        }
        mutex_unlock(&st_mutex);
        yield();
    }
}

static void stations_event(const struct queue_event *ev)
{
    if (ev->id == STATIONS_EVENT_EXTEND)
        extend();
    else if (ev->id == STATIONS_EVENT_PREPARE)
        prepare();
    else if (ev->id == STATIONS_EVENT_REST)
        add_rest();
    else if (ev->id == STATIONS_EVENT_SYNC)
        after_tune();
}

static struct bg_task stations_task = {
    .name = "Stations",
    .handle_event = stations_event,
};

/* On the audio thread: nothing here may read the disk */
static void track_changed(unsigned short id, void *data)
{
    struct mp3entry *id3 = audio_current_track();

    (void)id;
    (void)data;
    if (!owned())
        return;
    /* A track joined part-way began that long ago */
    remember(id3);
    /* A tune's rest counts as added: it is on its way */
    if (q_n + rest_to - rest_from - (playing_index() + 1) <= BATCH_AHEAD
        && !bg_task_queued(&stations_task, STATIONS_EVENT_EXTEND))
        bg_task_post(&stations_task, STATIONS_EVENT_EXTEND);
}

void stations_needle(int freq)
{
    prepare_from = freq;
}

void stations_prepare(int freq)
{
    prepare_from = freq;
    /* The screen opening is drawn first */
    quiet_until = current_tick + QUIET_TICKS;
    if (!bg_task_queued(&stations_task, STATIONS_EVENT_PREPARE))
        bg_task_post(&stations_task, STATIONS_EVENT_PREPARE);
}

static void track_skipped(unsigned short id, void *data)
{
    struct mp3entry *id3 = audio_current_track();
    struct preset *p;

    (void)id;
    (void)data;
    if (!owned() || id3 == NULL || id3->elapsed >= SKIP_MS
        || stations_is_jingle(id3->path))
        return;
    p = &band.p[active];
    if (p->n_skips >= SKIPS_MAX)
    {
        memmove(&p->skips[0], &p->skips[1],
                (SKIPS_MAX - 1) * sizeof(p->skips[0]));
        p->n_skips = SKIPS_MAX - 1;
    }
    p->skips[p->n_skips++] = path_key(id3->path);
}

/** Editing the band **/

/* st_mutex held */
static void remove_held(int n)
{
    if (active == n)
        active = -1;
    else if (active > n)
        active--;
    memmove(&band.p[n], &band.p[n + 1],
            (band.count - n - 1) * sizeof(band.p[0]));
    band.count--;
    band.edited = 1;
    save_held();
}

void stations_remove(int n)
{
    mutex_lock(&st_mutex);
    if (n >= 0 && n < band.count)
        remove_held(n);
    mutex_unlock(&st_mutex);
}

/* A playlist deleted from the catalogue takes its station off the band.
 * Not while the catalogue cannot be read at all. st_mutex held. */
static void drop_lost_playlists(void)
{
    int i;

    mutex_lock(&pl_mutex);
    catalog_get_directory(pl_dir, sizeof(pl_dir));
    if (dir_exists(pl_dir))
        for (i = band.count - 1; i >= 0; i--)
            if (band.p[i].kind == STATION_PLAYLIST
                && !playlist_find(band.p[i].id))
                remove_held(i);
    mutex_unlock(&pl_mutex);
}

void stations_reset(void)
{
    mutex_lock(&st_mutex);
    band.edited = 0;
    band.commit = -1;
    mutex_unlock(&st_mutex);
    stations_load();
}

/* What could be added: All Music, Around the Clock, the moods the engine
 * can play, the decades with frequencies and the genres the lists offer --
 * less what is already on the band */
struct cand
{
    uint8_t  kind;
    uint32_t id;
    char     name[32];          /* a playlist's */
};
static struct cand addable[2 + MOOD_COUNT + DECADE_COUNT + GENRE_COUNT
                           + PLAYLISTS_MAX];
static int n_addable;

int stations_find(int kind, uint32_t id)
{
    return find_in(band.p, band.count, kind, id);
}

uint32_t stations_playlist_id(const char *file)
{
    return playlist_id(file);
}

int stations_find_playlist(const char *file)
{
    int n;

    init_once();
    mutex_lock(&st_mutex);
    load_held();
    n = stations_find(STATION_PLAYLIST, playlist_id(file));
    mutex_unlock(&st_mutex);
    return n;
}

static void offer(int kind, uint32_t id)
{
    if (stations_find(kind, id) < 0 && n_addable < (int)ARRAYLEN(addable))
    {
        addable[n_addable].kind = (uint8_t)kind;
        addable[n_addable++].id = id;
    }
}

static bool offer_playlist(const char *file, void *data)
{
    int before = n_addable;

    (void)data;
    offer(STATION_PLAYLIST, playlist_id(file));
    if (n_addable > before)
        station_name_of(file, addable[before].name,
                      sizeof(addable[before].name));
    return n_addable < (int)ARRAYLEN(addable);
}

int stations_addable_find(int kind, uint32_t id)
{
    int i;

    if (band.count >= STATIONS_MAX)
        return -2;
    stations_addable();
    for (i = 0; i < n_addable; i++)
        if (addable[i].kind == kind && addable[i].id == id)
            return i;
    return -1;
}

int stations_addable(void)
{
    bool engine = global_settings.playlist_engine && sound_index_exists();
    int i, which;

    n_addable = 0;
    if (band.count >= STATIONS_MAX)
        return 0;
    offer(STATION_ALL, 0);
    if (engine)
    {
        offer(STATION_CLOCK, 0);
        for (i = 0; i < MOOD_COUNT; i++)
            offer(STATION_MOOD, (uint32_t)i);
    }
    for (i = 0; i < decade_genre_offer_count(DECADE_GENRE_DECADES); i++)
    {
        which = decade_genre_offer_at(DECADE_GENRE_DECADES, i);
        if (which >= DECADE_FIRST && which < DECADE_FIRST + DECADE_COUNT)
            offer(STATION_DECADE, (uint32_t)which);
    }
    for (i = 0; i < decade_genre_offer_count(DECADE_GENRE_GENRES); i++)
    {
        which = decade_genre_offer_at(DECADE_GENRE_GENRES, i);
        offer(STATION_GENRE, decade_genre_id(DECADE_GENRE_GENRES, which));
    }
    mutex_lock(&pl_mutex);
    playlists_each(offer_playlist, NULL);
    mutex_unlock(&pl_mutex);
    return n_addable;
}

void stations_addable_name(int n, char *buf, size_t size)
{
    char genre[32] = "";
    int which;

    if (addable[n].kind == STATION_PLAYLIST)
        strmemccpy(genre, addable[n].name, sizeof(genre));
    else if (addable[n].kind == STATION_GENRE
        && (which = decade_genre_which(DECADE_GENRE_GENRES,
                                       addable[n].id)) >= 0)
        decade_genre_name(DECADE_GENRE_GENRES, which, genre, sizeof(genre));
    kind_name(addable[n].kind, addable[n].id, genre, buf, size);
}

bool stations_add(int n)
{
    if (n < 0 || n >= n_addable || band.count >= STATIONS_MAX)
        return false;
    mutex_lock(&st_mutex);
    int kind = active >= 0 ? band.p[active].kind : -1;
    uint32_t id = active >= 0 ? band.p[active].id : 0;

    preset_set(&band.p[band.count], addable[n].kind, addable[n].id,
               band.count);
    if (addable[n].kind == STATION_PLAYLIST)
        strmemccpy(band.p[band.count].name, addable[n].name,
                   sizeof(band.p[0].name));
    band.count++;
    band.edited = 1;
    qsort(band.p, band.count, sizeof(band.p[0]), compare_freq);
    refind_active(kind, id);
    save_held();
    mutex_unlock(&st_mutex);
    return true;
}
