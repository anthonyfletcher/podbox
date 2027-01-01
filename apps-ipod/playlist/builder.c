/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Playlists built from rules over the library: a list of rules matched as
 * All or Any, where a rule may be a group of rules with its own All or Any.
 *
 * A built playlist is an ordinary .m3u8 in the playlist catalogue whose
 * rules head it as comment lines, so everything that plays a saved playlist
 * plays it, and every reader of a playlist skips the rules. Working one out
 * is one walk of the database's RAM copy, as Decades and Genres are.
 *
 * Text values are kept as text, not database offsets, so a rule outlives a
 * rebuild of the database, and are told apart with case folded: "Rock" and
 * "rock" are one value.
 *
 * Parts, in order:
 *   - the rules: values, describing them
 *   - the walk: matching, counting, the values list
 *   - choosing and writing
 *   - the file's header: reading it, changing it
 *   - keeping built playlists up to date
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "pathfuncs.h"
#include "string-extra.h"
#include "lang.h"
#include "timefuncs.h"
#include "settings/settings.h"
#include "database/tagcache.h"
#include "database/db_spoken.h"
#include "database/path_key.h"
#include "database/sound_mix.h"
#include "system/collate.h"
#include "system/bg_task.h"
#include "system/strutil.h"
#include "playlist/playlist.h"
#include "playlist/catalog.h"
#include "playlist/builder.h"
#include "widgets/yesno.h"

/* Tracks a playlist holds at most: as many as a playlist may load */
#define TRACKS_MAX       10000
/* Distinct values the values list holds */
#define VALUES_MAX       4096
/* Value folds of all of a playlist's rules, while it is matched */
#define FOLDS_MAX        (BUILDER_POOL / 2)
/* Remembered seek-to-fold answers, direct mapped */
#define MEMO_SLOTS       1024
#define HEADER_LINE      2304
#define FIRST_YEAR       1900
#define DECADES          20
#define DAY_SECS         86400UL

static const uint8_t field_tag[] = {
    tag_genre, tag_artist, tag_albumartist, tag_album, tag_composer,
    tag_grouping,
};

static const char *const field_word[BUILDER_FIELDS] = {
    "genre", "artist", "albumartist", "album", "composer", "grouping",
    "decade", "year", "rating", "playcount", "length", "added",
};
static const char *const op_word[BUILDER_OPS] = {
    "is", "isnot", "before", "after", "between", "atleast", "atmost",
    "shorter", "longer", "within", "notwithin",
};
static const char *const choose_word[BUILDER_CHOOSES] = {
    "random", "mostplayed", "leastrecent", "recentlyadded", "highestrated",
};

/* The walk's buffers are shared by the screens, on the UI thread, and the
 * update, on the background thread, so whoever comes second waits */
static struct mutex br_mutex;
/* parse_header()'s line alone: reading a header never waits for a walk, as
 * a file is replaced whole, never written in place */
static struct mutex hdr_mutex;

/** The rules **/

void builder_clear(struct builder_playlist *pl)
{
    memset(pl, 0, sizeof(*pl));
    pl->update = true;
    pl->spoken_out = true;
}

const char *builder_value(const struct builder_playlist *pl,
                          const struct builder_rule *r, int i)
{
    const char *s = pl->pool + r->vals;

    while (i-- > 0)
        s += strlen(s) + 1;
    return s;
}

/* Every rule of the playlist, the groups' too, for walking the pool */
static int all_rules(struct builder_playlist *pl, struct builder_rule **out)
{
    int n = 0, i, g;

    for (i = 0; i < pl->top.n; i++)
        out[n++] = &pl->top.r[i];
    for (g = 0; g < BUILDER_GROUPS; g++)
        if (pl->groups[g].used)
            for (i = 0; i < pl->groups[g].n; i++)
                out[n++] = &pl->groups[g].r[i];
    return n;
}

/* Rewrite the pool with rule 'r' given 'vals' and every other rule its own */
bool builder_set_values(struct builder_playlist *pl, struct builder_rule *r,
                        const char *const *vals, int n)
{
    static char pool[BUILDER_POOL];
    static uint16_t start[BUILDER_LIST_MAX * (1 + BUILDER_GROUPS)];
    static struct builder_rule *rules[BUILDER_LIST_MAX * (1 + BUILDER_GROUPS)];
    int count = all_rules(pl, rules), used = 0, i, j;

    if (n > BUILDER_VALUES_MAX)
        return false;
    /* Into a copy first, so a pool that would overflow changes nothing */
    for (i = 0; i < count; i++)
    {
        struct builder_rule *x = rules[i];
        bool mine = x == r;
        int nv = mine ? n : x->n_vals;

        start[i] = (uint16_t)used;
        if (!mine && !builder_has_values(x->field))
            continue;
        for (j = 0; j < nv; j++)
        {
            const char *v = mine ? vals[j] : builder_value(pl, x, j);
            size_t len = strlen(v) + 1;

            if (used + len > sizeof(pool))
                return false;
            memcpy(pool + used, v, len);
            used += len;
        }
    }
    for (i = 0; i < count; i++)
    {
        if (rules[i] == r)
            r->n_vals = (uint8_t)n;
        else if (!builder_has_values(rules[i]->field))
            continue;
        rules[i]->vals = start[i];
    }
    memcpy(pl->pool, pool, used);
    pl->pool_used = (uint16_t)used;
    return true;
}

int builder_new_group(struct builder_playlist *pl)
{
    int g;

    for (g = 0; g < BUILDER_GROUPS; g++)
        if (!pl->groups[g].used)
        {
            memset(&pl->groups[g], 0, sizeof(pl->groups[g]));
            pl->groups[g].used = true;
            pl->groups[g].any = true;
            return g;
        }
    return -1;
}

void builder_remove(struct builder_playlist *pl, struct builder_list *l,
                    int n)
{
    struct builder_rule *r = &l->r[n];

    if (r->field == BUILDER_GROUP && r->group >= 0)
    {
        struct builder_list *g = &pl->groups[r->group];

        while (g->n > 0)
            builder_remove(pl, g, g->n - 1);
        g->used = false;
    }
    else if (builder_has_values(r->field) && r->n_vals > 0)
        builder_set_values(pl, r, NULL, 0);
    memmove(&l->r[n], &l->r[n + 1], (l->n - n - 1) * sizeof(l->r[0]));
    l->n--;
}

