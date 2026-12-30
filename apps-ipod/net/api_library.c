/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The library resources: /albums, /artists, /tracks, /genres, /years,
 * /decades, /search and /charts, from the database's tables in RAM.
 *
 * Every list is a collection, sent as it is written, a piece at a time:
 * each piece starts again from the place it stopped at, so a page of 500
 * needs no buffer of its own. A sort other than the table's is an order of
 * rows made once per database commit and kept; a list sent in another
 * order, or after a commit, ends where it is. Genres, years and decades are
 * tables made the same way. Lists take kind=music|book|podcast|all, and
 * without it leave out what the player's own lists keep apart.
 *
 * Parts: kinds; filters; sorts; genres, years and decades; collections;
 * tracks across the library; search; charts; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "strcasecmp.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "system/text_match.h"
#include "database/tagcache.h"
#include "database/db_spoken.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"

#define LIMIT_DEFAULT           100
#define LIMIT_MAX               500
/* Room for what closes an album: its tracks_href */
#define ALBUM_TAIL              64
#define ORDER_MAX               8192
#define GENRES_MAX              512
#define GENRE_SLOTS             1024    /* a power of two over GENRES_MAX */
#define YEARS_MAX               256
#define SEARCH_LIMIT_DEFAULT    20
#define SEARCH_LIMIT_MAX        100
#define QUERY_MAX               32
#define CHART_MAX               100
#define FORGOTTEN_PLAYS         3

#define KIND_BOOK               (1 << 1)
#define KIND_PODCAST            (1 << 2)

enum kind { KIND_DEFAULT, KIND_ALL, KIND_ONLY_MUSIC, KIND_ONLY_BOOK,
            KIND_ONLY_PODCAST };

static struct api_track_row rows[API_ALBUM_TRACKS_MAX];
static char name[API_NAME_MAX];
static char name2[API_NAME_MAX];

/* Kinds */

static enum kind query_kind(const char *query)
{
    static const char *const names[] = {
        [KIND_ALL] = "all", [KIND_ONLY_MUSIC] = "music",
        [KIND_ONLY_BOOK] = "book", [KIND_ONLY_PODCAST] = "podcast",
    };
    char v[12];

    if(api_query_str(query, "kind", v, sizeof(v)))
        for(unsigned i = KIND_ALL; i < ARRAYLEN(names); i++)
            if(strcmp(v, names[i]) == 0)
                return i;
    return KIND_DEFAULT;
}

static bool album_of_kind(const struct tagcache_album *al, int k)
{
    switch(k) {
    case KIND_ALL:          return true;
    case KIND_ONLY_MUSIC:   return db_spoken_album_kind(al) == 0;
    case KIND_ONLY_BOOK:    return db_spoken_album_kind(al) == 1;
    case KIND_ONLY_PODCAST: return db_spoken_album_kind(al) == 2;
    default:                return !db_spoken_album_is_kind(al, 0);
    }
}

static int artist_albums(const struct tagcache_artist *ar, int k)
{
    int books = ar->spoken_albums - ar->podcast_albums, n = ar->albums;
    int apart = db_spoken_apart();

    switch(k) {
    case KIND_ALL:          return ar->albums;
    case KIND_ONLY_MUSIC:   return ar->albums - ar->spoken_albums;
    case KIND_ONLY_BOOK:    return books;
    case KIND_ONLY_PODCAST: return ar->podcast_albums;
    default:
        if(apart & KIND_BOOK)
            n -= books;
        if(apart & KIND_PODCAST)
            n -= ar->podcast_albums;
        return n;
    }
}

/* Filters */

/* What an album or track list is narrowed to */
struct filter {
    unsigned int artist, genre;
    int16_t year, decade;       /* 0 for any */
    uint8_t kind;
    bool by_artist, by_genre;
};

/* False, having answered 400, for a filter that names nothing */
static bool query_filter(struct http_conn *c, const struct http_req *r,
                         struct filter *f)
{
    char v[12];

    memset(f, 0, sizeof(*f));
    f->kind = query_kind(r->query);
    if(api_query_str(r->query, "artist", v, sizeof(v))) {
        if(!api_id32(v, &f->artist))
            goto bad;
        f->by_artist = true;
    }
    if(api_query_str(r->query, "genre", v, sizeof(v))) {
        if(!api_id32(v, &f->genre))
            goto bad;
        f->by_genre = true;
    }
    f->year = api_query_num(r->query, "year", 0);
    f->decade = api_query_num(r->query, "decade", 0);
    return true;
bad:
    api_problem(c, 400, "bad-request", "A filter's id is 8 hex digits.");
    return false;
}

