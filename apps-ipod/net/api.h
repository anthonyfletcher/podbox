/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player's web API, /api/v1: the router and what its areas share. The
 * conventions every endpoint keeps are in api.c's header.
 ****************************************************************************/
#ifndef NET_API_H
#define NET_API_H

#include <stdbool.h>
#include <stdint.h>
#include "net/http.h"

#define API_BASE                "/api/v1"
#define API_SEGMENTS            6

/* A request's path past API_BASE, cut at its slashes */
struct api_path {
    int n;
    const char *seg[API_SEGMENTS];
};

/* Answers a request whose path starts with API_BASE; `path` is the rest */
void api_request(struct http_conn *c, const struct http_req *r,
                 const char *path);

/* Each area answers its own paths and returns true, or false, answering
 * nothing, for a path that is not its */
bool api_player(struct http_conn *c, const struct http_req *r,
                const struct api_path *p);
bool api_library(struct http_conn *c, const struct http_req *r,
                 const struct api_path *p);
bool api_art(struct http_conn *c, const struct http_req *r,
             const struct api_path *p);
bool api_queue(struct http_conn *c, const struct http_req *r,
               const struct api_path *p);
bool api_playlists(struct http_conn *c, const struct http_req *r,
                   const struct api_path *p);
bool api_books(struct http_conn *c, const struct http_req *r,
               const struct api_path *p);
bool api_mixes(struct http_conn *c, const struct http_req *r,
               const struct api_path *p);
bool api_notes(struct http_conn *c, const struct http_req *r,
               const struct api_path *p);
bool api_report(struct http_conn *c, const struct http_req *r,
                const struct api_path *p);
bool api_device(struct http_conn *c, const struct http_req *r,
                const struct api_path *p);
/* Ten times a second: Disk Mode, begun a moment after it was asked for */
void api_device_tick(void);
/* /files: `rest` is the path past it, as the request gave it */
void api_files(struct http_conn *c, const struct http_req *r,
               const char *rest);
/* A track's lyrics file; an artist's bio and an album's notes pages, as
 * redirects to /notes */
struct tagcache_artist;
struct tagcache_album;
void api_lyrics(struct http_conn *c, int idx);
void api_artist_bio(struct http_conn *c, const struct tagcache_artist *ar);
void api_album_notes(struct http_conn *c, const struct tagcache_album *al);
/* Ten times a second while the link is up: the event stream, the player's
 * changes and finished jobs */
void api_tick(void);
void api_player_tick(void);
/* Starts the job setting shuffle and repeat (-1 leaves either); its id, or
 * 0 while another job runs */
int api_player_modes(int shuffle, int repeat);
/* Ask the next tick to send every stream the whole state */
void api_player_resend(void);

/* Shared by the areas */

/* The JSON buffer for a whole answer, and sending it */
#define API_JSON_MAX            4096
extern char api_json[API_JSON_MAX];
void api_reply(struct http_conn *c, int status);
/* RFC 9457: {"type","title","status","detail"} */
void api_problem(struct http_conn *c, int status, const char *type,
                 const char *detail);
/* 302 to API_BASE + `path` */
void api_redirect(struct http_conn *c, const char *path);
/* 202 for worker job `id`, with Location; 503 busy for 0 */
void api_accepted(struct http_conn *c, int id);
/* False, having answered 405, unless the method is `m` (GET takes HEAD) */
bool api_method(struct http_conn *c, const struct http_req *r,
                enum http_method m);
/* False, having answered 503, unless the database is in RAM */
bool api_library_ready(struct http_conn *c);

long api_query_num(const char *query, const char *key, long def);
/* A list's page from offset= and limit=: from 0, and 1 to `max` long,
 * `def` when absent */
void api_query_page(const char *query, int def, int max, int *offset,
                    int *limit);
/* The value of key= in a query, copied into `out`; false when absent */
bool api_query_str(const char *query, const char *key, char *out, int size);

/* A path segment's %XX escapes undone; false for a bad one, or one that
 * makes a slash or a NUL */
bool api_url_decode(const char *in, char *out, int size);
/* A name as a path segment: what is not a letter, digit or -._~ as %XX */
void api_url_encode(const char *in, char *out, int size);

/* Ids: 8 hex digits for albums, artists and art; 16 for tracks */
bool api_id32(const char *s, unsigned int *id);
bool api_id64(const char *s, uint64_t *id);

/* ,"key":{"id","type","name","href"}, a reference to another object.
 * `type` is the object's ("album"), `coll` its collection ("albums"). */
void api_ref32(const char *key, const char *type, const char *coll,
               unsigned int id, const char *name);
/* ,"art":"/api/v1/art/<key>", when key is not 0 */
void api_art_link(const char *field, unsigned int key);

#endif