/* Describing them */

static const char *field_name(int field)
{
    static const int16_t ids[BUILDER_FIELDS] = {
        LANG_ID3_GENRE, LANG_ID3_ARTIST, LANG_ID3_ALBUMARTIST,
        LANG_ID3_ALBUM, LANG_ID3_COMPOSER, LANG_ID3_GROUPING,
        LANG_BUILDER_DECADE, LANG_ID3_YEAR, LANG_BUILDER_RATING,
        LANG_BUILDER_PLAY_COUNT, LANG_ID3_LENGTH, LANG_BUILDER_ADDED,
    };

    return str(ids[field]);
}

void builder_field_name(int field, char *buf, size_t size)
{
    strlcpy(buf, field_name(field), size);
}

void builder_stars(int rating, char *buf, size_t size)
{
    if (rating & 1)
        snprintf(buf, size, "%d.5", rating / 2);
    else
        snprintf(buf, size, "%d", rating / 2);
}

void builder_value_text(const struct builder_playlist *pl,
                        const struct builder_rule *r, int i, char *buf,
                        size_t size)
{
    const char *v = builder_value(pl, r, i);

    if (r->field == BUILDER_DECADE)
        snprintf(buf, size, "%ss", v);
    else
        strlcpy(buf, v, size);
}

static void describe_values(const struct builder_playlist *pl,
                            const struct builder_rule *r, char *buf,
                            size_t size)
{
    char v[64];
    int i;

    buf[0] = '\0';
    for (i = 0; i < r->n_vals; i++)
    {
        if (i > 0)
        {
            strlcat(buf, " ", size);
            strlcat(buf, str(LANG_BUILDER_OR), size);
            strlcat(buf, " ", size);
        }
        builder_value_text(pl, r, i, v, sizeof(v));
        strlcat(buf, v, size);
    }
}

/* Whether a rule after the first starts in lower case when rules are joined
 * into a sentence: not in a language that capitalises nouns */
static bool join_lower(void)
{
    return str(LANG_BUILDER_LOWER_CASE)[0] == 'y';
}

static void describe_group(const struct builder_playlist *pl,
                           const struct builder_list *g, char *buf,
                           size_t size)
{
    char one[96];
    int i;

    buf[0] = '\0';
    for (i = 0; i < g->n; i++)
    {
        if (i > 0)
        {
            strlcat(buf, " ", size);
            strlcat(buf, str(g->any ? LANG_BUILDER_OR : LANG_BUILDER_AND),
                    size);
            strlcat(buf, " ", size);
        }
        builder_describe(pl, &g->r[i], one, sizeof(one));
        /* Lower case after the first: "Rated 4 or more or never played" */
        if (i > 0 && join_lower() && one[0] >= 'A' && one[0] <= 'Z')
            one[0] += 'a' - 'A';
        strlcat(buf, one, size);
    }
}

void builder_describe(const struct builder_playlist *pl,
                      const struct builder_rule *r, char *buf, size_t size)
{
    static char vals[256];
    const char *name;
    char a[16];

    if (r->field == BUILDER_GROUP)
    {
        describe_group(pl, &pl->groups[r->group], buf, size);
        return;
    }
    name = field_name(r->field);
    if (builder_has_values(r->field))
    {
        describe_values(pl, r, vals, sizeof(vals));
        snprintf(buf, size, str(r->op == BUILDER_ISNOT
                                ? LANG_BUILDER_RULE_IS_NOT
                                : LANG_BUILDER_RULE_IS), name, vals);
        return;
    }
    if (r->field == BUILDER_RATING)
        builder_stars(r->a, a, sizeof(a));
    else
        snprintf(a, sizeof(a), "%ld", (long)r->a);
    switch (r->op)
    {
    case BUILDER_BEFORE:
        snprintf(buf, size, str(LANG_BUILDER_RULE_BEFORE), name, a);
        break;
    case BUILDER_AFTER:
        snprintf(buf, size, str(LANG_BUILDER_RULE_AFTER), name, a);
        break;
    case BUILDER_BETWEEN:
        snprintf(buf, size, str(LANG_BUILDER_RULE_BETWEEN), name,
                 (int)r->a, (int)r->b);
        break;
    case BUILDER_ATLEAST:
        snprintf(buf, size, str(LANG_BUILDER_RULE_ATLEAST), name, a);
        break;
    case BUILDER_ATMOST:
        snprintf(buf, size, str(LANG_BUILDER_RULE_ATMOST), name, a);
        break;
    case BUILDER_SHORTER:
        snprintf(buf, size, str(LANG_BUILDER_RULE_SHORTER), (int)r->a);
        break;
    case BUILDER_LONGER:
        snprintf(buf, size, str(LANG_BUILDER_RULE_LONGER), (int)r->a);
        break;
    case BUILDER_WITHIN:
        snprintf(buf, size, str(LANG_BUILDER_RULE_WITHIN), (int)r->a);
        break;
    case BUILDER_NOTWITHIN:
        snprintf(buf, size, str(LANG_BUILDER_RULE_NOTWITHIN), (int)r->a);
        break;
    default:
        if (r->field == BUILDER_PLAYCOUNT && r->a == 0)
            strlcpy(buf, str(LANG_BUILDER_NEVER_PLAYED), size);
        else
            snprintf(buf, size, str(LANG_BUILDER_RULE_IS), name, a);
        break;
    }
}

void builder_sentence(const struct builder_playlist *pl, char *buf,
                      size_t size)
{
    static char one[256];
    int i;

    buf[0] = '\0';
    for (i = 0; i < pl->top.n; i++)
    {
        if (i > 0)
        {
            strlcat(buf, i == pl->top.n - 1 ? " " : ", ", size);
            if (i == pl->top.n - 1)
            {
                strlcat(buf, str(pl->top.any ? LANG_BUILDER_OR
                                             : LANG_BUILDER_AND), size);
                strlcat(buf, " ", size);
            }
        }
        builder_describe(pl, &pl->top.r[i], one, sizeof(one));
        if (i > 0 && join_lower() && one[0] >= 'A' && one[0] <= 'Z')
            one[0] += 'a' - 'A';
        strlcat(buf, one, size);
    }
    if (pl->top.n > 0)
        strlcat(buf, ". ", size);
    if (pl->limit == BUILDER_SONGS)
        snprintf(one, sizeof(one), str(LANG_BUILDER_LIMIT_SONGS),
                 pl->limit_n);
    else if (pl->limit == BUILDER_HOURS)
        snprintf(one, sizeof(one), str(LANG_BUILDER_LIMIT_HOURS),
                 pl->limit_n);
    else
        strlcpy(one, str(LANG_BUILDER_ALL_SONGS), sizeof(one));
    strlcat(buf, one, size);
    strlcat(buf, ", ", size);
    strlcat(buf, builder_choose_name(pl->choose), size);
    strlcat(buf, ".", size);
}