static bool track_in_genre(int idx, unsigned int genre)
{
    return tagcache_entry_string(idx, tag_genre, name2, sizeof(name2))
           && api_genre_id(name2) == genre;
}

static bool album_passes(int n, const struct tagcache_album *al,
                         const struct filter *f)
{
    int count;

    if(!album_of_kind(al, f->kind)
       || (f->by_artist && al->artist_art_hash != f->artist)
       || (f->year && al->year != f->year)
       || (f->decade && al->year / 10 * 10 != f->decade))
        return false;
    if(!f->by_genre)
        return true;
    count = api_album_tracks(n, al, rows, ARRAYLEN(rows));
    for(int i = 0; i < count; i++)
        if(track_in_genre(rows[i].idx, f->genre))
            return true;
    return false;
}

static bool track_passes(int idx, const struct filter *f)
{
    long year = 0;

    if(f->by_genre && !track_in_genre(idx, f->genre))
        return false;
    if(f->year || f->decade) {
        tagcache_entry_numeric(idx, tag_year, &year);
        if((f->year && year != f->year)
           || (f->decade && year / 10 * 10 != f->decade))
            return false;
    }
    return true;
}

/* Sorts */

enum sort { SORT_NAME, SORT_ARTIST, SORT_YEAR, SORT_PLAYS, SORT_PLAYED };

static const char *const sort_names[] = {
    [SORT_NAME] = "name", [SORT_ARTIST] = "artist", [SORT_YEAR] = "year",
    [SORT_PLAYS] = "plays", [SORT_PLAYED] = "played",
};

/* The order kept: rows of the album (or artist) table */
static int16_t order[ORDER_MAX];
static int order_count, order_sort = -1, order_gen;
static int32_t order_commit;
static bool order_artists;

static long sort_key(int row, int sort, bool artists)
{
    struct tagcache_album al;
    struct tagcache_artist ar;

    if(artists) {
        tagcache_artist_get(row, &ar);
        return sort == SORT_PLAYS ? ar.playcount : ar.lastplayed;
    }
    tagcache_album_get(row, &al);
    switch(sort) {
    case SORT_ARTIST: return al.artist_seek;
    case SORT_YEAR:   return al.year;
    case SORT_PLAYS:  return al.playcount;
    default:          return al.lastplayed;
    }
}

static int sorting, sorting_artists;

static int compare_order(const void *a, const void *b)
{
    int x = *(const int16_t *)a, y = *(const int16_t *)b;
    long kx = sort_key(x, sorting, sorting_artists);
    long ky = sort_key(y, sorting, sorting_artists);

    if(kx != ky)
        return kx < ky ? -1 : 1;
    return x - y;               /* the table's order within a key */
}

/* The rows in `sort` order, made unless kept; false for a table too big */
static bool make_order(int sort, bool artists)
{
    int count = artists ? tagcache_artist_count() : tagcache_album_count();

    if(order_sort == sort && order_artists == artists
       && order_commit == tagcache_commit_id())
        return true;
    if(count > ORDER_MAX)
        return false;
    for(int i = 0; i < count; i++)
        order[i] = i;
    sorting = sort;
    sorting_artists = artists;
    qsort(order, count, sizeof(order[0]), compare_order);
    order_count = count;
    order_sort = sort;
    order_artists = artists;
    order_commit = tagcache_commit_id();
    order_gen++;
    return true;
}

/* Genres, years and decades */

struct group {
    unsigned int id;            /* a genre's id; a year or decade */
    int tracks, albums;
    int idx;                    /* a genre's entry, for its name */
};

static struct group genres[GENRES_MAX], years[YEARS_MAX], decades[YEARS_MAX];
static int genre_count, year_count, decade_count;
static int32_t genres_commit = -1, years_commit = -1;

static int compare_genres(const void *a, const void *b)
{
    const struct group *x = a, *y = b;

    tagcache_entry_string(x->idx, tag_genre, name, sizeof(name));
    tagcache_entry_string(y->idx, tag_genre, name2, sizeof(name2));
    return strcasecmp(name, name2);
}

