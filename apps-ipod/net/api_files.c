/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Files: /files/{path}, the player's disk, which in a network session is
 * the player's own to read and write.
 *
 * A folder answers its listing, a file its content, with Range for a part.
 * PUT writes a file: a short one from the request's body, a longer one as
 * an upload the server streams here, written beside the file and renamed
 * over it once whole. POST makes a folder in one, PATCH moves or renames,
 * DELETE removes a file or an empty folder. The firmware's own calls are
 * used, not file_ops.c's, which take the screen's buffer and ask questions.
 *
 * Under /.rockbox only web-own, the playlists, eqs and sound may be
 * written: the rest is the firmware and its library, which a page has no
 * business changing.
 *
 * Parts: paths; folders; files; uploads; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "strcasecmp.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "dir.h"
#include "rbpaths.h"
#include "mv.h"
#ifdef HAVE_MULTIVOLUME
#include "pathfuncs.h"
#endif
#include "files/file_index.h"
#include "system/bg_task.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"

#define LIMIT_DEFAULT           200
#define LIMIT_MAX               1000
#define UPLOAD_KEEP_KIB         1024    /* free space an upload leaves */

static char path[MAX_PATH];
static char upload_path[MAX_PATH];
static char upload_part[MAX_PATH + 8];
static bool upload_replaces;

/* Paths */

/* `p` in place as the file system walks it: absolute, each separator
 * single, no "." part and no trailing slash but the root's. False for a
 * path that is not absolute or has a ".." part. writable() reads the
 * result, so no spelling of /.rockbox slips past it. */
static bool clean_path(char *p)
{
    char *out = p;
    const char *in = p;

    if(*in != '/')
        return false;
    while(*in) {
        const char *part;
        size_t len;

        while(*in == '/')
            in++;
        part = in;
        while(*in && *in != '/')
            in++;
        len = in - part;
        if(len == 0 || (len == 1 && part[0] == '.'))
            continue;
        if(len == 2 && part[0] == '.' && part[1] == '.')
            return false;
        *out++ = '/';
        memmove(out, part, len);
        out += len;
    }
    if(out == p)
        *out++ = '/';
    *out = '\0';
    return true;
}

/* The disk path a request names, into path[]: decoded and cleaned. False
 * for one that is not absolute or climbs out. */
static bool disk_path(const char *rest)
{
    return api_url_decode(rest[0] ? rest : "/", path, sizeof(path))
           && clean_path(path);
}

/* Whether `p` may be written: anywhere but /.rockbox, and there only the
 * folders the owner's own things live in */
static bool writable(const char *p)
{
    static const char *const open[] = {
        ROCKBOX_DIR "/web-own", ROCKBOX_DIR "/Playlists", ROCKBOX_DIR "/eqs",
        ROCKBOX_DIR "/sound",
    };
    size_t n = strlen(ROCKBOX_DIR);

#ifdef HAVE_MULTIVOLUME
    /* "/<0>/.rockbox" opens what "/.rockbox" does: the file system strips
     * a leading volume, so this does too, as often as one is there */
    const char *rest;

    while(path_strip_volume(p, &rest, false) >= 0 && rest != p)
        p = rest;
#endif
    if(strncasecmp(p, ROCKBOX_DIR, n) != 0 || (p[n] && p[n] != '/'))
        return true;
    for(unsigned i = 0; i < ARRAYLEN(open); i++) {
        size_t m = strlen(open[i]);

        if(strncasecmp(p, open[i], m) == 0 && (p[m] == '/' || !p[m]))
            return p[m] == '/';
    }
    return false;
}

static bool check_writable(struct http_conn *c, const char *p)
{
    if(writable(p))
        return true;
    api_problem(c, 403, "read-only-path",
                "Under /.rockbox only web-own, Playlists, eqs and sound "
                "may be changed.");
    return false;
}

