/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Art: /art/{key}, a cover or a portrait from the art cache, at the list's
 * size (small), the carousel's (medium) or Now Playing's (large).
 *
 * The cache's pixels are RGB565, so each is sent as a BMP with bit fields:
 * a 66-byte header put in front of the file's rows. A size the cache keeps
 * in columns, as the carousel's is, is turned into rows on the way out. A
 * cover's URL names its key, and the cache's generation in the page's own
 * query, so it is kept for a year.
 *
 * Parts: the BMP header; a column-stored cover turned; the route.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "metadata/art_cache.h"
#include "net/web.h"
#include "net/api.h"

#define BMP_HEADER_LEN          66
#define ART_TURNED_DIM          128     /* the 320x240 carousel's */
#define COVER_CACHE \
    "Cache-Control: max-age=31536000, immutable\r\n"

static uint8_t *put32le(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
    return p + 4;
}

static uint8_t *put16le(uint8_t *p, uint16_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    return p + 2;
}

/* The art cache's pixels are RGB565 rows, top first: a BMP with bit
 * fields and a negative height takes them as they are */
static void bmp_header(uint8_t *h, int w, int ht)
{
    uint32_t pixels = (uint32_t)w * ht * 2;
    uint8_t *p = h;

    *p++ = 'B';
    *p++ = 'M';
    p = put32le(p, BMP_HEADER_LEN + pixels);
    p = put32le(p, 0);
    p = put32le(p, BMP_HEADER_LEN);
    p = put32le(p, 40);
    p = put32le(p, w);
    p = put32le(p, -ht);
    p = put16le(p, 1);
    p = put16le(p, 16);
    p = put32le(p, 3);                  /* BI_BITFIELDS */
    p = put32le(p, pixels);
    p = put32le(p, 2835);               /* 72 dpi */
    p = put32le(p, 2835);
    p = put32le(p, 0);
    p = put32le(p, 0);
    p = put32le(p, 0xf800);
    p = put32le(p, 0x07e0);
    put32le(p, 0x001f);
}

/* One column-stored cover, turned into rows: covers sent at once take
 * turns here, each reloading it when another has used it last */
static uint16_t turned[ART_TURNED_DIM * ART_TURNED_DIM];
static unsigned int turned_key, turned_gen;
static int turned_size = -1;

struct turned_state {
    unsigned int key;
    int size;
    int dim;
    int row;                    /* the next to send, -1 before the header */
};

static bool turn_cover(const struct turned_state *s)
{
    char path[MAX_PATH];
    struct art_cache_header hdr;
    long bytes = (long)s->dim * s->dim * 2;
    bool ok;
    int fd;

    if(turned_key == s->key && turned_size == s->size
       && turned_gen == art_cache_generation())
        return true;
    turned_size = -1;
    art_cache_thumb_path(s->key, s->size, path, sizeof(path));
    fd = open(path, O_RDONLY);
    if(fd < 0)
        return false;
    ok = read(fd, &hdr, sizeof(hdr)) == (ssize_t)sizeof(hdr)
         && hdr.width == s->dim && hdr.height == s->dim
         && hdr.layout == AA_COLUMNS && read(fd, turned, bytes) == bytes;
    close(fd);
    if(!ok)
        return false;
    for(int y = 0; y < s->dim; y++)
        for(int x = y + 1; x < s->dim; x++) {
            uint16_t t = turned[y * s->dim + x];

            turned[y * s->dim + x] = turned[x * s->dim + y];
            turned[x * s->dim + y] = t;
        }
    turned_key = s->key;
    turned_size = s->size;
    turned_gen = art_cache_generation();
    return true;
}

static int turned_piece(char *buf, int max, void *state)
{
    struct turned_state *s = state;
    int row_bytes = s->dim * 2, n = 0;

    if(s->row >= s->dim || !turn_cover(s))
        return 0;
    if(s->row < 0) {
        bmp_header((uint8_t *)buf, s->dim, s->dim);
        n = BMP_HEADER_LEN;
        s->row = 0;
    }
    while(s->row < s->dim && n + row_bytes <= max) {
        memcpy(buf + n, &turned[s->row * s->dim], row_bytes);
        n += row_bytes;
        s->row++;
    }
    return n;
}

/* /art/{key}?size=small|medium|large: the list, grid or Now Playing size */
static void serve_art(struct http_conn *c, const struct http_req *r,
                      const char *id)
{
    static uint8_t bmp[BMP_HEADER_LEN];
    char path[MAX_PATH];
    struct art_cache_header hdr;
    char size_name[8];
    unsigned int key;
    const char *name = "coverflow";
    int size;
    long pixels;
    int fd;

    if(api_query_str(r->query, "size", size_name, sizeof(size_name))) {
        if(strcmp(size_name, "small") == 0)
            name = "list";
        else if(strcmp(size_name, "large") == 0)
            name = "wps";
        else if(strcmp(size_name, "medium") != 0)
            name = NULL;
    }
    size = name ? art_cache_size_index(name) : -1;
    if(!api_id32(id, &key) || !key || size < 0) {
        api_problem(c, 404, "not-found", "No such cover.");
        return;
    }
    art_cache_thumb_path(key, size, path, sizeof(path));
    fd = open(path, O_RDONLY);
    if(fd < 0) {
        api_problem(c, 404, "not-found", "No cover for this.");
        return;
    }
    pixels = 0;
    if(read(fd, &hdr, sizeof(hdr)) == (ssize_t)sizeof(hdr)
       && hdr.magic == ART_CACHE_MAGIC
       && hdr.version == ART_CACHE_FORMAT_VERSION
       && hdr.width > 0 && hdr.width <= ART_CACHE_MAX_DIM
       && hdr.height > 0 && hdr.height <= ART_CACHE_MAX_DIM)
        pixels = (long)hdr.width * hdr.height * 2;
    if(!pixels || ffilesize(fd) != (off_t)(sizeof(hdr) + pixels)
       || (hdr.layout != AA_ROWS
           && (hdr.width != hdr.height || hdr.width > ART_TURNED_DIM))) {
        close(fd);
        api_problem(c, 404, "not-found", "The cover's file is damaged.");
        return;
    }
    if(hdr.layout != AA_ROWS) {
        struct turned_state s = { key, size, hdr.width, -1 };

        close(fd);
        http_reply_gen(c, 200, "image/bmp", COVER_CACHE, turned_piece, &s,
                       sizeof(s));
        return;
    }
    bmp_header(bmp, hdr.width, hdr.height);
    http_reply_file(c, 200, "image/bmp", COVER_CACHE, bmp, sizeof(bmp), fd,
                    pixels);
}

bool api_art(struct http_conn *c, const struct http_req *r,
             const struct api_path *p)
{
    if(strcmp(p->seg[0], "art") != 0)
        return false;
    if(p->n != 2)
        api_problem(c, 404, "not-found", "Art is /art/{key}.");
    else if(api_method(c, r, HTTP_GET))
        serve_art(c, r, p->seg[1]);
    return true;
}
