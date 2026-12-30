/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Playlists of one decade or one genre, drawn from the database.
 *
 * Neither needs the Playlist Engine: a decade is the year tag and a genre the
 * genre tag, both in the database's RAM copy. What the engine adds is the
 * order -- with an index, the tracks drawn are chained by how they sound.
 *
 * A decade or genre is offered only when it can fill a playlist: enough
 * tracks of a playable length, by enough artists that the artist rule can
 * hold. Working that out is one walk of the RAM copy, kept until the database
 * changes.
 *
 * Genres are told apart by their text with case folded and nothing else, so
 * "Rock" and "rock" are one genre and "Alt Rock" another. Spoken-word genres
 * are never music here, whatever the Segregate settings say.
 *
 * Parts, in order:
 *   - what the library holds: the survey
 *   - drawing a playlist, and the artist rule
 *   - playing it
 *   - the lists
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "general.h"
#include "file.h"
#include "lang.h"
#include "audio.h"
#include "timefuncs.h"
#include "settings/settings.h"
#include "database/tagcache.h"
#include "system/collate.h"
#include "database/db_spoken.h"
#include "database/sound_index.h"
#include "database/sound_mix.h"
#include "playlist/playlist.h"
#include "playlist/decade_genre.h"
#include "playlist/mix_menu.h"
#include "playlist/stations.h"
#include "system/activity.h"
#include "system/app_util.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "root_menu.h"

/* What it takes to be offered: this many tracks by this many artists. A
 * library under DG_SMALL asks for a share of itself instead, with a floor. */
#define DG_MIN_TRACKS    100
#define DG_MIN_ARTISTS   6
#define DG_SMALL         2000
#define DG_SMALL_PERCENT 5
#define DG_SMALL_FLOOR   40

/* Shorter tracks are intros and interludes, as in the engine's mixes */
#define DG_MIN_LENGTH_MS 90000

#define DG_FIRST_YEAR    1900
#define DG_DECADES       20

/* Distinct genre spellings counted at once. One first met after the table
 * fills is left out; the walk is in key order, which is no order at all, so
 * a large genre is met early. */
#define DG_GENRE_SLOTS   128

/* Tracks a playlist is drawn from: three for each it can hold, so the artist
 * rule has room to choose */
#define DG_POOL          (SOUND_MIX_MAX * 3)

#define DG_PER_ARTIST    2
#define DG_ARTIST_GAP    3

/** What the library holds: the survey **/

struct dg_bucket
{
    long     seek;          /* the genre's seek; -1 for an empty slot */
    uint32_t fold;          /* its text, case folded and hashed */
    int16_t  into;          /* the slot this spelling counts under */
    bool     untagged;      /* no genre: music, but no genre's */
    bool     spoken;        /* a book or podcast: not music */
    uint8_t  n_artists;     /* distinct, up to DG_MIN_ARTISTS */
    int      count;
    long     artists[DG_MIN_ARTISTS];
};

static struct dg_bucket genres[DG_GENRE_SLOTS];
static struct dg_bucket decades[DG_DECADES];

/* What qualifies: decade numbers ascending, genre slots by name */
static int16_t offer[2][DG_GENRE_SLOTS];
static int n_offer[2];

/* Tracks a decade or genre needed in the last survey */
static int least_tracks = DG_MIN_TRACKS;

static struct
{
    bool valid;
    int32_t commit;
    uint32_t generation;
} seen;

static uint32_t fold_text(const char *s)
{
    uint32_t h = 2166136261u;

    for (; *s != '\0'; s++)
    {
        char c = *s;

        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        h = (h ^ (uint8_t)c) * 16777619u;
    }
    return h;
}

static void bucket_add(struct dg_bucket *b, long artist, int count)
{
    int i;

    b->count += count;
    if (b->n_artists >= DG_MIN_ARTISTS)
        return;
    for (i = 0; i < b->n_artists; i++)
        if (b->artists[i] == artist)
            return;
    b->artists[b->n_artists++] = artist;
}

/* Point a spelling met for the first time at the slot already counting the
 * same text, if there is one: "Rock" and "rock" are one genre */
