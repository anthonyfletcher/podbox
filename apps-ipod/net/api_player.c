/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player resource and the event stream: /player, its actions, and
 * /events.
 *
 * Playback is read as iAP reads it: the playing track's mp3entry, copied
 * out with no call that yields, so it cannot change half way. Changes call
 * the audio functions directly, as iAP's do; each waits only for the audio
 * thread to take it.
 *
 * The stream sends the whole player object as a "player" event whenever
 * any of it changes, watched ten times a second while a stream is open, and
 * a ping every 5 seconds so a page notices a pulled cable.
 *
 * Parts: the player object; changing it; the event stream; the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "sound.h"
#include "audio.h"
#include "audio/playback.h"
#include "metadata.h"
#include "settings.h"
#include "playlist/playlist.h"
#include "playlist/stations.h"
#include "screens/playback/wps.h"
#include "system/volume.h"
#include "database/tagcache.h"
#include "metadata/art_cache.h"
#include "metadata/art_name.h"
#include "net/json.h"
#include "net/web.h"
#include "net/api.h"

#define PING_INTERVAL           (5 * HZ)
#define SEEK_JUMP_MS            2000
#define PAUSED_JUMP_MS          500

/* The player object */

static long now_ms(void)
{
    return current_tick * (1000 / HZ);
}

static void json_colour(const char *key, unsigned int c)
{
    json_cat("\"%s\":\"#%02x%02x%02x\"", key, RGB_UNPACK_RED(c),
             RGB_UNPACK_GREEN(c), RGB_UNPACK_BLUE(c));
}

/* The playing track, from its mp3entry: in the library's shape when the
 * database holds it */
static void json_playing(const struct mp3entry *id3)
{
    const char *title = id3->title;
    const char *artist = id3->artist ? id3->artist : id3->albumartist;
    unsigned int art = art_cache_track_key(id3->path);
    int idx = tagcache_find_path(id3->path);
    uint64_t key = idx >= 0 ? tagcache_entry_key(idx) : 0;
    struct tagcache_album al;
    struct found_palette pal;
    bool known;

    if(!title || !title[0]) {
        title = strrchr(id3->path, '/');
        title = title ? title + 1 : id3->path;
    }
    json_cat(",\"track\":{\"type\":\"track\"");
    if(key)
        json_cat(",\"id\":\"%08lx%08lx\",\"href\":\"" API_BASE
                 "/tracks/%08lx%08lx\"", (unsigned long)(key >> 32),
                 (unsigned long)key, (unsigned long)(key >> 32),
                 (unsigned long)key);
    json_key_str("title", title);
    if(artist)
        api_ref32("artist", "artist", "artists", art_name_hash(artist),
                  artist);
    if(id3->album) {
        if(idx >= 0 && tagcache_album_get(tagcache_album_of(idx), &al)) {
            api_ref32("album", "album", "albums", al.art_hash, id3->album);
        } else {
            /* Not in the library: named, with nowhere to go */
            json_cat(",\"album\":{\"type\":\"album\",\"name\":");
            json_str(id3->album);
            json_cat("}");
        }
    }
    if(id3->year > 0)
        json_cat(",\"year\":%d", id3->year);
    json_cat(",\"duration_ms\":%lu", id3->length);
    api_art_link("art", art);
    json_cat("}");
    if(art && art_cache_palette(art, &pal, &known)) {
        json_cat(",\"palette\":{");
        json_colour("accent", pal.accent);
        json_cat(",");
        json_colour("dominant", pal.dominant);
        if(pal.has_vivid) {
            json_cat(",");
            json_colour("vivid", pal.vivid);
        }
        json_cat("}");
    }
}

static int volume_scale(void)
{
    int scale = 1;

    for(int i = sound_numdecimals(SOUND_VOLUME); i > 0; i--)
        scale *= 10;
    return scale;
}

static void json_player(void)
{
    static const char *const repeats[] = {
        [REPEAT_OFF] = "off", [REPEAT_ALL] = "all", [REPEAT_ONE] = "one",
        [REPEAT_SHUFFLE] = "shuffle", [REPEAT_AB] = "ab",
    };
    int status = audio_status();
    struct mp3entry *id3 = (status & AUDIO_STATUS_PLAY)
                           ? audio_current_track() : NULL;
    struct playlist_info *pl = playlist_get_current();
    int amount = playlist_amount();
    int index = pl->index - pl->first_index;
    int scale = volume_scale();
    int station;

    if(index < 0)
        index += amount;
    json_cat("{\"type\":\"player\",\"href\":\"" API_BASE "/player\"");
    json_cat(",\"state\":\"%s\"", !id3 ? "stopped"
             : (status & AUDIO_STATUS_PAUSE) ? "paused" : "playing");
    if(id3) {
        json_cat(",\"position_ms\":%lu,\"at_ms\":%ld", id3->elapsed,
                 now_ms());
        json_playing(id3);
    }
    json_cat(",\"queue\":{\"position\":%d,\"length\":%d,\"href\":\""
             API_BASE "/queue\"}", index, amount);
    json_cat(",\"shuffle\":%s,\"repeat\":\"%s\"",
             global_settings.playlist_shuffle ? "true" : "false",
             (unsigned)global_settings.repeat_mode < ARRAYLEN(repeats)
             ? repeats[global_settings.repeat_mode] : "off");
    station = stations_playing();
    if(station >= 0) {
        char name[64];
        int freq = stations_freq(station);

        stations_name(station, name, sizeof(name));
        json_cat(",\"station\":{\"id\":\"%d\",\"type\":\"station\","
                 "\"href\":\"" API_BASE "/stations/%d\"", freq, freq);
        json_key_str("name", name);
        json_cat("}");
    }
    json_cat(",\"volume\":{\"db\":%d,\"min_db\":%d,\"max_db\":%d,"
             "\"step_db\":%d}", global_status.volume / scale,
             sound_min(SOUND_VOLUME) / scale, volume_ceiling() / scale,
             MAX(sound_steps(SOUND_VOLUME) / scale, 1));
    json_cat("}");
}

