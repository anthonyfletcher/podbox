/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Spoken word and the other shelves: /books, /podcasts, /listening,
 * /videos and /ebooks.
 *
 * A book and a podcast are albums the database files as spoken word, named
 * by the album's id. A book's place is the one the player saved for it, and
 * the time left is worked out from its tracks' lengths; an episode's state
 * is the player's own, from its play count and last position. Marking a
 * book can stop playback, so it is a worker job; marking an episode writes
 * the database's figures, which its own thread does.
 *
 * Videos and ebooks are named by their path key, from the documents walk's
 * indexes, which are read from the disk a page at a time.
 *
 * Parts: books; bookmarks; podcasts; listening; videos and ebooks; the
 * routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "metadata.h"
#include "database/tagcache.h"
#include "database/db_spoken.h"
#include "database/db_episode.h"
#include "database/path_key.h"
#include "metadata/book_resume.h"
#include "metadata/book_marks.h"
#include "metadata/listen_stats.h"
/* /videos: on a player with the Videos shelf, as SOURCES builds it */
#if defined(HAVE_VIDEO_DECODER) || defined(HAVE_BCMFW_VIDEO)     || (defined(SIMULATOR) && (defined(IPOD_VIDEO) || defined(IPOD_6G)))
#define API_VIDEOS
#include "files/video_index.h"
#include "files/video_marks.h"
#endif
#include "files/book_index.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"
#include "net/web_worker.h"

#define LIMIT_DEFAULT           100
#define LIMIT_MAX               500
#define VIDEO_MARKS_MAX         512
#define DESCRIPTION_MAX         1024

enum { KIND_BOOK = 1, KIND_PODCAST = 2 };

static struct api_track_row rows[API_ALBUM_TRACKS_MAX];
static char book_id[BOOK_ID_MAX];
static char text[DESCRIPTION_MAX];
static struct web_job req_job;

static void query_page(const struct http_req *r, int *offset, int *limit)
{
    *offset = MAX(api_query_num(r->query, "offset", 0), 0);
    *limit = MIN(MAX(api_query_num(r->query, "limit", LIMIT_DEFAULT), 1),
                 LIMIT_MAX);
}

/* Books */

static const char *const left_names[] = {
    [BOOK_LEFT_PARTWAY] = "partway", [BOOK_LEFT_ENDED] = "partway",
    [BOOK_LEFT_FINISHED] = "finished", [BOOK_LEFT_UNSTARTED] = "unstarted",
};

/* The book's place and time: its state, where it is and how long is left */
static void json_book_place(int n, const struct tagcache_album *al)
{
    struct book_resume pos;
    int count = api_album_tracks(n, al, rows, ARRAYLEN(rows));
    long total = 0, left = 0, len, at_len = 0;
    int at = -1;
    bool saved = book_resume_id_of(al->album_seek, al->artist_seek, book_id,
                                   sizeof(book_id))
                 && book_resume_find(book_id, &pos);

    for(int i = 0; i < count; i++) {
        if(tagcache_entry_numeric(rows[i].idx, tag_length, &len))
            total += len;
        if(saved && pos.track && tagcache_entry_key(rows[i].idx) == pos.track) {
            at = i;
            at_len = len;
        }
    }
    json_cat(",\"state\":\"%s\"", !saved ? "unstarted"
             : left_names[pos.left]);
    if(saved && at >= 0 && pos.left <= BOOK_LEFT_ENDED) {
        char id[17];

        api_track_id(id, pos.track);
        json_cat(",\"position\":{\"track\":{\"id\":\"%s\",\"type\":\"track\","
                 "\"href\":\"" API_BASE "/tracks/%s\"},\"position_ms\":%lu}",
                 id, id, pos.left == BOOK_LEFT_ENDED ? 0 : pos.elapsed);
        for(int i = at; i < count; i++)
            if(tagcache_entry_numeric(rows[i].idx, tag_length, &len))
                left += len;
        left -= pos.left == BOOK_LEFT_ENDED ? at_len : (long)pos.elapsed;
    } else {
        left = saved && pos.left == BOOK_LEFT_FINISHED ? 0 : total;
    }
    json_cat(",\"duration_ms\":%ld,\"remaining_ms\":%ld", total,
             MAX(left, 0));
    if(al->series_part)
        json_cat(",\"series_part\":%d", al->series_part);
}