const char *builder_choose_name(int choose)
{
    static const int16_t ids[BUILDER_CHOOSES] = {
        LANG_RANDOM, LANG_BUILDER_MOST_PLAYED, LANG_BUILDER_LEAST_RECENT,
        LANG_RECENTLY_ADDED, LANG_BUILDER_HIGHEST_RATED,
    };

    return str(ids[choose]);
}

/** The walk **/

bool builder_offered(void)
{
    return tagcache_is_in_ram();
}

static unsigned long now_secs(void)
{
    struct tm *tm = get_time();

    return valid_time(tm) ? (unsigned long)mktime(tm) : 0;
}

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
    /* 0 is kept for a track with no value */
    return h ? h : 1;
}

static struct
{
    int32_t seek;
    uint32_t fold;
    int8_t tag;
} memo[MEMO_SLOTS];
static int32_t memo_commit = -1;
static uint32_t memo_generation;

/* The folded text of a tag's string, 0 for none. The memo is dropped when
 * the database changes, as the offsets do. */
static uint32_t seek_fold(int tag, long seek)
{
    static char text[256];
    unsigned int h;

    if (seek < 0)
        return 0;
    if (memo_commit != tagcache_commit_id()
        || memo_generation != tagcache_generation())
    {
        memset(memo, 0, sizeof(memo));
        memo_commit = tagcache_commit_id();
        memo_generation = tagcache_generation();
    }
    h = ((unsigned long)seek * 2654435761u + (unsigned)tag) % MEMO_SLOTS;
    if (memo[h].fold != 0 && memo[h].seek == seek && memo[h].tag == tag)
        return memo[h].fold;
    if (!tagcache_seek_string(tag, seek, text, sizeof(text)))
        return 0;
    memo[h].seek = (int32_t)seek;
    memo[h].tag = (int8_t)tag;
    memo[h].fold = fold_text(text);
    return memo[h].fold;
}

/* Whether a genre names spoken word, read from its text: the database's own
 * table of spoken genres is built a while after it loads */
static bool spoken_genre(long seek)
{
    static struct
    {
        int32_t seek;
        int8_t spoken;          /* 0 unknown, 1 music, 2 spoken */
    } cache[256];
    static int32_t cache_commit = -1;
    static uint32_t cache_generation;
    static char text[64];
    unsigned int h;

    if (seek < 0)
        return false;
    if (cache_commit != tagcache_commit_id()
        || cache_generation != tagcache_generation())
    {
        memset(cache, 0, sizeof(cache));
        cache_commit = tagcache_commit_id();
        cache_generation = tagcache_generation();
    }
    h = (unsigned long)seek * 2654435761u % ARRAYLEN(cache);
    if (cache[h].spoken == 0 || cache[h].seek != seek)
    {
        cache[h].seek = (int32_t)seek;
        cache[h].spoken = tagcache_seek_string(tag_genre, seek, text,
                                               sizeof(text))
                          && db_spoken_is_spoken_genre(text) ? 2 : 1;
    }
    return cache[h].spoken == 2;
}

/* The rules made ready to match: each value's fold, by where the rule's
 * values start in folds[] */
static uint32_t folds[FOLDS_MAX];
static int16_t fold_at[1 + BUILDER_GROUPS][BUILDER_LIST_MAX];
static unsigned long match_now;

static bool prepare_list(const struct builder_playlist *pl,
                         const struct builder_list *l, int which, int *used)
{
    int i, j;

    for (i = 0; i < l->n; i++)
    {
        const struct builder_rule *r = &l->r[i];

        fold_at[which][i] = (int16_t)*used;
        if (!builder_has_values(r->field))
            continue;
        if (*used + r->n_vals > FOLDS_MAX)
            return false;
        for (j = 0; j < r->n_vals; j++)
        {
            const char *v = builder_value(pl, r, j);

            folds[(*used)++] = r->field == BUILDER_DECADE
                               ? (uint32_t)atoi(v) : fold_text(v);
        }
    }
    return true;
}

static bool prepare(const struct builder_playlist *pl)
{
    int used = 0, g;

    match_now = now_secs();
    if (!prepare_list(pl, &pl->top, 0, &used))
        return false;
    for (g = 0; g < BUILDER_GROUPS; g++)
        if (pl->groups[g].used
            && !prepare_list(pl, &pl->groups[g], 1 + g, &used))
            return false;
    return true;
}

static long numeric(int idx_id, int tag)
{
    long v;

    return tagcache_entry_numeric(idx_id, tag, &v) ? v : 0;
}

static bool compare_op(long v, const struct builder_rule *r)
{
    switch (r->op)
    {
    case BUILDER_IS:      return v == r->a;
    case BUILDER_ISNOT:   return v != r->a;
    case BUILDER_BEFORE:
    case BUILDER_SHORTER: return v < r->a;
    case BUILDER_AFTER:
    case BUILDER_LONGER:  return v > r->a;
    case BUILDER_BETWEEN: return v >= MIN(r->a, r->b) && v <= MAX(r->a, r->b);
    case BUILDER_ATLEAST: return v >= r->a;
    case BUILDER_ATMOST:  return v <= r->a;
    default:              return false;
    }
}

static bool list_match(const struct builder_playlist *pl,
                       const struct builder_list *l, int which, int idx_id);

