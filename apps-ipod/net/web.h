/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What the player's web server answers: the API and the page's files.
 ****************************************************************************/
#ifndef NET_WEB_H
#define NET_WEB_H

#include "net/http.h"

/* Answers one request. On the stack's thread, as is the next. */
void web_request(struct http_conn *c, const struct http_req *r);
/* Ten times a second while the link is up: tells the event streams what
 * changed, and pings them */
void web_tick(void);

/* Whether the request may go on: it names the player as its Host, and a
 * change carries X-PodBox: 1. False, having answered 403, when not. */
bool web_request_allowed(struct http_conn *c, const struct http_req *r);

/* An upload: the server calls web_upload_begin() for a PUT with a body too
 * long to hold, which answers the file to write it to, or -1 having
 * answered; then web_upload_end() when the body is all in (ok, the file
 * written whole), or with no connection when it was lost. One at a time. */
int web_upload_begin(struct http_conn *c, const struct http_req *r,
                     long length);
void web_upload_end(struct http_conn *c, bool ok);

#define NO_STORE                "Cache-Control: no-store\r\n"

/* The page served for / when /.rockbox/web/ has none */
extern const char web_fallback_page[];
extern const long web_fallback_page_len;

#endif
