/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Sources: what the API is given to play, queue or save, read from a
 * request on the stack's thread and walked as files on the worker.
 *
 * The library's sources walk the album table in its order and each album's
 * tracks in disc and track order, so an artist, a genre or the whole
 * library plays as its albums do on the player; the whole library leaves
 * out what the player's own lists keep apart. A playlist is read line by
 * line, and the queue row by row from where it starts. A mood or journey
 * is the list the sound index gives for it, On Repeat its own list, and a
 * station only plays: its list is drawn as it goes.
 *
 * Parts: reading a source from JSON; walking one.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "playlist/playlist.h"
#include "playlist/catalog.h"
#include "system/strutil.h"
#include "database/db_spoken.h"
#include "database/sound_mix.h"
#include "database/sound_mood.h"
#include "settings/menu_layout.h"
#include "playlist/mood_screen.h"
#include "playlist/on_repeat.h"
#include "playlist/stations.h"
#include "playlist/decade_genre.h"
#include "settings.h"
#include "audio.h"
#include "metadata.h"
#include "net/json.h"
#include "net/api.h"
#include "net/api_db.h"
#include "net/api_source.h"

/* Reading a source from JSON */

static const char *const type_names[] = {
    [SOURCE_ALBUM] = "album", [SOURCE_ARTIST] = "artist",
    [SOURCE_GENRE] = "genre", [SOURCE_YEAR] = "year",
    [SOURCE_DECADE] = "decade", [SOURCE_TRACK] = "track",
    [SOURCE_TRACKS] = "tracks", [SOURCE_PLAYLIST] = "playlist",
    [SOURCE_LIBRARY] = "library", [SOURCE_QUEUE] = "queue",
    [SOURCE_MOOD] = "mood", [SOURCE_JOURNEY] = "journey",
    [SOURCE_STATION] = "station", [SOURCE_ON_REPEAT] = "on_repeat",
    [SOURCE_MIX] = "mix", [SOURCE_WIND_DOWN] = "wind_down",
    [SOURCE_DECADE_MIX] = "decade_mix", [SOURCE_GENRE_MIX] = "genre_mix",
};

/* In the order of sound_mood.h's moods */
static const char *const mood_slugs[MOOD_COUNT] = {
    "calm", "energetic", "dark", "bright", "warm", "raw", "lush", "punchy",
    "smooth", "sparse", "dense", "hypnotic", "slow", "fast", "melancholy",
    "uplifting",
};

int api_mood_find(const char *slug)
{
    for(int m = 0; m < MOOD_COUNT; m++)
        if(strcmp(slug, mood_slugs[m]) == 0)
            return m;
    return -1;
}

const char *api_mood_slug(int mood)
{
    return mood >= 0 && mood < MOOD_COUNT ? mood_slugs[mood] : "";
}

bool api_source_listable(const struct api_source *s)
{
    return s->type != SOURCE_STATION && s->type != SOURCE_MIX
           && s->type != SOURCE_WIND_DOWN;
}

/* The string at `v` into `out`, at most size - 1 bytes; false if it is not
 * a string */
static bool json_string(const char *v, char *out, int size)
{
    int n = 0;

    if(!v || *v++ != '"')
        return false;
    while(*v && *v != '"' && n < size - 1)
        out[n++] = *v++;
    out[n] = '\0';
    return *v == '"';
}

static bool parse_keys(const char *v, struct api_source *s)
{
    char id[18];

    if(!v || *v != '[')
        return false;
    v++;
    while(*v == ' ')
        v++;
    while(*v == '"' && s->n_keys < API_SOURCE_KEYS_MAX) {
        if(!json_string(v, id, sizeof(id))
           || !api_id64(id, &s->keys[s->n_keys]))
            return false;
        s->n_keys++;
        v += strlen(id) + 2;
        while(*v == ' ' || *v == ',')
            v++;
    }
    return *v == ']' || s->n_keys == API_SOURCE_KEYS_MAX;
}