static bool rule_match(const struct builder_playlist *pl,
                       const struct builder_rule *r, const int16_t first,
                       int idx_id)
{
    uint32_t f;
    long v;
    int j;
    bool in = false;

    switch (r->field)
    {
    case BUILDER_GROUP:
        return list_match(pl, &pl->groups[r->group], 1 + r->group, idx_id);
    case BUILDER_DECADE:
        v = numeric(idx_id, tag_year);
        f = v >= FIRST_YEAR ? (uint32_t)(v / 10 * 10) : 0;
        for (j = 0; j < r->n_vals && !in; j++)
            in = folds[first + j] == f;
        return in != (r->op == BUILDER_ISNOT);
    case BUILDER_YEAR:
        v = numeric(idx_id, tag_year);
        return v > 0 && compare_op(v, r);
    case BUILDER_RATING:
        return compare_op(numeric(idx_id, tag_rating), r);
    case BUILDER_PLAYCOUNT:
        return compare_op(numeric(idx_id, tag_playcount), r);
    case BUILDER_LENGTH:
        v = numeric(idx_id, tag_length);
        return r->op == BUILDER_SHORTER ? v < r->a * 60000L
                                        : v > r->a * 60000L;
    case BUILDER_ADDED:
        if (match_now == 0)
            return false;
        v = numeric(idx_id, tag_mtime);
        in = (unsigned long)v + r->a * DAY_SECS >= match_now;
        return in == (r->op == BUILDER_WITHIN);
    default:
        f = seek_fold(field_tag[r->field],
                      tagcache_entry_seek(idx_id, field_tag[r->field]));
        for (j = 0; j < r->n_vals && !in; j++)
            in = folds[first + j] == f;
        /* A track with no value is not "not Jazz": it says nothing */
        return f != 0 && in != (r->op == BUILDER_ISNOT);
    }
}

static bool list_match(const struct builder_playlist *pl,
                       const struct builder_list *l, int which, int idx_id)
{
    int i;

    for (i = 0; i < l->n; i++)
    {
        bool m = rule_match(pl, &l->r[i], fold_at[which][i], idx_id);

        if (m == l->any)
            return m;
    }
    return !l->any || l->n == 0;
}

/* The list a walk matches: the playlist's own, or one group's alone */
static const struct builder_list *walk_list;
static int walk_which;

static bool track_match(const struct builder_playlist *pl, int idx_id)
{
    if (pl->spoken_out
        && spoken_genre(tagcache_entry_seek(idx_id, tag_genre)))
        return false;
    return list_match(pl, walk_list, walk_which, idx_id);
}

static void lock(void)
{
    mutex_lock(&br_mutex);
}

static struct bg_task update_task;
/* Set, under br_mutex, while the update saves: only then does a stop request
 * end the walk and the save */
static bool walk_stops;
#define STOPPED (-2)

static bool stopping(void)
{
    return walk_stops && bg_task_should_stop(&update_task);
}

/* Each matching track's idx_id to 'each'; how many matched, -1 when the
 * library cannot be read, or STOPPED */
static int walk(const struct builder_playlist *pl, void (*each)(int idx_id))
{
    int slots, n, idx_id, found = 0;
    uint64_t key;

    if (!tagcache_is_in_ram() || !prepare(pl))
        return -1;
    cpu_boost(true);
    slots = tagcache_path_slots();
    for (n = 0; n < slots; n++)
    {
        if ((n & 255) == 0)
        {
            yield();
            if (stopping())
            {
                found = STOPPED;
                break;
            }
        }
        if (!tagcache_path_slot(n, &key, &idx_id) || idx_id < 0)
            continue;
        if (!track_match(pl, idx_id))
            continue;
        if (each)
            each(idx_id);
        found++;
    }
    cpu_boost(false);
    return found;
}

int builder_count(const struct builder_playlist *pl)
{
    int n;

    lock();
    walk_list = &pl->top;
    walk_which = 0;
    n = walk(pl, NULL);
    mutex_unlock(&br_mutex);
    return n;
}

int builder_count_group(const struct builder_playlist *pl, int group)
{
    int n;

    if (group < 0)
        return builder_count(pl);
    lock();
    walk_list = &pl->groups[group];
    walk_which = 1 + group;
    n = walk(pl, NULL);
    mutex_unlock(&br_mutex);
    return n;
}

/* The values list */

static uint32_t v_fold[VALUES_MAX];
static int32_t v_seek[VALUES_MAX];
static uint16_t v_count[VALUES_MAX];
static int16_t v_order[VALUES_MAX];
static int n_values;
static int v_field;

static int compare_values(const void *a, const void *b)
{
    static char na[128], nb[128];
    int x = *(const int16_t *)a, y = *(const int16_t *)b;

    if (v_field == BUILDER_DECADE)
        return (int)v_fold[x] - (int)v_fold[y];
    if (!tagcache_seek_string(field_tag[v_field], v_seek[x], na, sizeof(na)))
        na[0] = '\0';
    if (!tagcache_seek_string(field_tag[v_field], v_seek[y], nb, sizeof(nb)))
        nb[0] = '\0';
    return collate_cmp(na, nb);
}

int builder_values_survey(int field, bool spoken_out, bool *left_out)
{
    int slots, n, idx_id, i;
    unsigned int h;
    uint64_t key;

    *left_out = false;
    n_values = 0;
    v_field = field;
    if (!tagcache_is_in_ram() || !builder_has_values(field))
        return 0;
    lock();
    memset(v_fold, 0, sizeof(v_fold));
    cpu_boost(true);
    slots = tagcache_path_slots();
    for (n = 0; n < slots; n++)
    {
        uint32_t f;
        long seek = -1;

        if ((n & 255) == 0)
            yield();
        if (!tagcache_path_slot(n, &key, &idx_id) || idx_id < 0)
            continue;
        if (spoken_out
            && spoken_genre(tagcache_entry_seek(idx_id, tag_genre)))
            continue;
        if (field == BUILDER_DECADE)
        {
            long y = numeric(idx_id, tag_year);

            if (y < FIRST_YEAR || y >= FIRST_YEAR + 10 * DECADES)
                continue;
            f = (uint32_t)(y / 10 * 10);
        }
        else
        {
            seek = tagcache_entry_seek(idx_id, field_tag[field]);
            f = seek_fold(field_tag[field], seek);
            if (f == 0)
                continue;
        }
        /* Open addressing on the fold; a value met once the table is full
         * is left out */
        for (i = 0, h = f % VALUES_MAX; i < VALUES_MAX;
             i++, h = (h + 1) % VALUES_MAX)
            if (v_fold[h] == f || v_fold[h] == 0)
                break;
        if (i == VALUES_MAX)
        {
            *left_out = true;
            continue;
        }
        if (v_fold[h] == 0)
        {
            v_fold[h] = f;
            v_seek[h] = (int32_t)seek;
            v_count[h] = 0;
        }
        if (v_count[h] < UINT16_MAX)
            v_count[h]++;
    }
    cpu_boost(false);
    for (h = 0; h < VALUES_MAX; h++)
        if (v_fold[h] != 0)
            v_order[n_values++] = (int16_t)h;
    qsort(v_order, n_values, sizeof(v_order[0]), compare_values);
    mutex_unlock(&br_mutex);
    return n_values;
}

