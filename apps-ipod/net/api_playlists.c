/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Playlists: /playlists, the .m3u and .m3u8 files in the playlist catalogue
 * folder, named by their file names.
 *
 * Reading, renaming and deleting run on the stack's thread, as short file
 * work. Writing tracks is a worker job: a new playlist written from a
 * source, a source added to the end of one, and a track moved or removed,
 * which copies the file to a new one beside it and renames that over it.
 * New playlists are .m3u8, a full path a line.
 *
 * Parts: names and paths; the jobs; reading; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "strcasecmp.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "dir.h"
#include "playlist/playlist.h"
#include "playlist/builder.h"
#include "playlist/catalog.h"
#include "system/strutil.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"
#include "net/api_source.h"
#include "net/web_worker.h"

#define LIMIT_DEFAULT           100
#define LIMIT_MAX               500
#define NAME_LEN                128

static struct web_job req_job;
static char line[MAX_PATH];
static char track_path[MAX_PATH];

/* Names and paths */

static bool is_playlist_file(const char *name)
{
    const char *ext = strrchr(name, '.');

    /* not macOS's AppleDouble "._" beside each one Finder copied */
    return ext && !(name[0] == '.' && name[1] == '_')
           && (!strcasecmp(ext, ".m3u") || !strcasecmp(ext, ".m3u8"));
}

/* A file name a page may give: no folders, nothing hidden */
static bool name_ok(const char *name)
{
    return name[0] && name[0] != '.' && !strchr(name, '/')
           && !strchr(name, '\\') && strlen(name) < NAME_LEN;
}

static void playlist_path(char *out, int size, const char *file)
{
    char dir[MAX_PATH];

    catalog_get_directory(dir, sizeof(dir));
    snprintf(out, size, "%s/%s", dir, file);
}

/* The last playlist json_playlist() found Build a Playlist's rules in */
static struct builder_playlist built;
static bool built_ok;

/* A playlist's fields, its own } left to the caller */
static void json_playlist(const char *file)
{
    static char path[MAX_PATH];
    char href[NAME_LEN * 3], name[NAME_LEN];
    const char *dot = strrchr(file, '.');

    api_url_encode(file, href, sizeof(href));
    strlcpy(name, file, sizeof(name));
    if(dot && dot - file < (int)sizeof(name))
        name[dot - file] = '\0';
    json_cat("{\"type\":\"playlist\"");
    json_key_str("id", file);
    json_cat(",\"href\":\"" API_BASE "/playlists/%s\"", href);
    json_key_str("name", name);
    json_cat(",\"tracks_href\":\"" API_BASE "/playlists/%s/tracks\"",
             href);
    playlist_path(path, sizeof(path), file);
    built_ok = builder_load(&built, path);
    if(built_ok)
        json_cat(",\"built\":true,\"kept_up_to_date\":%s",
                 built.update ? "true" : "false");
}

/* The jobs */

static bool write_line(const char *path, uint64_t key, void *data)
{
    int fd = *(int *)data;

    (void)key;
    return fdprintf(fd, "%s\n", path) > 0;
}

/* job->path written from job->source; job->flag appends instead */
static int run_write(struct web_job *j)
{
    int fd = open(j->path, j->flag ? O_WRONLY : O_WRONLY | O_CREAT | O_TRUNC,
                  0666);

    if(fd < 0) {
        j->detail = "The playlist could not be written.";
        return 500;
    }
    if(j->flag)
        lseek(fd, 0, SEEK_END);
    if(!api_source_each(&j->source, write_line, &fd)) {
        close(fd);
        j->detail = "The library is being updated.";
        return 503;
    }
    if(close(fd) < 0) {
        j->detail = "The disk may be full.";
        return 500;
    }
    return 0;
}

/* Track a of job->path removed (b < 0) or moved to place b, through a
 * copy renamed over it; other lines stay where they are */
