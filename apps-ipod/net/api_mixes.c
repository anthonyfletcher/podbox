/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Moods, journeys and the radio: /moods, /journeys and /stations.
 *
 * A mood is named by a word (calm, energetic, ...) and a journey by its two
 * moods (calm-energetic), never by its place in the menu, which the owner
 * can rearrange. The tracks a mood or journey would play are its preview,
 * made from the sound index as the player makes its list, without touching
 * the queue: a pass over the index, a second or so, on the stack's thread.
 * Playing one is PUT /queue with it as the source.
 *
 * A station is named by its frequency in tenths of a MHz. The band is read
 * from its file, or the first time worked out from the library.
 *
 * Parts: moods and journeys; previews; stations; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "lang.h"
#include "settings.h"
#include "database/sound_index.h"
#include "database/sound_mix.h"
#include "database/sound_mood.h"
#include "settings/menu_layout.h"
#include "playlist/mood_screen.h"
#include "playlist/stations.h"
#include "playlist/on_repeat.h"
#include "playlist/decade_genre.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"
#include "net/api_source.h"

#define PREVIEW_MAX             200
#define PREVIEW_DEFAULT         50
#define NAME_LEN                64

/* Moods and journeys */

static void json_mood(int m)
{
    const char *slug = api_mood_slug(m);

    json_cat("{\"id\":\"%s\",\"type\":\"mood\",\"href\":\"" API_BASE
             "/moods/%s\"", slug, slug);
    json_key_str("name", str(sound_mood_name(m)));
    json_cat(",\"tracks_href\":\"" API_BASE "/moods/%s/tracks\"}", slug);
}

static void json_journey(int lang, int from, int to)
{
    const char *a = api_mood_slug(from), *b = api_mood_slug(to);

    json_cat("{\"id\":\"%s-%s\",\"type\":\"journey\",\"href\":\"" API_BASE
             "/journeys/%s-%s\"", a, b, a, b);
    json_key_str("name", str(lang));
    json_cat(",\"from\":{\"id\":\"%s\",\"type\":\"mood\",\"href\":\""
             API_BASE "/moods/%s\"},\"to\":{\"id\":\"%s\",\"type\":\"mood\","
             "\"href\":\"" API_BASE "/moods/%s\"},\"tracks_href\":\""
             API_BASE "/journeys/%s-%s/tracks\"}", a, a, b, b, a, b);
}

/* The journey called `id`: its moods and name; false when there is none */
static bool find_journey(const char *id, int *lang, int *from, int *to)
{
    for(int n = 0; mood_screen_journey(n, lang, from, to); n++) {
        char slug[NAME_LEN];

        snprintf(slug, sizeof(slug), "%s-%s", api_mood_slug(*from),
                 api_mood_slug(*to));
        if(strcmp(slug, id) == 0)
            return true;
    }
    return false;
}

static void reply_moods(struct http_conn *c, bool journeys)
{
    int lang, from, to, n = 0;

    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"available\":%s,\"items\":[",
             sound_index_exists() ? "true" : "false");
    if(journeys) {
        for(; mood_screen_journey(n, &lang, &from, &to); n++) {
            json_cat(n ? "," : "");
            json_journey(lang, from, to);
        }
    } else {
        for(; n < MOOD_COUNT; n++) {
            json_cat(n ? "," : "");
            json_mood(n);
        }
    }
    json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}", n, n);
    api_reply(c, 200);
}

/* Previews */

static uint64_t preview_keys[PREVIEW_MAX];
static int32_t preview_len[PREVIEW_MAX];
static uint32_t preview_who[PREVIEW_MAX];
static int preview_count, preview_gen;

struct preview_state {
    int at, gen;
    bool started, sent;
};

static int preview_piece(char *buf, int max, void *state)
{
    struct preview_state *s = state;

    json_begin(buf, max);
    if(s->at < 0 || s->gen != preview_gen)
        return 0;
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":0,\"limit\":%d,\"items\":[",
                 preview_count, preview_count);
        s->started = true;
    }
    for(; s->at < preview_count; s->at++) {
        int mark = json_mark(), idx = tagcache_find_key(preview_keys[s->at]);

        if(idx < 0)
            continue;
        json_cat(s->sent ? "," : "");
        api_json_track(idx, false);
        json_cat("}");
        if(json_full()) {
            json_rewind(mark);
            return json_length();
        }
        s->sent = true;
    }
    json_cat("]}");
    s->at = -1;
    return json_length();
}