/* An album as a book or a podcast */
static void json_spoken(const struct tagcache_album *al, const char *type,
                        const char *coll)
{
    api_json_album_as(al, type, coll);
}

/* The row of the spoken album with that id, or -1 */
static int spoken_row(const char *seg, int kind, struct tagcache_album *al)
{
    unsigned int id;
    int n;

    if(!api_id32(seg, &id) || (n = api_album_row(id, al)) < 0
       || db_spoken_album_kind(al) != kind)
        return -1;
    return n;
}

static int run_mark_book(struct web_job *j)
{
    if(!book_resume_mark(j->path, j->a)) {
        j->detail = "The mark could not be saved.";
        return 500;
    }
    return 0;
}

/* Bookmarks */

struct marks_walk {
    int want, at;
    bool found;
    char path[MAX_PATH];
    unsigned long elapsed, offset;
};

static bool mark_json(const struct book_mark *m, void *data)
{
    struct marks_walk *w = data;
    int mark = json_mark();

    json_cat("%s{\"type\":\"bookmark\",\"position\":%d,\"href\":\"" API_BASE
             "/books/%s/bookmarks/%d\"", w->at ? "," : "", w->at,
             w->path, w->at);
    json_key_str("label", m->label);
    json_cat(",\"position_ms\":%lu,\"track\":", m->elapsed);
    api_json_file(m->path);
    json_cat("}");
    if(json_full()) {
        /* Past what one answer holds */
        json_rewind(mark);
        return false;
    }
    w->at++;
    return true;
}

static bool mark_find(const struct book_mark *m, void *data)
{
    struct marks_walk *w = data;

    if(w->at++ != w->want)
        return true;
    strlcpy(w->path, m->path, sizeof(w->path));
    w->elapsed = m->elapsed;
    w->offset = m->offset;
    w->found = true;
    return false;
}