bool api_source_parse(const char *body, struct api_source *s,
                      const char **detail)
{
    const char *src = json_value(body, "source");
    char type[12], id[MAX_PATH];
    struct tagcache_album al;
    struct tagcache_artist ar;
    const char *v;
    unsigned i;

    memset(s, 0, sizeof(*s));
    *detail = "Give a source: {\"type\":...}.";
    if(!src || *src != '{' || !json_string(json_value(src, "type"), type,
                                           sizeof(type)))
        return false;
    for(i = 0; i < ARRAYLEN(type_names); i++)
        if(strcmp(type, type_names[i]) == 0)
            break;
    if(i == ARRAYLEN(type_names)) {
        *detail = "No source of that type.";
        return false;
    }
    s->type = i;
    v = json_value(src, "id");

    switch(s->type) {
    case SOURCE_ALBUM:
    case SOURCE_ARTIST:
    case SOURCE_GENRE:
        *detail = "Name it by its id.";
        if(!json_string(v, id, sizeof(id)) || !api_id32(id, &s->id))
            return false;
        *detail = "No such album or artist.";
        if(s->type == SOURCE_ALBUM)
            return api_album_row(s->id, &al) >= 0;
        if(s->type == SOURCE_ARTIST)
            return api_artist_row(s->id, &ar) >= 0;
        return true;
    case SOURCE_YEAR:
    case SOURCE_DECADE:
        *detail = "Give the year as a number.";
        if(!v || *v < '0' || *v > '9')
            return false;
        s->id = strtoul(v, NULL, 10);
        return true;
    case SOURCE_TRACK:
        *detail = "Name the track by its id.";
        if(!json_string(v, id, sizeof(id)) || !api_id64(id, &s->keys[0]))
            return false;
        s->n_keys = 1;
        *detail = "No such track.";
        return tagcache_find_key(s->keys[0]) >= 0;
    case SOURCE_TRACKS:
        *detail = "Give \"ids\", a list of track ids.";
        return parse_keys(json_value(src, "ids"), s) && s->n_keys > 0;
    case SOURCE_MOOD: {
        char to[16];

        *detail = "Name the mood, as /moods does.";
        if(!json_string(v, id, sizeof(id)) || api_mood_find(id) < 0)
            return false;
        s->id = s->to = api_mood_find(id);
        /* With "to", a journey between the two */
        if(json_string(json_value(src, "to"), to, sizeof(to))) {
            if(api_mood_find(to) < 0)
                return false;
            s->to = api_mood_find(to);
        }
        return true;
    }
    case SOURCE_JOURNEY: {
        int lang, from, to;

        *detail = "Name the journey, as /journeys does.";
        if(!json_string(v, id, sizeof(id)))
            return false;
        for(int n = 0; mood_screen_journey(n, &lang, &from, &to); n++) {
            char slug[40];

            snprintf(slug, sizeof(slug), "%s-%s", mood_slugs[from],
                     mood_slugs[to]);
            if(strcmp(slug, id) == 0) {
                s->id = from;
                s->to = to;
                return true;
            }
        }
        return false;
    }
    case SOURCE_STATION: {
        int off, n;

        *detail = "Name the station by its frequency, as /stations does.";
        if(!json_string(v, id, sizeof(id)) || stations_load() <= 0)
            return false;
        n = stations_nearest(atoi(id), &off);
        if(off != 0)
            return false;
        s->id = n;
        return true;
    }
    case SOURCE_MIX:
    case SOURCE_WIND_DOWN: {
        const char *seed = json_value(src, "seed");

        if(s->type == SOURCE_WIND_DOWN) {
            const char *m = json_value(src, "minutes");

            *detail = "Give \"minutes\", how long it is to last.";
            if(!m || *m < '1' || *m > '9')
                return false;
            s->id = strtoul(m, NULL, 10);
        }
        *detail = "Give \"seed\", a track's id.";
        if(seed) {
            if(!json_string(seed, id, sizeof(id))
               || !api_id64(id, &s->keys[0]))
                return false;
            s->n_keys = 1;
            *detail = "No such track.";
            return tagcache_find_key(s->keys[0]) >= 0;
        }
        /* A wind-down starts from what plays; a mix needs a seed */
        return s->type == SOURCE_WIND_DOWN;
    }
    case SOURCE_DECADE_MIX:
    case SOURCE_GENRE_MIX: {
        bool decades = s->type == SOURCE_DECADE_MIX;
        int kind = decades ? DECADE_GENRE_DECADES : DECADE_GENRE_GENRES;
        unsigned int key;
        int which = -1;

        *detail = decades ? "Name the decade by its first year, as "
                            "/mixes/decades does."
                          : "Name the genre by its id, as /mixes/genres does.";
        if(!json_string(v, id, sizeof(id)) || !decade_genre_offered(kind))
            return false;
        if(decades) {
            which = (atoi(id) - decade_genre_first_year(0)) / 10;
            if(which < 0 || decade_genre_first_year(which) != atoi(id))
                which = -1;
        } else if(api_id32(id, &key)) {
            which = decade_genre_which(kind, key);
        }
        for(int n = 0; which >= 0 && n < decade_genre_offer_count(kind); n++)
            if(decade_genre_offer_at(kind, n) == which) {
                s->id = which;
                return true;
            }
        *detail = "The library has no playlist for it.";
        return false;
    }
    case SOURCE_PLAYLIST: {
        char dir[MAX_PATH];
        int fd;

        *detail = "Name the playlist by its id.";
        if(!json_string(v, id, sizeof(id)) || !id[0] || strchr(id, '/')
           || strstr(id, ".."))
            return false;
        catalog_get_directory(dir, sizeof(dir));
        snprintf(s->path, sizeof(s->path), "%s/%s", dir, id);
        fd = open(s->path, O_RDONLY);
        *detail = "No such playlist.";
        if(fd < 0)
            return false;
        close(fd);
        return true;
    }
    default:
        return true;
    }
}