static const char *file_type(const char *name)
{
    static const char *const types[][2] = {
        { ".mp3", "audio/mpeg" }, { ".m4a", "audio/mp4" },
        { ".flac", "audio/flac" }, { ".ogg", "audio/ogg" },
        { ".opus", "audio/ogg" }, { ".wav", "audio/wav" },
        { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" },
        { ".png", "image/png" }, { ".bmp", "image/bmp" },
        { ".txt", "text/plain; charset=utf-8" },
        { ".md", "text/markdown; charset=utf-8" },
        { ".cfg", "text/plain; charset=utf-8" },
        { ".log", "text/plain; charset=utf-8" },
        { ".m3u8", "audio/x-mpegurl" }, { ".m3u", "audio/x-mpegurl" },
        { ".lrc", "text/plain" }, { ".html", "text/html; charset=utf-8" },
        { ".js", "text/javascript" }, { ".css", "text/css" },
        { ".json", "application/json" },
    };
    const char *dot = strrchr(name, '.');

    for(unsigned i = 0; dot && i < ARRAYLEN(types); i++)
        if(strcasecmp(dot, types[i][0]) == 0)
            return types[i][1];
    return "application/octet-stream";
}

/* A path as an href's: each part escaped, the slashes between kept */
static void encode_path(const char *in, char *out, int size)
{
    static char part[MAX_PATH];
    int n = 0;

    out[0] = '\0';
    while(*in && n < size - 1) {
        const char *slash = strchr(in, '/');
        int len = slash ? slash - in : (int)strlen(in);

        if(len) {
            snprintf(part, sizeof(part), "%.*s", len, in);
            api_url_encode(part, out + n, size - n);
            n += strlen(out + n);
        }
        if(!slash || n >= size - 1)
            break;
        out[n++] = '/';
        out[n] = '\0';
        in = slash + 1;
    }
}

/* Folders */

struct list_state {
    int at, left, sent, total, offset, limit;
    int gen;                    /* folder_gen when the list began */
    bool started;
};

/* The folder listed, one at a time: a list of another ends one being sent */
static char folder[MAX_PATH];
static int folder_gen;

static int list_piece(char *buf, int max, void *state)
{
    struct list_state *s = state;
    struct dirent *e;
    DIR *d;
    int n = 0;

    json_begin(buf, max);
    if(s->left < 0 || s->gen != folder_gen || !(d = opendir(folder)))
        return 0;
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    while(s->left > 0 && (e = readdir(d))) {
        struct dirinfo info;
        char href[MAX_PATH * 3];
        int mark;

        if(e->d_name[0] == '.' && (!e->d_name[1] || !strcmp(e->d_name, "..")))
            continue;
        if(n++ < s->at)
            continue;
        info = dir_get_info(d, e);
        mark = json_mark();
        json_cat(s->sent ? "," : "");
        snprintf(path, sizeof(path), "%s/%s",
                 strcmp(folder, "/") ? folder : "", e->d_name);
        encode_path(path, href, sizeof(href));
        json_cat("{\"type\":\"%s\"",
                 info.attribute & ATTR_DIRECTORY ? "folder" : "file");
        json_key_str("name", e->d_name);
        json_cat(",\"href\":\"" API_BASE "/files%s\"", href);
        if(!(info.attribute & ATTR_DIRECTORY))
            json_cat(",\"size\":%ld", (long)info.size);
        json_cat(",\"modified_at\":%ld}", (long)info.mtime);
        if(json_full()) {
            json_rewind(mark);
            closedir(d);
            return json_length();
        }
        s->at++;
        s->left--;
        s->sent++;
    }
    closedir(d);
    json_cat("]}");
    s->left = -1;
    return json_length();
}

static void list_folder(struct http_conn *c, const struct http_req *r)
{
    struct list_state s;
    DIR *d = opendir(path);
    struct dirent *e;

    if(!d) {
        api_problem(c, 404, "not-found", "No such folder.");
        return;
    }
    memset(&s, 0, sizeof(s));
    while((e = readdir(d)))
        if(!(e->d_name[0] == '.'
             && (!e->d_name[1] || !strcmp(e->d_name, ".."))))
            s.total++;
    closedir(d);
    strlcpy(folder, path, sizeof(folder));
    s.gen = ++folder_gen;
    api_query_page(r->query, LIMIT_DEFAULT, LIMIT_MAX, &s.offset, &s.limit);
    s.at = s.offset;
    s.left = MIN(s.limit, MAX(s.total - s.offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, list_piece, &s,
                   sizeof(s));
}

/* Files */

/* The file at path[], whole or the part a Range header asked for */
static void send_file(struct http_conn *c, const struct http_req *r, int fd)
{
    static char headers[128];
    long size = ffilesize(fd), from = 0, to = size - 1;
    bool part = false;

    if(r->range[0] && sscanf(r->range, "bytes=%ld-%ld", &from, &to) >= 1) {
        if(from < 0 || from >= size || to < from) {
            close(fd);
            snprintf(headers, sizeof(headers), "Content-Range: bytes */%ld\r\n",
                     size);
            http_reply(c, 416, NULL, headers, NULL, 0);
            return;
        }
        to = MIN(to, size - 1);
        lseek(fd, from, SEEK_SET);
        part = true;
    }
    if(part)
        snprintf(headers, sizeof(headers), "Accept-Ranges: bytes\r\n"
                 "Content-Range: bytes %ld-%ld/%ld\r\n" NO_STORE, from, to,
                 size);
    else
        strlcpy(headers, "Accept-Ranges: bytes\r\n" NO_STORE,
                sizeof(headers));
    http_reply_file(c, part ? 206 : 200, file_type(path), headers, NULL, 0,
                    fd, to - from + 1);
}

/* PUT with the whole body in the request */
static void put_small(struct http_conn *c, const struct http_req *r)
{
    int fd, existed = file_exists(path);

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if(fd < 0) {
        api_problem(c, 409, "conflict", "The file could not be made there.");
        return;
    }
    if(write(fd, r->body, r->body_len) != r->body_len) {
        close(fd);
        api_problem(c, 507, "disk-full", "The file could not be written.");
        return;
    }
    close(fd);
    bg_task_update(&file_index_task);
    http_reply(c, existed ? 204 : 201, NULL, NO_STORE, NULL, 0);
}

static void make_folder(struct http_conn *c, const struct http_req *r)
{
    const char *v = json_value(r->body, "name");
    char name[128];
    int n = 0;

    if(!json_is(r->body, "type", "folder") || !v || *v != '"') {
        api_problem(c, 400, "bad-request",
                    "Give {\"type\":\"folder\",\"name\":...}.");
        return;
    }
    for(v++; *v && *v != '"' && n < (int)sizeof(name) - 1; v++)
        name[n++] = *v;
    name[n] = '\0';
    if(!name[0] || strchr(name, '/') || !strcmp(name, "..")
       || !strcmp(name, ".")) {
        api_problem(c, 400, "bad-request", "That name cannot be a folder.");
        return;
    }
    strlcat(path, strcmp(path, "/") ? "/" : "", sizeof(path));
    strlcat(path, name, sizeof(path));
    if(!check_writable(c, path))
        return;
    if(mkdir(path) < 0)
        api_problem(c, 409, "conflict", "The folder could not be made.");
    else
        http_reply(c, 201, NULL, NO_STORE, NULL, 0);
}

static void move(struct http_conn *c, const struct http_req *r)
{
    static char to[MAX_PATH];
    const char *v = json_value(r->body, "path");
    int n = 0;

    if(!v || *v != '"') {
        api_problem(c, 400, "bad-request", "Give the new \"path\".");
        return;
    }
    for(v++; *v && *v != '"' && n < (int)sizeof(to) - 1; v++)
        to[n++] = *v;
    to[n] = '\0';
    if(!clean_path(to)) {
        api_problem(c, 400, "bad-request", "The new path must be absolute.");
        return;
    }
    if(!check_writable(c, path) || !check_writable(c, to))
        return;
    if(rename(path, to) < 0)
        api_problem(c, 409, "conflict", "It could not be moved there.");
    else
        http_reply(c, 204, NULL, NO_STORE, NULL, 0);
}

/* Uploads */

int web_upload_begin(struct http_conn *c, const struct http_req *r,
                     long length)
{
    const char *rest = r->path + strlen(API_BASE "/files");
    sector_t size = 0, free_kib = 0;
    int fd;

    if(!web_request_allowed(c, r))
        return -1;
    if(strncmp(r->path, API_BASE "/files/", strlen(API_BASE "/files/")) != 0
       || !disk_path(rest)) {
        api_problem(c, 413, "bad-request", "Only a file may be this long.");
        return -1;
    }
    if(!check_writable(c, path))
        return -1;
    if(upload_path[0]) {
        api_problem(c, 503, "busy", "Another upload is on its way.");
        return -1;
    }
    /* Refused before a byte is written, with a megabyte left over for the
     * player's own files: a disk filled would fail its settings and
     * database writes while the upload ran */
    volume_size(IF_MV(0,) &size, &free_kib);
    if((unsigned long long)length / 1024 + 1 + UPLOAD_KEEP_KIB
       > (unsigned long long)free_kib) {
        api_problem(c, 507, "disk-full", "There is not room for the file.");
        return -1;
    }
    strlcpy(upload_path, path, sizeof(upload_path));
    snprintf(upload_part, sizeof(upload_part), "%s.part", path);
    upload_replaces = file_exists(path);
    fd = open(upload_part, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if(fd < 0) {
        upload_path[0] = '\0';
        api_problem(c, 409, "conflict", "The file could not be made there.");
    }
    return fd;
}

void web_upload_end(struct http_conn *c, bool ok)
{
    static char old[MAX_PATH + 8];

    /* The file replaced is moved aside, not removed, until the new one has
     * its name: a rename that fails puts it back */
    if(ok && upload_replaces) {
        snprintf(old, sizeof(old), "%s.old", upload_path);
        remove(old);
        ok = rename(upload_path, old) >= 0;
    }
    if(ok && rename(upload_part, upload_path) < 0) {
        if(upload_replaces)
            rename(old, upload_path);
        ok = false;
    }
    if(ok && upload_replaces)
        remove(old);
    if(!ok) {
        remove(upload_part);
        if(c)
            api_problem(c, 507, "disk-full", "The file could not be written.");
    } else {
        bg_task_update(&file_index_task);
        if(c)
            http_reply(c, upload_replaces ? 204 : 201, NULL, NO_STORE, NULL,
                       0);
    }
    upload_path[0] = '\0';
}

/* The routes */

void api_files(struct http_conn *c, const struct http_req *r,
               const char *rest)
{
    int fd;

    if(rest[0] && rest[0] != '/') {
        api_problem(c, 404, "not-found", "No such resource.");
        return;
    }
    if(!disk_path(rest)) {
        api_problem(c, 400, "bad-request", "That is not a path on the disk.");
        return;
    }
    switch(r->method) {
    case HTTP_PUT:
        if(check_writable(c, path))
            put_small(c, r);
        break;
    case HTTP_POST:
        make_folder(c, r);
        break;
    case HTTP_PATCH:
        move(c, r);
        break;
    case HTTP_DELETE:
        if(!strcmp(path, "/")) {
            api_problem(c, 403, "read-only-path",
                        "The disk itself cannot be deleted.");
            break;
        }
        if(!check_writable(c, path))
            break;
        if(remove(path) < 0 && rmdir(path) < 0)
            api_problem(c, 409, "conflict",
                        "It is not there, or is a folder with things in it.");
        else
            http_reply(c, 204, NULL, NO_STORE, NULL, 0);
        break;
    default:
        if(!api_method(c, r, HTTP_GET))
            break;
        if(dir_exists(path))
            list_folder(c, r);
        else if((fd = open(path, O_RDONLY)) >= 0)
            send_file(c, r, fd);
        else
            api_problem(c, 404, "not-found", "No such file or folder.");
        break;
    }
}
