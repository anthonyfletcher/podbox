/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The HTTP/1.1 server on the USB network link, on lwIP's raw API.
 *
 * A few connections at once, each with a buffer for its request and one
 * for its output. A request is read whole (headers, then a short body)
 * before web.c answers it; the answer goes out as the TCP window allows,
 * a file 4 KB at a time from the disk, and a long list chunked, written a
 * piece at a time as the last is sent. A PUT with a body too long to hold
 * is an upload: web.c names the file, and the body goes to it as it comes.
 * Connections are kept open between requests, and one left idle is closed
 * after a few seconds, or at once when a new connection needs its place. An event stream keeps its
 * connection for good and is written to by http_stream_send().
 *
 * Each request is one line in the Network Log, written once its answer is
 * with TCP or its connection ends: the request line, kept from before
 * request() cuts it, the status, the bytes and the time.
 *
 * Parts: the Network Log's lines; connections, opened and closed; output,
 * pumped into TCP; the request, read and handed to web.c; the answers web.c
 * calls; lwIP's callbacks.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "strcasecmp.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "lwip/tcp.h"
#include "net/http.h"
#include "net/net.h"
#include "net/web.h"
#include "system/debug_log.h"
#include "usb_log.h"

#define HTTP_PORT               80
/* A browser opens six connections to a host, shared by its windows */
#define CONNS                   8
#define STREAMS_MAX             4
#define REQ_MAX                 2048
#define BODY_MAX                1024
/* The largest JSON answer, API_JSON_MAX, with its headers */
#define OUT_MAX                 (4096 + 1024)
#define IDLE_TIMEOUT            (5 * HZ)
/* An upload that receives nothing this long is dropped, freeing the one
 * upload there may be */
#define UPLOAD_STALL            (30 * HZ)
#define POLL_INTERVAL           2       /* in TCP's 500 ms ticks */
#define CHUNK_HEAD              6       /* "xxxx\r\n" */
#define LOG_REQ_MAX             96      /* of the request line logged */
#define LOG_NOTE_MAX            48

enum conn_state { C_FREE, C_IDLE, C_WRITE, C_STREAM, C_UPLOAD };

struct http_conn {
    struct tcp_pcb *pcb;
    enum conn_state state;
    bool close_after;
    bool head_only;
    bool answered;
    int fd;
    const char *mem;
    long left;                  /* of the file or the data */
    int (*gen)(char *buf, int max, void *state);
    int up_fd;                  /* an upload's file */
    long up_left;               /* its bytes still to come */
    bool up_ok;
    long gen_state[HTTP_GEN_STATE / sizeof(long)];
    long active;
    int req_len;
    int out_len, out_at;
    char req[REQ_MAX + 1];
    char out[OUT_MAX];
    /* The request's line to come in the Network Log */
    bool log_open;
    int log_status;
    long log_start;
    unsigned long log_out;      /* bytes given to TCP */
    char log_req[LOG_REQ_MAX + 4];      /* "GET /path?query", "..." if cut */
    char log_note[LOG_NOTE_MAX];        /* why, beside the status */
};

static struct http_conn conns[CONNS];
static struct tcp_pcb *listener;
static char body[BODY_MAX + 1];
/* The pcb a callback's work aborted, which that callback must report */
static struct tcp_pcb *aborted_pcb;

static const char busy_reply[] =
    "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\n"
    "Retry-After: 1\r\nConnection: close\r\n\r\n";

/* The Network Log's lines */

static int slot(const struct http_conn *c)
{
    return c - conns;
}

/* A whole request is in: its line kept before request() cuts it */
static void log_begin(struct http_conn *c)
{
    const char *end = strstr(c->req, "\r\n");
    int n = end ? end - c->req : c->req_len;

    c->log_open = true;
    c->log_status = 0;
    c->log_start = current_tick;
    c->log_out = 0;
    c->log_note[0] = '\0';
    if(n > 9 && strncmp(c->req + n - 9, " HTTP/1.", 8) == 0)
        n -= 9;
    if(n > LOG_REQ_MAX) {
        memcpy(c->log_req, c->req, LOG_REQ_MAX);
        strcpy(c->log_req + LOG_REQ_MAX, "...");
    } else {
        memcpy(c->log_req, c->req, n);
        c->log_req[n] = '\0';
    }
}