static int run_edit(struct web_job *j)
{
    static char copy[MAX_PATH], moved[MAX_PATH];
    int in, out, track = 0, kept = 0;
    bool found = false, placed = j->b < 0;

    snprintf(copy, sizeof(copy), "%s.new", j->path);
    in = open(j->path, O_RDONLY);
    if(in < 0) {
        j->detail = "No such playlist.";
        return 404;
    }
    while(!placed && read_line(in, moved, sizeof(moved)) > 0)
        if(moved[0] && moved[0] != '#' && track++ == j->a)
            break;
    lseek(in, 0, SEEK_SET);
    out = open(copy, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if(out < 0) {
        close(in);
        j->detail = "The playlist could not be written.";
        return 500;
    }
    track = 0;
    while(read_line(in, line, sizeof(line)) > 0) {
        if(!line[0] || line[0] == '#') {
            fdprintf(out, "%s\n", line);
            continue;
        }
        if(track++ == j->a) {
            found = true;
            continue;
        }
        if(!placed && kept == j->b) {
            fdprintf(out, "%s\n", moved);
            placed = true;
        }
        fdprintf(out, "%s\n", line);
        kept++;
    }
    if(!placed)
        fdprintf(out, "%s\n", moved);
    close(in);
    if(close(out) < 0 || !found || remove(j->path) < 0
       || rename(copy, j->path) < 0) {
        remove(copy);
        j->detail = found ? "The playlist could not be written."
                          : "The playlist has changed.";
        return found ? 500 : 409;
    }
    return 0;
}

/* Reading */

struct list_state {
    int row, left, sent, total, offset, limit;
    int listed_gen;
    bool started, tracks;
};

/* The playlist whose tracks are listed, one at a time: a list of another's
 * moves listed_gen on, and ends one still being sent */
static char listed[MAX_PATH];
static int listed_gen;

_Static_assert(sizeof(struct list_state) <= HTTP_GEN_STATE,
               "a list's place must fit the connection's");

/* The `row`th playlist file's name, counting from 0, or false */
static bool nth_file(int row, char *name, int size)
{
    char dir[MAX_PATH];
    struct dirent *e;
    DIR *d;
    int n = 0;
    bool found = false;

    catalog_get_directory(dir, sizeof(dir));
    d = opendir(dir);
    if(!d)
        return false;
    while((e = readdir(d))) {
        if(!is_playlist_file(e->d_name))
            continue;
        if(n++ == row) {
            strlcpy(name, e->d_name, size);
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

/* The `row`th track's file in `listed`, or false */
static bool nth_track(int row, char *path, int size)
{
    int fd = open(listed, O_RDONLY), n = 0;
    bool found = false;

    if(fd < 0)
        return false;
    while(read_line(fd, line, sizeof(line)) > 0) {
        if(!line[0] || line[0] == '#')
            continue;
        if(n++ == row) {
            found = playlist_line_path(listed, line, path, size) >= 0;
            break;
        }
    }
    close(fd);
    return found;
}

static int count_tracks(const char *path)
{
    int fd = open(path, O_RDONLY), n = 0;

    if(fd < 0)
        return 0;
    while(read_line(fd, line, sizeof(line)) > 0)
        if(line[0] && line[0] != '#')
            n++;
    close(fd);
    return n;
}

static int list_piece(char *buf, int max, void *state)
{
    struct list_state *s = state;
    char name[NAME_LEN];

    json_begin(buf, max);
    if(s->left < 0)
        return 0;
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0 && (!s->tracks || s->listed_gen == listed_gen);
        s->row++) {
        int mark = json_mark();

        if(s->sent)
            json_cat(",");
        if(s->tracks) {
            if(!nth_track(s->row, track_path, sizeof(track_path)))
                break;
            json_cat("{\"type\":\"playlist_item\",\"position\":%d,"
                     "\"track\":", s->row);
            api_json_file(track_path);
            json_cat("}");
        } else {
            if(!nth_file(s->row, name, sizeof(name)))
                break;
            json_playlist(name);
            json_cat("}");
        }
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
                       bool tracks)
{
    struct list_state s;
    char name[NAME_LEN];

    memset(&s, 0, sizeof(s));
    s.tracks = tracks;
    s.listed_gen = listed_gen;
    if(tracks)
        s.total = count_tracks(listed);
    else
        while(nth_file(s.total, name, sizeof(name)))
            s.total++;
    s.offset = MAX(api_query_num(r->query, "offset", 0), 0);
    s.limit = MIN(MAX(api_query_num(r->query, "limit", LIMIT_DEFAULT), 1),
                  LIMIT_MAX);
    s.row = s.offset;
    s.left = MIN(s.limit, MAX(s.total - s.offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, list_piece, &s,
                   sizeof(s));
}

/* The routes */

static void start_job(struct http_conn *c, int (*run)(struct web_job *))
{
    req_job.run = run;
    req_job.kind = "playlist";
    api_accepted(c, web_worker_start(&req_job));
}

static bool body_source(struct http_conn *c, const struct http_req *r)
{
    const char *detail;

    if(!api_source_parse(r->body, &req_job.source, &detail)) {
        api_problem(c, 400, "bad-request", detail);
        return false;
    }
    if(!api_source_listable(&req_job.source)) {
        api_problem(c, 400, "bad-request",
                    "A station, a mix or a wind-down can only be played.");
        return false;
    }
    return req_job.source.type == SOURCE_PLAYLIST
           || req_job.source.type == SOURCE_QUEUE || api_library_ready(c);
}

/* POST /playlists: {"name","source"} */
static void create(struct http_conn *c, const struct http_req *r)
{
    char name[NAME_LEN], file[NAME_LEN + 8], href[sizeof(file) * 3];
    const char *v = json_value(r->body, "name");
    int n = 0, fd;

    if(!v || *v != '"') {
        api_problem(c, 400, "bad-request", "Give the playlist a name.");
        return;
    }
    for(v++; *v && *v != '"' && n < NAME_LEN - 1; v++)
        name[n++] = *v;
    name[n] = '\0';
    snprintf(file, sizeof(file), "%s.m3u8", name);
    if(!name_ok(name)) {
        api_problem(c, 400, "bad-request", "That name cannot be a file.");
        return;
    }
    playlist_path(req_job.path, sizeof(req_job.path), file);
    fd = open(req_job.path, O_RDONLY);
    if(fd >= 0) {
        close(fd);
        api_problem(c, 409, "conflict", "A playlist has that name.");
        return;
    }
    if(!body_source(c, r))
        return;
    req_job.flag = false;
    api_url_encode(file, href, sizeof(href));
    snprintf(req_job.result, sizeof(req_job.result), API_BASE
             "/playlists/%s", href);
    start_job(c, run_write);
}

static void one_route(struct http_conn *c, const struct http_req *r,
                      const struct api_path *p)
{
    char file[NAME_LEN], name[NAME_LEN], to[MAX_PATH];
    const char *v;
    int n = 0, fd;

    if(!api_url_decode(p->seg[1], file, sizeof(file)) || !name_ok(file)
       || !is_playlist_file(file)) {
        api_problem(c, 404, "not-found", "No such playlist.");
        return;
    }
    playlist_path(to, sizeof(to), file);
    if(strcmp(to, listed) != 0) {
        strlcpy(listed, to, sizeof(listed));
        listed_gen++;
    }
    fd = open(listed, O_RDONLY);
    if(fd < 0) {
        api_problem(c, 404, "not-found", "No such playlist.");
        return;
    }
    close(fd);
    strlcpy(req_job.path, listed, sizeof(req_job.path));

    if(p->n == 2 && r->method == HTTP_DELETE) {
        if(remove(listed) < 0)
            api_problem(c, 500, "server-error", "It could not be deleted.");
        else
            http_reply(c, 204, NULL, NO_STORE, NULL, 0);
    } else if(p->n == 2 && r->method == HTTP_PATCH) {
        v = json_value(r->body, "name");
        if(!v || *v != '"') {
            api_problem(c, 400, "bad-request", "Give the new \"name\".");
            return;
        }
        for(v++; *v && *v != '"' && n < NAME_LEN - 1; v++)
            name[n++] = *v;
        name[n] = '\0';
        if(!name_ok(name)) {
            api_problem(c, 400, "bad-request", "That name cannot be a file.");
            return;
        }
        snprintf(file, sizeof(file), "%s%s", name, strrchr(listed, '.'));
        playlist_path(to, sizeof(to), file);
        if(rename(listed, to) < 0) {
            api_problem(c, 409, "conflict", "It could not be renamed.");
            return;
        }
        json_begin(api_json, API_JSON_MAX);
        json_playlist(file);
        json_cat("}");
        api_reply(c, 200);
    } else if(p->n == 2) {
        if(!api_method(c, r, HTTP_GET))
            return;
        json_begin(api_json, API_JSON_MAX);
        json_playlist(file);
        if(built_ok) {
            static char rules[512];

            builder_sentence(&built, rules, sizeof(rules));
            json_key_str("rules", rules);
        }
        json_cat(",\"track_count\":%d}", count_tracks(listed));
        api_reply(c, 200);
    } else if(p->n == 3 && strcmp(p->seg[2], "tracks") == 0) {
        if(r->method == HTTP_POST) {
            if(body_source(c, r)) {
                req_job.flag = true;
                req_job.result[0] = '\0';
                start_job(c, run_write);
            }
        } else if(api_method(c, r, HTTP_GET)) {
            reply_list(c, r, true);
        }
    } else if(p->n == 4 && strcmp(p->seg[2], "tracks") == 0) {
        char *end;
        long pos = strtol(p->seg[3], &end, 10);

        if(*end || pos < 0 || pos >= count_tracks(listed)) {
            api_problem(c, 404, "not-found", "No such track in it.");
        } else if(r->method == HTTP_DELETE) {
            req_job.a = pos;
            req_job.b = -1;
            start_job(c, run_edit);
        } else if(api_method(c, r, HTTP_PATCH)) {
            v = json_value(r->body, "position");
            if(!v || *v < '0' || *v > '9'
               || strtol(v, NULL, 10) >= count_tracks(listed)) {
                api_problem(c, 400, "bad-request",
                            "Give \"position\", a place in the playlist.");
                return;
            }
            req_job.a = pos;
            req_job.b = strtol(v, NULL, 10);
            start_job(c, run_edit);
        }
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

bool api_playlists(struct http_conn *c, const struct http_req *r,
                   const struct api_path *p)
{
    if(strcmp(p->seg[0], "playlists") != 0)
        return false;
    if(p->n == 1) {
        if(r->method == HTTP_POST)
            create(c, r);
        else if(api_method(c, r, HTTP_GET))
            reply_list(c, r, false);
    } else {
        one_route(c, r, p);
    }
    return true;
}
