/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player's web API, /api/v1: its router, what its areas share, and the
 * device.
 *
 * The conventions, which every endpoint keeps:
 * - resources are plural nouns with ids in the path; GET reads, POST to a
 *   collection creates, PATCH changes fields, PUT sets, DELETE removes; an
 *   action that is not a state is a sub-resource (POST /player/next);
 * - JSON in snake_case, times in ms (_ms), dates in Unix seconds (_at),
 *   levels in dB (_db); a field with no value is left out;
 * - every object has id, type and href, and art where it has a picture; a
 *   reference to another object is {"id","type","name","href"};
 * - ids survive a rebuild: a track's is its path key (16 hex digits), an
 *   album's its cover key (art_hash, the hash of its names), an artist's
 *   the hash of its name (8 hex digits each);
 * - a collection is {"total","offset","limit","items"}, taking offset,
 *   limit, sort and filters named after fields;
 * - errors are RFC 9457 problem+json, with a type from a fixed list;
 * - work that waits on the audio thread or the disk is a worker job,
 *   answered 202 with Location /jobs/{id}, its end sent as a "job" event.
 *
 * Parts: answers, errors and redirects; jobs; requests' queries, ids and
 * names; references; the library; the router.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "database/tagcache.h"
#include "metadata/art_cache.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/web_worker.h"

#define API_VERSION             1

char api_json[API_JSON_MAX];

/* Answers, errors and redirects */

void api_reply(struct http_conn *c, int status)
{
    if(json_full()) {
        api_problem(c, 500, "too-large", "The answer outgrew its buffer.");
        return;
    }
    http_reply(c, status, "application/json", NO_STORE, api_json,
               json_length());
}

static const char *problem_title(int status)
{
    switch(status) {
    case 400: return "Bad request";
    case 403: return "Forbidden";
    case 404: return "Not found";
    case 405: return "Method not allowed";
    case 409: return "Conflict";
    case 412: return "Changed since read";
    case 416: return "Outside the file";
    case 507: return "The disk is full";
    case 501: return "Not implemented yet";
    case 503: return "Unavailable";
    default:  return "Server error";
    }
}

void api_problem(struct http_conn *c, int status, const char *type,
                 const char *detail)
{
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"type\":\"%s\",\"title\":\"%s\",\"status\":%d", type,
             problem_title(status), status);
    json_key_str("detail", detail);
    json_cat("}");
    http_reply(c, status, "application/problem+json", NO_STORE, api_json,
               json_length());
}

void api_redirect(struct http_conn *c, const char *path)
{
    static char headers[MAX_PATH];

    snprintf(headers, sizeof(headers),
             "Location: " API_BASE "%s\r\nCache-Control: no-cache\r\n", path);
    http_reply(c, 302, NULL, headers, NULL, 0);
}

/* Jobs */

static void json_job(const struct web_job_state *s)
{
    json_cat("{\"id\":\"%d\",\"type\":\"job\",\"href\":\"" API_BASE
             "/jobs/%d\",\"kind\":\"%s\",\"state\":\"%s\"", s->id, s->id,
             s->kind, !s->done ? "running" : s->status ? "failed" : "done");
    if(s->status)
        json_cat(",\"status\":%d", s->status);
    if(s->detail)
        json_key_str("detail", s->detail);
    if(s->result[0])
        json_cat(",\"result\":\"%s\"", s->result);
    json_cat("}");
}

void api_accepted(struct http_conn *c, int id)
{
    static char headers[96];
    struct web_job_state s;

    if(!id || !web_worker_state(id, &s)) {
        api_problem(c, 503, "busy", "Another change is still being made.");
        return;
    }
    snprintf(headers, sizeof(headers), "Location: " API_BASE
             "/jobs/%d\r\nCache-Control: no-store\r\n", id);
    json_begin(api_json, API_JSON_MAX);
    json_job(&s);
    http_reply(c, 202, "application/json", headers, api_json,
               json_length());
}

static void get_job(struct http_conn *c, const char *seg)
{
    struct web_job_state s;

    if(!web_worker_state(atoi(seg), &s)) {
        api_problem(c, 404, "not-found", "No such job, or it is long done.");
        return;
    }
    json_begin(api_json, API_JSON_MAX);
    json_job(&s);
    api_reply(c, 200);
}

void api_tick(void)
{
    struct web_job_state s;
    int id = web_worker_finished();

    if(id && http_stream_count() && web_worker_state(id, &s)) {
        json_begin(api_json, API_JSON_MAX);
        json_cat("event: job\ndata: ");
        json_job(&s);
        json_cat("\n\n");
        http_stream_send(api_json, json_length());
    }
    api_device_tick();
    api_player_tick();
}

bool api_method(struct http_conn *c, const struct http_req *r,
                enum http_method m)
{
    if(r->method == m || (m == HTTP_GET && r->method == HTTP_HEAD))
        return true;
    api_problem(c, 405, "bad-request", "That method is not used here.");
    return false;
}

bool api_library_ready(struct http_conn *c)
{
    if(tagcache_is_in_ram() && tagcache_album_count())
        return true;
    api_problem(c, 503, "library-loading", "The iPod is loading its library.");
    return false;
}

/* Requests' queries and ids */