/* The request's line, once: its answer is all with TCP (`why` NULL), or
 * its connection ended first, and why */
static void log_end(struct http_conn *c, const char *why)
{
    char status[12];

    if(!c->log_open)
        return;
    c->log_open = false;
    if(c->log_status)
        net_counts.answered[c->log_status < 400 ? 0
                            : c->log_status < 500 ? 1 : 2]++;
    if(!debug_log_enabled(DEBUG_LOG_NETWORK))
        return;
    if(c->log_status)
        snprintf(status, sizeof(status), "%d", c->log_status);
    else
        strcpy(status, "no answer");
    debug_log(DEBUG_LOG_NETWORK, "#%d %s %s, %lu B, %ld ms%s%s%s%s%s",
              slot(c), c->log_req, status, c->log_out,
              (current_tick - c->log_start) * 1000 / HZ,
              c->log_note[0] ? " (" : "", c->log_note,
              c->log_note[0] ? ")" : "", why ? ", " : "", why ? why : "");
}

void http_log_note(struct http_conn *c, const char *note)
{
    strlcpy(c->log_note, note, sizeof(c->log_note));
}

/* A reply in the USB log: its status and the first 8 bytes of its path,
 * past the API's prefix; none for a connection refused */
static void log_reply(const struct http_conn *c, int status)
{
    char path[8] = { 0 };
    const char *end, *at = NULL;
    uint32_t lo, hi;

    if(c) {
        end = c->req + c->req_len;
        at = memchr(c->req, ' ', c->req_len);
    }
    if(at) {
        at++;
        if(end - at >= 7 && strncmp(at, "/api/v1", 7) == 0)
            at += 7;
        for(int i = 0; i < 8 && at + i < end && at[i] != ' '
                       && at[i] != '?'; i++)
            path[i] = at[i];
    }
    memcpy(&lo, path, 4);
    memcpy(&hi, path + 4, 4);
    usb_log(USB_LOG_NCM, USB_LOG_NCM_HTTP, status, lo, hi);
}

/* Connections */

/* `why` the connection ends, for the Network Log; NULL when its last
 * answer is done */
static void conn_free(struct http_conn *c, const char *why)
{
    if(c->state == C_STREAM)
        debug_log(DEBUG_LOG_NETWORK, "#%d event stream closed after %ld s%s%s",
                  slot(c), (current_tick - c->log_start) / HZ,
                  why ? ", " : "", why ? why : "");
    else
        log_end(c, why);
    net_counts.conns--;
    if(c->state == C_UPLOAD) {
        close(c->up_fd);
        web_upload_end(NULL, false);
    }
    if(c->fd >= 0)
        close(c->fd);
    c->fd = -1;
    c->left = 0;
    c->gen = NULL;
    c->pcb = NULL;
    c->state = C_FREE;
}

static void conn_detach(struct tcp_pcb *pcb)
{
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
}

static void conn_close(struct http_conn *c, const char *why)
{
    struct tcp_pcb *pcb = c->pcb;

    conn_detach(pcb);
    if(tcp_close(pcb) != ERR_OK) {
        tcp_abort(pcb);
        aborted_pcb = pcb;
    }
    conn_free(c, why);
}

static struct http_conn *conn_slot(void)
{
    struct http_conn *idle = NULL;

    for(int i = 0; i < CONNS; i++) {
        struct http_conn *c = &conns[i];

        if(c->state == C_FREE)
            return c;
        if(c->state == C_IDLE && c->req_len == 0
           && (!idle || TIME_BEFORE(c->active, idle->active)))
            idle = c;
    }
    if(idle) {
        debug_log(DEBUG_LOG_NETWORK, "#%d idle, closed for a new connection",
                  slot(idle));
        conn_close(idle, NULL);
    }
    return idle;
}

/* Output */

/* The generator's next part as a chunk, or the last, empty one */
static void chunk(struct http_conn *c)
{
    static const char hex[] = "0123456789abcdef";
    int n = c->gen(c->out + CHUNK_HEAD, OUT_MAX - CHUNK_HEAD - 2,
                   c->gen_state);

    if(n <= 0) {
        memcpy(c->out, "0\r\n\r\n", 5);
        c->out_len = 5;
        c->gen = NULL;
        return;
    }
    for(int i = 0; i < 4; i++)
        c->out[i] = hex[(n >> (12 - 4 * i)) & 15];
    c->out[4] = '\r';
    c->out[5] = '\n';
    c->out[CHUNK_HEAD + n] = '\r';
    c->out[CHUNK_HEAD + n + 1] = '\n';
    c->out_len = CHUNK_HEAD + n + 2;
}

