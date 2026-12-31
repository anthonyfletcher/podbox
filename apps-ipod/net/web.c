/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What the player's web server answers, on the stack's thread: the API
 * under /api/v1 (api.c), and the page's files.
 *
 * Every request must name the player as its Host, which stops a page on
 * another site from reaching it through a name it controls; every request
 * that changes anything must carry X-PodBox: 1, which a page on another
 * site cannot send without a preflight that is never answered.
 *
 * Parts: the page's files, the owner's from /.rockbox/web-own/ over those
 * shipped in /.rockbox/web/; the checks and the routes.
 ****************************************************************************/
#include <stdio.h>
#include "string-extra.h"
#include "strcasecmp.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "net/api.h"
#include "net/web.h"

/* The page's files */

static const char *content_type(const char *path)
{
    static const char *const types[][2] = {
        { ".html", "text/html; charset=utf-8" },
        { ".js", "text/javascript" },
        { ".css", "text/css" },
        { ".json", "application/json" },
        { ".webmanifest", "application/manifest+json" },
        { ".svg", "image/svg+xml" },
        { ".png", "image/png" },
        { ".ico", "image/x-icon" },
    };
    const char *dot = strrchr(path, '.');

    for(unsigned i = 0; dot && i < ARRAYLEN(types); i++)
        if(strcasecmp(dot, types[i][0]) == 0)
            return types[i][1];
    return "application/octet-stream";
}

/* The file at `name` in `dir`, or its .gz when the browser takes one */
static int open_page_file(const char *dir, const char *name, bool gzip,
                          bool *gz)
{
    static char path[MAX_PATH];
    int fd = -1;

    *gz = false;
    if(gzip) {
        snprintf(path, sizeof(path), ROCKBOX_DIR "/%s%s.gz", dir, name);
        fd = open(path, O_RDONLY);
        *gz = fd >= 0;
    }
    if(fd < 0) {
        snprintf(path, sizeof(path), ROCKBOX_DIR "/%s%s", dir, name);
        fd = open(path, O_RDONLY);
    }
    return fd;
}

/* A file of the page: the owner's own in /.rockbox/web-own/, which an
 * update never touches, over the shipped one in /.rockbox/web/ */
static void serve_file(struct http_conn *c, const struct http_req *r)
{
    const char *name = strcmp(r->path, "/") == 0 ? "/index.html" : r->path;
    bool gz;
    int fd;

    if(strstr(name, "..") || strchr(name, '\\')
       || strlen(name) > MAX_PATH - 32) {
        api_problem(c, 404, "not-found", "No such file.");
        return;
    }
    fd = open_page_file("web-own", name, r->gzip, &gz);
    if(fd < 0)
        fd = open_page_file("web", name, r->gzip, &gz);
    if(fd >= 0) {
        http_reply_file(c, 200, content_type(name),
                        gz ? "Cache-Control: no-cache\r\n"
                             "Content-Encoding: gzip\r\n"
                           : "Cache-Control: no-cache\r\n",
                        NULL, 0, fd, ffilesize(fd));
    } else if(strcmp(name, "/index.html") == 0) {
        http_reply_data(c, 200, "text/html; charset=utf-8", NO_STORE,
                        web_fallback_page, web_fallback_page_len);
    } else {
        api_problem(c, 404, "not-found", "No such file.");
    }
}

/* The checks and the routes */

static bool host_ok(const char *host)
{
    static const char *const names[] = { "podbox.local", "192.168.77.1" };

    for(unsigned i = 0; i < ARRAYLEN(names); i++) {
        int n = strlen(names[i]);

        if(strncasecmp(host, names[i], n) == 0
           && (host[n] == '\0' || strcmp(host + n, ":80") == 0))
            return true;
    }
    return false;
}

bool web_request_allowed(struct http_conn *c, const struct http_req *r)
{
    static char note[48];

    if(!host_ok(r->host)) {
        snprintf(note, sizeof(note), "Host \"%s\"", r->host);
        http_log_note(c, note);
        api_problem(c, 403, "forbidden",
                    "Open the player's page as http://podbox.local/.");
        return false;
    }
    if(r->method != HTTP_GET && r->method != HTTP_HEAD
       && !r->podbox_header) {
        http_log_note(c, "no X-PodBox header");
        api_problem(c, 403, "forbidden",
                    "A change needs the X-PodBox: 1 header.");
        return false;
    }
    return true;
}

void web_request(struct http_conn *c, const struct http_req *r)
{
    int base = strlen(API_BASE);

    if(!web_request_allowed(c, r)) {
        ;
    } else if(strncmp(r->path, API_BASE, base) == 0
              && (r->path[base] == '/' || r->path[base] == '\0')) {
        api_request(c, r, r->path + base);
    } else if(strncmp(r->path, "/api/", 5) == 0) {
        api_problem(c, 404, "not-found", "The API is at " API_BASE ".");
    } else if(r->method != HTTP_GET && r->method != HTTP_HEAD) {
        api_problem(c, 405, "bad-request", "The page's files are read only.");
    } else {
        serve_file(c, r);
    }
}

void web_tick(void)
{
    api_tick();
}