/* Walking one */

static struct tagcache_search tcs;
static struct api_track_row rows[API_ALBUM_TRACKS_MAX];
static char path[MAX_PATH];
static char line[MAX_PATH];
static char tag[API_NAME_MAX];

/* Whether album track idx belongs to a library-wide source */
static bool track_in(const struct api_source *s, int idx)
{
    long year = 0;

    switch(s->type) {
    case SOURCE_GENRE:
        return tagcache_entry_string(idx, tag_genre, tag, sizeof(tag))
               && api_genre_id(tag) == s->id;
    case SOURCE_YEAR:
        return tagcache_entry_numeric(idx, tag_year, &year)
               && year == (long)s->id;
    case SOURCE_DECADE:
        return tagcache_entry_numeric(idx, tag_year, &year)
               && year / 10 * 10 == (long)s->id;
    default:
        return true;
    }
}

static bool album_in(const struct api_source *s,
                     const struct tagcache_album *al)
{
    switch(s->type) {
    case SOURCE_ALBUM:   return al->art_hash == s->id;
    case SOURCE_ARTIST:  return al->artist_art_hash == s->id;
    case SOURCE_LIBRARY: return !db_spoken_album_is_kind(al, 0);
    default:             return true;
    }
}

/* Each database entry's file; false once `fn` has had enough */
static bool emit(int idx, bool (*fn)(const char *, uint64_t, void *),
                 void *data)
{
    if(!tagcache_retrieve(&tcs, idx, tag_filename, path, sizeof(path)))
        return true;
    return fn(path, tagcache_entry_key(idx), data);
}

static bool each_album_track(const struct api_source *s,
                             bool (*fn)(const char *, uint64_t, void *),
                             void *data)
{
    int32_t commit = tagcache_commit_id();
    struct tagcache_album al;

    for(int n = 0; tagcache_album_get(n, &al); n++) {
        int count;

        if(!album_in(s, &al))
            continue;
        count = api_album_tracks(n, &al, rows, ARRAYLEN(rows));
        for(int i = 0; i < count; i++) {
            if(!track_in(s, rows[i].idx))
                continue;
            if(!emit(rows[i].idx, fn, data))
                return true;
            /* A commit while inserting yielded renumbers the rows */
            if(tagcache_commit_id() != commit)
                return true;
        }
    }
    return true;
}

static void each_playlist_line(const struct api_source *s,
                               bool (*fn)(const char *, uint64_t, void *),
                               void *data)
{
    int fd = open(s->path, O_RDONLY);

    if(fd < 0)
        return;
    while(read_line(fd, line, sizeof(line)) > 0) {
        int idx;

        if(line[0] == '#' || line[0] == '\0')
            continue;
        if(playlist_line_path(s->path, line, path, sizeof(path)) < 0)
            continue;
        idx = tagcache_find_path(path);
        if(!fn(path, idx >= 0 ? tagcache_entry_key(idx) : 0, data))
            break;
    }
    close(fd);
}