static void merge_spelling(struct dg_bucket *b)
{
    int j;

    for (j = 0; j < DG_GENRE_SLOTS; j++)
    {
        struct dg_bucket *t = &genres[j];

        if (t != b && t->seek >= 0 && !t->untagged && !t->spoken
            && t->into == j && t->fold == b->fold)
        {
            b->into = (int16_t)j;
            return;
        }
    }
}

/* The slot for a genre's seek, claimed if new; NULL once the table is full */
static struct dg_bucket *genre_slot(long seek)
{
    unsigned int h = (unsigned int)((unsigned long)seek * 2654435761u)
                     % DG_GENRE_SLOTS;
    char name[64];
    int n;

    for (n = 0; n < DG_GENRE_SLOTS; n++, h = (h + 1) % DG_GENRE_SLOTS)
    {
        struct dg_bucket *b = &genres[h];

        if (b->seek == seek)
            return b;
        if (b->seek >= 0)
            continue;

        b->seek = seek;
        b->into = (int16_t)h;
        b->untagged = !tagcache_seek_string(tag_genre, seek, name,
                                            sizeof(name));
        b->spoken = !b->untagged && db_spoken_is_spoken_genre(name);
        b->fold = b->untagged ? 0 : fold_text(name);
        if (!b->untagged && !b->spoken)
            merge_spelling(b);
        return b;
    }
    return NULL;
}

static bool genre_name(int slot, char *buf, size_t size)
{
    return tagcache_seek_string(tag_genre, genres[slot].seek, buf, size);
}

static int compare_genres(const void *a, const void *b)
{
    char na[64], nb[64];

    if (!genre_name(*(const int16_t *)a, na, sizeof(na)))
        na[0] = '\0';
    if (!genre_name(*(const int16_t *)b, nb, sizeof(nb)))
        nb[0] = '\0';
    return collate_cmp(na, nb);
}

/* The slot of the track at idx_id, or NULL for one no playlist here may hold:
 * too short, or spoken word. 'none' stands for a track that is music but has
 * no genre slot of its own -- untagged, or met after the table filled. */
static struct dg_bucket none_slot;

static struct dg_bucket *track_slot(int idx_id)
{
    struct dg_bucket *g;
    long len;

    if (!tagcache_entry_numeric(idx_id, tag_length, &len)
        || len < DG_MIN_LENGTH_MS)
        return NULL;
    g = genre_slot(tagcache_entry_seek(idx_id, tag_genre));
    if (g == NULL || g->untagged)
        return &none_slot;
    return g->spoken ? NULL : &genres[g->into];
}

static int decade_of(int idx_id)
{
    long year;

    if (!tagcache_entry_numeric(idx_id, tag_year, &year)
        || year < DG_FIRST_YEAR || year >= DG_FIRST_YEAR + 10 * DG_DECADES)
        return -1;
    return (int)(year - DG_FIRST_YEAR) / 10;
}

static bool qualifies(const struct dg_bucket *b, int least)
{
    return b->count >= least && b->n_artists >= DG_MIN_ARTISTS;
}

/* The tables and the pool are shared by the lists, on the UI thread, and a
 * station's extension, on the background thread, so whoever comes second
 * waits. Recursive, as Rockbox mutexes are. */
static struct mutex dg_mutex;
static bool dg_mutex_ready;

static void dg_lock(void)
{
    /* Threads here are cooperative, so nothing runs between the test and
     * the set */
    if (!dg_mutex_ready)
    {
        mutex_init(&dg_mutex);
        dg_mutex_ready = true;
    }
    mutex_lock(&dg_mutex);
}

