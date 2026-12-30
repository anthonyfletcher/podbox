/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The database as the API names and writes it.
 *
 * An album's id is its cover key (art_hash, the hash of its names), an
 * artist's the hash of its name and a genre's the same of its name, so ids
 * survive a rebuild; finding a row walks the table, a few thousand rows of
 * RAM. A track's id is its path key.
 *
 * Parts: lookups; an album's tracks; the objects.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "metadata/art_name.h"
#include "net/json.h"
#include "net/api.h"
#include "net/api_db.h"

static char name[API_NAME_MAX];
static char album_name[API_NAME_MAX];
static char artist_name[API_NAME_MAX];

/* Lookups */

int api_album_row(unsigned int id, struct tagcache_album *al)
{
    for(int n = 0; tagcache_album_get(n, al); n++)
        if(al->art_hash == id)
            return n;
    return -1;
}

int api_artist_row(unsigned int id, struct tagcache_artist *ar)
{
    for(int n = 0; tagcache_artist_get(n, ar); n++)
        if(ar->art_hash == id)
            return n;
    return -1;
}

const char *api_seek_name(char *buf, int tag, long seek)
{
    if(!tagcache_seek_string(tag, seek, buf, API_NAME_MAX))
        buf[0] = '\0';
    return buf;
}

unsigned int api_genre_id(const char *genre)
{
    return art_name_hash(genre);
}

void api_track_id(char *out, uint64_t key)
{
    snprintf(out, 17, "%08lx%08lx", (unsigned long)(key >> 32),
             (unsigned long)key);
}

/* An album's tracks */

static int compare_rows(const void *a, const void *b)
{
    const struct api_track_row *x = a, *y = b;

    if(x->order != y->order)
        return x->order < y->order ? -1 : 1;
    return x->idx - y->idx;
}

int api_album_tracks(int n, const struct tagcache_album *al,
                     struct api_track_row *rows, int max)
{
    int count = 0;

    for(int idx = al->first; idx <= al->last && count < max; idx++) {
        long disc = 0, track = 0;

        if(tagcache_album_of(idx) != n)
            continue;
        tagcache_entry_numeric(idx, tag_discnumber, &disc);
        tagcache_entry_numeric(idx, tag_tracknumber, &track);
        rows[count].idx = idx;
        rows[count].order = disc * 100000 + track;
        count++;
    }
    qsort(rows, count, sizeof(rows[0]), compare_rows);
    return count;
}

/* The objects */

void api_json_album(const struct tagcache_album *al)
{
    api_json_album_as(al, "album", "albums");
}

void api_json_album_as(const struct tagcache_album *al, const char *type,
                       const char *coll)
{
    json_cat("{\"id\":\"%08lx\",\"type\":\"%s\",\"href\":\"" API_BASE
             "/%s/%08lx\"", (unsigned long)al->art_hash, type, coll,
             (unsigned long)al->art_hash);
    json_key_str("title", api_seek_name(name, tag_album, al->album_seek));
    api_ref32("artist", "artist", "artists", al->artist_art_hash,
              api_seek_name(name, tag_albumartist, al->artist_seek));
    if(al->year > 0)
        json_cat(",\"year\":%d", al->year);
    json_cat(",\"track_count\":%d", al->tracks);
    if(al->playcount)
        json_cat(",\"play_count\":%ld", (long)al->playcount);
    api_art_link("art", al->art_hash);
}

void api_json_artist(const struct tagcache_artist *ar, int albums)
{
    json_cat("{\"id\":\"%08lx\",\"type\":\"artist\",\"href\":\"" API_BASE
             "/artists/%08lx\"", (unsigned long)ar->art_hash,
             (unsigned long)ar->art_hash);
    json_key_str("name", api_seek_name(name, tag_albumartist, ar->seek));
    json_cat(",\"album_count\":%d", albums);
    if(ar->playcount)
        json_cat(",\"play_count\":%ld", (long)ar->playcount);
    api_art_link("art", ar->cover_hash);
    api_art_link("portrait", ar->art_hash);
}

void api_json_track(int idx, bool full)
{
    struct tagcache_album al;
    bool in_album = tagcache_album_get(tagcache_album_of(idx), &al);
    char id[17];
    long v;

    api_track_id(id, tagcache_entry_key(idx));
    json_cat("{\"id\":\"%s\",\"type\":\"track\",\"href\":\"" API_BASE
             "/tracks/%s\"", id, id);
    if(!tagcache_entry_string(idx, tag_title, name, sizeof(name)))
        name[0] = '\0';
    json_key_str("title", name);
    if(in_album) {
        api_seek_name(album_name, tag_album, al.album_seek);
        api_seek_name(artist_name, tag_albumartist, al.artist_seek);
    }
    if(!tagcache_entry_string(idx, tag_artist, name, sizeof(name)))
        strlcpy(name, in_album ? artist_name : "", sizeof(name));
    if(name[0])
        api_ref32("artist", "artist", "artists", art_name_hash(name), name);
    if(in_album)
        api_ref32("album", "album", "albums", al.art_hash, album_name);
    if(tagcache_entry_numeric(idx, tag_discnumber, &v) && v > 0)
        json_cat(",\"disc\":%ld", v);
    if(tagcache_entry_numeric(idx, tag_tracknumber, &v) && v > 0)
        json_cat(",\"number\":%ld", v);
    if(tagcache_entry_numeric(idx, tag_length, &v))
        json_cat(",\"duration_ms\":%ld", v);
    if(in_album)
        api_art_link("art", al.art_hash);
    if(!full)
        return;
    if(tagcache_entry_numeric(idx, tag_year, &v) && v > 0)
        json_cat(",\"year\":%ld", v);
    if(tagcache_entry_string(idx, tag_genre, name, sizeof(name))) {
        json_cat(",\"genre\":{\"id\":\"%08x\",\"type\":\"genre\"",
                 api_genre_id(name));
        json_key_str("name", name);
        json_cat(",\"href\":\"" API_BASE "/genres/%08x\"}",
                 api_genre_id(name));
    }
    if(tagcache_entry_string(idx, tag_composer, name, sizeof(name)))
        json_key_str("composer", name);
    if(tagcache_entry_numeric(idx, tag_bitrate, &v) && v > 0)
        json_cat(",\"bitrate_kbps\":%ld", v);
    if(tagcache_entry_numeric(idx, tag_rating, &v))
        json_cat(",\"rating\":%ld", v);
    if(tagcache_entry_numeric(idx, tag_playcount, &v))
        json_cat(",\"play_count\":%ld", v);
    if(tagcache_entry_numeric(idx, tag_playtime, &v) && v > 0)
        json_cat(",\"play_time_ms\":%ld", v);
    if(tagcache_entry_numeric(idx, tag_lastelapsed, &v) && v > 0)
        json_cat(",\"last_position_ms\":%ld", v);
}

void api_json_file(const char *path)
{
    int idx = tagcache_find_path(path);
    const char *base;

    if(idx >= 0) {
        api_json_track(idx, false);
        json_cat("}");
        return;
    }
    base = strrchr(path, '/');
    json_cat("{\"type\":\"track\"");
    json_key_str("title", base ? base + 1 : path);
    json_key_str("path", path);
    json_cat("}");
}
