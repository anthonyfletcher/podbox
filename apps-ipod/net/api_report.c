/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The Playback Report and its badges: /report, /badges and /playback-log.
 *
 * Read from what the report saved the last time it was worked out on the
 * player, never built here: building takes the screen's buffer and puts up
 * progress. So the figures are as of then, for the one year the saved index
 * holds, and a page wanting another year or newer figures is told to open
 * Spun on the player. Rankings are worked out from the saved tables as the
 * report's own are, a pass over a table's records on the disk.
 *
 * Parts: the saved index; totals; rankings; days and weeks; badges; the
 * log; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "system/library_files.h"
#include "database/tagcache.h"
#include "viewers/playback_viewer/pv_stats.h"
#include "viewers/playback_viewer/pv_badges.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"

#define TOP_DEFAULT             20
#define TOP_MAX                 100
#define WEEKS_MAX               600
#define DAY_SECONDS             86400L

static struct pv_saved saved;
static struct pv_agg agg, linked;

/* The saved index */

/* Opens it into `saved`; false, having answered, when there is none */
static bool open_saved(struct http_conn *c)
{
    if(pv_stats_saved_open(&saved))
        return true;
    api_problem(c, 409, "conflict",
                "There is no saved report yet: open Spun on the iPod once.");
    return false;
}

static bool read_row(long at, int row, struct pv_agg *out)
{
    return lseek(saved.fd, at + (long)row * sizeof(*out), SEEK_SET) >= 0
           && read(saved.fd, out, sizeof(*out)) == (ssize_t)sizeof(*out);
}

/* Totals */

static void json_totals(const char *key, const struct pv_totals *t)
{
    json_cat(",\"%s\":{\"plays\":%ld,\"skips\":%ld,\"listened_s\":%ld,"
             "\"night_plays\":%ld,\"artists\":%d,\"tracks\":%d,\"albums\":%d,"
             "\"days\":%d,\"longest_streak_days\":%d", key, t->plays,
             t->skips, t->seconds, t->night, t->artists, t->titles,
             t->albums, t->days, t->streak);
    if(t->ts_min)
        json_cat(",\"first_at\":%lu,\"last_at\":%lu", t->ts_min, t->ts_max);
    json_cat(",\"hours\":[");
    for(int h = 0; h < 24; h++)
        json_cat("%s%d", h ? "," : "", t->hour_hist[h]);
    json_cat("]");
    if(t->best_week_secs)
        json_cat(",\"best_week\":{\"start_at\":%ld,\"listened_s\":%ld}",
                 t->best_week_day * DAY_SECONDS, t->best_week_secs);
    if(t->prev_plays)
        json_cat(",\"previous_year\":{\"plays\":%ld,\"listened_s\":%ld}",
                 t->prev_plays, t->prev_seconds);
    json_cat("}");
}

static void reply_report(struct http_conn *c)
{
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"type\":\"report\",\"href\":\"" API_BASE "/report\"");
    if(saved.year)
        json_cat(",\"year\":%d", saved.year);
    json_totals("totals", &saved.totals);
    json_totals("lifetime", &saved.lifetime);
    json_cat(",\"top_href\":\"" API_BASE "/report/top\",\"days_href\":\""
             API_BASE "/report/days\",\"weeks_href\":\"" API_BASE
             "/report/weeks\",\"badges_href\":\"" API_BASE "/badges\"}");
    api_reply(c, 200);
}

/* Rankings */

enum rank { RANK_PLAYS, RANK_TIME, RANK_SKIPS, RANK_LOYAL, RANK_FORGOTTEN,
            RANK_NIGHT };

static const char *const rank_names[] = {
    [RANK_PLAYS] = "plays", [RANK_TIME] = "time", [RANK_SKIPS] = "skips",
    [RANK_LOYAL] = "loyal", [RANK_FORGOTTEN] = "forgotten",
    [RANK_NIGHT] = "night",
};

/* A row's score for a ranking, as the report's own; 0 leaves it out */
static long rank_score(const struct pv_agg *a, int rank, unsigned long cutoff)
{
    long weight = rank == RANK_TIME ? (long)a->y_seconds : a->y_count;

    switch(rank) {
    case RANK_SKIPS:     return a->y_skips;
    case RANK_LOYAL:     return a->y_skips == 0 ? a->y_count : 0;
    case RANK_FORGOTTEN: return a->last_ts && a->last_ts <= cutoff
                                ? a->y_count : 0;
    case RANK_NIGHT:     return a->y_count ? a->night : 0;
    default:             return weight;
    }
}