static void reply_preview(struct http_conn *c, const struct http_req *r,
                          int from, int to)
{
    struct sound_mix_out out = {
        .keys = preview_keys, .len_ms = preview_len, .who = preview_who,
    };
    struct preview_state s = { 0, 0, false, false };
    int want = MIN(MAX(api_query_num(r->query, "limit", PREVIEW_DEFAULT), 1),
                   PREVIEW_MAX);
    int n;

    if(!api_library_ready(c))
        return;
    if(!sound_index_exists()) {
        api_problem(c, 409, "conflict",
                    "The library's sound has not been scanned yet.");
        return;
    }
    n = sound_mix_mood_keys(from, to, want, &out);
    if(n < 0) {
        api_problem(c, 503, "busy", "The mix could not be made now.");
        return;
    }
    preview_count = n;
    s.gen = ++preview_gen;
    http_reply_gen(c, 200, "application/json", NO_STORE, preview_piece, &s,
                   sizeof(s));
}

/* Stations */

static void json_station(int n)
{
    char name[NAME_LEN];
    int freq = stations_freq(n);

    stations_name(n, name, sizeof(name));
    json_cat("{\"id\":\"%d\",\"type\":\"station\",\"href\":\"" API_BASE
             "/stations/%d\",\"frequency_mhz\":\"%d.%d\"", freq, freq,
             freq / 10, freq % 10);
    json_key_str("name", name);
    if(stations_playing() == n)
        json_cat(",\"playing\":true");
    json_cat("}");
}

/* The preset at `seg`'s frequency, or -1 */
static int station_at(const char *seg)
{
    char *end;
    int freq = strtol(seg, &end, 10), off;
    int n;

    if(*end || stations_load() <= 0)
        return -1;
    n = stations_nearest(freq, &off);
    return off == 0 ? n : -1;
}

static void reply_list(struct http_conn *c, bool available)
{
    char name[NAME_LEN];
    int count = available ? stations_addable() : stations_count();
    int n, sent = 0;

    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"items\":[");
    for(n = 0; n < count; n++) {
        int mark = json_mark();

        json_cat(sent ? "," : "");
        if(available) {
            stations_addable_name(n, name, sizeof(name));
            json_cat("{\"id\":\"%d\",\"type\":\"available_station\"", n);
            json_key_str("name", name);
            json_cat("}");
        } else {
            json_station(n);
        }
        if(json_full()) {
            json_rewind(mark);
            break;
        }
        sent++;
    }
    json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}", count, sent);
    api_reply(c, 200);
}

static void stations_route(struct http_conn *c, const struct http_req *r,
                           const struct api_path *p)
{
    int n;

    if(!api_library_ready(c))
        return;
    stations_load();
    if(p->n == 1) {
        if(r->method == HTTP_DELETE) {
            stations_reset();
            http_reply(c, 204, NULL, NO_STORE, NULL, 0);
        } else if(r->method == HTTP_POST) {
            const char *v = json_value(r->body, "available");
            const char *s = v && *v == '"' ? v + 1 : v;

            if(!s || *s < '0' || *s > '9' || atoi(s) >= stations_addable()) {
                api_problem(c, 400, "bad-request",
                            "Give \"available\", an id from "
                            "/stations/available.");
            } else if(!stations_add(atoi(s))) {
                api_problem(c, 409, "conflict", "The band is full.");
            } else {
                http_reply(c, 201, NULL, NO_STORE, NULL, 0);
            }
        } else if(api_method(c, r, HTTP_GET)) {
            reply_list(c, false);
        }
    } else if(p->n == 2 && strcmp(p->seg[1], "available") == 0) {
        if(api_method(c, r, HTTP_GET))
            reply_list(c, true);
    } else if(p->n != 2 || (n = station_at(p->seg[1])) < 0) {
        api_problem(c, 404, "not-found", "No station there.");
    } else if(r->method == HTTP_DELETE) {
        stations_remove(n);
        http_reply(c, 204, NULL, NO_STORE, NULL, 0);
    } else if(api_method(c, r, HTTP_GET)) {
        json_begin(api_json, API_JSON_MAX);
        json_station(n);
        api_reply(c, 200);
    }
}

/* The Playlists screen's rows, and its decades' and genres' */

/* A decade's id is its first year, a genre's its folded name's hash */
static void dg_id(int kind, int which, char *id, int size)
{
    if(kind == DECADE_GENRE_DECADES)
        snprintf(id, size, "%d", decade_genre_first_year(which));
    else
        snprintf(id, size, "%08lx",
                 (unsigned long)decade_genre_id(kind, which));
}

/* A decade's or genre's playlist, its own } left to the caller */
static void json_dg(int kind, int which)
{
    char id[12], name[NAME_LEN];
    const char *what = kind == DECADE_GENRE_DECADES ? "decade" : "genre";

    dg_id(kind, which, id, sizeof(id));
    decade_genre_name(kind, which, name, sizeof(name));
    json_cat("{\"id\":\"%s\",\"type\":\"%s_mix\",\"href\":\"" API_BASE
             "/mixes/%ss/%s\"", id, what, what, id);
    json_key_str("name", name);
    json_cat(",\"source\":{\"type\":\"%s_mix\",\"id\":\"%s\"}", what, id);
}