/* Every entry's genre, counted: in name order */
static void make_genres(void)
{
    static int16_t slots[GENRE_SLOTS];
    uint64_t key;
    int idx;

    if(genres_commit == tagcache_commit_id())
        return;
    memset(slots, -1, sizeof(slots));
    genre_count = 0;
    for(int n = 0; tagcache_path_slot(n, &key, &idx); n++) {
        unsigned int id, h;

        if(idx < 0 || !tagcache_entry_string(idx, tag_genre, name,
                                             sizeof(name)))
            continue;
        id = api_genre_id(name);
        for(h = id & (GENRE_SLOTS - 1); slots[h] >= 0
            && genres[slots[h]].id != id; h = (h + 1) & (GENRE_SLOTS - 1))
            ;
        if(slots[h] < 0) {
            if(genre_count == GENRES_MAX)
                continue;
            slots[h] = genre_count;
            genres[genre_count].id = id;
            genres[genre_count].tracks = 0;
            genres[genre_count].albums = 0;
            genres[genre_count].idx = idx;
            genre_count++;
        }
        genres[slots[h]].tracks++;
    }
    qsort(genres, genre_count, sizeof(genres[0]), compare_genres);
    genres_commit = tagcache_commit_id();
}

static void count_group(struct group *g, int *count, unsigned int id,
                        int tracks)
{
    int i;

    for(i = 0; i < *count && g[i].id != id; i++)
        ;
    if(i == *count) {
        if(*count == YEARS_MAX)
            return;
        g[i].id = id;
        g[i].tracks = g[i].albums = 0;
        (*count)++;
    }
    g[i].albums++;
    g[i].tracks += tracks;
}

static int compare_years(const void *a, const void *b)
{
    const struct group *x = a, *y = b;

    return (int)x->id - (int)y->id;
}

/* The albums' years and decades, counted: in time order */
static void make_years(void)
{
    struct tagcache_album al;

    if(years_commit == tagcache_commit_id())
        return;
    year_count = decade_count = 0;
    for(int n = 0; tagcache_album_get(n, &al); n++) {
        if(al.year <= 0 || !album_of_kind(&al, KIND_DEFAULT))
            continue;
        count_group(years, &year_count, al.year, al.tracks);
        count_group(decades, &decade_count, al.year / 10 * 10, al.tracks);
    }
    qsort(years, year_count, sizeof(years[0]), compare_years);
    qsort(decades, decade_count, sizeof(decades[0]), compare_years);
    years_commit = tagcache_commit_id();
}

static struct group *find_group(struct group *g, int count, unsigned int id)
{
    for(int i = 0; i < count; i++)
        if(g[i].id == id)
            return &g[i];
    return NULL;
}

static void json_genre(const struct group *g)
{
    tagcache_entry_string(g->idx, tag_genre, name, sizeof(name));
    json_cat("{\"id\":\"%08x\",\"type\":\"genre\",\"href\":\"" API_BASE
             "/genres/%08x\"", g->id, g->id);
    json_key_str("name", name);
    json_cat(",\"track_count\":%d,\"albums_href\":\"" API_BASE
             "/albums?genre=%08x\",\"tracks_href\":\"" API_BASE
             "/tracks?genre=%08x\"", g->tracks, g->id, g->id);
}

static void json_year(const struct group *g, bool decade)
{
    const char *coll = decade ? "decades" : "years";
    const char *field = decade ? "decade" : "year";

    json_cat("{\"id\":\"%u\",\"type\":\"%s\",\"href\":\"" API_BASE
             "/%s/%u\",\"%s\":%u,\"album_count\":%d,\"track_count\":%d,"
             "\"albums_href\":\"" API_BASE "/albums?%s=%u\"", g->id, field,
             coll, g->id, field, g->id, g->albums, g->tracks, field, g->id);
}

/* Collections */

enum list_what {
    LIST_ALBUMS, LIST_ARTISTS, LIST_ALBUM_TRACKS, LIST_GENRES, LIST_YEARS,
    LIST_DECADES,
};

struct list_state {
    int32_t db;
    int row;                    /* the next row (or place in the order) */
    int left;                   /* items still to send, -1 when ended */
    int sent, total, offset, limit;
    int gen;                    /* order_gen when sorted */
    struct filter f;            /* albums; album tracks: f.artist the row */
    uint8_t what;
    int8_t sort;                /* -1 for the table's own order */
    bool desc, started;
};

_Static_assert(sizeof(struct list_state) <= HTTP_GEN_STATE,
               "a list's place must fit the connection's");

static int list_rows(struct list_state *s)
{
    struct tagcache_album al;

    switch(s->what) {
    case LIST_ALBUMS:  return tagcache_album_count();
    case LIST_ARTISTS: return tagcache_artist_count();
    case LIST_GENRES:  make_genres(); return genre_count;
    case LIST_YEARS:   make_years(); return year_count;
    case LIST_DECADES: make_years(); return decade_count;
    default:
        if(!tagcache_album_get(s->f.artist, &al))
            return 0;
        return api_album_tracks(s->f.artist, &al, rows, ARRAYLEN(rows));
    }
}