static bool survey_held(void)
{
    int least, total = 0, slots, n, idx_id, d;
    struct dg_bucket *g;
    uint64_t key;

    if (!tagcache_is_in_ram())
        return false;
    if (seen.valid && seen.commit == tagcache_commit_id()
        && seen.generation == tagcache_generation())
        return true;

    memset(genres, 0, sizeof(genres));
    memset(decades, 0, sizeof(decades));
    for (n = 0; n < DG_GENRE_SLOTS; n++)
        genres[n].seek = -1;

    cpu_boost(true);
    slots = tagcache_path_slots();
    for (n = 0; n < slots; n++)
    {
        if ((n & 255) == 0)
            yield();
        if (!tagcache_path_slot(n, &key, &idx_id) || idx_id < 0)
            continue;

        g = track_slot(idx_id);
        if (g == NULL)
            continue;

        long artist = tagcache_entry_seek(idx_id, tag_artist);

        total++;
        if ((d = decade_of(idx_id)) >= 0)
            bucket_add(&decades[d], artist, 1);
        if (g != &none_slot)
            bucket_add(g, artist, 1);
    }
    cpu_boost(false);

    least = DG_MIN_TRACKS;
    if (total < DG_SMALL)
        least = MAX(DG_SMALL_FLOOR, total * DG_SMALL_PERCENT / 100);
    least_tracks = least;

    n_offer[DECADE_GENRE_DECADES] = 0;
    for (d = 0; d < DG_DECADES; d++)
        if (qualifies(&decades[d], least))
            offer[DECADE_GENRE_DECADES][n_offer[DECADE_GENRE_DECADES]++] = d;

    n_offer[DECADE_GENRE_GENRES] = 0;
    for (n = 0; n < DG_GENRE_SLOTS; n++)
    {
        g = &genres[n];
        if (g->seek >= 0 && g->into == n && !g->untagged && !g->spoken
            && qualifies(g, least))
            offer[DECADE_GENRE_GENRES][n_offer[DECADE_GENRE_GENRES]++] = n;
    }
    qsort(offer[DECADE_GENRE_GENRES], n_offer[DECADE_GENRE_GENRES],
          sizeof(int16_t), compare_genres);

    seen.valid = true;
    seen.commit = tagcache_commit_id();
    seen.generation = tagcache_generation();
    return true;
}

static bool survey(void)
{
    bool ok;

    dg_lock();
    ok = survey_held();
    mutex_unlock(&dg_mutex);
    return ok;
}

bool decade_genre_offered(int kind)
{
    return survey() && n_offer[kind] > 0;
}

/** Drawing a playlist, and the artist rule **/

struct dg_pick
{
    uint64_t key;
    uint32_t who;           /* the artist's seek plus one */
    int32_t  len;           /* ms */
};

static struct dg_pick pool[DG_POOL];
static uint8_t taken[DG_POOL];

/* The draw's own sequence, under dg_mutex. Not rand(): the walk yields, and
 * another thread's rand() would take from a sequence seeded to repeat. */
static uint32_t draw_state;

static void draw_seed(unsigned int seed)
{
    draw_state = (seed * 0x9e3779b9u) ^ 0x85a308d3u;
    if (draw_state == 0)
        draw_state = 1;     /* xorshift stays at zero */
}

static int draw_rand(void)
{
    draw_state ^= draw_state << 13;
    draw_state ^= draw_state >> 17;
    draw_state ^= draw_state << 5;
    return (int)(draw_state >> 1);
}

/* Whether pool[i] keeps the artist rule after the 'n' already in 'order':
 * nobody within DG_ARTIST_GAP of their last track, and nobody past 'cap' in
 * all */
static bool artist_ok(const int16_t *order, int n, int i, int cap)
{
    uint32_t who = pool[i].who;
    int j, used = 0;

    for (j = n - 1; j >= 0 && j >= n - DG_ARTIST_GAP; j--)
        if (pool[order[j]].who == who)
            return false;
    for (j = 0; j < n; j++)
        if (pool[order[j]].who == who)
            used++;
    return used < cap;
}

/* Whether a station refuses the track: one of its own recent tracks, or one
 * played inside its memory */
static bool refused(const struct sound_mix_out *rules, uint64_t key,
                    int idx_id)
{
    long played;
    int i;

    if (rules == NULL)
        return false;
    for (i = 0; i < rules->n_excl; i++)
        if (rules->excl[i] == key)
            return true;
    return tagcache_entry_numeric(idx_id, tag_lastplayed, &played)
           && played > rules->played_floor;
}

/* Whether the track at idx_id, of genre slot 'g', belongs to decade or genre
 * 'which' of 'kind' */
static bool belongs(int kind, int which, int idx_id,
                    const struct dg_bucket *g)
{
    switch (kind)
    {
    case DECADE_GENRE_DECADES:
        return decade_of(idx_id) == which;
    case DECADE_GENRE_GENRES:
        return g == &genres[which];
    default:
        return true;
    }
}

/* A third kind beside decades and genres, for draw() alone: the tracks of a
 * set of keys, sorted, which are taken whatever their length or genre */