static void reply_dg(struct http_conn *c, const struct api_path *p, int kind)
{
    int count = decade_genre_offer_count(kind), n, sent = 0;

    json_begin(api_json, API_JSON_MAX);
    if(p->n == 3) {
        for(n = 0; n < count; n++) {
            int which = decade_genre_offer_at(kind, n);
            char id[12];

            dg_id(kind, which, id, sizeof(id));
            if(strcmp(id, p->seg[2]) == 0) {
                json_dg(kind, which);
                json_cat("}");
                api_reply(c, 200);
                return;
            }
        }
        api_problem(c, 404, "not-found", "The library has no playlist "
                    "for it.");
        return;
    }
    json_cat("{\"items\":[");
    for(n = 0; n < count; n++) {
        int mark = json_mark();

        json_cat(sent ? "," : "");
        json_dg(kind, decade_genre_offer_at(kind, n));
        json_cat("}");
        if(json_full()) {
            json_rewind(mark);
            break;
        }
        sent++;
    }
    json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}", count, sent);
    api_reply(c, 200);
}

/* A row of the Playlists screen: one that plays, or one that lists */
static void json_row(bool *first, const char *id, int lang, const char *href,
                     const char *source)
{
    json_cat("%s{\"id\":\"%s\",\"type\":\"playlists_row\"",
             *first ? "" : ",", id);
    json_key_str("name", str(lang));
    if(href)
        json_cat(",\"href\":\"" API_BASE "%s\"", href);
    if(source)
        json_cat(",\"source\":{\"type\":\"%s\"}", source);
    json_cat("}");
    *first = false;
}

/* The rows the player's Playlists screen offers above the saved playlists,
 * each only when the player would offer it */
static void reply_rows(struct http_conn *c)
{
    bool engine = global_settings.playlist_engine && sound_index_exists();
    bool first = true;

    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"items\":[");
    if(on_repeat_offered(false))
        json_row(&first, "on_repeat", LANG_ON_REPEAT, NULL, "on_repeat");
    if(stations_offered())
        json_row(&first, "radio", LANG_RADIO, "/stations", NULL);
    if(engine) {
        json_row(&first, "moods", LANG_MOODS, "/moods", NULL);
        json_row(&first, "journeys", LANG_JOURNEYS, "/journeys", NULL);
    }
    if(decade_genre_offered(DECADE_GENRE_DECADES))
        json_row(&first, "decades", LANG_DECADES, "/mixes/decades", NULL);
    if(decade_genre_offered(DECADE_GENRE_GENRES))
        json_row(&first, "genres", LANG_GENRES, "/mixes/genres", NULL);
    json_cat("]}");
    api_reply(c, 200);
}

static void mixes_route(struct http_conn *c, const struct http_req *r,
                        const struct api_path *p)
{
    if(!api_method(c, r, HTTP_GET) || !api_library_ready(c))
        return;
    if(p->n == 1)
        reply_rows(c);
    else if(p->n <= 3 && strcmp(p->seg[1], "decades") == 0)
        reply_dg(c, p, DECADE_GENRE_DECADES);
    else if(p->n <= 3 && strcmp(p->seg[1], "genres") == 0)
        reply_dg(c, p, DECADE_GENRE_GENRES);
    else
        api_problem(c, 404, "not-found", "No such resource.");
}

/* The routes */

bool api_mixes(struct http_conn *c, const struct http_req *r,
               const struct api_path *p)
{
    bool journeys = strcmp(p->seg[0], "journeys") == 0;
    int lang, from, to;

    if(strcmp(p->seg[0], "stations") == 0) {
        stations_route(c, r, p);
        return true;
    }
    if(strcmp(p->seg[0], "mixes") == 0) {
        mixes_route(c, r, p);
        return true;
    }
    if(!journeys && strcmp(p->seg[0], "moods") != 0)
        return false;
    if(!api_method(c, r, HTTP_GET))
        return true;
    if(p->n == 1) {
        reply_moods(c, journeys);
        return true;
    }
    if(journeys) {
        if(!find_journey(p->seg[1], &lang, &from, &to))
            from = -1;
    } else {
        from = to = api_mood_find(p->seg[1]);
        lang = from >= 0 ? sound_mood_name(from) : 0;
    }
    if(from < 0 || p->n > 3
       || (p->n == 3 && strcmp(p->seg[2], "tracks") != 0)) {
        api_problem(c, 404, "not-found", "No such resource.");
    } else if(p->n == 3) {
        reply_preview(c, r, from, to);
    } else {
        json_begin(api_json, API_JSON_MAX);
        if(journeys)
            json_journey(lang, from, to);
        else
            json_mood(from);
        api_reply(c, 200);
    }
    return true;
}
