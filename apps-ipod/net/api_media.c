/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Words beside the music: a track's lyrics, and the notes pages (artists'
 * bios, albums' notes, and the rest of /Notes).
 *
 * Lyrics are the file the lyrics viewer would show, served as it is: a
 * .lrc, .lrc8 or .snc with the track's name, beside it or in a folder above
 * it. The viewer's own loader is not used, as it takes its memory from the
 * audio buffer.
 *
 * A notes page is named by the hash of its path, which the notes index
 * keeps, and its Markdown is served raw for the page to render. Finding a
 * track's bio or album notes reads no file.
 *
 * Parts: a track's file; lyrics; notes pages; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "database/tagcache.h"
#include "viewers/notes_viewer/notes_files.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"
#include "net/api_db.h"

static char path[MAX_PATH];
static char found[MAX_PATH];

/* A track's file */

/* Database entry idx's file into path[] */
static bool track_path(int idx)
{
    static struct tagcache_search tcs;
    bool ok;

    if(!tagcache_search_ready() || !tagcache_search(&tcs, tag_filename))
        return false;
    ok = tagcache_retrieve(&tcs, idx, tag_filename, path, sizeof(path));
    tagcache_search_finish(&tcs);
    return ok;
}

/* Lyrics */

/* The lyrics file for path[], as the viewer looks for it, into found[]:
 * its name with each extension in its folder, then each folder above */
static bool find_lyrics(void)
{
    static const char *const exts[] = { ".lrc", ".lrc8", ".snc" };
    static char dir[MAX_PATH], base[MAX_PATH];
    char *slash, *dot;

    strlcpy(dir, path, sizeof(dir));
    slash = strrchr(dir, '/');
    if(!slash)
        return false;
    strlcpy(base, slash + 1, sizeof(base));
    dot = strrchr(base, '.');
    if(dot)
        *dot = '\0';
    do {
        *slash = '\0';
        for(unsigned i = 0; i < ARRAYLEN(exts); i++) {
            snprintf(found, sizeof(found), "%s/%s%s", dir, base, exts[i]);
            if(file_exists(found))
                return true;
        }
    } while((slash = strrchr(dir, '/')) != NULL);
    return false;
}

void api_lyrics(struct http_conn *c, int idx)
{
    const char *ext;
    int fd;

    if(!track_path(idx)) {
        api_problem(c, 503, "busy", "The library is being updated.");
        return;
    }
    if(!find_lyrics() || (fd = open(found, O_RDONLY)) < 0) {
        api_problem(c, 404, "not-found", "This track has no lyrics file.");
        return;
    }
    ext = strrchr(found, '.');
    http_reply_file(c, 200, strcmp(ext, ".lrc8") == 0
                    ? "text/plain; charset=utf-8" : "text/plain",
                    strcmp(ext, ".snc") == 0 ? "X-Lyrics-Format: snc\r\n"
                    NO_STORE : "X-Lyrics-Format: lrc\r\n" NO_STORE,
                    NULL, 0, fd, ffilesize(fd));
}

/* Notes pages */

static const char *const kind_names[] = {
    [NOTES_PAGE_PERSON] = "person", [NOTES_PAGE_ALBUM] = "album",
    [NOTES_PAGE_OTHER] = "other",
};

/* Page i's object, closed */
static void json_note(int i)
{
    const struct notes_page *pg = notes_page_get(i);
    char *name, *dot;

    if(!pg || !notes_page_path(pg, path, sizeof(path)))
        return;
    name = strrchr(path, '/');
    name = name ? name + 1 : path;
    json_cat("{\"id\":\"%08lx\",\"type\":\"note\",\"href\":\"" API_BASE
             "/notes/%08lx\",\"kind\":\"%s\"", (unsigned long)pg->hash,
             (unsigned long)pg->hash,
             pg->kind < ARRAYLEN(kind_names) && kind_names[pg->kind]
             ? kind_names[pg->kind] : "other");
    json_key_str("path", path);
    dot = strrchr(name, '.');
    if(dot)
        *dot = '\0';
    json_key_str("name", name);
    json_cat(",\"text_href\":\"" API_BASE "/notes/%08lx/text\"}",
             (unsigned long)pg->hash);
}