#define DG_SET 3
static const uint64_t *set_keys;
static int set_n;

static bool in_set(uint64_t key)
{
    int lo = 0, hi = set_n - 1;

    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;

        if (set_keys[mid] == key)
            return true;
        if (set_keys[mid] < key)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return false;
}

/* Draw up to 'want' tracks of decade or genre slot 'which' -- or of all the
 * music, or of the set -- into keys[], who[] and len[], refusing what
 * 'rules' refuses where given. A reservoir sample of the whole library, so every track that
 * qualifies is as likely as any other; then taken in that random order under
 * the artist rule. The cap on each artist is raised, a track at a time, only
 * for a playlist that cannot be filled under it -- a genre held by few
 * artists -- so the extra tracks are shared out rather than going to whoever
 * the shuffle put first. */
static int draw(int kind, int which, uint64_t *keys, uint32_t *who,
                int32_t *len, int want, const struct sound_mix_out *rules)
{
    static int16_t order[SOUND_MIX_MAX];
    int slots = tagcache_path_slots();
    int held = 0, seen_n = 0, n, i, idx_id;
    int cap = DG_PER_ARTIST;
    uint64_t key;

    cpu_boost(true);
    for (n = 0; n < slots; n++)
    {
        struct dg_bucket *g;

        if ((n & 255) == 0)
            yield();
        if (!tagcache_path_slot(n, &key, &idx_id) || idx_id < 0)
            continue;
        if (kind == DG_SET)
        {
            if (!in_set(key))
                continue;
            g = &none_slot;
        }
        else if ((g = track_slot(idx_id)) == NULL)
            continue;
        if (!belongs(kind, which, idx_id, g) || refused(rules, key, idx_id))
            continue;

        i = seen_n < DG_POOL ? seen_n : draw_rand() % (seen_n + 1);
        seen_n++;
        if (i >= DG_POOL)
            continue;
        if (i == held)
            held++;
        long ms = 0;

        tagcache_entry_numeric(idx_id, tag_length, &ms);
        pool[i].key = key;
        pool[i].who = (uint32_t)tagcache_entry_seek(idx_id, tag_artist) + 1;
        pool[i].len = (int32_t)ms;
    }
    cpu_boost(false);

    /* The reservoir keeps its first entries in library order until they are
     * displaced, so it is shuffled before it is read in order */
    for (i = held - 1; i > 0; i--)
    {
        int j = draw_rand() % (i + 1);
        struct dg_pick t = pool[i];

        pool[i] = pool[j];
        pool[j] = t;
    }

    memset(taken, 0, sizeof(taken));
    n = 0;
    while (n < want)
    {
        for (i = 0; i < held; i++)
            if (!taken[i] && artist_ok(order, n, i, cap))
                break;
        if (i < held)
        {
            taken[i] = 1;
            order[n++] = (int16_t)i;
        }
        else if (cap < want)
            cap++;
        else
            break;
    }

    for (i = 0; i < n; i++)
    {
        keys[i] = pool[order[i]].key;
        who[i] = pool[order[i]].who;
        if (len != NULL)
            len[i] = pool[order[i]].len;
    }
    return n;
}

/* Seed the draw so that Decades and Genres repeat as their setting says.
 * Predictable and Weekly mix in which list and which row, or every decade
 * would draw from the same sequence. Weekly changes on the day the Weekly
 * moods do -- see mix_vary_begin() in database/sound_mix.c. dg_mutex held. */
static void seed(int kind, int which)
{
    unsigned int row = (unsigned int)(kind * DG_GENRE_SLOTS + which + 1);
    struct tm *tm;

    switch (global_settings.decade_genre_playlist)
    {
    case MIX_VARY_PREDICTABLE:
        draw_seed(row);
        break;

    case MIX_VARY_WEEKLY:
        tm = get_time();
        draw_seed(row * 7919u + (valid_time(tm)
                                 ? (unsigned)(tm->tm_year * 53
                                              + tm->tm_yday / 7)
                                 : 1u));
        break;

    default:
        draw_seed(prng_newseed());
        break;
    }
}

/** Playing it **/