static void pump(struct http_conn *c)
{
    bool wrote = false;

    while(1) {
        int n;

        if(c->out_at == c->out_len) {
            c->out_at = c->out_len = 0;
            if(c->gen) {
                chunk(c);
                continue;
            }
            if(c->left <= 0)
                break;
            n = MIN(c->left, (long)OUT_MAX);
            if(c->mem) {
                memcpy(c->out, c->mem, n);
                c->mem += n;
            } else {
                n = read(c->fd, c->out, n);
            }
            if(n <= 0) {
                /* Short of the length promised: only closing says so */
                c->left = 0;
                c->close_after = true;
                break;
            }
            c->out_len = n;
            c->left -= n;
        }
        n = MIN((int)tcp_sndbuf(c->pcb), c->out_len - c->out_at);
        if(n <= 0)
            break;
        if(tcp_write(c->pcb, c->out + c->out_at, n,
                     TCP_WRITE_FLAG_COPY) != ERR_OK) {
            net_counts.send_full++;
            break;
        }
        c->out_at += n;
        c->log_out += n;
        net_counts.bytes_out += n;
        wrote = true;
    }
    if(wrote)
        tcp_output(c->pcb);
}

/* The answer is all with TCP: wait for the next request, or close */
static void finish_if_done(struct http_conn *c)
{
    if(c->state != C_WRITE || c->out_at < c->out_len || c->left > 0
       || c->gen)
        return;
    if(c->fd >= 0) {
        close(c->fd);
        c->fd = -1;
    }
    log_end(c, NULL);
    if(c->close_after) {
        conn_close(c, NULL);
    } else {
        c->state = C_IDLE;
        c->active = current_tick;
    }
}

/* The request */

/* An upload's next bytes; at its end, web.c answers it */
static void upload_feed(struct http_conn *c, const void *data, int n)
{
    n = MIN(n, (int)MIN(c->up_left, (long)INT_MAX));
    if(n > 0 && c->up_ok && write(c->up_fd, data, n) != n)
        c->up_ok = false;
    c->up_left -= n;
    if(c->up_left > 0)
        return;
    if(close(c->up_fd) < 0)
        c->up_ok = false;
    c->state = C_WRITE;
    c->answered = false;
    web_upload_end(c, c->up_ok);
    if(!c->answered)
        http_reply(c, 500, NULL, NULL, NULL, 0);
}

static bool header_is(const char *line, const char *name, const char **value)
{
    int n = strlen(name);

    if(strncasecmp(line, name, n) != 0 || line[n] != ':')
        return false;
    line += n + 1;
    while(*line == ' ' || *line == '\t')
        line++;
    *value = line;
    return true;
}

/* Bytes of the request answered, or 0 while it is incomplete. Lines are
 * cut in place only once the whole request is in. */