static int top_rows[TOP_MAX];
static long top_scores[TOP_MAX];

/* The best `limit` rows of the table at `at`, of `n`, into top_rows */
static int make_top(long at, int n, int rank, int limit)
{
    unsigned long gap = (unsigned long)saved.totals.redis_days * DAY_SECONDS;
    unsigned long cutoff = saved.totals.ts_max > gap
                           ? saved.totals.ts_max - gap : 0;
    int count = 0;

    lseek(saved.fd, at, SEEK_SET);
    for(int i = 0; i < n; i++) {
        long score;
        int k;

        if(read(saved.fd, &agg, sizeof(agg)) != (ssize_t)sizeof(agg))
            break;
        score = rank_score(&agg, rank, cutoff);
        if(score <= 0)
            continue;
        for(k = count; k > 0 && top_scores[k - 1] < score; k--)
            ;
        if(k >= limit)
            continue;
        if(count < limit)
            count++;
        memmove(&top_rows[k + 1], &top_rows[k],
                (count - 1 - k) * sizeof(top_rows[0]));
        memmove(&top_scores[k + 1], &top_scores[k],
                (count - 1 - k) * sizeof(top_scores[0]));
        top_rows[k] = i;
        top_scores[k] = score;
    }
    return count;
}

/* One ranked row: its names, figures and the library's object it is */
static void json_ranked(int place, const char *table, const struct pv_agg *a)
{
    json_cat("%s{\"position\":%d", place ? "," : "", place);
    json_key_str("name", a->name);
    json_cat(",\"plays\":%d,\"listened_s\":%u,\"skips\":%u,\"night_plays\":%u",
             a->y_count, a->y_seconds, a->y_skips, a->night);
    if(a->last_ts)
        json_cat(",\"last_played_at\":%lu", a->last_ts);
    if(saved.year && (a->p_count || a->p_seconds))
        json_cat(",\"previous_year\":{\"plays\":%d,\"listened_s\":%u}",
                 a->p_count, a->p_seconds);
    if(table[0] == 'a' && table[1] == 'r') {
        api_ref32("artist", "artist", "artists", a->art_hash, a->name);
    } else {
        if(a->artist >= 0 && read_row(saved.at_artist, a->artist, &linked))
            api_ref32("artist", "artist", "artists", linked.art_hash,
                      linked.name);
        if(table[1] == 'l')
            api_ref32("album", "album", "albums", a->art_hash, a->name);
        else if(a->album >= 0 && read_row(saved.at_album, a->album, &linked))
            api_ref32("album", "album", "albums", linked.art_hash,
                      linked.name);
    }
    if(table[0] == 't' && pv_agg_file_key(a)
       && tagcache_find_key(pv_agg_file_key(a)) >= 0) {
        char id[17];

        api_track_id(id, pv_agg_file_key(a));
        json_cat(",\"track\":{\"id\":\"%s\",\"type\":\"track\",\"href\":\""
                 API_BASE "/tracks/%s\"}", id, id);
    }
    api_art_link("art", a->art_hash);
    json_cat("}");
}

static void reply_top(struct http_conn *c, const struct http_req *r,
                      const char *table)
{
    char v[12];
    int rank = RANK_PLAYS, limit, count, n;
    long at;

    if(strcmp(table, "artists") == 0) {
        at = saved.at_artist;
        n = saved.n_artist;
    } else if(strcmp(table, "albums") == 0) {
        at = saved.at_album;
        n = saved.n_album;
    } else if(strcmp(table, "tracks") == 0) {
        at = saved.at_title;
        n = saved.n_title;
    } else {
        api_problem(c, 404, "not-found", "Rank artists, albums or tracks.");
        return;
    }
    if(api_query_str(r->query, "rank", v, sizeof(v))) {
        for(rank = 0; rank < (int)ARRAYLEN(rank_names); rank++)
            if(strcmp(v, rank_names[rank]) == 0)
                break;
        if(rank == (int)ARRAYLEN(rank_names)) {
            api_problem(c, 400, "bad-request", "No such ranking.");
            return;
        }
    }
    limit = MIN(MAX(api_query_num(r->query, "limit", TOP_DEFAULT), 1),
                TOP_MAX);
    count = make_top(at, n, rank, limit);
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"type\":\"ranking\",\"rank\":\"%s\",\"items\":[",
             rank_names[rank]);
    for(int i = 0; i < count; i++) {
        int mark = json_mark();

        if(!read_row(at, top_rows[i], &agg))
            break;
        json_ranked(i, table, &agg);
        if(json_full()) {
            json_rewind(mark);
            count = i;
            break;
        }
    }
    json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}", count, limit);
    api_reply(c, 200);
}