bool builder_values_name(int n, char *buf, size_t size)
{
    int h;

    if (n < 0 || n >= n_values)
        return false;
    h = v_order[n];
    if (v_field == BUILDER_DECADE)
    {
        snprintf(buf, size, "%lu", (unsigned long)v_fold[h]);
        return true;
    }
    return tagcache_seek_string(field_tag[v_field], v_seek[h], buf, size);
}

int builder_values_count(int n)
{
    return n >= 0 && n < n_values ? v_count[v_order[n]] : 0;
}

void builder_year_range(int *first, int *last)
{
    int slots, n, idx_id;
    uint64_t key;

    *first = *last = 0;
    if (!tagcache_is_in_ram())
        return;
    slots = tagcache_path_slots();
    for (n = 0; n < slots; n++)
    {
        long y;

        if ((n & 255) == 0)
            yield();
        if (!tagcache_path_slot(n, &key, &idx_id) || idx_id < 0)
            continue;
        y = numeric(idx_id, tag_year);
        if (y < FIRST_YEAR || y > 2200)
            continue;
        if (*first == 0 || y < *first)
            *first = (int)y;
        if (y > *last)
            *last = (int)y;
    }
}

/** Choosing and writing **/

static int32_t chosen[TRACKS_MAX];
static int n_chosen;
static int n_seen;              /* matches offered, for the reservoir */
static int cap;
/* The tracks already chosen, by idx_id, so a kept one is not drawn again:
 * below 65536 as bits, above in chosen_key[], which only a sorted playlist
 * uses and only a random one keeps tracks */
static uint8_t taken[65536 / 8];
static int n_taken_high;

static int sort_choose;
/* chosen[]'s sort keys while a sorted playlist is drawn; a random one's
 * kept idx_ids from 65536, in order */
static uint64_t chosen_key[TRACKS_MAX];