static int request(struct http_conn *c)
{
    /* In enum http_method's order */
    static const char *const methods[] = {
        "GET", "HEAD", "POST", "PUT", "PATCH", "DELETE",
    };
    struct http_req r;
    char *end, *line, *next, *sp, *q;
    int head_len;
    long body_len = 0, upload_length;
    bool upload;

    c->req[c->req_len] = '\0';
    end = strstr(c->req, "\r\n\r\n");
    if(!end) {
        if(c->req_len < REQ_MAX)
            return 0;
        log_begin(c);
        http_log_note(c, "headers too long");
        c->close_after = true;
        c->state = C_WRITE;
        http_reply(c, 431, NULL, NULL, NULL, 0);
        return c->req_len;
    }
    head_len = end - c->req + 4;
    /* Asked again while a short body comes in */
    if(!c->log_open)
        log_begin(c);

    for(line = strstr(c->req, "\r\n") + 2; line < end; line = next) {
        const char *v;

        next = strstr(line, "\r\n") + 2;
        if(header_is(line, "Content-Length", &v))
            body_len = strtol(v, NULL, 10);
    }
    if(body_len < 0) {
        http_log_note(c, "bad Content-Length");
        c->close_after = true;
        c->state = C_WRITE;
        http_reply(c, 400, NULL, NULL, NULL, 0);
        return c->req_len;
    }
    /* Past what a body may be, only an upload's */
    upload = body_len > BODY_MAX;
    upload_length = upload ? body_len : 0;
    if(upload) {
        body_len = 0;
        body[0] = '\0';
    } else {
        if(head_len + body_len > REQ_MAX) {
            /* It would never fit the buffer to be answered */
            http_log_note(c, "body too long, not an upload");
            c->close_after = true;
            c->state = C_WRITE;
            http_reply(c, 413, NULL, NULL, NULL, 0);
            return c->req_len;
        }
        if(c->req_len < head_len + body_len)
            return 0;
        memcpy(body, c->req + head_len, body_len);
        body[body_len] = '\0';
    }

    memset(&r, 0, sizeof(r));
    r.body = body;
    r.body_len = body_len;
    r.host = "";
    r.query = "";
    r.range = "";
    next = strstr(c->req, "\r\n");      /* at end, if nowhere sooner */
    *end = '\0';
    *next = '\0';
    line = next + 2;
    while(line < end) {
        const char *v;

        next = strstr(line, "\r\n");
        if(next)
            *next = '\0';
        if(header_is(line, "Host", &v))
            r.host = v;
        else if(header_is(line, "Range", &v))
            r.range = v;
        else if(header_is(line, "X-PodBox", &v))
            r.podbox_header = strcmp(v, "1") == 0;
        else if(header_is(line, "Accept-Encoding", &v))
            r.gzip = strstr(v, "gzip") != NULL;
        else if(header_is(line, "Connection", &v))
            c->close_after |= strcasecmp(v, "close") == 0;
        if(!next)
            break;
        line = next + 2;
    }

    /* The request line: method, target, version */
    sp = strchr(c->req, ' ');
    if(sp) {
        *sp = '\0';
        r.path = sp + 1;
        sp = strchr(sp + 1, ' ');
    }
    c->state = C_WRITE;
    c->answered = false;
    c->head_only = false;
    if(!sp || strncmp(sp + 1, "HTTP/1.", 7) != 0) {
        http_log_note(c, "not an HTTP/1 request line");
        c->close_after = true;
        http_reply(c, 400, NULL, NULL, NULL, 0);
        return head_len + body_len;
    }
    *sp = '\0';
    if(strcmp(sp + 1, "HTTP/1.0") == 0)
        c->close_after = true;
    q = strchr(r.path, '?');
    if(q) {
        *q = '\0';
        r.query = q + 1;
    }
    r.method = HTTP_OTHER;
    for(unsigned i = 0; i < ARRAYLEN(methods); i++)
        if(strcmp(c->req, methods[i]) == 0)
            r.method = i;
    c->head_only = r.method == HTTP_HEAD;

    if(upload) {
        c->up_fd = r.method == HTTP_PUT
                   ? web_upload_begin(c, &r, upload_length) : -1;
        if(c->up_fd < 0) {
            /* The body is not read: only closing gets past it */
            c->close_after = true;
            if(!c->answered)
                http_reply(c, 413, NULL, NULL, NULL, 0);
            return c->req_len;
        }
        snprintf(c->log_note, sizeof(c->log_note), "upload of %ld B",
                 upload_length);
        c->state = C_UPLOAD;
        c->up_left = upload_length;
        c->up_ok = true;
        upload_feed(c, c->req + head_len, c->req_len - head_len);
        return c->req_len;
    }

    web_request(c, &r);
    if(!c->answered && c->state == C_WRITE)
        http_reply(c, 500, NULL, NULL, NULL, 0);
    return head_len + body_len;
}

static void process(struct http_conn *c)
{
    while(c->state == C_IDLE && c->req_len > 0) {
        int used = request(c);

        if(used == 0)
            break;
        if(c->state == C_FREE)
            return;
        memmove(c->req, c->req + used, c->req_len - used);
        c->req_len -= used;
        finish_if_done(c);
    }
}

/* The answers */

static const char *status_text(int status)
{
    switch(status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 302: return "Found";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 412: return "Precondition Failed";
    case 416: return "Range Not Satisfiable";
    case 413: return "Content Too Large";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    case 507: return "Insufficient Storage";
    default:  return "Internal Server Error";
    }
}