/* Days and weeks */

struct days_state {
    int at, left, sent, total, offset, limit;
    bool weeks, started;
};

/* The weeks, Monday to Sunday, summed from the days; how many */
static struct week { long start; long secs; int plays, skips; }
    weeks[WEEKS_MAX];

static int make_weeks(const struct pv_saved *from)
{
    struct pv_day d;
    int count = 0;

    lseek(from->fd, from->at_days, SEEK_SET);
    for(int i = 0; i < from->n_days; i++) {
        long monday;

        if(read(from->fd, &d, sizeof(d)) != (ssize_t)sizeof(d))
            break;
        /* Unix day 4 was a Monday */
        monday = d.day - (d.day + 3) % 7;
        if(count == 0 || weeks[count - 1].start != monday) {
            if(count == WEEKS_MAX)
                break;
            weeks[count].start = monday;
            weeks[count].secs = 0;
            weeks[count].plays = weeks[count].skips = 0;
            count++;
        }
        weeks[count - 1].secs += d.secs;
        weeks[count - 1].plays += d.count;
        weeks[count - 1].skips += d.skips;
    }
    return count;
}

/* Each piece opens the index for itself: the request's has long closed */
static int days_piece(char *buf, int max, void *state)
{
    static struct pv_saved own;
    struct days_state *s = state;
    struct pv_day d;

    json_begin(buf, max);
    if(s->left < 0 || !pv_stats_saved_open(&own))
        return 0;
    if(s->weeks)
        make_weeks(&own);
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0; s->at++) {
        int mark = json_mark();

        json_cat(s->sent ? "," : "");
        if(s->weeks) {
            json_cat("{\"start_at\":%ld,\"plays\":%d,\"listened_s\":%ld,"
                     "\"skips\":%d}", weeks[s->at].start * DAY_SECONDS,
                     weeks[s->at].plays, weeks[s->at].secs,
                     weeks[s->at].skips);
        } else {
            lseek(own.fd, own.at_days + (long)s->at * sizeof(d), SEEK_SET);
            if(read(own.fd, &d, sizeof(d)) != (ssize_t)sizeof(d))
                break;
            json_cat("{\"date_at\":%ld,\"plays\":%d,\"listened_s\":%u,"
                     "\"skips\":%d}", d.day * DAY_SECONDS, d.count, d.secs,
                     d.skips);
        }
        if(json_full()) {
            json_rewind(mark);
            close(own.fd);
            return json_length();
        }
        s->left--;
        s->sent++;
    }
    close(own.fd);
    json_cat("]}");
    s->left = -1;
    return json_length();
}