static const char *query_find(const char *q, const char *key)
{
    int n = strlen(key);

    while(q && *q) {
        if(strncmp(q, key, n) == 0 && q[n] == '=')
            return q + n + 1;
        q = strchr(q, '&');
        if(q)
            q++;
    }
    return NULL;
}

long api_query_num(const char *query, const char *key, long def)
{
    const char *v = query_find(query, key);

    return v ? strtol(v, NULL, 10) : def;
}

void api_query_page(const char *query, int def, int max, int *offset,
                    int *limit)
{
    *offset = MAX(api_query_num(query, "offset", 0), 0);
    *limit = MIN(MAX(api_query_num(query, "limit", def), 1), max);
}

bool api_query_str(const char *query, const char *key, char *out, int size)
{
    const char *v = query_find(query, key);
    int n = 0;

    if(!v)
        return false;
    while(v[n] && v[n] != '&' && n < size - 1) {
        out[n] = v[n];
        n++;
    }
    out[n] = '\0';
    return true;
}

static bool hex_digits(const char *s, int digits, uint64_t *v)
{
    *v = 0;
    for(int i = 0; i < digits; i++) {
        int ch = s[i], d;

        if(ch >= '0' && ch <= '9')
            d = ch - '0';
        else if(ch >= 'a' && ch <= 'f')
            d = ch - 'a' + 10;
        else
            return false;
        *v = *v << 4 | d;
    }
    return s[digits] == '\0';
}

static int hex_value(int ch)
{
    return ch >= '0' && ch <= '9' ? ch - '0'
         : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
         : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
}

bool api_url_decode(const char *in, char *out, int size)
{
    int n = 0;

    for(; *in && n < size - 1; in++) {
        int ch = *in;

        if(ch == '%') {
            int hi = hex_value(in[1]), lo = hi < 0 ? -1 : hex_value(in[2]);

            if(lo < 0)
                return false;
            ch = hi << 4 | lo;
            in += 2;
            if(ch == 0 || ch == '/')
                return false;
        }
        out[n++] = ch;
    }
    out[n] = '\0';
    return !*in;
}

void api_url_encode(const char *in, char *out, int size)
{
    static const char hex[] = "0123456789ABCDEF";
    int n = 0;

    for(; *in && n < size - 4; in++) {
        unsigned char ch = *in;

        if((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
           || (ch >= '0' && ch <= '9') || strchr("-._~", ch)) {
            out[n++] = ch;
        } else {
            out[n++] = '%';
            out[n++] = hex[ch >> 4];
            out[n++] = hex[ch & 15];
        }
    }
    out[n] = '\0';
}

bool api_id32(const char *s, unsigned int *id)
{
    uint64_t v;

    if(!s || !hex_digits(s, 8, &v))
        return false;
    *id = v;
    return true;
}

bool api_id64(const char *s, uint64_t *id)
{
    return s && hex_digits(s, 16, id);
}

/* References */

void api_ref32(const char *key, const char *type, const char *coll,
               unsigned int id, const char *name)
{
    json_cat(",\"%s\":{\"id\":\"%08x\",\"type\":\"%s\"", key, id, type);
    json_key_str("name", name);
    json_cat(",\"href\":\"" API_BASE "/%s/%08x\"}", coll, id);
}

void api_art_link(const char *field, unsigned int key)
{
    if(key)
        json_cat(",\"%s\":\"" API_BASE "/art/%08x\"", field, key);
}

/* The library */

static void library(struct http_conn *c)
{
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"type\":\"library\",\"href\":\"" API_BASE "/library\"");
    json_cat(",\"state\":\"%s\"", tagcache_is_in_ram() ? "ready" : "loading");
    json_cat(",\"commit\":%ld", (long)tagcache_commit_id());
    json_cat(",\"album_count\":%d,\"artist_count\":%d",
             tagcache_album_count(), tagcache_artist_count());
    json_cat(",\"art_generation\":%u}", art_cache_generation());
    api_reply(c, 200);
}

/* The router */

void api_request(struct http_conn *c, const struct http_req *r,
                 const char *path)
{
    static char buf[MAX_PATH];
    struct api_path p;
    char *s, *save;

    /* A file's path keeps its slashes */
    if(strncmp(path, "/files", 6) == 0 && (path[6] == '/' || !path[6])) {
        api_files(c, r, path + 6);
        return;
    }
    strlcpy(buf, path, sizeof(buf));
    p.n = 0;
    for(s = strtok_r(buf, "/", &save); s && p.n < API_SEGMENTS;
        s = strtok_r(NULL, "/", &save))
        p.seg[p.n++] = s;

    if(p.n == 1 && strcmp(p.seg[0], "library") == 0) {
        if(api_method(c, r, HTTP_GET))
            library(c);
    } else if(p.n == 2 && strcmp(p.seg[0], "jobs") == 0) {
        if(api_method(c, r, HTTP_GET))
            get_job(c, p.seg[1]);
    } else if(p.n == 0 || !(api_player(c, r, &p) || api_queue(c, r, &p)
                            || api_playlists(c, r, &p)
                            || api_library(c, r, &p) || api_books(c, r, &p)
                            || api_mixes(c, r, &p) || api_notes(c, r, &p)
                            || api_report(c, r, &p) || api_device(c, r, &p)
                            || api_art(c, r, &p))) {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}