static int note_page(const char *seg)
{
    unsigned int id;
    int count = notes_page_count();

    if(!api_id32(seg, &id))
        return -1;
    for(int i = 0; i < count; i++) {
        const struct notes_page *pg = notes_page_get(i);

        if(pg && pg->hash == id)
            return i;
    }
    return -1;
}

struct notes_state {
    int at, left, sent, total, offset, limit;
    unsigned int gen;
    bool started;
};

static int notes_piece(char *buf, int max, void *state)
{
    struct notes_state *s = state;

    json_begin(buf, max);
    if(s->left < 0 || s->gen != notes_pages_generation())
        return 0;
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0 && s->at < s->total; s->at++) {
        int mark = json_mark();

        json_cat(s->sent ? "," : "");
        json_note(s->at);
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

/* 302 to page `page`'s resource, or 404 */
static void redirect_page(struct http_conn *c, int page, const char *none)
{
    const struct notes_page *pg = page >= 0 ? notes_page_get(page) : NULL;
    char to[32];

    if(!pg) {
        api_problem(c, 404, "not-found", none);
        return;
    }
    snprintf(to, sizeof(to), "/notes/%08lx", (unsigned long)pg->hash);
    api_redirect(c, to);
}

void api_artist_bio(struct http_conn *c, const struct tagcache_artist *ar)
{
    struct notes_pages p;

    notes_find_names(api_seek_name(found, tag_albumartist, ar->seek), NULL,
                     NULL, NULL, &p);
    redirect_page(c, p.have & NOTES_BIO ? p.bio : -1,
                  "This artist has no bio page.");
}

void api_album_notes(struct http_conn *c, const struct tagcache_album *al)
{
    static struct notes_album a;
    struct notes_pages p;

    if(!notes_album_of(al->album_seek, al->artist_seek, &a)) {
        api_problem(c, 404, "not-found", "No such album.");
        return;
    }
    notes_find_names(a.albumartist, a.artist, a.album, a.path, &p);
    redirect_page(c, p.have & NOTES_ALBUM ? p.album : -1,
                  "This album has no notes page.");
}

/* The routes */

bool api_notes(struct http_conn *c, const struct http_req *r,
               const struct api_path *p)
{
    struct notes_state s;
    int page, fd;

    if(strcmp(p->seg[0], "notes") != 0)
        return false;
    if(!api_method(c, r, HTTP_GET))
        return true;
    if(p->n == 1) {
        memset(&s, 0, sizeof(s));
        s.gen = notes_pages_generation();
        s.total = notes_page_count();
        s.offset = MAX(api_query_num(r->query, "offset", 0), 0);
        s.limit = MIN(MAX(api_query_num(r->query, "limit", 100), 1), 500);
        s.at = s.offset;
        s.left = MIN(s.limit, MAX(s.total - s.offset, 0));
        http_reply_gen(c, 200, "application/json", NO_STORE, notes_piece, &s,
                       sizeof(s));
    } else if((page = note_page(p->seg[1])) < 0 || p->n > 3
              || (p->n == 3 && strcmp(p->seg[2], "text") != 0)) {
        api_problem(c, 404, "not-found", "No such notes page.");
    } else if(p->n == 2) {
        json_begin(api_json, API_JSON_MAX);
        json_note(page);
        api_reply(c, 200);
    } else if(!notes_page_path(notes_page_get(page), path, sizeof(path))
              || (fd = open(path, O_RDONLY)) < 0) {
        api_problem(c, 404, "not-found", "The page's file is gone.");
    } else {
        http_reply_file(c, 200, "text/markdown; charset=utf-8", NO_STORE,
                        NULL, 0, fd, ffilesize(fd));
    }
    return true;
}