/* The status line and headers into the output; length -1 for none */
static int head(struct http_conn *c, int status, const char *type,
                const char *extra, long length)
{
    int n;

    log_reply(c, status);
    c->log_status = status;
    n = snprintf(c->out, OUT_MAX, "HTTP/1.1 %d %s\r\n", status,
                 status_text(status));

    if(type)
        n += snprintf(c->out + n, OUT_MAX - n, "Content-Type: %s\r\n", type);
    if(length >= 0 && status != 204)
        n += snprintf(c->out + n, OUT_MAX - n, "Content-Length: %ld\r\n",
                      length);
    n += snprintf(c->out + n, OUT_MAX - n, "Connection: %s\r\n%s\r\n",
                  c->close_after ? "close" : "keep-alive", extra ? extra : "");
    c->answered = true;
    c->out_at = 0;
    return n;
}

void http_reply(struct http_conn *c, int status, const char *type,
                const char *extra, const void *data, int len)
{
    int n = head(c, status, type, extra, len);

    if(n + len > OUT_MAX) {
        c->close_after = true;
        n = head(c, 500, NULL, NULL, 0);
        len = 0;
    }
    if(!c->head_only && len > 0) {
        memcpy(c->out + n, data, len);
        n += len;
    }
    c->out_len = n;
    pump(c);
}

void http_reply_file(struct http_conn *c, int status, const char *type,
                     const char *extra, const void *prefix, int prefix_len,
                     int fd, long length)
{
    int n = head(c, status, type, extra, prefix_len + length);

    if(c->head_only) {
        close(fd);
    } else {
        memcpy(c->out + n, prefix, prefix_len);
        n += prefix_len;
        c->fd = fd;
        c->mem = NULL;
        c->left = length;
    }
    c->out_len = n;
    pump(c);
}

void http_reply_data(struct http_conn *c, int status, const char *type,
                     const char *extra, const void *data, long len)
{
    c->out_len = head(c, status, type, extra, len);
    if(!c->head_only) {
        c->mem = data;
        c->left = len;
    }
    pump(c);
}

void http_reply_gen(struct http_conn *c, int status, const char *type,
                    const char *extra,
                    int (*gen)(char *buf, int max, void *state),
                    const void *state, int state_len)
{
    static char headers[256];

    snprintf(headers, sizeof(headers), "%sTransfer-Encoding: chunked\r\n",
             extra ? extra : "");
    c->out_len = head(c, status, type, headers, -1);
    if(!c->head_only) {
        memcpy(c->gen_state, state, MIN(state_len, HTTP_GEN_STATE));
        c->gen = gen;
    }
    pump(c);
}

bool http_reply_stream(struct http_conn *c)
{
    if(http_stream_count() >= STREAMS_MAX) {
        http_reply(c, 503, NULL, NULL, NULL, 0);
        return false;
    }
    c->out_len = head(c, 200, "text/event-stream",
                      "Cache-Control: no-store\r\n", -1);
    c->state = C_STREAM;
    pump(c);
    log_end(c, "event stream open");
    return true;
}

int http_stream_count(void)
{
    int n = 0;

    for(int i = 0; i < CONNS; i++)
        n += conns[i].state == C_STREAM;
    return n;
}

void http_stream_send(const char *data, int len)
{
    for(int i = 0; i < CONNS; i++) {
        struct http_conn *c = &conns[i];

        if(c->state != C_STREAM)
            continue;
        if(OUT_MAX - c->out_len < len) {
            conn_close(c, "fell behind");
            continue;
        }
        memcpy(c->out + c->out_len, data, len);
        c->out_len += len;
        pump(c);
    }
}

/* lwIP's callbacks */