static bool is_taken(int idx_id)
{
    int lo = 0, hi = n_taken_high;

    if (idx_id < 65536)
        return taken[idx_id >> 3] & (1 << (idx_id & 7));
    while (lo < hi)
    {
        int mid = (lo + hi) / 2;

        if (chosen_key[mid] < (uint64_t)idx_id)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < n_taken_high && chosen_key[lo] == (uint64_t)idx_id;
}

/* Below 65536 at once; above, take_high() lists them once all are kept */
static void set_taken(int idx_id)
{
    if (idx_id < 65536)
        taken[idx_id >> 3] |= 1 << (idx_id & 7);
}

static int compare_key(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

    return x < y ? -1 : x > y;
}

/* The kept tracks from 65536 into chosen_key[], for is_taken() */
static void take_high(int kept)
{
    n_taken_high = 0;
    for (int i = 0; i < kept; i++)
        if (chosen[i] >= 65536)
            chosen_key[n_taken_high++] = chosen[i];
    qsort(chosen_key, n_taken_high, sizeof(chosen_key[0]), compare_key);
}

/* Where the drawn tracks start in chosen[]: after any kept ones */
static int base;

/* A track's place in a sorted order as one number, the larger first */
static uint64_t sort_key(int idx_id)
{
    switch (sort_choose)
    {
    case BUILDER_MOST_PLAYED:
        return (uint64_t)(uint32_t)numeric(idx_id, tag_playcount) << 32
               | (uint32_t)numeric(idx_id, tag_lastplayed);
    case BUILDER_LEAST_RECENT:
        return (uint32_t)~(uint32_t)numeric(idx_id, tag_lastplayed);
    case BUILDER_RECENTLY_ADDED:
        return (uint32_t)numeric(idx_id, tag_mtime);
    default:
        return (uint64_t)(uint32_t)numeric(idx_id, tag_rating) << 32
               | (uint32_t)numeric(idx_id, tag_playcount);
    }
}

/* chosen[] as a heap with its smallest key at the root */
static void sift_down(int i)
{
    for (;;)
    {
        int c = 2 * i + 1;
        uint64_t k;
        int32_t id;

        if (c >= n_chosen)
            return;
        if (c + 1 < n_chosen && chosen_key[c + 1] < chosen_key[c])
            c++;
        if (chosen_key[c] >= chosen_key[i])
            return;
        k = chosen_key[i];
        chosen_key[i] = chosen_key[c];
        chosen_key[c] = k;
        id = chosen[i];
        chosen[i] = chosen[c];
        chosen[c] = id;
        i = c;
    }
}

/* Each match offered to chosen[]. A random playlist draws a reservoir: every
 * one while there is room, then each replacing a drawn one at random with
 * falling odds. A sorted one keeps the best 'cap', and once full, a match
 * better than the worst kept replaces it. */
static void offer(int idx_id)
{
    if (is_taken(idx_id))
        return;
    if (sort_choose != BUILDER_RANDOM)
    {
        uint64_t k = sort_key(idx_id);
        int i;

        if (n_chosen < cap)
        {
            chosen_key[n_chosen] = k;
            chosen[n_chosen++] = idx_id;
            if (n_chosen == cap)
                for (i = cap / 2 - 1; i >= 0; i--)
                    sift_down(i);
        }
        else if (k > chosen_key[0])
        {
            chosen_key[0] = k;
            chosen[0] = idx_id;
            sift_down(0);
        }
        return;
    }
    n_seen++;
    if (n_chosen < cap)
        chosen[n_chosen++] = idx_id;
    else
    {
        int j = rand() % n_seen;

        if (j < cap - base)
            chosen[base + j] = idx_id;
    }
}

static int compare_chosen(const void *a, const void *b)
{
    uint64_t x = sort_key(*(const int32_t *)a);
    uint64_t y = sort_key(*(const int32_t *)b);

    return x > y ? -1 : x < y;
}

static void shuffle(int32_t *a, int n)
{
    int i;

    for (i = n - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        int32_t t = a[i];

        a[i] = a[j];
        a[j] = t;
    }
}

/* Cut the list to the limit: songs, or tracks until the hours are passed */
static void apply_limit(const struct builder_playlist *pl)
{
    long total = 0, most;
    int i;

    if (pl->limit == BUILDER_SONGS)
        n_chosen = MIN(n_chosen, (int)pl->limit_n);
    else if (pl->limit == BUILDER_HOURS)
    {
        most = (long)pl->limit_n * 3600L * 1000L;
        for (i = 0; i < n_chosen && total < most; i++)
            total += numeric(chosen[i], tag_length);
        n_chosen = i;
    }
}

/* The tracks of 'file' that still match, in their order, into chosen[] */
static void read_old(const struct builder_playlist *pl, const char *file)
{
    static char line[MAX_PATH + 32], path[MAX_PATH];
    int fd = open_utf8(file, O_RDONLY);

    if (fd < 0)
        return;
    while (read_line(fd, line, sizeof(line)) > 0)
    {
        uint64_t key;
        int idx_id;

        if (line[0] == '#' || line[0] == '\0'
            || playlist_line_path(file, line, path, sizeof(path)) < 0)
            continue;
        key = path_key(path);
        if (n_chosen >= cap)
            break;
        idx_id = tagcache_find_key(key);
        if (idx_id >= 0 && !is_taken(idx_id) && track_match(pl, idx_id))
        {
            chosen[n_chosen++] = idx_id;
            set_taken(idx_id);
        }
    }
    close(fd);
}

static bool write_header(int fd, const struct builder_playlist *pl);

/* 'tmp' over 'file', or 'tmp' gone and 'file' as it was */
static bool replace_file(const char *tmp, const char *file)
{
    if (rename(tmp, file) >= 0)
        return true;
    if (remove(file) >= 0 && rename(tmp, file) >= 0)
        return true;
    remove(tmp);
    return false;
}

/* Write chosen[] to 'file' under the header, through a temporary file */
static bool write_tracks(const struct builder_playlist *pl, const char *file)
{
    static char tmp[MAX_PATH], path[MAX_PATH];
    static struct tagcache_search tcs;
    int fd, i;
    bool ok;

    if (!tagcache_search(&tcs, tag_filename))
        return false;
    snprintf(tmp, sizeof(tmp), "%s.new", file);
    fd = open_utf8(tmp, O_CREAT | O_WRONLY | O_TRUNC);
    ok = fd >= 0 && write_header(fd, pl);
    for (i = 0; i < n_chosen && ok; i++)
        if (tagcache_retrieve(&tcs, chosen[i], tag_filename, path,
                              sizeof(path)))
            ok = fdprintf(fd, "%s\n", path) > 0;
    tagcache_search_finish(&tcs);
    if (fd >= 0 && close(fd) < 0)
        ok = false;
    if (!ok)
    {
        remove(tmp);
        return false;
    }
    return replace_file(tmp, file);
}

static int save_held(const struct builder_playlist *pl, const char *file,
                     bool update)
{
    int kept, i, found;

    if (!tagcache_is_in_ram() || !prepare(pl))
        return -1;
    walk_list = &pl->top;
    walk_which = 0;
    cap = MIN(TRACKS_MAX, MAX(global_settings.max_files_in_playlist, 1));
    n_chosen = n_seen = n_taken_high = 0;
    memset(taken, 0, sizeof(taken));
    sort_choose = pl->choose;

    /* A random playlist worked out again keeps what still matches, so it
     * does not reshuffle because an album was added */
    if (update && pl->choose == BUILDER_RANDOM)
    {
        read_old(pl, file);
        take_high(n_chosen);
    }
    kept = base = n_chosen;
    found = walk(pl, offer);
    if (found < 0)
        return found;
    if (pl->choose == BUILDER_RANDOM)
        shuffle(chosen + kept, n_chosen - kept);
    else
        qsort(chosen, n_chosen, sizeof(chosen[0]), compare_chosen);
    apply_limit(pl);

    /* A fresh random list of a mix's length is chained by how it sounds,
     * as On Repeat's is */
    if (pl->choose == BUILDER_RANDOM && kept == 0 && n_chosen > 1
        && n_chosen <= SOUND_MIX_MAX && global_settings.playlist_engine)
    {
        static uint64_t keys[SOUND_MIX_MAX];
        int n = 0;

        for (i = 0; i < n_chosen; i++)
            keys[i] = tagcache_entry_key(chosen[i]);
        sound_mix_order_keys(keys, NULL, n_chosen);
        for (i = 0; i < n_chosen; i++)
        {
            int idx_id = tagcache_find_key(keys[i]);

            if (idx_id >= 0)
                chosen[n++] = idx_id;
        }
        n_chosen = n;
    }

    if (stopping())
        return STOPPED;
    return write_tracks(pl, file) ? n_chosen : -1;
}

static int save(const struct builder_playlist *pl, const char *file,
                bool update, bool stops)
{
    int n;

    lock();
    walk_stops = stops;
    n = save_held(pl, file, update);
    walk_stops = false;
    mutex_unlock(&br_mutex);
    return n;
}

int builder_save(const struct builder_playlist *pl, const char *file,
                 bool update)
{
    return save(pl, file, update, false);
}

/** The file's header **/

#define HEADER_MAGIC "#PODBOX-BUILD"
#define HEADER_VERSION 1
/* A hand-edited header's numbers are held to these, so that a length in
 * milliseconds or an age in seconds worked out from them fits a long */
#define RULE_NUMBER_MAX 9999
#define LIMIT_HOURS_MAX 500

static bool put_value(int fd, const char *v)
{
    if (fdprintf(fd, " \"") <= 0)
        return false;
    for (; *v; v++)
        if (fdprintf(fd, *v == '"' ? "\"\"" : "%c", *v) <= 0)
            return false;
    return fdprintf(fd, "\"") > 0;
}

static bool put_rule(int fd, const struct builder_playlist *pl,
                     const struct builder_rule *r)
{
    int j;

    if (fdprintf(fd, "#RULE %s %s", field_word[r->field],
                 op_word[r->op]) <= 0)
        return false;
    if (builder_has_values(r->field))
    {
        for (j = 0; j < r->n_vals; j++)
            if (!put_value(fd, builder_value(pl, r, j)))
                return false;
    }
    else if (r->op == BUILDER_BETWEEN)
        fdprintf(fd, " %ld %ld", (long)r->a, (long)r->b);
    else
        fdprintf(fd, " %ld", (long)r->a);
    return fdprintf(fd, "\n") > 0;
}

static bool write_header(int fd, const struct builder_playlist *pl)
{
    static const char *const limit_word[] = { "all", "songs", "hours" };
    int i, j;
    bool ok;

    ok = fdprintf(fd, "#EXTM3U\n" HEADER_MAGIC " %d\n#MATCH %s\n",
                  HEADER_VERSION, pl->top.any ? "any" : "all") > 0;
    for (i = 0; i < pl->top.n && ok; i++)
    {
        const struct builder_rule *r = &pl->top.r[i];
        const struct builder_list *g;

        if (r->field != BUILDER_GROUP)
        {
            ok = put_rule(fd, pl, r);
            continue;
        }
        g = &pl->groups[r->group];
        ok = fdprintf(fd, "#GROUP %s\n", g->any ? "any" : "all") > 0;
        for (j = 0; j < g->n && ok; j++)
            ok = put_rule(fd, pl, &g->r[j]);
        ok = ok && fdprintf(fd, "#ENDGROUP\n") > 0;
    }
    if (!ok)
        return false;
    if (pl->limit == BUILDER_ALL)
        ok = fdprintf(fd, "#LIMIT all\n") > 0;
    else
        ok = fdprintf(fd, "#LIMIT %s %d\n", limit_word[pl->limit],
                      pl->limit_n) > 0;
    return ok && fdprintf(fd, "#CHOOSE %s\n#UPDATE %s\n#SPOKEN %s\n"
                          "#MADE %ld\n#END\n",
                          choose_word[pl->choose],
                          pl->update ? "on" : "off",
                          pl->spoken_out ? "out" : "in",
                          (long)tagcache_commit_id()) > 0;
}

/* The next word of a header line, NUL-terminated in place; NULL at the end.
 * A quoted word may hold spaces, and "" stands for a quote. */
static char *next_word(char **p)
{
    char *s = *p, *w, *o;

    while (*s == ' ')
        s++;
    if (*s == '\0')
        return NULL;
    if (*s != '"')
    {
        w = s;
        while (*s && *s != ' ')
            s++;
        if (*s)
            *s++ = '\0';
        *p = s;
        return w;
    }
    w = o = ++s;
    while (*s)
    {
        if (*s == '"')
        {
            if (s[1] != '"')
            {
                s++;
                break;
            }
            s++;
        }
        *o++ = *s++;
    }
    *o = '\0';
    *p = s;
    return w;
}

static int word_index(const char *w, const char *const *words, int n)
{
    int i;

    for (i = 0; w && i < n; i++)
        if (!strcmp(w, words[i]))
            return i;
    return -1;
}

static bool parse_rule(struct builder_playlist *pl, struct builder_list *l,
                       char *p)
{
    static const char *vals[BUILDER_VALUES_MAX];
    struct builder_rule *r;
    int field = word_index(next_word(&p), field_word, BUILDER_FIELDS);
    int op = word_index(next_word(&p), op_word, BUILDER_OPS);
    int n = 0;
    char *w;

    if (field < 0 || op < 0 || l->n >= BUILDER_LIST_MAX)
        return false;
    r = &l->r[l->n];
    memset(r, 0, sizeof(*r));
    r->field = (uint8_t)field;
    r->op = (uint8_t)op;
    r->group = -1;
    l->n++;
    if (builder_has_values(field))
    {
        while (n < BUILDER_VALUES_MAX && (w = next_word(&p)) != NULL)
            vals[n++] = w;
        return builder_set_values(pl, r, vals, n);
    }
    if ((w = next_word(&p)) == NULL)
        return false;
    r->a = MIN(MAX(atoi(w), 0), RULE_NUMBER_MAX);
    if ((w = next_word(&p)) != NULL)
        r->b = MIN(MAX(atoi(w), 0), RULE_NUMBER_MAX);
    return true;
}

static bool parse_header(struct builder_playlist *pl, int fd)
{
    static char line[HEADER_LINE];
    struct builder_list *in = &pl->top;
    bool magic = false;

    builder_clear(pl);
    pl->made = -1;
    while (read_line(fd, line, sizeof(line)) > 0)
    {
        char *p = line, *w;

        if (line[0] != '#')
            return false;
        w = next_word(&p);
        if (!strcmp(w, "#EXTM3U"))
            continue;
        if (!magic)
        {
            if (strcmp(w, HEADER_MAGIC)
                || (w = next_word(&p)) == NULL || atoi(w) != HEADER_VERSION)
                return false;
            magic = true;
        }
        else if (!strcmp(w, "#END"))
            return true;
        else if (!strcmp(w, "#MATCH"))
            pl->top.any = !strcmp(next_word(&p) ?: "", "any");
        else if (!strcmp(w, "#RULE"))
        {
            if (!parse_rule(pl, in, p))
                return false;
        }
        else if (!strcmp(w, "#GROUP"))
        {
            int g = builder_new_group(pl);
            struct builder_rule *r;

            if (g < 0 || in != &pl->top || pl->top.n >= BUILDER_LIST_MAX)
                return false;
            r = &pl->top.r[pl->top.n++];
            memset(r, 0, sizeof(*r));
            r->field = BUILDER_GROUP;
            r->group = (int8_t)g;
            in = &pl->groups[g];
            in->any = !strcmp(next_word(&p) ?: "", "any");
        }
        else if (!strcmp(w, "#ENDGROUP"))
            in = &pl->top;
        else if (!strcmp(w, "#LIMIT"))
        {
            w = next_word(&p);
            pl->limit = !strcmp(w ?: "", "songs") ? BUILDER_SONGS
                        : !strcmp(w ?: "", "hours") ? BUILDER_HOURS
                        : BUILDER_ALL;
            w = next_word(&p);
            pl->limit_n = w ? (uint16_t)atoi(w) : 0;
            if (pl->limit_n == 0)
                pl->limit = BUILDER_ALL;
            else if (pl->limit == BUILDER_HOURS)
                pl->limit_n = MIN(pl->limit_n, LIMIT_HOURS_MAX);
        }
        else if (!strcmp(w, "#CHOOSE"))
        {
            int c = word_index(next_word(&p), choose_word, BUILDER_CHOOSES);

            pl->choose = c < 0 ? BUILDER_RANDOM : c;
        }
        else if (!strcmp(w, "#UPDATE"))
            pl->update = !strcmp(next_word(&p) ?: "", "on");
        else if (!strcmp(w, "#SPOKEN"))
            pl->spoken_out = !strcmp(next_word(&p) ?: "", "out");
        else if (!strcmp(w, "#MADE"))
            pl->made = atoi(next_word(&p) ?: "-1");
        else
            return false;
    }
    return false;
}

bool builder_load(struct builder_playlist *pl, const char *file)
{
    int fd = open_utf8(file, O_RDONLY);
    bool ok;

    if (fd < 0)
        return false;
    mutex_lock(&hdr_mutex);
    ok = parse_header(pl, fd);
    mutex_unlock(&hdr_mutex);
    close(fd);
    return ok;
}

bool builder_kept_up_to_date(const char *file)
{
    static struct builder_playlist pl;

    return builder_load(&pl, file) && pl.update;
}

bool builder_stop_updating(const char *file)
{
    static char tmp[MAX_PATH], line[HEADER_LINE];
    int in = open_utf8(file, O_RDONLY), out;
    bool ok = true, header = true;

    if (in < 0)
        return false;
    snprintf(tmp, sizeof(tmp), "%s.new", file);
    out = open_utf8(tmp, O_CREAT | O_WRONLY | O_TRUNC);
    if (out < 0)
    {
        close(in);
        return false;
    }
    while (ok && read_line(in, line, sizeof(line)) > 0)
    {
        if (header && !strcmp(line, "#UPDATE on"))
            strcpy(line, "#UPDATE off");
        if (line[0] != '#')
            header = false;
        ok = fdprintf(out, "%s\n", line) > 0;
    }
    close(in);
    if (close(out) < 0)
        ok = false;
    if (!ok)
    {
        remove(tmp);
        return false;
    }
    return replace_file(tmp, file);
}

bool builder_ask_hand_edit(const char *file)
{
    static char name[BUILDER_NAME_MAX], question[BUILDER_NAME_MAX + 64];
    const char *base;
    char *dot;

    if (!builder_kept_up_to_date(file))
        return true;
    path_basename(file, &base);
    strlcpy(name, base, sizeof(name));
    if ((dot = strrchr(name, '.')) != NULL)
        *dot = '\0';
    snprintf(question, sizeof(question), str(LANG_BUILDER_STOP_UPDATING),
             name);
    if (!yesno_pop(question))
        return false;
    builder_stop_updating(file);
    return true;
}

/** Keeping built playlists up to date **/

/* The database every built playlist was last found worked out against:
 * until it moves, the catalogue is not read again */
static int32_t done_commit = -1;
/* The pass towards a commit, and how many stale playlists it has passed
 * over as unwritable or playing: each is tried once a commit */
static int32_t pass_commit = -1;
static int passed;
/* The playing playlist, passed over: once another plays, the pass is made
 * again */
static char held[MAX_PATH];

/* Whether 'file' is the current playlist's. Its name is read under the
 * playlist's lock, as the control file's writer cuts it short meanwhile. */
static bool is_current(const char *file)
{
    static char name[MAX_PATH];
    struct playlist_info *cur = playlist_get_current();
    bool same;

    mutex_lock(&cur->mutex);
    same = playlist_get_name(cur, name, sizeof(name)) != NULL
           && path_key(name) == path_key(file);
    mutex_unlock(&cur->mutex);
    return same;
}

/* The playlist of the catalogue, after 'skip' others, kept up to date and
 * worked out against an older database than 'commit', its path into 'file';
 * false for none */
static bool find_stale(int32_t commit, int skip, char *file, size_t size,
                       struct builder_playlist *pl)
{
    static char dir[MAX_PATH];
    struct dirent *e;
    DIR *d;
    bool found = false;
    int n;

    catalog_get_directory(dir, sizeof(dir));
    n = strlen(dir);
    if (n > 1 && dir[n - 1] == '/')
        dir[n - 1] = 0;
    if ((d = opendir(dir)) == NULL)
        return false;
    while (!found && (e = readdir(d)) != NULL)
    {
        const char *ext = strrchr((char *)e->d_name, '.');

        if (!ext || strcasecmp(ext, ".m3u8"))
            continue;
        snprintf(file, size, "%s/%s", dir, e->d_name);
        found = builder_load(pl, file) && pl->update && pl->made != commit
                && skip-- == 0;
    }
    closedir(d);
    return found;
}

/* Background thread, every few seconds: once the database has changed and
 * settled, one stale playlist per turn */
static void update_tick(void)
{
    static char file[MAX_PATH];
    static struct builder_playlist pl;
    int32_t commit;
    int n;

    if (!tagcache_is_in_ram() || tagcache_is_busy())
        return;
    commit = tagcache_commit_id();
    if (commit == done_commit)
    {
        if (held[0] == '\0' || is_current(held))
            return;
        done_commit = pass_commit = -1;
    }
    if (commit != pass_commit)
    {
        pass_commit = commit;
        passed = 0;
        held[0] = '\0';
    }
    if (!find_stale(commit, passed, file, sizeof(file), &pl))
    {
        done_commit = commit;
        return;
    }
    /* A playing playlist resumes by offsets into its file, so it is left as
     * it is while it is the current one */
    if (is_current(file))
    {
        strlcpy(held, file, sizeof(held));
        passed++;
        return;
    }
    /* One that cannot be written waits for the database to move again; one
     * stopped short is tried again next turn */
    n = save(&pl, file, true, true);
    if (n < 0 && n != STOPPED)
        passed++;
}

static void update_request(bool rebuild)
{
    (void)rebuild;
}

static struct bg_task update_task = {
    .name = "built playlists",
    .request = update_request,
    .tick = update_tick,
};

void builder_init(void)
{
    mutex_init(&br_mutex);
    mutex_init(&hdr_mutex);
    bg_task_init(&update_task);
}
