/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The queue: /queue and /queue/items, and the player's shuffle and repeat,
 * which reorder it.
 *
 * Reading runs on the stack's thread: a row's file comes from the playlist,
 * a read of the control file at worst. Every change is a worker job,
 * answered 202 with the job, since each waits on the audio thread or
 * rewrites the control file. Positions count from where the queue starts,
 * which with shuffle or a resumed queue need not be the playlist's first
 * entry.
 *
 * Replacing the queue starts the music as soon as the chosen track and a
 * few after it are in, unless it is to be shuffled, which needs them all.
 *
 * Parts: positions; the jobs; reading; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "audio.h"
#include "settings.h"
#include "playlist/playlist.h"
#include "playlist/stations.h"
#include "database/sound_mix.h"
#include "metadata/book_resume.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"
#include "net/api_source.h"
#include "net/web_worker.h"

#define PLAY_AHEAD              3
#define LIMIT_DEFAULT           100
#define LIMIT_MAX               500

enum { WHERE_NEXT, WHERE_LAST, WHERE_SHUFFLED };

static struct web_job req_job;

/* Positions */

/* The playlist index of queue position `pos`, or -1 past its end */
static int raw_index(int pos)
{
    int amount = playlist_amount();

    if(pos < 0 || pos >= amount)
        return -1;
    return (playlist_get_first_index(NULL) + pos) % amount;
}

static int queue_position(void)
{
    struct playlist_info *pl = playlist_get_current();
    int amount = playlist_amount();
    int index = pl->index - pl->first_index;

    return index < 0 ? index + amount : index;
}

/* The jobs */

struct insert_state {
    struct playlist_insert_context ctx;
    uint64_t start;
    int added;                  /* in all, across reopenings */
    int first;                  /* the start track's place, -1 until in */
    int ahead;                  /* added after it */
    bool open, started, play_early;
};

static bool insert_open(struct insert_state *s, int position)
{
    if(playlist_insert_context_create(NULL, &s->ctx, position, false,
                                      false) < 0) {
        /* create() keeps the playlist lock even when it fails */
        playlist_insert_context_release(&s->ctx);
        return false;
    }
    s->open = true;
    return true;
}

static void insert_close(struct insert_state *s)
{
    if(s->open)
        playlist_insert_context_release(&s->ctx);
    s->open = false;
}

/* Adds one file; once the start track and a few after it are in, plays */
static bool insert_file(const char *path, uint64_t key, void *data)
{
    struct insert_state *s = data;
    int count = s->ctx.count;

    if(s->first < 0 && (!s->start || key == s->start))
        s->first = s->added;
    if(playlist_insert_context_add(&s->ctx, path) < 0)
        return false;
    playlist_insert_context_yield(&s->ctx);
    if(s->ctx.count == count)
        return true;                    /* not found: left out */
    s->added++;
    if(s->first >= 0 && s->play_early && !s->started
       && ++s->ahead > PLAY_AHEAD) {
        insert_close(s);
        playlist_start(s->first, 0, 0);
        s->started = true;
        if(!insert_open(s, PLAYLIST_INSERT_LAST))
            return false;
    }
    return true;
}

/* job->source replaces the queue; job->flag shuffles it. A mood or journey
 * is built and started as the player's Mood Playlist is, and a station is
 * tuned to. */