static void reply_days(struct http_conn *c, const struct http_req *r,
                       bool weeks)
{
    struct days_state s;

    memset(&s, 0, sizeof(s));
    s.weeks = weeks;
    s.total = weeks ? make_weeks(&saved) : saved.n_days;
    s.offset = MAX(api_query_num(r->query, "offset", 0), 0);
    s.limit = MIN(MAX(api_query_num(r->query, "limit", 100), 1), 500);
    s.at = s.offset;
    s.left = MIN(s.limit, MAX(s.total - s.offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, days_piece, &s,
                   sizeof(s));
}

/* Badges */

static bool badge_unlocked[400];
static unsigned long badge_when[ARRAYLEN(badge_unlocked)];

static const char *const tier_names[] = {
    [PV_TIER_GOLD] = "gold", [PV_TIER_ICE] = "ice", [PV_TIER_VIO] = "violet",
    [PV_TIER_EMBER] = "ember", [PV_TIER_OMEGA] = "omega",
    [PV_TIER_PINK] = "pink",
};

/* A secret badge is nameless until earned */
static void json_badge(int i)
{
    const struct pv_badge *b = pv_badges_get(i);
    bool hidden = (b->flags & PV_BADGE_SECRET) && !badge_unlocked[i];

    json_cat("{\"id\":\"%d\",\"type\":\"badge\",\"href\":\"" API_BASE
             "/badges/%d\",\"tier\":\"%s\",\"unlocked\":%s", i, i,
             b->tier < ARRAYLEN(tier_names) ? tier_names[b->tier] : "gold",
             badge_unlocked[i] ? "true" : "false");
    if(hidden) {
        json_cat(",\"secret\":true}");
        return;
    }
    json_key_str("name", b->name);
    json_key_str("description", b->desc);
    if(b->flags & PV_BADGE_SECRET)
        json_cat(",\"secret\":true");
    if(badge_when[i])
        json_cat(",\"unlocked_at\":%lu", badge_when[i]);
    json_cat("}");
}

struct badges_state {
    int at, left, sent, total, offset, limit;
    bool started;
};

static int badges_piece(char *buf, int max, void *state)
{
    struct badges_state *s = state;

    json_begin(buf, max);
    if(s->left < 0)
        return 0;
    pv_badges_read_saved(badge_unlocked, badge_when, ARRAYLEN(badge_unlocked));
    if(!s->started) {
        int unlocked = 0;

        for(int i = 0; i < s->total; i++)
            unlocked += badge_unlocked[i];
        json_cat("{\"total\":%d,\"unlocked\":%d,\"offset\":%d,\"limit\":%d,"
                 "\"items\":[", s->total, unlocked, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0; s->at++) {
        int mark = json_mark();

        json_cat(s->sent ? "," : "");
        json_badge(s->at);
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

static void badges_route(struct http_conn *c, const struct http_req *r,
                         const struct api_path *p)
{
    struct badges_state s;
    int total = MIN(pv_badges_count(), (int)ARRAYLEN(badge_unlocked));
    char *end;

    if(p->n == 1) {
        memset(&s, 0, sizeof(s));
        s.total = total;
        s.offset = MAX(api_query_num(r->query, "offset", 0), 0);
        s.limit = MIN(MAX(api_query_num(r->query, "limit", 100), 1), 500);
        s.at = s.offset;
        s.left = MIN(s.limit, MAX(total - s.offset, 0));
        http_reply_gen(c, 200, "application/json", NO_STORE, badges_piece,
                       &s, sizeof(s));
        return;
    }
    long i = strtol(p->seg[1], &end, 10);

    if(p->n > 2 || *end || i < 0 || i >= total) {
        api_problem(c, 404, "not-found", "No such badge.");
        return;
    }
    pv_badges_read_saved(badge_unlocked, badge_when, ARRAYLEN(badge_unlocked));
    json_begin(api_json, API_JSON_MAX);
    json_badge(i);
    api_reply(c, 200);
}

/* The routes */

bool api_report(struct http_conn *c, const struct http_req *r,
                const struct api_path *p)
{
    const char *what = p->seg[0];

    if(strcmp(what, "report") && strcmp(what, "badges")
       && strcmp(what, "playback-log"))
        return false;
    if(!api_method(c, r, HTTP_GET))
        return true;
    if(what[0] == 'b') {
        badges_route(c, r, p);
        return true;
    }
    if(what[0] == 'p') {
        int fd = open(LIB_PLAYBACK_LOG, O_RDONLY);

        if(p->n > 1 || fd < 0)
            api_problem(c, 404, "not-found", "There is no playback log.");
        else
            http_reply_file(c, 200, "text/plain; charset=utf-8", NO_STORE,
                            NULL, 0, fd, ffilesize(fd));
        return true;
    }
    if(!open_saved(c))
        return true;
    if(p->n == 1) {
        long year = api_query_num(r->query, "year", saved.year);

        if(year != saved.year)
            api_problem(c, 409, "conflict", "The saved report is for "
                        "another year: open that year in Spun on the iPod.");
        else
            reply_report(c);
    } else if(p->n == 3 && strcmp(p->seg[1], "top") == 0) {
        reply_top(c, r, p->seg[2]);
    } else if(p->n == 2 && strcmp(p->seg[1], "days") == 0) {
        reply_days(c, r, false);
    } else if(p->n == 2 && strcmp(p->seg[1], "weeks") == 0) {
        reply_days(c, r, true);
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
    if(saved.fd >= 0)
        close(saved.fd);
    saved.fd = -1;
    return true;
}