/* Changing it */

static void play_or_resume(void)
{
    if(audio_status() & AUDIO_STATUS_PLAY)
        audio_resume();
    else if(playlist_amount() > 0)
        playlist_start(playlist_get_current()->index, 0, 0);
}

static void seek_to(unsigned long ms)
{
    audio_pre_ff_rewind();
    audio_ff_rewind(ms);
}

static bool is_number(const char *v)
{
    return v && ((*v >= '0' && *v <= '9') || (*v == '-' && v[1] >= '0'
                                              && v[1] <= '9'));
}

/* The queue's track at place `pos`, counted from where it starts, played
 * from its start: skipped to when playing, as iAP skips, else started */
static bool jump_to(long pos)
{
    struct playlist_info *pl = playlist_get_current();
    int amount = playlist_amount(), now = pl->index - pl->first_index;

    if(pos < 0 || pos >= amount)
        return false;
    if(now < 0)
        now += amount;
    if(!(audio_status() & AUDIO_STATUS_PLAY)) {
        playlist_start((pl->first_index + pos) % amount, 0, 0);
    } else if(pos == now) {
        seek_to(0);
    } else {
        audio_skip(pos - now);
    }
    return true;
}

/* PATCH /player: the fields given, each checked before any is applied */
static void patch_player(struct http_conn *c, const char *body)
{
    const char *state = json_value(body, "state");
    const char *jump = json_value(body, "queue_position");
    const char *pos = json_value(body, "position_ms");
    const char *vol = json_value(body, "volume_db");
    int status = audio_status();
    struct mp3entry *id3 = audio_current_track();

    const char *shuffle = json_value(body, "shuffle");
    const char *repeat = json_value(body, "repeat");
    int shuffle_to = -1, repeat_to = -1, job = 0;

    if(json_value(body, "speed")) {
        api_problem(c, 501, "bad-request", "Speed is not settable yet.");
        return;
    }
    if(shuffle)
        shuffle_to = !strncmp(shuffle, "true", 4) ? 1
                   : !strncmp(shuffle, "false", 5) ? 0 : -2;
    if(repeat)
        repeat_to = json_is(body, "repeat", "off") ? REPEAT_OFF
                  : json_is(body, "repeat", "all") ? REPEAT_ALL
                  : json_is(body, "repeat", "one") ? REPEAT_ONE
                  : json_is(body, "repeat", "ab") ? REPEAT_AB : -2;
    if((state && !json_is(body, "state", "playing")
        && !json_is(body, "state", "paused")
        && !json_is(body, "state", "stopped"))
       || (pos && !is_number(pos)) || (vol && !is_number(vol))
       || shuffle_to == -2 || repeat_to == -2 || (jump && !is_number(jump))
       || (!state && !pos && !vol && !shuffle && !repeat && !jump)) {
        api_problem(c, 400, "bad-request", "Give state, position_ms, "
                    "volume_db, shuffle, repeat or queue_position.");
        return;
    }
    if(jump && (strtol(jump, NULL, 10) < 0
                 || strtol(jump, NULL, 10) >= playlist_amount())) {
        api_problem(c, 409, "conflict", "The queue has no such place.");
        return;
    }
    if(shuffle || repeat) {
        job = api_player_modes(shuffle_to, repeat_to);
        if(!job) {
            api_problem(c, 503, "busy", "Another change is still being made.");
            return;
        }
    }
    if(jump)
        jump_to(strtol(jump, NULL, 10));

    if(json_is(body, "state", "playing"))
        play_or_resume();
    else if(json_is(body, "state", "paused")
            && (status & AUDIO_STATUS_PLAY))
        audio_pause();
    else if(json_is(body, "state", "stopped"))
        audio_stop();
    if(pos && (audio_status() & AUDIO_STATUS_PLAY) && id3)
        seek_to(MIN((unsigned long)MAX(strtol(pos, NULL, 10), 0),
                    id3->length));
    if(vol) {
        int v = strtol(vol, NULL, 10) * volume_scale();

        global_status.volume = MIN(MAX(v, sound_min(SOUND_VOLUME)),
                                   volume_ceiling());
        setvol();
    }
    if(job)
        api_accepted(c, job);
    else
        http_reply(c, 204, NULL, NO_STORE, NULL, 0);
}