static int run_replace(struct web_job *j)
{
    static struct insert_state s;
    int index;

    if(j->source.type == SOURCE_STATION) {
        if(stations_tune(j->source.id))
            return 0;
        j->detail = "That station has nothing to play.";
        return 404;
    }
    if(j->source.type == SOURCE_MIX || j->source.type == SOURCE_WIND_DOWN) {
        static char seed[MAX_PATH];
        int added;

        if(!api_source_seed_path(&j->source, seed, sizeof(seed))) {
            j->detail = "There is no track to start it from.";
            return 404;
        }
        added = j->source.type == SOURCE_MIX
              ? sound_mix_from_track_unasked(seed, global_settings.mix_length,
                                             NULL)
              : sound_mix_winddown_unasked(seed, 0,
                                           j->source.id * 60000L, NULL);
        if(added > 0)
            return 0;
        j->detail = added == SOUND_MIX_NO_RECORD
                    ? "That track's sound has not been scanned."
                    : "Nothing in the library is near enough to it.";
        return 404;
    }
    if(j->source.type == SOURCE_MOOD || j->source.type == SOURCE_JOURNEY) {
        if(sound_mix_mood_unasked(j->source.id, j->source.to,
                                  global_settings.mix_length, NULL) > 0)
            return 0;
        j->detail = "Nothing in the library fits it; is the sound scanned?";
        return 404;
    }

    memset(&s, 0, sizeof(s));
    s.start = j->start;
    s.first = -1;
    s.play_early = !j->flag && !global_settings.playlist_shuffle;
    book_resume_save();
    if(playlist_create(NULL, NULL) < 0 || !insert_open(&s,
                                                       PLAYLIST_INSERT_LAST)) {
        j->detail = "The queue could not be made.";
        return 500;
    }
    if(!api_source_each(&j->source, insert_file, &s)) {
        insert_close(&s);
        j->detail = "The library is being updated.";
        return 503;
    }
    insert_close(&s);
    if(s.started)
        return 0;
    if(s.added == 0) {
        j->detail = "None of its files was found.";
        return 404;
    }
    index = s.first >= 0 ? s.first : 0;
    if(j->flag || global_settings.playlist_shuffle) {
        index = playlist_shuffle(0, j->flag ? -1 : index);
        if(j->flag || !global_settings.play_selected)
            index = 0;
    }
    playlist_start(index, 0, 0);
    return 0;
}

/* job->source added where job->a says */
static int run_add(struct web_job *j)
{
    static struct insert_state s;
    static const int where[] = {
        [WHERE_NEXT] = PLAYLIST_INSERT, [WHERE_LAST] = PLAYLIST_INSERT_LAST,
        [WHERE_SHUFFLED] = PLAYLIST_INSERT_SHUFFLED,
    };

    if(playlist_amount() == 0 || !(audio_status() & AUDIO_STATUS_PLAY)) {
        j->start = 0;
        j->flag = false;
        return run_replace(j);
    }
    memset(&s, 0, sizeof(s));
    s.first = -1;
    if(!insert_open(&s, where[j->a])) {
        j->detail = "The queue could not be added to.";
        return 500;
    }
    if(!api_source_each(&j->source, insert_file, &s)) {
        insert_close(&s);
        j->detail = "The library is being updated.";
        return 503;
    }
    insert_close(&s);
    return 0;
}

/* Positions a and b, checked when the job was made, may have moved since */
static int run_move(struct web_job *j)
{
    int from = raw_index(j->a), to = raw_index(j->b);

    if(from < 0 || to < 0 || playlist_move(NULL, from, to) < 0) {
        j->detail = "The queue has changed.";
        return 409;
    }
    return 0;
}

static int run_remove(struct web_job *j)
{
    int index = raw_index(j->a);

    if(index < 0 || playlist_delete(NULL, index) < 0) {
        j->detail = "The queue has changed.";
        return 409;
    }
    return 0;
}

/* All but the playing track, which goes on playing */
static int run_clear(struct web_job *j)
{
    (void)j;
    playlist_remove_all_tracks(NULL);
    return 0;
}

/* job->flag: shuffled, otherwise sorted back */
static int run_order(struct web_job *j)
{
    if(j->flag)
        playlist_randomise(NULL, current_tick, true);
    else
        playlist_sort(NULL, true);
    return 0;
}

/* The player's shuffle (job->a, -1 to leave) and repeat (job->b), as iAP
 * sets them: saved, the queue reordered or the tracks ahead reloaded */