static void bookmarks_route(struct http_conn *c, const struct http_req *r,
                            const struct api_path *p,
                            const struct tagcache_album *al)
{
    static struct marks_walk w;
    static char loaded[BOOK_ID_MAX];

    memset(&w, 0, sizeof(w));
    if(!book_resume_id_of(al->album_seek, al->artist_seek, book_id,
                          sizeof(book_id))) {
        api_problem(c, 404, "not-found", "No such book.");
        return;
    }
    if(p->n == 3 && r->method == HTTP_POST) {
        if(!book_resume_loaded(loaded, sizeof(loaded))
           || strcmp(loaded, book_id) != 0) {
            api_problem(c, 409, "conflict",
                        "Only the book playing can be bookmarked.");
        } else if(!book_marks_add_playing()) {
            api_problem(c, 500, "server-error", "The bookmark was not saved.");
        } else {
            http_reply(c, 201, NULL, NO_STORE, NULL, 0);
        }
    } else if(p->n == 3 && api_method(c, r, HTTP_GET)) {
        snprintf(w.path, sizeof(w.path), "%08lx", (unsigned long)al->art_hash);
        json_begin(api_json, API_JSON_MAX);
        json_cat("{\"items\":[");
        book_marks_each(book_id, mark_json, &w);
        json_cat("],\"total\":%d}", w.at);
        api_reply(c, 200);
    } else if(p->n == 4 && api_method(c, r, HTTP_DELETE)) {
        w.want = atoi(p->seg[3]);
        book_marks_each(book_id, mark_find, &w);
        if(!w.found)
            api_problem(c, 404, "not-found", "No such bookmark.");
        else if(!book_marks_delete(book_id, w.path, w.elapsed, w.offset))
            api_problem(c, 500, "server-error", "It could not be deleted.");
        else
            http_reply(c, 204, NULL, NO_STORE, NULL, 0);
    } else if(p->n > 4) {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

/* Podcasts */

static const char *episode_state(int idx)
{
    long elapsed = 0, plays = 0;

    tagcache_entry_numeric(idx, tag_lastelapsed, &elapsed);
    tagcache_entry_numeric(idx, tag_playcount, &plays);
    return elapsed > 0 ? "partway" : plays > 0 ? "finished" : "unstarted";
}

static int compare_newest(const void *a, const void *b)
{
    const struct api_track_row *x = a, *y = b;

    return x->order == y->order ? 0 : x->order > y->order ? -1 : 1;
}

/* A show's episodes into rows[], newest first */
static int show_episodes(int n, const struct tagcache_album *al)
{
    int count = api_album_tracks(n, al, rows, ARRAYLEN(rows));

    for(int i = 0; i < count; i++) {
        long track = 0, mtime = 0;

        tagcache_entry_numeric(rows[i].idx, tag_tracknumber, &track);
        tagcache_entry_numeric(rows[i].idx, tag_mtime, &mtime);
        if(!tagcache_entry_string(rows[i].idx, tag_title, text, sizeof(text)))
            text[0] = '\0';
        rows[i].order = db_episode_key(text, al->track_repeats ? 0 : track,
                                       mtime);
    }
    qsort(rows, count, sizeof(rows[0]), compare_newest);
    return count;
}

static void json_show_counts(int n, const struct tagcache_album *al)
{
    int count = api_album_tracks(n, al, rows, ARRAYLEN(rows));
    int unstarted = 0, partway = 0, finished = 0;

    for(int i = 0; i < count; i++) {
        const char *s = episode_state(rows[i].idx);

        if(s[0] == 'u')
            unstarted++;
        else if(s[0] == 'p')
            partway++;
        else
            finished++;
    }
    json_cat(",\"episodes\":{\"unstarted\":%d,\"partway\":%d,\"finished\":%d,"
             "\"href\":\"" API_BASE "/podcasts/%08lx/episodes\"}", unstarted,
             partway, finished, (unsigned long)al->art_hash);
}

static void json_episode(int idx, unsigned int show)
{
    api_json_track(idx, false);
    json_cat(",\"state\":\"%s\",\"episode_href\":\"" API_BASE
             "/podcasts/%08x/episodes/", episode_state(idx), show);
    api_track_id(text, tagcache_entry_key(idx));
    json_cat("%s\"}", text);
}

/* PATCH an episode: finished, or unstarted, as the player marks one */
static void patch_episode(struct http_conn *c, const struct http_req *r,
                          int idx)
{
    long plays = 0;

    tagcache_entry_numeric(idx, tag_playcount, &plays);
    if(json_is(r->body, "state", "finished")) {
        tagcache_update_numeric(idx, tag_playcount, MAX(plays, 1));
    } else if(json_is(r->body, "state", "unstarted")) {
        tagcache_update_numeric(idx, tag_playcount, 0);
    } else {
        api_problem(c, 400, "bad-request",
                    "Give \"state\": \"finished\" or \"unstarted\".");
        return;
    }
    tagcache_update_numeric(idx, tag_lastelapsed, 0);
    tagcache_update_numeric(idx, tag_lastoffset, 0);
    http_reply(c, 204, NULL, NO_STORE, NULL, 0);
}

/* Collections of books, shows and episodes */

enum { LIST_BOOKS, LIST_SHOWS, LIST_EPISODES, LIST_VIDEOS, LIST_EBOOKS };

struct list_state {
    int32_t db;
    int row, left, sent, total, offset, limit;
    int album;                  /* episodes: the show's row */
    uint8_t what;
    bool started;
};

_Static_assert(sizeof(struct list_state) <= HTTP_GEN_STATE,
               "a list's place must fit the connection's");

/* Videos and ebooks: the index walked to row `want`, writing it */
struct index_walk {
    int want, at;
    bool write, found;
    uint64_t key;               /* or found by this key */
};

#ifdef API_VIDEOS
static struct video_mark vmarks[VIDEO_MARKS_MAX];
static int vmark_count;

static void json_video(const struct video_entry *e)
{
    static const char *const kinds[] = {
        [VIDEO_KIND_NONE] = "video", [VIDEO_KIND_MOVIE] = "movie",
        [VIDEO_KIND_TV] = "tv", [VIDEO_KIND_MUSIC] = "music_video",
        [VIDEO_KIND_PODCAST] = "podcast",
    };
    uint64_t key = path_key(e->path);
    const struct video_mark *m = video_marks_find(vmarks, vmark_count, key);
    char id[17];

    api_track_id(id, key);
    json_cat("{\"id\":\"%s\",\"type\":\"video\",\"href\":\"" API_BASE
             "/videos/%s\",\"kind\":\"%s\"", id, id,
             (unsigned)e->kind < ARRAYLEN(kinds) ? kinds[e->kind] : "video");
    json_key_str("title", e->title);
    if(e->show[0])
        json_key_str("show", e->show);
    if(e->artist[0])
        json_key_str("artist", e->artist);
    if(e->season)
        json_cat(",\"season\":%d", e->season);
    if(e->episode)
        json_cat(",\"episode\":%d", e->episode);
    if(e->year)
        json_cat(",\"year\":%d", e->year);
    if(e->length_ms)
        json_cat(",\"duration_ms\":%lu", (unsigned long)e->length_ms);
    json_cat(",\"state\":\"%s\"", !m ? "unstarted"
             : m->state == VIDEO_MARK_WATCHED ? "finished" : "partway");
    if(m && m->state == VIDEO_MARK_STARTED)
        json_cat(",\"progress_permille\":%d", m->permille);
    json_key_str("path", e->path);
    json_cat("}");
}

static bool video_step(const struct video_entry *e, void *data)
{
    struct index_walk *w = data;

    if(w->key ? path_key(e->path) != w->key : w->at++ != w->want)
        return true;
    w->found = true;
    if(w->write)
        json_video(e);
    return false;
}
#endif

static void json_ebook(const struct book_entry *e)
{
    char id[17];

    api_track_id(id, path_key(e->path));
    json_cat("{\"id\":\"%s\",\"type\":\"ebook\",\"href\":\"" API_BASE
             "/ebooks/%s\"", id, id);
    json_key_str("title", e->title);
    if(e->author[0])
        json_key_str("author", e->author);
    if(e->series[0]) {
        json_key_str("series", e->series);
        json_cat(",\"series_position\":%d", e->series_pos);
    }
    json_cat(",\"parts\":%d", e->parts);
    json_key_str("path", e->path);
    json_cat("}");
}

static bool ebook_step(const struct book_entry *e, void *data)
{
    struct index_walk *w = data;

    if(w->key ? path_key(e->path) != w->key : w->at++ != w->want)
        return true;
    w->found = true;
    if(w->write)
        json_ebook(e);
    return false;
}

/* Index row `want` (or the entry of `key`), written when `write` */
static bool index_entry(int what, int want, uint64_t key, bool write)
{
    static struct book_index_text btext;
    struct index_walk w = { want, 0, write, false, key };

#ifdef API_VIDEOS
    static struct video_index_text vtext;

    if(what == LIST_VIDEOS) {
        vmark_count = video_marks_read(vmarks, VIDEO_MARKS_MAX);
        video_index_each(video_step, &w, &vtext);
        return w.found;
    }
#else
    (void)what;
#endif
    book_index_each(ebook_step, &w, &btext);
    return w.found;
}

static int index_count(int what)
{
    int n = 0;

    while(index_entry(what, n, 0, false))
        n++;
    return n;
}

/* Whether the list's row n is in it, and when `write` its item written */
static bool list_row(struct list_state *s, int n, bool write)
{
    struct tagcache_album al;

    switch(s->what) {
    case LIST_BOOKS:
    case LIST_SHOWS:
        if(!tagcache_album_get(n, &al) || db_spoken_album_kind(&al)
           != (s->what == LIST_BOOKS ? KIND_BOOK : KIND_PODCAST))
            return false;
        if(write) {
            if(s->what == LIST_BOOKS) {
                json_spoken(&al, "book", "books");
                json_book_place(n, &al);
            } else {
                json_spoken(&al, "podcast", "podcasts");
                json_show_counts(n, &al);
            }
            json_cat("}");
        }
        return true;
    case LIST_EPISODES:
        if(write)
            json_episode(rows[n].idx, tagcache_album_get(s->album, &al)
                                      ? al.art_hash : 0);
        return true;
    default:
        return index_entry(s->what, n, 0, write);
    }
}

static int list_rows(struct list_state *s)
{
    struct tagcache_album al;

    switch(s->what) {
    case LIST_BOOKS:
    case LIST_SHOWS:    return tagcache_album_count();
    case LIST_EPISODES:
        return tagcache_album_get(s->album, &al)
               ? show_episodes(s->album, &al) : 0;
    default:            return s->total;
    }
}

static int list_piece(char *buf, int max, void *state)
{
    struct list_state *s = state;
    int rows_n;

    json_begin(buf, max);
    if(s->left < 0 || (s->what < LIST_VIDEOS
                       && s->db != tagcache_commit_id()))
        return 0;
    rows_n = list_rows(s);
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0 && s->row < rows_n; s->row++) {
        int mark = json_mark();

        if(!list_row(s, s->row, false))
            continue;
        if(s->sent)
            json_cat(",");
        list_row(s, s->row, true);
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

static void reply_list(struct http_conn *c, const struct http_req *r,
                       struct list_state *s)
{
    int rows_n;

    s->db = tagcache_commit_id();
    query_page(r, &s->offset, &s->limit);
    if(s->what >= LIST_VIDEOS) {
        s->total = index_count(s->what);
        s->row = s->offset;
    } else {
        rows_n = list_rows(s);
        s->row = rows_n;
        for(int n = 0; n < rows_n; n++) {
            if(!list_row(s, n, false))
                continue;
            if(s->total++ == s->offset)
                s->row = n;
        }
    }
    s->left = MIN(s->limit, MAX(s->total - s->offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, list_piece, s,
                   sizeof(*s));
}

/* Listening */

static void json_listening(const char *key, int kind)
{
    struct listen_stats all;
    int items, finished;

    listen_stats_sum(kind, &all, &items, &finished);
    json_cat("\"%s\":{\"count\":%d,\"finished\":%d,\"listened_s\":%lu,"
             "\"days\":%d,\"best_streak_days\":%d,\"longest_play_s\":%lu}",
             key, items, finished, (unsigned long)all.seconds, all.days,
             all.best_streak, (unsigned long)all.longest);
}

/* The routes */

static void books_route(struct http_conn *c, const struct http_req *r,
                        const struct api_path *p)
{
    struct list_state s;
    struct tagcache_album al;
    struct listen_stats st;
    int n;

    memset(&s, 0, sizeof(s));
    if(p->n == 1) {
        if(api_method(c, r, HTTP_GET)) {
            s.what = LIST_BOOKS;
            reply_list(c, r, &s);
        }
        return;
    }
    if((n = spoken_row(p->seg[1], KIND_BOOK, &al)) < 0) {
        api_problem(c, 404, "not-found", "No such book.");
    } else if(p->n >= 3 && strcmp(p->seg[2], "bookmarks") == 0) {
        bookmarks_route(c, r, p, &al);
    } else if(p->n > 2) {
        api_problem(c, 404, "not-found", "No such resource.");
    } else if(r->method == HTTP_PATCH) {
        int left = json_is(r->body, "state", "finished") ? BOOK_LEFT_FINISHED
                 : json_is(r->body, "state", "unstarted") ? BOOK_LEFT_UNSTARTED
                 : json_is(r->body, "state", "partway") ? BOOK_LEFT_PARTWAY
                 : -1;

        if(left < 0 || !book_resume_id_of(al.album_seek, al.artist_seek,
                                          req_job.path,
                                          sizeof(req_job.path))) {
            api_problem(c, 400, "bad-request", "Give \"state\": \"finished\","
                        " \"unstarted\" or \"partway\".");
            return;
        }
        req_job.a = left;
        req_job.run = run_mark_book;
        req_job.kind = "book";
        api_accepted(c, web_worker_start(&req_job));
    } else if(api_method(c, r, HTTP_GET)) {
        json_begin(api_json, API_JSON_MAX);
        json_spoken(&al, "book", "books");
        json_book_place(n, &al);
        if(listen_stats_get(book_resume_key(book_id), &st))
            json_cat(",\"listening\":{\"listened_s\":%lu,\"days\":%d}",
                     (unsigned long)st.seconds, st.days);
        json_cat(",\"tracks_href\":\"" API_BASE "/albums/%08lx/tracks\","
                 "\"bookmarks_href\":\"" API_BASE "/books/%08lx/bookmarks\"}",
                 (unsigned long)al.art_hash, (unsigned long)al.art_hash);
        api_reply(c, 200);
    }
}

static void podcasts_route(struct http_conn *c, const struct http_req *r,
                           const struct api_path *p)
{
    struct list_state s;
    struct tagcache_album al;
    uint64_t key;
    int n, idx;

    memset(&s, 0, sizeof(s));
    if(p->n == 1) {
        if(api_method(c, r, HTTP_GET)) {
            s.what = LIST_SHOWS;
            reply_list(c, r, &s);
        }
        return;
    }
    if((n = spoken_row(p->seg[1], KIND_PODCAST, &al)) < 0) {
        api_problem(c, 404, "not-found", "No such podcast.");
    } else if(p->n == 2) {
        if(api_method(c, r, HTTP_GET)) {
            json_begin(api_json, API_JSON_MAX);
            json_spoken(&al, "podcast", "podcasts");
            json_show_counts(n, &al);
            json_cat("}");
            api_reply(c, 200);
        }
    } else if(strcmp(p->seg[2], "episodes") != 0 || p->n > 4) {
        api_problem(c, 404, "not-found", "No such resource.");
    } else if(p->n == 3) {
        if(api_method(c, r, HTTP_GET)) {
            s.what = LIST_EPISODES;
            s.album = n;
            reply_list(c, r, &s);
        }
    } else if(!api_id64(p->seg[3], &key) || (idx = tagcache_find_key(key)) < 0
              || tagcache_album_of(idx) != n) {
        api_problem(c, 404, "not-found", "No such episode.");
    } else if(r->method == HTTP_PATCH) {
        patch_episode(c, r, idx);
    } else if(api_method(c, r, HTTP_GET)) {
        static struct tagcache_search tcs;
        static char path[MAX_PATH];
        bool described = false;

        if(tagcache_search_ready() && tagcache_search(&tcs, tag_filename)) {
            described = tagcache_retrieve(&tcs, idx, tag_filename, path,
                                          sizeof(path))
                        && db_episode_comment(path, text, sizeof(text));
            tagcache_search_finish(&tcs);
        }
        json_begin(api_json, API_JSON_MAX);
        api_json_track(idx, true);
        json_cat(",\"state\":\"%s\"", episode_state(idx));
        if(described)
            json_key_str("description", text);
        json_cat("}");
        api_reply(c, 200);
    }
}

static void index_route(struct http_conn *c, const struct http_req *r,
                        const struct api_path *p, int what)
{
    struct list_state s;
    uint64_t key;

    if(!api_method(c, r, HTTP_GET))
        return;
    memset(&s, 0, sizeof(s));
    s.what = what;
    if(p->n == 1) {
        reply_list(c, r, &s);
        return;
    }
    json_begin(api_json, API_JSON_MAX);
    if(p->n != 2 || !api_id64(p->seg[1], &key)
       || !index_entry(what, 0, key, true))
        api_problem(c, 404, "not-found", "No such resource.");
    else
        api_reply(c, 200);
}

bool api_books(struct http_conn *c, const struct http_req *r,
               const struct api_path *p)
{
    const char *what = p->seg[0];

#ifdef API_VIDEOS
    if(strcmp(what, "videos") == 0) {
        index_route(c, r, p, LIST_VIDEOS);
        return true;
    }
#endif
    if(strcmp(what, "ebooks") == 0) {
        index_route(c, r, p, LIST_EBOOKS);
        return true;
    }
    if(strcmp(what, "books") && strcmp(what, "podcasts")
       && strcmp(what, "listening"))
        return false;
    if(!api_library_ready(c))
        return true;
    if(what[0] == 'b') {
        books_route(c, r, p);
    } else if(what[0] == 'p') {
        podcasts_route(c, r, p);
    } else if(p->n > 1) {
        api_problem(c, 404, "not-found", "No such resource.");
    } else if(api_method(c, r, HTTP_GET)) {
        json_begin(api_json, API_JSON_MAX);
        json_cat("{\"type\":\"listening\",\"href\":\"" API_BASE
                 "/listening\",");
        json_listening("books", KIND_BOOK);
        json_cat(",");
        json_listening("podcasts", KIND_PODCAST);
        json_cat("}");
        api_reply(c, 200);
    }
    return true;
}