static bool path_of(struct tagcache_search *tcs, uint64_t key, char *path,
                    size_t size)
{
    int idx_id = tagcache_find_key(key);

    return idx_id >= 0
           && tagcache_retrieve(tcs, idx_id, tag_filename, path, size);
}

/* UI thread, never re-entered: its buffers are static, off the main stack */
static bool start(const uint64_t *keys, int n)
{
    struct playlist_insert_context context;
    static struct tagcache_search tcs;
    static char path[MAX_PATH];
    int i, added = 0;

    if (!tagcache_search(&tcs, tag_filename))
        return false;
    /* The playlist is replaced only once there is a track to put in it */
    for (i = 0; i < n && !path_of(&tcs, keys[i], path, sizeof(path)); i++)
        ;
    if (i == n || playlist_create(NULL, NULL) < 0)
    {
        tagcache_search_finish(&tcs);
        return false;
    }

    if (playlist_insert_context_create(NULL, &context, PLAYLIST_INSERT_LAST,
                                       false, false) >= 0)
    {
        /* 'path' already holds keys[i]'s */
        for (; i < n; i++)
        {
            if (added > 0 && !path_of(&tcs, keys[i], path, sizeof(path)))
                continue;
            if (playlist_insert_context_add(&context, path) < 0)
                break;
            added++;
        }
    }
    /* create() keeps the playlist lock even when it fails */
    playlist_insert_context_release(&context);
    tagcache_search_finish(&tcs);

    if (added == 0)
        return false;
    playlist_start(0, 0, 0);
    return true;
}

int decade_genre_keys(int kind, int which, uint64_t *keys, uint32_t *who)
{
    int want = MIN(MAX(global_settings.decade_genre_length, 1),
                   SOUND_MIX_MAX);
    int n;

    dg_lock();
    seed(kind, which);
    n = draw(kind, which, keys, who, NULL, want, NULL);
    mutex_unlock(&dg_mutex);

    if (n > 1 && global_settings.playlist_engine && sound_index_exists())
        sound_mix_order_keys(keys, who, n);
    return n;
}

/* The list slot 'which' of 'kind' plays, into keys[SOUND_MIX_MAX] in
 * running order: how many */
static int build(int kind, int which, uint64_t *keys)
{
    static uint32_t who[SOUND_MIX_MAX];

    return decade_genre_keys(kind, which, keys, who);
}

/* Build slot 'which' of 'kind' and start it. False, having said why, when it
 * could not be. */
static bool play(int kind, int which)
{
    static uint64_t keys[SOUND_MIX_MAX];
    int n;

    if (global_settings.party_mode && audio_status())
    {
        splash(HZ, ID2P(LANG_PARTY_MODE));
        return false;
    }

    if (!survey())
    {
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
        return false;
    }

    splash(0, ID2P(LANG_WAIT));
    n = build(kind, which, keys);

    if (n > 0 && !warn_on_pl_erase())
        return false;

    if (n == 0 || !start(keys, n))
    {
        splash(HZ * 2, ID2P(LANG_SOUND_MIX_FAILED));
        return false;
    }
    return true;
}

/** The lists **/

static const char *get_name(int n, void *data, char *buffer, size_t size)
{
    int kind = (intptr_t)data;

    if (!decade_genre_name(kind, offer[kind][n], buffer, size))
        buffer[0] = '\0';
    return buffer;
}

/* The row Select was held on, for its menu once the list has closed */
static int held = -1;

static int pick_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_CONTEXT)
    {
        held = gui_synclist_get_sel_pos(lists);
        return ACTION_STD_CANCEL;
    }
    return action;
}

struct dg_choice
{
    int kind;
    int which;
};

static int build_for_save(void *data, uint64_t *keys)
{
    const struct dg_choice *c = data;

    return survey() ? build(c->kind, c->which, keys) : 0;
}

/* Holding Select on row 'n' of the list of 'kind'. True when USB took
 * over. */
static bool row_menu(int kind, int n)
{
    struct dg_choice c = { kind, offer[kind][n] };
    char name[32];

    get_name(n, (void *)(intptr_t)kind, name, sizeof(name));
    return mix_menu(name, kind == DECADE_GENRE_DECADES ? STATION_DECADE
                                                       : STATION_GENRE,
                    decade_genre_id(kind, c.which),
                    global_settings.decade_genre_playlist, build_for_save,
                    &c);
}