/* The table row at place `at` in the list's order */
static int list_order(const struct list_state *s, int at, int rows_n)
{
    if(s->sort < 0)
        return s->desc ? rows_n - 1 - at : at;
    return s->desc ? order[order_count - 1 - at] : order[at];
}

/* Whether row n is in the list, and when `write` its item written */
static bool list_row(struct list_state *s, int n, bool write)
{
    struct tagcache_album al;
    struct tagcache_artist ar;

    switch(s->what) {
    case LIST_ALBUMS:
        if(!tagcache_album_get(n, &al) || !album_passes(n, &al, &s->f))
            return false;
        if(write)
            api_json_album(&al);
        break;
    case LIST_ARTISTS:
        if(!tagcache_artist_get(n, &ar) || artist_albums(&ar, s->f.kind) <= 0)
            return false;
        if(write)
            api_json_artist(&ar, artist_albums(&ar, s->f.kind));
        break;
    case LIST_GENRES:
        if(write)
            json_genre(&genres[n]);
        break;
    case LIST_YEARS:
    case LIST_DECADES:
        if(write)
            json_year(s->what == LIST_YEARS ? &years[n] : &decades[n],
                      s->what == LIST_DECADES);
        break;
    default:
        if(write)
            api_json_track(rows[n].idx, false);
        break;
    }
    if(write)
        json_cat("}");
    return true;
}

static int list_piece(char *buf, int max, void *state)
{
    struct list_state *s = state;
    int rows_n;

    json_begin(buf, max);
    if(s->left < 0 || s->db != tagcache_commit_id()
       || (s->sort >= 0 && s->gen != order_gen))
        return 0;
    rows_n = list_rows(s);
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0 && s->row < rows_n; s->row++) {
        int mark = json_mark(), n = list_order(s, s->row, rows_n);

        if(!list_row(s, n, false))
            continue;
        if(s->sent)
            json_cat(",");
        list_row(s, n, true);
        if(json_full()) {
            json_rewind(mark);
            return json_length();
        }
        s->left--;
        s->sent++;
    }
    json_cat("]}");
    s->left = -1;
    return json_length();
}

static void query_page(const struct http_req *r, int *offset, int *limit)
{
    *offset = MAX(api_query_num(r->query, "offset", 0), 0);
    *limit = MIN(MAX(api_query_num(r->query, "limit", LIMIT_DEFAULT), 1),
                 LIMIT_MAX);
}

/* A collection's page: its sort and filters read, the rows in it counted,
 * and the first sent found */
static void reply_list(struct http_conn *c, const struct http_req *r,
                       struct list_state *s)
{
    char v[12];
    int rows_n;

