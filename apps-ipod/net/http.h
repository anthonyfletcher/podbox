/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The HTTP server on the USB network link: connections and requests. What
 * each path answers is web.c's.
 ****************************************************************************/
#ifndef NET_HTTP_H
#define NET_HTTP_H

#include <stdbool.h>

enum http_method {
    HTTP_GET, HTTP_HEAD, HTTP_POST, HTTP_PUT, HTTP_PATCH, HTTP_DELETE,
    HTTP_OTHER
};

struct http_conn;

struct http_req {
    enum http_method method;
    const char *path;           /* no query, not decoded */
    const char *query;          /* after '?', or "" */
    const char *host;           /* "" when absent */
    const char *body;           /* NUL-terminated */
    int body_len;
    const char *range;          /* the Range header, or "" */
    bool podbox_header;         /* X-PodBox: 1 */
    bool gzip;                  /* Accept-Encoding names gzip */
};

/* Listens on port 80. Runs on the stack's thread, as does everything
 * here. */
void http_start(void);
/* Drops every connection: the link went down */
void http_abort_all(void);

/* Each request is answered by exactly one of the next five, with the
 * extra header lines (each ending "\r\n") or NULL. */

/* A body of `len` bytes, up to 3 KB with the headers */
void http_reply(struct http_conn *c, int status, const char *type,
                const char *extra, const void *body, int len);
/* `prefix` (up to 1 KB) and then `length` bytes of the open file `fd`,
 * which the connection closes when done */
void http_reply_file(struct http_conn *c, int status, const char *type,
                     const char *extra, const void *prefix, int prefix_len,
                     int fd, long length);
/* `len` bytes at `data`, which must outlive the answer */
void http_reply_data(struct http_conn *c, int status, const char *type,
                     const char *extra, const void *data, long len);
/* A body made as it is sent: `gen` writes its next part into `buf`, at
 * most `max` bytes and at least something, and answers its length, 0 once
 * there is no more. `state`, copied, is the generator's to keep its place
 * in. Sent chunked. */
#define HTTP_GEN_STATE          64
void http_reply_gen(struct http_conn *c, int status, const char *type,
                    const char *extra,
                    int (*gen)(char *buf, int max, void *state),
                    const void *state, int state_len);
/* An event stream: the connection stays open for http_stream_send().
 * False, having answered 503, when there are already enough. */
bool http_reply_stream(struct http_conn *c);

/* Why the request was answered as it was, beside its status in the Network
 * Log; before the answer */
void http_log_note(struct http_conn *c, const char *note);

/* Writes to every open event stream; a stream too far behind to take it is
 * closed, and the page reopens it */
void http_stream_send(const char *data, int len);
int http_stream_count(void);

#endif