int decade_genre_pick(int kind)
{
    struct simplelist_info info;
    int ret = GO_TO_PREVIOUS;
    int selection = 0;

    if (!survey())
    {
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
        return GO_TO_PREVIOUS;
    }

    /* Choosing one of a list of options, as the Moods list is */
    push_current_activity(ACTIVITY_OPTIONSELECT);

    for (;;)
    {
        int32_t commit = tagcache_commit_id();

        simplelist_info_init(&info,
                             str(kind == DECADE_GENRE_DECADES ? LANG_DECADES
                                                              : LANG_GENRES),
                             n_offer[kind], (void *)(intptr_t)kind);
        info.get_name = get_name;
        info.action_callback = pick_action;
        info.wps_on_play = true;
        info.selection = selection;

        held = -1;
        if (simplelist_show_list(&info))
        {
            ret = GO_TO_ROOT;
            break;
        }
        if (info.selection == -2)
        {
            ret = GO_TO_WPS;
            break;
        }
        if (held >= 0)
            info.selection = held;
        else if (info.selection < 0)
            break;

        /* What the list showed was numbered under the database as it was */
        if (commit != tagcache_commit_id())
        {
            splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
            survey();
            if (n_offer[kind] == 0)
                break;
            selection = 0;
            continue;
        }
        if (held >= 0)
        {
            if (row_menu(kind, held))
            {
                ret = GO_TO_ROOT;
                break;
            }
            selection = held;
            continue;
        }
        if (play(kind, offer[kind][info.selection]))
        {
            ret = GO_TO_WPS;
            break;
        }
        selection = info.selection;
    }

    pop_current_activity();
    return ret;
}

/** For the stations **/

uint32_t decade_genre_id(int kind, int which)
{
    return kind == DECADE_GENRE_GENRES ? genres[which].fold
                                       : (uint32_t)which;
}

int decade_genre_which(int kind, uint32_t id)
{
    int n;

    if (kind != DECADE_GENRE_GENRES)
        return (int)id < DG_DECADES ? (int)id : -1;
    if (!survey())
        return -1;
    for (n = 0; n < DG_GENRE_SLOTS; n++)
        if (genres[n].seek >= 0 && genres[n].into == n && !genres[n].untagged
            && !genres[n].spoken && genres[n].fold == id)
            return n;
    return -1;
}

bool decade_genre_name(int kind, int which, char *buf, size_t size)
{
    if (kind == DECADE_GENRE_DECADES)
    {
        snprintf(buf, size, str(LANG_DECADE_NAME),
                 DG_FIRST_YEAR + 10 * which);
        return true;
    }
    return which >= 0 && which < DG_GENRE_SLOTS && genre_name(which, buf, size);
}

int decade_genre_first_year(int which)
{
    return DG_FIRST_YEAR + 10 * which;
}

int decade_genre_offer_count(int kind)
{
    return survey() ? n_offer[kind] : 0;
}

int decade_genre_offer_at(int kind, int n)
{
    return offer[kind][n];
}

int decade_genre_least(void)
{
    return least_tracks;
}

bool decade_genre_track(int idx_id, int *decade, int *genre)
{
    struct dg_bucket *g;
    bool music;

    dg_lock();
    g = survey_held() ? track_slot(idx_id) : NULL;
    music = g != NULL;
    if (music)
    {
        *decade = decade_of(idx_id);
        *genre = g == &none_slot ? -1 : (int)(g - genres);
    }
    mutex_unlock(&dg_mutex);
    return music;
}

int decade_genre_station(int kind, int which, int want,
                         struct sound_mix_out *out)
{
    int n;

    dg_lock();
    draw_seed(prng_newseed());
    n = survey_held() ? draw(kind, which, out->keys, out->who, out->len_ms,
                             MIN(want, SOUND_MIX_MAX), out)
                      : 0;
    mutex_unlock(&dg_mutex);
    return n;
}

int decade_genre_station_set(const uint64_t *set, int set_count, int want,
                             struct sound_mix_out *out)
{
    int n;

    dg_lock();
    set_keys = set;
    set_n = set_count;
    n = decade_genre_station(DG_SET, 0, want, out);
    set_keys = NULL;
    set_n = 0;
    mutex_unlock(&dg_mutex);
    return n;
}