    s->db = tagcache_commit_id();
    query_page(r, &s->offset, &s->limit);
    s->sort = -1;
    s->desc = api_query_str(r->query, "order", v, sizeof(v))
              && strcmp(v, "desc") == 0;
    if((s->what == LIST_ALBUMS || s->what == LIST_ARTISTS)
       && api_query_str(r->query, "sort", v, sizeof(v))) {
        unsigned i;

        for(i = 0; i < ARRAYLEN(sort_names); i++)
            if(strcmp(v, sort_names[i]) == 0)
                break;
        if(i == ARRAYLEN(sort_names)
           || (s->what == LIST_ARTISTS && i != SORT_NAME && i != SORT_PLAYS
               && i != SORT_PLAYED)) {
            api_problem(c, 400, "bad-request", "No such sort here.");
            return;
        }
        if(i != SORT_NAME) {
            if(!make_order(i, s->what == LIST_ARTISTS)) {
                api_problem(c, 501, "bad-request", "Too many to sort.");
                return;
            }
            s->sort = i;
            s->gen = order_gen;
            /* Most first, unless asked otherwise */
            if(i == SORT_PLAYS || i == SORT_PLAYED)
                s->desc = !(api_query_str(r->query, "order", v, sizeof(v))
                            && strcmp(v, "asc") == 0);
        }
    }
    rows_n = list_rows(s);
    s->total = s->sent = 0;
    s->started = false;
    s->row = rows_n;
    for(int at = 0; at < rows_n; at++) {
        if(!list_row(s, list_order(s, at, rows_n), false))
            continue;
        if(s->total++ == s->offset)
            s->row = at;
    }
    s->left = MIN(s->limit, MAX(s->total - s->offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, list_piece, s,
                   sizeof(*s));
}

/* Tracks across the library */

struct tracks_state {
    int32_t db;
    int album, at;              /* the next album row and its track */
    int left, sent, total, offset, limit;
    struct filter f;
    bool started;
};

_Static_assert(sizeof(struct tracks_state) <= HTTP_GEN_STATE,
               "a list's place must fit the connection's");

/* From album s->album's track s->at on, each passing track to `fn` until
 * it returns false; false at the end of the library */
static bool tracks_walk(struct tracks_state *s,
                        bool (*fn)(struct tracks_state *s, int idx))
{
    struct tagcache_album al;

    for(; tagcache_album_get(s->album, &al); s->album++, s->at = 0) {
        struct filter f = s->f;
        int count;

        /* A track's own genre and year, not its album's */
        f.by_genre = false;
        f.year = f.decade = 0;
        if(!album_passes(s->album, &al, &f))
            continue;
        count = api_album_tracks(s->album, &al, rows, ARRAYLEN(rows));
        for(; s->at < count; s->at++)
            if(track_passes(rows[s->at].idx, &s->f)
               && !fn(s, rows[s->at].idx))
                return true;
    }
    return false;
}

static bool track_count(struct tracks_state *s, int idx)
{
    (void)idx;
    s->total++;
    return true;
}

static bool track_skip(struct tracks_state *s, int idx)
{
    (void)idx;
    return s->sent++ < s->offset;
}

static bool track_write(struct tracks_state *s, int idx)
{
    int mark = json_mark();

    if(s->left <= 0)
        return false;
    if(s->sent)
        json_cat(",");
    api_json_track(idx, false);
    json_cat("}");
    if(json_full()) {
        json_rewind(mark);
        return false;
    }
    s->left--;
    s->sent++;
    return true;
}

static int tracks_piece(char *buf, int max, void *state)
{
    struct tracks_state *s = state;

    json_begin(buf, max);
    if(s->left < 0 || s->db != tagcache_commit_id())
        return 0;
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    if(tracks_walk(s, track_write) && s->left > 0)
        return json_length();   /* the piece is full: on from here */
    json_cat("]}");
    s->left = -1;
    return json_length();
}

static void reply_tracks(struct http_conn *c, const struct http_req *r)
{
    struct tracks_state s;

    memset(&s, 0, sizeof(s));
    if(!query_filter(c, r, &s.f))
        return;
    s.db = tagcache_commit_id();
    query_page(r, &s.offset, &s.limit);
    tracks_walk(&s, track_count);
    s.album = s.at = 0;
    tracks_walk(&s, track_skip);
    s.sent = 0;
    s.left = MIN(s.limit, MAX(s.total - s.offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, tracks_piece, &s,
                   sizeof(s));
}

/* Search */

enum { FIND_ARTISTS, FIND_ALBUMS, FIND_TRACKS, FIND_DONE };

struct search_state {
    int row, found, limit;
    uint8_t stage, types;       /* types: bits of FIND_* */
    bool open;                  /* the stage's object is begun */
    char q[QUERY_MAX];
};

_Static_assert(sizeof(struct search_state) <= HTTP_GEN_STATE,
               "a search's place must fit the connection's");

/* Row n of the stage's table, written when it matches; false past the
 * table's end */
static bool search_row(struct search_state *s, int n, bool *matched)
{
    struct tagcache_album al;
    struct tagcache_artist ar;
    uint64_t key;
    int idx;

    *matched = false;
    switch(s->stage) {
    case FIND_ARTISTS:
        if(!tagcache_artist_get(n, &ar))
            return false;
        if(artist_albums(&ar, KIND_ALL) <= 0
           || !text_match(api_seek_name(name, tag_albumartist, ar.seek), s->q))
            return true;
        *matched = true;
        if(s->found < s->limit) {
            json_cat(s->found ? "," : "");
            api_json_artist(&ar, artist_albums(&ar, KIND_DEFAULT));
            json_cat("}");
        }
        return true;
    case FIND_ALBUMS:
        if(!tagcache_album_get(n, &al))
            return false;
        if(!text_match(api_seek_name(name, tag_album, al.album_seek), s->q))
            return true;
        *matched = true;
        if(s->found < s->limit) {
            json_cat(s->found ? "," : "");
            api_json_album(&al);
            json_cat("}");
        }
        return true;
    default:
        if(!tagcache_path_slot(n, &key, &idx))
            return false;
        if(idx < 0 || !tagcache_entry_string(idx, tag_title, name,
                                             sizeof(name))
           || !text_match(name, s->q))
            return true;
        *matched = true;
        if(s->found < s->limit) {
            json_cat(s->found ? "," : "");
            api_json_track(idx, false);
            json_cat("}");
        }
        return true;
    }
}

static int search_piece(char *buf, int max, void *state)
{
    static const char *const keys[] = { "artists", "albums", "tracks" };
    struct search_state *s = state;
    bool matched;

    json_begin(buf, max);
    if(s->stage == FIND_DONE)
        return 0;
    if(s->row < 0) {
        json_cat("{\"type\":\"search\"");
        json_key_str("q", s->q);
        s->row = 0;
    }
    for(; s->stage < FIND_DONE; s->stage++, s->row = 0, s->found = 0) {
        if(!(s->types & (1 << s->stage)))
            continue;
        if(!s->open) {
            json_cat(",\"%s\":{\"limit\":%d,\"items\":[", keys[s->stage],
                     s->limit);
            s->open = true;
        }
        while(1) {
            int mark = json_mark();

            if(!search_row(s, s->row, &matched))
                break;
            if(json_full()) {
                json_rewind(mark);
                return json_length();
            }
            s->found += matched;
            s->row++;
        }
        json_cat("],\"total\":%d}", s->found);
        s->open = false;
    }
    json_cat("}");
    return json_length();
}

static void reply_search(struct http_conn *c, const struct http_req *r)
{
    struct search_state s;
    char raw[QUERY_MAX * 3], types[40];

    memset(&s, 0, sizeof(s));
    if(!api_query_str(r->query, "q", raw, sizeof(raw))) {
        api_problem(c, 400, "bad-request", "Give q, the text to find.");
        return;
    }
    for(char *p = raw; *p; p++)
        if(*p == '+')
            *p = ' ';
    if(!api_url_decode(raw, s.q, sizeof(s.q)) || strlen(s.q) < 2) {
        api_problem(c, 400, "bad-request", "Give at least two letters.");
        return;
    }
    s.types = (1 << FIND_ARTISTS) | (1 << FIND_ALBUMS) | (1 << FIND_TRACKS);
    if(api_query_str(r->query, "types", types, sizeof(types)))
        s.types = (strstr(types, "artist") ? 1 << FIND_ARTISTS : 0)
                | (strstr(types, "album") ? 1 << FIND_ALBUMS : 0)
                | (strstr(types, "track") ? 1 << FIND_TRACKS : 0);
    s.limit = MIN(MAX(api_query_num(r->query, "limit",
                                    SEARCH_LIMIT_DEFAULT), 1),
                  SEARCH_LIMIT_MAX);
    s.row = -1;
    http_reply_gen(c, 200, "application/json", NO_STORE, search_piece, &s,
                   sizeof(s));
}

/* Charts */

enum chart { CHART_MOST, CHART_RECENT, CHART_FORGOTTEN };

struct chart_state {
    int at, limit;
    uint8_t chart;
    bool artists, started;
};

static int16_t chart_rows[CHART_MAX];
static int chart_count;

/* Row n's place in the chart: higher first; false to leave it out */
static bool chart_score(enum chart chart, bool artists, int n, long *score)
{
    struct tagcache_album al;
    struct tagcache_artist ar;
    long plays, played;

    if(artists) {
        if(!tagcache_artist_get(n, &ar)
           || artist_albums(&ar, KIND_DEFAULT) <= 0)
            return false;
        plays = ar.playcount;
        played = ar.lastplayed;
    } else {
        if(!tagcache_album_get(n, &al) || !album_of_kind(&al, KIND_DEFAULT))
            return false;
        plays = al.playcount;
        played = al.lastplayed;
    }
    if(plays <= 0)
        return false;
    switch(chart) {
    case CHART_MOST:   *score = plays; return true;
    case CHART_RECENT: *score = played; return true;
    default:
        *score = -played;       /* the longest unplayed of the well liked */
        return plays >= FORGOTTEN_PLAYS;
    }
}

/* The top `limit` rows into chart_rows */
static void make_chart(enum chart chart, bool artists, int limit)
{
    static long scores[CHART_MAX];
    int count = artists ? tagcache_artist_count() : tagcache_album_count();

    chart_count = 0;
    for(int n = 0; n < count; n++) {
        long score;
        int at;

        if(!chart_score(chart, artists, n, &score))
            continue;
        for(at = chart_count; at > 0 && scores[at - 1] < score; at--)
            ;
        if(at >= limit)
            continue;
        if(chart_count < limit)
            chart_count++;
        memmove(&scores[at + 1], &scores[at],
                (chart_count - 1 - at) * sizeof(scores[0]));
        memmove(&chart_rows[at + 1], &chart_rows[at],
                (chart_count - 1 - at) * sizeof(chart_rows[0]));
        scores[at] = score;
        chart_rows[at] = n;
    }
}

static int chart_piece(char *buf, int max, void *state)
{
    struct chart_state *s = state;
    struct tagcache_album al;
    struct tagcache_artist ar;

    json_begin(buf, max);
    if(s->at < 0)
        return 0;
    make_chart(s->chart, s->artists, s->limit);
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":0,\"limit\":%d,\"items\":[",
                 chart_count, s->limit);
        s->started = true;
    }
    for(; s->at < chart_count; s->at++) {
        int mark = json_mark();

        json_cat(s->at ? "," : "");
        if(s->artists) {
            tagcache_artist_get(chart_rows[s->at], &ar);
            api_json_artist(&ar, artist_albums(&ar, KIND_DEFAULT));
        } else {
            tagcache_album_get(chart_rows[s->at], &al);
            api_json_album(&al);
        }
        json_cat("}");
        if(json_full()) {
            json_rewind(mark);
            return json_length();
        }
    }
    json_cat("]}");
    s->at = -1;
    return json_length();
}