static void next_or_previous(struct http_conn *c, bool next)
{
    struct mp3entry *id3 = audio_current_track();

    if(audio_status() & AUDIO_STATUS_PLAY) {
        if(next)
            audio_next();
        /* As the player's own button: a few seconds in, it restarts */
        else if(id3 && id3->elapsed >= DEFAULT_SKIP_THRESH)
            seek_to(0);
        else
            audio_prev();
    }
    http_reply(c, 204, NULL, NO_STORE, NULL, 0);
}

/* The event stream */

/* What the stream watches: a change in any of it is an event */
struct player_sig {
    int status;
    unsigned int track;
    int index, amount, shuffle, repeat, volume;
    unsigned long elapsed;
    long at;
};

static struct player_sig last_sig;
static bool last_sent;
static long next_ping;

static unsigned int hash_str(unsigned int h, const char *s)
{
    while(s && *s)
        h = h * 31 + (unsigned char)*s++;
    return h;
}

static void player_sig(struct player_sig *s)
{
    struct mp3entry *id3 = audio_current_track();
    struct playlist_info *pl = playlist_get_current();

    memset(s, 0, sizeof(*s));
    s->status = audio_status();
    if((s->status & AUDIO_STATUS_PLAY) && id3) {
        s->track = hash_str(hash_str(0, id3->path), id3->title);
        s->elapsed = id3->elapsed;
    }
    s->index = pl->index;
    s->amount = playlist_amount();
    s->shuffle = global_settings.playlist_shuffle;
    s->repeat = global_settings.repeat_mode;
    s->volume = global_status.volume;
    s->at = current_tick;
}

/* A seek shows as the position moving other than with the clock */
static bool player_changed(const struct player_sig *a,
                           const struct player_sig *b)
{
    long moved = (long)(b->elapsed - a->elapsed);

    if(a->status != b->status || a->track != b->track
       || a->index != b->index || a->amount != b->amount
       || a->shuffle != b->shuffle || a->repeat != b->repeat
       || a->volume != b->volume)
        return true;
    if(b->status & AUDIO_STATUS_PAUSE)
        return labs(moved) > PAUSED_JUMP_MS;
    if(b->status & AUDIO_STATUS_PLAY)
        return labs(moved - (b->at - a->at) * (1000 / HZ)) > SEEK_JUMP_MS;
    return false;
}

void api_player_resend(void)
{
    last_sent = false;
}

void api_player_tick(void)
{
    struct player_sig sig;
    bool changed;

    if(http_stream_count() == 0) {
        last_sent = false;
        return;
    }
    player_sig(&sig);
    changed = !last_sent || player_changed(&last_sig, &sig);
    last_sig = sig;
    if(changed) {
        json_begin(api_json, API_JSON_MAX);
        json_cat("event: player\ndata: ");
        json_player();
        json_cat("\n\n");
        http_stream_send(api_json, json_length());
        last_sent = true;
        next_ping = current_tick + PING_INTERVAL;
    } else if(TIME_AFTER(current_tick, next_ping)) {
        http_stream_send(": ping\n\n", 8);
        next_ping = current_tick + PING_INTERVAL;
    }
}

/* The routes */

bool api_player(struct http_conn *c, const struct http_req *r,
                const struct api_path *p)
{
    if(p->n == 1 && strcmp(p->seg[0], "events") == 0) {
        if(api_method(c, r, HTTP_GET) && http_reply_stream(c))
            api_player_resend();
        return true;
    }
    if(strcmp(p->seg[0], "player") != 0)
        return false;
    if(p->n == 1) {
        if(r->method == HTTP_PATCH) {
            patch_player(c, r->body);
        } else if(api_method(c, r, HTTP_GET)) {
            json_begin(api_json, API_JSON_MAX);
            json_player();
            api_reply(c, 200);
        }
    } else if(p->n == 2 && (strcmp(p->seg[1], "next") == 0
                            || strcmp(p->seg[1], "previous") == 0)) {
        if(api_method(c, r, HTTP_POST))
            next_or_previous(c, p->seg[1][0] == 'n');
    } else if(p->n == 2 && strcmp(p->seg[1], "art") == 0) {
        struct mp3entry *id3 = audio_current_track();
        unsigned int key = (audio_status() & AUDIO_STATUS_PLAY) && id3
                           ? art_cache_track_key(id3->path) : 0;
        char path[48];

        if(!api_method(c, r, HTTP_GET))
            return true;
        if(!key) {
            api_problem(c, 404, "not-found", "Nothing is playing.");
            return true;
        }
        snprintf(path, sizeof(path), "/art/%08x%s%s", key,
                 r->query[0] ? "?" : "", r->query);
        api_redirect(c, path);
    } else {
        return false;
    }
    return true;
}