static err_t http_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p,
                       err_t err)
{
    struct http_conn *c = arg;

    aborted_pcb = NULL;
    if(!p) {
        conn_close(c, "closed by the computer");
        return aborted_pcb == pcb ? ERR_ABRT : ERR_OK;
    }
    if(err != ERR_OK) {
        pbuf_free(p);
        return err;
    }
    int used = 0;

    if(c->state != C_UPLOAD && c->state != C_STREAM && c->req_len < REQ_MAX) {
        used = pbuf_copy_partial(p, c->req + c->req_len,
                                 REQ_MAX - c->req_len, 0);
        c->req_len += used;
    }
    tcp_recved(pcb, p->tot_len);
    c->active = current_tick;
    process(c);
    /* What did not fit the buffer goes to an upload its headers began;
     * past the buffer otherwise is dropped, as such a request is refused */
    for(struct pbuf *q = p; q && c->state == C_UPLOAD; q = q->next) {
        if(used >= q->len) {
            used -= q->len;
            continue;
        }
        upload_feed(c, (char *)q->payload + used, q->len - used);
        used = 0;
    }
    pbuf_free(p);
    return aborted_pcb == pcb ? ERR_ABRT : ERR_OK;
}

static err_t http_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    struct http_conn *c = arg;

    (void)len;
    aborted_pcb = NULL;
    pump(c);
    finish_if_done(c);
    if(c->state == C_IDLE)
        process(c);
    return aborted_pcb == pcb ? ERR_ABRT : ERR_OK;
}

/* Retries output TCP had no room for, and closes an idle connection */
static err_t http_poll(void *arg, struct tcp_pcb *pcb)
{
    struct http_conn *c = arg;

    aborted_pcb = NULL;
    if(c->state == C_IDLE
       && TIME_AFTER(current_tick, c->active + IDLE_TIMEOUT)) {
        conn_close(c, NULL);
    } else if(c->state == C_UPLOAD
              && TIME_AFTER(current_tick, c->active + UPLOAD_STALL)) {
        conn_close(c, "upload stalled");
    } else {
        pump(c);
        finish_if_done(c);
    }
    return aborted_pcb == pcb ? ERR_ABRT : ERR_OK;
}

/* The pcb is already gone */
static void http_err(void *arg, err_t err)
{
    static char why[32];

    snprintf(why, sizeof(why), "reset, lwIP error %d", err);
    conn_free(arg, why);
}

static err_t http_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    struct http_conn *c;

    (void)arg;
    if(err != ERR_OK || !pcb)
        return ERR_VAL;
    c = conn_slot();
    if(!c) {
        int n[C_UPLOAD + 1] = { 0 };

        for(int i = 0; i < CONNS; i++)
            n[conns[i].state]++;
        net_counts.busy++;
        /* conn_slot() takes an idle one, so these are all mid-request */
        debug_log(DEBUG_LOG_NETWORK, "503 no free connection: %d reading, "
                  "%d writing, %d event streams, %d uploads", n[C_IDLE],
                  n[C_WRITE], n[C_STREAM], n[C_UPLOAD]);
        log_reply(NULL, 503);
        tcp_write(pcb, busy_reply, sizeof(busy_reply) - 1, 0);
        if(tcp_close(pcb) != ERR_OK) {
            tcp_abort(pcb);
            return ERR_ABRT;
        }
        return ERR_OK;
    }
    c->pcb = pcb;
    c->state = C_IDLE;
    c->log_open = false;
    if(++net_counts.conns > net_counts.conns_peak)
        net_counts.conns_peak = net_counts.conns;
    c->close_after = false;
    c->fd = -1;
    c->left = 0;
    c->gen = NULL;
    c->req_len = c->out_len = c->out_at = 0;
    c->active = current_tick;
    tcp_arg(pcb, c);
    tcp_recv(pcb, http_recv);
    tcp_sent(pcb, http_sent);
    tcp_err(pcb, http_err);
    tcp_poll(pcb, http_poll, POLL_INTERVAL);
    tcp_nagle_disable(pcb);
    return ERR_OK;
}

void http_start(void)
{
    struct tcp_pcb *pcb;

    if(listener)
        return;
    for(int i = 0; i < CONNS; i++)
        conns[i].fd = -1;
    pcb = tcp_new();
    if(!pcb)
        return;
    if(tcp_bind(pcb, IP_ADDR_ANY, HTTP_PORT) != ERR_OK) {
        tcp_close(pcb);
        return;
    }
    listener = tcp_listen(pcb);
    if(listener)
        tcp_accept(listener, http_accept);
}

void http_abort_all(void)
{
    for(int i = 0; i < CONNS; i++) {
        struct http_conn *c = &conns[i];

        if(c->state == C_FREE)
            continue;
        conn_detach(c->pcb);
        tcp_abort(c->pcb);
        conn_free(c, "link down");
    }
}