static void reply_chart(struct http_conn *c, const struct http_req *r,
                        const char *which)
{
    static const char *const names[] = {
        [CHART_MOST] = "most-played", [CHART_RECENT] = "recently-played",
        [CHART_FORGOTTEN] = "forgotten",
    };
    struct chart_state s;
    char type[12];
    unsigned i;

    for(i = 0; i < ARRAYLEN(names); i++)
        if(strcmp(which, names[i]) == 0)
            break;
    if(i == ARRAYLEN(names)) {
        api_problem(c, 404, "not-found", "No such chart.");
        return;
    }
    memset(&s, 0, sizeof(s));
    s.chart = i;
    s.artists = api_query_str(r->query, "type", type, sizeof(type))
                && strcmp(type, "artist") == 0;
    s.limit = MIN(MAX(api_query_num(r->query, "limit", 20), 1), CHART_MAX);
    http_reply_gen(c, 200, "application/json", NO_STORE, chart_piece, &s,
                   sizeof(s));
}

/* The routes */

static void art_redirect(struct http_conn *c, const struct http_req *r,
                         unsigned int key)
{
    char path[64];

    if(!key) {
        api_problem(c, 404, "not-found", "It has no art.");
        return;
    }
    snprintf(path, sizeof(path), "/art/%08x%s%s", key,
             r->query[0] ? "?" : "", r->query);
    api_redirect(c, path);
}