static int run_modes(struct web_job *j)
{
    bool playing = audio_status() & AUDIO_STATUS_PLAY;

    if(j->a >= 0 && j->a != global_settings.playlist_shuffle) {
        global_settings.playlist_shuffle = j->a;
        settings_save();
        if(playing && stations_playing() < 0) {
            if(j->a)
                playlist_randomise(NULL, current_tick, true);
            else
                playlist_sort(NULL, true);
        }
    }
    if(j->b >= 0 && j->b != global_settings.repeat_mode) {
        global_settings.repeat_mode = j->b;
        settings_save();
        if(playing)
            audio_flush_and_reload_tracks();
    }
    return 0;
}

/* Reading */

struct items_state {
    int row, left, sent, total, offset, limit;
    bool started;
};

_Static_assert(sizeof(struct items_state) <= HTTP_GEN_STATE,
               "the queue's place must fit the connection's");

static int items_piece(char *buf, int max, void *state)
{
    struct items_state *s = state;
    struct playlist_track_info info;

    json_begin(buf, max);
    if(s->left < 0)
        return 0;
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0; s->row++) {
        int mark = json_mark(), index = raw_index(s->row);

        if(index < 0 || playlist_get_track_info(NULL, index, &info) < 0)
            break;
        json_cat("%s{\"type\":\"queue_item\",\"position\":%d,\"href\":\""
                 API_BASE "/queue/items/%d\"", s->sent ? "," : "", s->row,
                 s->row);
        if(info.attr & PLAYLIST_ATTR_QUEUED)
            json_cat(",\"queued\":true");
        json_cat(",\"track\":");
        api_json_file(info.filename);
        json_cat("}");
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

static void get_items(struct http_conn *c, const struct http_req *r)
{
    struct items_state s;

    memset(&s, 0, sizeof(s));
    s.total = playlist_amount();
    s.offset = MAX(api_query_num(r->query, "offset", 0), 0);
    s.limit = MIN(MAX(api_query_num(r->query, "limit", LIMIT_DEFAULT), 1),
                  LIMIT_MAX);
    s.row = s.offset;
    s.left = MIN(s.limit, MAX(s.total - s.offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, items_piece, &s,
                   sizeof(s));
}

static void get_queue(struct http_conn *c)
{
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"type\":\"queue\",\"href\":\"" API_BASE "/queue\","
             "\"position\":%d,\"length\":%d,\"items_href\":\"" API_BASE
             "/queue/items\"}", queue_position(), playlist_amount());
    api_reply(c, 200);
}

/* The routes */

static void start_job(struct http_conn *c, int (*run)(struct web_job *),
                      const char *kind)
{
    req_job.run = run;
    req_job.kind = kind;
    api_accepted(c, web_worker_start(&req_job));
}

/* A request body's source into req_job; false having answered */
static bool body_source(struct http_conn *c, const struct http_req *r,
                        bool queue_allowed)
{
    const char *detail;

    if(!api_source_parse(r->body, &req_job.source, &detail)) {
        api_problem(c, 400, "bad-request", detail);
        return false;
    }
    if(!queue_allowed && req_job.source.type == SOURCE_QUEUE) {
        api_problem(c, 400, "bad-request", "The queue is not a source here.");
        return false;
    }
    if(r->method != HTTP_PUT && !api_source_listable(&req_job.source)) {
        api_problem(c, 400, "bad-request",
                    "A station, a mix or a wind-down can only be played.");
        return false;
    }
    if(req_job.source.type != SOURCE_PLAYLIST && !api_library_ready(c))
        return false;
    if(global_settings.party_mode && audio_status()) {
        api_problem(c, 409, "party-mode",
                    "Party Mode is on: the queue cannot be changed.");
        return false;
    }
    return true;
}

static void put_queue(struct http_conn *c, const struct http_req *r)
{
    const char *start = json_value(r->body, "start");
    const char *shuffle = json_value(r->body, "shuffle");
    char id[18];

    if(!body_source(c, r, false))
        return;
    req_job.start = 0;
    if(start && *start == '{') {
        const char *v = json_value(start, "track");

        if(!v || *v != '"' || strlen(v) < 18 || v[17] != '"') {
            api_problem(c, 400, "bad-request", "Start from a track id.");
            return;
        }
        memcpy(id, v + 1, 16);
        id[16] = '\0';
        if(!api_id64(id, &req_job.start)) {
            api_problem(c, 400, "bad-request", "Start from a track id.");
            return;
        }
    }
    req_job.flag = shuffle && strncmp(shuffle, "true", 4) == 0;
    start_job(c, run_replace, "queue");
}

static void post_items(struct http_conn *c, const struct http_req *r)
{
    if(!body_source(c, r, false))
        return;
    req_job.a = json_is(r->body, "position", "next") ? WHERE_NEXT
              : json_is(r->body, "position", "shuffled") ? WHERE_SHUFFLED
              : WHERE_LAST;
    start_job(c, run_add, "queue");
}

static void patch_queue(struct http_conn *c, const struct http_req *r)
{
    if(!json_is(r->body, "order", "shuffled")
       && !json_is(r->body, "order", "sorted")) {
        api_problem(c, 400, "bad-request",
                    "Give \"order\": \"shuffled\" or \"sorted\".");
        return;
    }
    req_job.flag = json_is(r->body, "order", "shuffled");
    start_job(c, run_order, "queue");
}

static void item_route(struct http_conn *c, const struct http_req *r,
                       const char *seg)
{
    char *end;
    long pos = strtol(seg, &end, 10);

    if(*end || raw_index(pos) < 0) {
        api_problem(c, 404, "not-found", "No such queue position.");
    } else if(r->method == HTTP_DELETE) {
        req_job.a = pos;
        start_job(c, run_remove, "queue");
    } else if(r->method == HTTP_PATCH) {
        const char *to = json_value(r->body, "position");

        if(!to || *to < '0' || *to > '9'
           || raw_index(strtol(to, NULL, 10)) < 0) {
            api_problem(c, 400, "bad-request",
                        "Give \"position\", a place in the queue.");
            return;
        }
        req_job.a = pos;
        req_job.b = strtol(to, NULL, 10);
        start_job(c, run_move, "queue");
    } else if(api_method(c, r, HTTP_GET)) {
        struct playlist_track_info info;

        if(playlist_get_track_info(NULL, raw_index(pos), &info) < 0) {
            api_problem(c, 404, "not-found", "No such queue position.");
            return;
        }
        json_begin(api_json, API_JSON_MAX);
        json_cat("{\"type\":\"queue_item\",\"position\":%ld,\"href\":\""
                 API_BASE "/queue/items/%ld\",\"track\":", pos, pos);
        api_json_file(info.filename);
        json_cat("}");
        api_reply(c, 200);
    }
}

int api_player_modes(int shuffle, int repeat)
{
    req_job.a = shuffle;
    req_job.b = repeat;
    req_job.run = run_modes;
    req_job.kind = "player";
    return web_worker_start(&req_job);
}

bool api_queue(struct http_conn *c, const struct http_req *r,
               const struct api_path *p)
{
    if(strcmp(p->seg[0], "queue") != 0)
        return false;
    if(p->n == 1) {
        if(r->method == HTTP_PUT)
            put_queue(c, r);
        else if(r->method == HTTP_PATCH)
            patch_queue(c, r);
        else if(api_method(c, r, HTTP_GET))
            get_queue(c);
    } else if(strcmp(p->seg[1], "items") != 0) {
        return false;
    } else if(p->n == 2) {
        if(r->method == HTTP_POST)
            post_items(c, r);
        else if(r->method == HTTP_DELETE)
            start_job(c, run_clear, "queue");
        else if(api_method(c, r, HTTP_GET))
            get_items(c, r);
    } else if(p->n == 3) {
        item_route(c, r, p->seg[2]);
    } else {
        return false;
    }
    return true;
}