/* Each of `n` keys' files */
static void each_key(const uint64_t *keys, int n,
                     bool (*fn)(const char *, uint64_t, void *), void *data)
{
    for(int i = 0; i < n; i++) {
        int idx = tagcache_find_key(keys[i]);

        if(idx >= 0 && !emit(idx, fn, data))
            break;
    }
}

/* A mood's or journey's list, On Repeat's, or a decade's or genre's, into
 * keys[]; how many */
static int mix_keys(const struct api_source *s, uint64_t *keys, int max)
{
    static int32_t len[ON_REPEAT_MAX > 256 ? ON_REPEAT_MAX : 256];
    static uint32_t who[ARRAYLEN(len)];
    struct sound_mix_out out = { .keys = keys, .len_ms = len, .who = who };

    max = MIN(max, (int)ARRAYLEN(len));
    if(s->type == SOURCE_DECADE_MIX || s->type == SOURCE_GENRE_MIX)
        return max < SOUND_MIX_MAX ? 0
               : decade_genre_keys(s->type == SOURCE_DECADE_MIX
                                   ? DECADE_GENRE_DECADES
                                   : DECADE_GENRE_GENRES, s->id, keys, who);
    if(s->type == SOURCE_ON_REPEAT)
        return on_repeat_keys(keys, MIN(max, global_settings.on_repeat_length),
                              NULL);
    return sound_mix_mood_keys(s->id, s->to,
                               MIN(max, global_settings.mix_length), &out);
}

static void each_queue_row(bool (*fn)(const char *, uint64_t, void *),
                           void *data)
{
    struct playlist_track_info info;
    int amount = playlist_amount();
    int first = playlist_get_first_index(NULL);

    for(int i = 0; i < amount; i++) {
        int idx;

        if(playlist_get_track_info(NULL, (first + i) % amount, &info) < 0)
            continue;
        idx = tagcache_find_path(info.filename);
        if(!fn(info.filename, idx >= 0 ? tagcache_entry_key(idx) : 0, data))
            break;
    }
}

bool api_source_seed_path(const struct api_source *s, char *out, int size)
{
    struct mp3entry *id3;
    bool ok;
    int idx;

    if(s->n_keys == 0) {
        id3 = audio_current_track();
        if(!(audio_status() & AUDIO_STATUS_PLAY) || !id3 || !id3->path[0])
            return false;
        strlcpy(out, id3->path, size);
        return true;
    }
    idx = tagcache_find_key(s->keys[0]);
    if(idx < 0 || !tagcache_search_ready()
       || !tagcache_search(&tcs, tag_filename))
        return false;
    ok = tagcache_retrieve(&tcs, idx, tag_filename, out, size);
    tagcache_search_finish(&tcs);
    return ok;
}

bool api_source_each(const struct api_source *s,
                     bool (*fn)(const char *path, uint64_t key, void *data),
                     void *data)
{
    if(s->type == SOURCE_PLAYLIST) {
        each_playlist_line(s, fn, data);
        return true;
    }
    if(s->type == SOURCE_QUEUE) {
        each_queue_row(fn, data);
        return true;
    }
    if(!tagcache_is_in_ram() || !tagcache_search_ready()
       || !tagcache_search(&tcs, tag_filename))
        return false;
    if(s->type == SOURCE_TRACK || s->type == SOURCE_TRACKS) {
        each_key(s->keys, s->n_keys, fn, data);
    } else if(s->type == SOURCE_MOOD || s->type == SOURCE_JOURNEY
              || s->type == SOURCE_ON_REPEAT || s->type == SOURCE_DECADE_MIX
              || s->type == SOURCE_GENRE_MIX) {
        static uint64_t keys[256];

        each_key(keys, MAX(mix_keys(s, keys, ARRAYLEN(keys)), 0), fn, data);
    } else if(s->type != SOURCE_STATION) {
        each_album_track(s, fn, data);
    }
    tagcache_search_finish(&tcs);
    return true;
}