static void reply_album(struct http_conn *c, int n,
                        const struct tagcache_album *al)
{
    int count = api_album_tracks(n, al, rows, ARRAYLEN(rows));

    json_begin(api_json, API_JSON_MAX);
    api_json_album(al);
    json_cat(",\"tracks\":[");
    for(int i = 0; i < count; i++) {
        int mark = json_mark();

        json_cat(i ? "," : "");
        api_json_track(rows[i].idx, false);
        json_cat("}");
        if(json_full() || json_length() > API_JSON_MAX - ALBUM_TAIL) {
            /* Past what one answer holds: the rest from tracks_href */
            json_rewind(mark);
            break;
        }
    }
    json_cat("],\"tracks_href\":\"" API_BASE "/albums/%08lx/tracks\"}",
             (unsigned long)al->art_hash);
    api_reply(c, 200);
}

static void albums_route(struct http_conn *c, const struct http_req *r,
                         const struct api_path *p)
{
    struct list_state s;
    struct tagcache_album al;
    unsigned int id;
    int n;

    memset(&s, 0, sizeof(s));
    if(p->n == 1) {
        s.what = LIST_ALBUMS;
        if(query_filter(c, r, &s.f))
            reply_list(c, r, &s);
    } else if(!api_id32(p->seg[1], &id) || (n = api_album_row(id, &al)) < 0) {
        api_problem(c, 404, "not-found", "No such album.");
    } else if(p->n == 2) {
        reply_album(c, n, &al);
    } else if(p->n == 3 && strcmp(p->seg[2], "tracks") == 0) {
        s.what = LIST_ALBUM_TRACKS;
        s.f.artist = n;
        reply_list(c, r, &s);
    } else if(p->n == 3 && strcmp(p->seg[2], "art") == 0) {
        art_redirect(c, r, al.art_hash);
    } else if(p->n == 3 && strcmp(p->seg[2], "notes") == 0) {
        api_album_notes(c, &al);
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

static void artists_route(struct http_conn *c, const struct http_req *r,
                          const struct api_path *p)
{
    struct list_state s;
    struct tagcache_artist ar;
    unsigned int id;
    char of[12];

    memset(&s, 0, sizeof(s));
    s.f.kind = query_kind(r->query);
    if(p->n == 1) {
        s.what = LIST_ARTISTS;
        reply_list(c, r, &s);
    } else if(!api_id32(p->seg[1], &id) || api_artist_row(id, &ar) < 0) {
        api_problem(c, 404, "not-found", "No such artist.");
    } else if(p->n == 2) {
        json_begin(api_json, API_JSON_MAX);
        api_json_artist(&ar, artist_albums(&ar, s.f.kind));
        json_cat(",\"albums_href\":\"" API_BASE "/albums?artist=%08lx\","
                 "\"tracks_href\":\"" API_BASE "/tracks?artist=%08lx\"}",
                 (unsigned long)ar.art_hash, (unsigned long)ar.art_hash);
        api_reply(c, 200);
    } else if(p->n == 3 && strcmp(p->seg[2], "albums") == 0) {
        s.what = LIST_ALBUMS;
        s.f.artist = ar.art_hash;
        s.f.by_artist = true;
        reply_list(c, r, &s);
    } else if(p->n == 3 && strcmp(p->seg[2], "art") == 0) {
        bool portrait = api_query_str(r->query, "of", of, sizeof(of))
                        && strcmp(of, "portrait") == 0;

        art_redirect(c, r, portrait ? ar.art_hash : ar.cover_hash);
    } else if(p->n == 3 && strcmp(p->seg[2], "bio") == 0) {
        api_artist_bio(c, &ar);
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

static void tracks_route(struct http_conn *c, const struct http_req *r,
                         const struct api_path *p)
{
    struct tagcache_album al;
    uint64_t key;
    int idx;

    if(p->n == 1) {
        reply_tracks(c, r);
        return;
    }
    if(!api_id64(p->seg[1], &key) || (idx = tagcache_find_key(key)) < 0) {
        api_problem(c, 404, "not-found", "No such track.");
    } else if(p->n == 2) {
        json_begin(api_json, API_JSON_MAX);
        api_json_track(idx, true);
        json_cat("}");
        api_reply(c, 200);
    } else if(p->n == 3 && strcmp(p->seg[2], "art") == 0) {
        art_redirect(c, r, tagcache_album_get(tagcache_album_of(idx), &al)
                           ? al.art_hash : 0);
    } else if(p->n == 3 && strcmp(p->seg[2], "lyrics") == 0) {
        api_lyrics(c, idx);
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

/* /genres, /years and /decades, and one of them */
static void groups_route(struct http_conn *c, const struct http_req *r,
                         const struct api_path *p)
{
    struct list_state s;
    struct group *g;
    unsigned int id;
    char *end;

    memset(&s, 0, sizeof(s));
    s.what = p->seg[0][0] == 'g' ? LIST_GENRES
           : p->seg[0][0] == 'y' ? LIST_YEARS : LIST_DECADES;
    if(p->n == 1) {
        reply_list(c, r, &s);
        return;
    }
    if(s.what == LIST_GENRES) {
        make_genres();
        g = api_id32(p->seg[1], &id) ? find_group(genres, genre_count, id)
                                     : NULL;
    } else {
        make_years();
        id = strtoul(p->seg[1], &end, 10);
        g = *end ? NULL : s.what == LIST_YEARS
            ? find_group(years, year_count, id)
            : find_group(decades, decade_count, id);
    }
    if(!g || p->n > 2) {
        api_problem(c, 404, "not-found", "No such resource.");
        return;
    }
    json_begin(api_json, API_JSON_MAX);
    if(s.what == LIST_GENRES)
        json_genre(g);
    else
        json_year(g, s.what == LIST_DECADES);
    json_cat("}");
    api_reply(c, 200);
}

bool api_library(struct http_conn *c, const struct http_req *r,
                 const struct api_path *p)
{
    static const char *const routes[] = {
        "albums", "artists", "tracks", "genres", "years", "decades",
        "search", "charts",
    };
    const char *what = p->seg[0];
    unsigned i;

    for(i = 0; i < ARRAYLEN(routes); i++)
        if(strcmp(what, routes[i]) == 0)
            break;
    if(i == ARRAYLEN(routes))
        return false;
    if(!api_method(c, r, HTTP_GET) || !api_library_ready(c))
        return true;
    switch(i) {
    case 0: albums_route(c, r, p); break;
    case 1: artists_route(c, r, p); break;
    case 2: tracks_route(c, r, p); break;
    case 3: case 4: case 5: groups_route(c, r, p); break;
    case 6:
        if(p->n == 1)
            reply_search(c, r);
        else
            api_problem(c, 404, "not-found", "No such resource.");
        break;
    default:
        if(p->n == 2)
            reply_chart(c, r, p->seg[1]);
        else
            api_problem(c, 404, "not-found", "Name a chart.");
        break;
    }
    return true;
}
