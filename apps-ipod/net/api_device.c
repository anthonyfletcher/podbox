/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player itself: /settings, /sound, /device, /tasks and /games.
 *
 * Settings are read straight from the settings table; a change is checked
 * here and made on the UI thread (web_ui.c), as the menu makes it, then
 * saved. Disk Mode is answered first and switched a moment later, so the
 * page has its answer before the link goes; ejecting the disk brings the
 * network back. The screen is the framebuffer as it stands, as a BMP, and
 * a press from the page wakes it as a remote's does.
 *
 * Parts: settings; sound; the device; the screen; buttons; tasks; games;
 * the routes.
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include "string-extra.h"
#include "strcasecmp.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "lcd.h"
#include "button.h"
#include "backlight.h"
#include "powermgmt.h"
#include "power.h"
#include "mv.h"
#include "usb.h"
#include "version.h"
#include "rbpaths.h"
#include "lang.h"
#include "settings.h"
#include "settings/settings_list.h"
#include "settings/settings_tags.h"
#include "system/debug_log.h"
#include "screens/settings/settings_help.h"
#include "system/bg_task.h"
#include "system/library_files.h"
#include "files/file_index.h"
#include "metadata/art_cache.h"
#include "screens/covers/album_covers.h"
#include "input/pad.h"
#ifdef HAVE_ARCADE
#include "games/arcade/arcade.h"
#include "games/arcade/shell_score.h"
#endif
#include "net/json.h"
#include "net/web.h"
#include "net/web_ui.h"
#include "net/api.h"

#define VALUE_MAX               256
#define HELP_MAX                1024
#define LIMIT_MAX               500
#define DISK_SWITCH_DELAY       (HZ * 3 / 10)
#define BMP_HEADER_LEN          66

static char value[VALUE_MAX];
static char help[HELP_MAX];

/* Settings */

static const char *setting_kind(const struct settings_list *s)
{
    uint32_t f = s->flags;

    if((f & F_BOOL_SETTING) == F_BOOL_SETTING)
        return "bool";
    if(f & F_RGB)
        return "colour";
    if(f & F_CHOICE_SETTING)
        return "choice";
    if(f & F_TABLE_SETTING)
        return "table";
    if(f & F_INT_SETTING || (f & F_T_SOUND))
        return "int";
    if(f & F_FILENAME || (f & F_T_MASK) == F_T_CHARPTR
       || (f & F_T_MASK) == F_T_UCHARPTR)
        return "text";
    return "custom";
}

/* A setting the API shows: one with a name to set it by */
static bool setting_shown(const struct settings_list *s)
{
    return s->cfg_name && s->cfg_name[0] && !(s->flags & F_DEPRECATED);
}

static void json_setting(const struct settings_list *s, bool full)
{
    const char *vals = setting_get_cfgvals(s);
    uint16_t tags = settings_tags_get(s);

    cfg_to_string(s, value, sizeof(value));
    json_cat("{\"id\":");
    json_str(s->cfg_name);
    json_cat(",\"type\":\"setting\",\"href\":\"" API_BASE "/settings/");
    {
        char href[96];

        api_url_encode(s->cfg_name, href, sizeof(href));
        json_cat("%s\"", href);
    }
    if(s->lang_id >= 0)
        json_key_str("name", str(s->lang_id));
    json_cat(",\"kind\":\"%s\"", setting_kind(s));
    json_key_str("value", value);
    if(vals) {
        json_cat(",\"choices\":[");
        for(const char *v = vals; *v; ) {
            const char *comma = strchr(v, ',');
            int n = comma ? comma - v : (int)strlen(v);

            json_cat(v == vals ? "\"%.*s\"" : ",\"%.*s\"", n, v);
            v += n + (comma ? 1 : 0);
        }
        json_cat("]");
    } else if(s->flags & F_INT_SETTING) {
        json_cat(",\"min\":%d,\"max\":%d,\"step\":%d",
                 MIN(s->int_setting->min, s->int_setting->max),
                 MAX(s->int_setting->min, s->int_setting->max),
                 s->int_setting->step);
    }
    json_cat(",\"advanced\":%s,\"topics\":[",
             tags & TAG_ADVANCED ? "true" : "false");
    for(int bit = 1, n = 0; bit < 16; bit++) {
        const char *topic = settings_tag_name(1 << bit);

        if(topic && (tags & (1 << bit)))
            json_cat(n++ ? ",\"%s\"" : "\"%s\"", topic);
    }
    json_cat("]");
    if(full && settings_help_lookup(s->cfg_name, help, sizeof(help)))
        json_key_str("help", help);
    json_cat("}");
}

struct settings_state {
    int at, left, sent, total, offset, limit;
    uint16_t topic;             /* only settings with it; 0 for all */
    bool started;
};

static bool setting_listed(const struct settings_list *s, uint16_t topic)
{
    return setting_shown(s) && (!topic || (settings_tags_get(s) & topic));
}

static int settings_piece(char *buf, int max, void *state)
{
    struct settings_state *s = state;
    const struct settings_list *list;
    int count;

    json_begin(buf, max);
    if(s->left < 0)
        return 0;
    list = get_settings_list(&count);
    if(!s->started) {
        json_cat("{\"total\":%d,\"offset\":%d,\"limit\":%d,\"items\":[",
                 s->total, s->offset, s->limit);
        s->started = true;
    }
    for(; s->left > 0 && s->at < count; s->at++) {
        int mark = json_mark();

        if(!setting_listed(&list[s->at], s->topic))
            continue;
        json_cat(s->sent ? "," : "");
        json_setting(&list[s->at], false);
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

static void reply_settings(struct http_conn *c, const struct http_req *r,
                           uint16_t topic)
{
    struct settings_state s;
    const struct settings_list *list;
    char t[20];
    int count, n = 0;

    memset(&s, 0, sizeof(s));
    s.topic = topic;
    if(!topic && api_query_str(r->query, "topic", t, sizeof(t))) {
        for(int bit = 1; bit < 16; bit++) {
            const char *name = settings_tag_name(1 << bit);

            if(name && strcasecmp(name, t) == 0)
                s.topic = 1 << bit;
        }
        if(!s.topic) {
            api_problem(c, 400, "bad-request", "No such topic.");
            return;
        }
    }
    list = get_settings_list(&count);
    s.offset = MAX(api_query_num(r->query, "offset", 0), 0);
    s.limit = MIN(MAX(api_query_num(r->query, "limit", 100), 1), LIMIT_MAX);
    s.at = count;
    for(int i = 0; i < count; i++) {
        if(!setting_listed(&list[i], s.topic))
            continue;
        if(n++ == s.offset)
            s.at = i;
    }
    s.total = n;
    s.left = MIN(s.limit, MAX(n - s.offset, 0));
    http_reply_gen(c, 200, "application/json", NO_STORE, settings_piece, &s,
                   sizeof(s));
}

/* PATCH /settings/{id}: {"value": ...}, as the .cfg would hold it */
static void patch_setting(struct http_conn *c, const struct http_req *r,
                          const struct settings_list *s)
{
    const char *v = json_value(r->body, "value");
    int n = 0, check;

    if(!v) {
        api_problem(c, 400, "bad-request", "Give the new \"value\".");
        return;
    }
    if(*v == '"') {
        for(v++; *v && *v != '"' && n < VALUE_MAX - 1; v++)
            value[n++] = *v;
    } else {
        for(; *v && *v != ',' && *v != '}' && *v != ' ' && n < VALUE_MAX - 1;
            v++)
            value[n++] = *v;
    }
    value[n] = '\0';
    if(setting_get_cfgvals(s) && !cfg_string_to_int(s, &check, value)) {
        api_problem(c, 400, "bad-request", "That is not one of its choices.");
        return;
    }
    if(!web_ui_post(WEB_UI_SETTING, s->cfg_name, value)) {
        api_problem(c, 503, "busy", "Another change is still being made.");
        return;
    }
    http_reply(c, 202, NULL, NO_STORE, NULL, 0);
}

static void settings_route(struct http_conn *c, const struct http_req *r,
                           const struct api_path *p)
{
    const struct settings_list *s;
    char name[64];

    if(p->n == 1) {
        if(api_method(c, r, HTTP_GET))
            reply_settings(c, r, 0);
        return;
    }
    if(p->n > 2 || !api_url_decode(p->seg[1], name, sizeof(name))
       || !(s = find_setting_by_cfgname(name)) || !setting_shown(s)) {
        api_problem(c, 404, "not-found", "No such setting.");
    } else if(r->method == HTTP_PATCH) {
        patch_setting(c, r, s);
    } else if(api_method(c, r, HTTP_GET)) {
        json_begin(api_json, API_JSON_MAX);
        json_setting(s, true);
        api_reply(c, 200);
    }
}

/* Sound */

/* The .cfg files in `dir`, named without the extension */
static void reply_cfg_files(struct http_conn *c, const char *dir,
                            const char *type, const char *current)
{
    struct dirent *e;
    DIR *d = opendir(dir);
    int n = 0;

    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"items\":[");
    while(d && (e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        int mark = json_mark();

        if(!dot || strcasecmp(dot, ".cfg") || e->d_name[0] == '.')
            continue;
        json_cat("%s{\"type\":\"%s\",\"name\":", n ? "," : "", type);
        strlcpy(value, e->d_name, MIN((int)sizeof(value),
                                      (int)(dot - e->d_name) + 1));
        json_str(value);
        if(current && strcmp(value, current) == 0)
            json_cat(",\"current\":true");
        json_cat("}");
        if(json_full()) {
            json_rewind(mark);
            break;
        }
        n++;
    }
    if(d)
        closedir(d);
    json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}", n, n);
    api_reply(c, 200);
}

/* PUT /sound/eq {"preset"} or /sound/profile {"name"}: on the UI thread */
static void put_named(struct http_conn *c, const struct http_req *r,
                      const char *key, enum web_ui_call call)
{
    const char *v = json_value(r->body, key);
    int n = 0;

    if(!v || *v != '"') {
        api_problem(c, 400, "bad-request", "Name it.");
        return;
    }
    for(v++; *v && *v != '"' && n < VALUE_MAX - 1; v++)
        value[n++] = *v;
    value[n] = '\0';
    if(!value[0] || strchr(value, '/') || strstr(value, "..")) {
        api_problem(c, 400, "bad-request", "That is not a name.");
        return;
    }
    if(!web_ui_post(call, value, NULL))
        api_problem(c, 503, "busy", "Another change is still being made.");
    else
        http_reply(c, 202, NULL, NO_STORE, NULL, 0);
}

static void sound_route(struct http_conn *c, const struct http_req *r,
                        const struct api_path *p)
{
    const char *what = p->n == 2 ? p->seg[1] : "";

    if(p->n == 1) {
        if(api_method(c, r, HTTP_GET))
            reply_settings(c, r, TAG_SOUND);
    } else if(strcmp(what, "eq-presets") == 0) {
        if(api_method(c, r, HTTP_GET))
            reply_cfg_files(c, EQS_DIR, "eq_preset", NULL);
    } else if(strcmp(what, "headphones") == 0) {
        if(api_method(c, r, HTTP_GET))
            reply_cfg_files(c, EQS_DIR "/headphones", "headphone",
                            (const char *)global_settings.eq_correction);
    } else if(strcmp(what, "profiles") == 0) {
        if(api_method(c, r, HTTP_GET))
            reply_cfg_files(c, ROCKBOX_DIR "/sound", "sound_profile",
                            global_settings.sound_profile);
    } else if(strcmp(what, "eq") == 0) {
        if(api_method(c, r, HTTP_PUT))
            put_named(c, r, "preset", WEB_UI_EQ_PRESET);
    } else if(strcmp(what, "profile") == 0) {
        if(api_method(c, r, HTTP_PUT))
            put_named(c, r, "name", WEB_UI_SOUND_PROFILE);
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

/* The device */

/* When Disk Mode is to begin, 0 for not asked */
static long disk_at;
static const char mode_event[] = "event: mode\ndata: {\"mode\":\"disk\"}\n\n";

void api_device_tick(void)
{
    if(disk_at && TIME_AFTER(current_tick, disk_at)) {
        disk_at = 0;
        usb_network_switch(false);
    }
}

static void reply_device(struct http_conn *c)
{
    sector_t size = 0, avail = 0;

    volume_size(IF_MV(0,) &size, &avail);
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"type\":\"device\",\"href\":\"" API_BASE "/device\"");
    json_key_str("model", MODEL_NAME);
    json_key_str("firmware", rbversion);
    json_cat(",\"battery\":{\"level\":%d,\"charging\":%s,\"minutes\":%d,"
             "\"voltage_mv\":%d}", battery_level(),
             charging_state() ? "true" : "false", battery_time(),
             battery_voltage());
    json_cat(",\"disk\":{\"size_kib\":%lu,\"free_kib\":%lu}",
             (unsigned long)size, (unsigned long)avail);
    json_cat(",\"uptime_ms\":%ld,\"mode\":\"network\"",
             current_tick * (1000 / HZ));
    json_cat(",\"screen\":{\"width\":%d,\"height\":%d,\"backlight\":%s,"
             "\"href\":\"" API_BASE "/device/screen\"}}", LCD_WIDTH, LCD_HEIGHT,
             is_backlight_on(false) ? "true" : "false");
    api_reply(c, 200);
}

/* The screen */

static void put32le(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}

static int screen_piece(char *buf, int max, void *state)
{
    int *row = state;
    int row_bytes = LCD_WIDTH * 2, n = 0;

    if(*row >= LCD_HEIGHT)
        return 0;
    if(*row < 0) {
        uint32_t pixels = (uint32_t)row_bytes * LCD_HEIGHT;
        uint8_t *h = (uint8_t *)buf;

        memset(h, 0, BMP_HEADER_LEN);
        h[0] = 'B';
        h[1] = 'M';
        put32le(h + 2, BMP_HEADER_LEN + pixels);
        put32le(h + 10, BMP_HEADER_LEN);
        put32le(h + 14, 40);
        put32le(h + 18, LCD_WIDTH);
        put32le(h + 22, (uint32_t)-LCD_HEIGHT);
        h[26] = 1;
        h[28] = 16;
        put32le(h + 30, 3);         /* BI_BITFIELDS */
        put32le(h + 34, pixels);
        put32le(h + 54, 0xf800);
        put32le(h + 58, 0x07e0);
        put32le(h + 62, 0x001f);
        n = BMP_HEADER_LEN;
        *row = 0;
    }
    while(*row < LCD_HEIGHT && n + row_bytes <= max) {
        memcpy(buf + n, FBADDR(0, *row), row_bytes);
        n += row_bytes;
        (*row)++;
    }
    return n;
}

/* Buttons */

static long button_code(const char *name)
{
    static const struct { const char *name; long code; } buttons[] = {
#ifdef BUTTON_MENU
        { "menu", BUTTON_MENU },
#endif
#ifdef BUTTON_PLAY
        { "play", BUTTON_PLAY },
#endif
#ifdef BUTTON_SELECT
        { "select", BUTTON_SELECT },
#endif
#ifdef BUTTON_LEFT
        { "previous", BUTTON_LEFT },
#endif
#ifdef BUTTON_RIGHT
        { "next", BUTTON_RIGHT },
#endif
#ifdef BUTTON_SCROLL_FWD
        { "scroll_forward", BUTTON_SCROLL_FWD },
        { "scroll_back", BUTTON_SCROLL_BACK },
#endif
    };

    for(unsigned i = 0; i < ARRAYLEN(buttons); i++)
        if(json_is(name, "button", buttons[i].name))
            return buttons[i].code;
    return 0;
}

/* A press: down, held as repeats for hold_ms, then up. As a remote's: it
 * wakes the screen and acts too, since whoever sends it cannot see a dark
 * screen to wake first. */
static void post_button(struct http_conn *c, const struct http_req *r)
{
    long code = button_code(r->body);
    const char *hold = json_value(r->body, "hold_ms");
    int repeats = hold ? MIN(atoi(hold) / 100, 30) : 0;

    if(!code) {
        api_problem(c, 400, "bad-request", "No such button here.");
        return;
    }
    backlight_on();
    reset_poweroff_timer();
    button_queue_post(code, 0);
    for(int i = 0; i < repeats; i++)
        button_queue_post(code | BUTTON_REPEAT, 0);
    button_queue_post(code | BUTTON_REL, 0);
    http_reply(c, 204, NULL, NO_STORE, NULL, 0);
}

/* Tasks */

static const struct { const char *id; struct bg_task *task; } tasks[] = {
    { "database", &tagcache_task },
    { "art", &art_cache_task },
    { "covers", &album_covers_task },
    { "files", &file_index_task },
};

static void tasks_route(struct http_conn *c, const struct http_req *r,
                        const struct api_path *p)
{
    unsigned i;

    if(p->n == 1) {
        if(!api_method(c, r, HTTP_GET))
            return;
        json_begin(api_json, API_JSON_MAX);
        json_cat("{\"items\":[");
        for(i = 0; i < ARRAYLEN(tasks); i++)
            json_cat("%s{\"id\":\"%s\",\"type\":\"task\",\"href\":\""
                     API_BASE "/tasks/%s\",\"state\":\"%s\"}", i ? "," : "",
                     tasks[i].id, tasks[i].id, bg_task_state(tasks[i].task));
        json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}",
                 (int)ARRAYLEN(tasks), (int)ARRAYLEN(tasks));
        api_reply(c, 200);
        return;
    }
    for(i = 0; i < ARRAYLEN(tasks); i++)
        if(strcmp(p->seg[1], tasks[i].id) == 0)
            break;
    if(i == ARRAYLEN(tasks) || p->n > 3
       || (p->n == 3 && strcmp(p->seg[2], "runs") != 0)) {
        api_problem(c, 404, "not-found", "No such task.");
    } else if(p->n == 3) {
        if(!api_method(c, r, HTTP_POST))
            return;
        if(json_value(r->body, "rebuild")
           && strncmp(json_value(r->body, "rebuild"), "true", 4) == 0)
            bg_task_rebuild(tasks[i].task);
        else
            bg_task_update(tasks[i].task);
        http_reply(c, 202, NULL, NO_STORE, NULL, 0);
    } else if(api_method(c, r, HTTP_GET)) {
        json_begin(api_json, API_JSON_MAX);
        json_cat("{\"id\":\"%s\",\"type\":\"task\",\"href\":\"" API_BASE
                 "/tasks/%s\",\"state\":\"%s\",\"runs_href\":\"" API_BASE
                 "/tasks/%s/runs\"}", tasks[i].id, tasks[i].id,
                 bg_task_state(tasks[i].task), tasks[i].id);
        api_reply(c, 200);
    }
}

/* Games */

#ifdef HAVE_ARCADE
static void games_route(struct http_conn *c, const struct http_req *r,
                        const struct api_path *p)
{
    static struct arcade_scores scores;
    static char file[MAX_PATH];
    struct dirent *e;
    DIR *d;
    int n = 0;

    if(!api_method(c, r, HTTP_GET))
        return;
    if(p->n > 1) {
        api_problem(c, 404, "not-found", "Games are listed at /games.");
        return;
    }
    d = opendir(SCORES_DIR);
    json_begin(api_json, API_JSON_MAX);
    json_cat("{\"items\":[");
    while(d && (e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        int mark = json_mark();

        if(!dot || strcasecmp(dot, ".sco"))
            continue;
        snprintf(file, sizeof(file), SCORES_DIR "/%s", e->d_name);
        if(!shell_scores_read(file, &scores))
            continue;
        json_cat("%s{\"type\":\"game\"", n ? "," : "");
        json_key_str("name", scores.cart);
        json_cat(",\"plays\":%lu,\"played_s\":%lu,\"boards\":%d,"
                 "\"achievements\":%d}", (unsigned long)scores.plays,
                 (unsigned long)scores.seconds, scores.count, scores.nach);
        if(json_full()) {
            json_rewind(mark);
            break;
        }
        n++;
    }
    if(d)
        closedir(d);
    json_cat("],\"total\":%d,\"offset\":0,\"limit\":%d}", n, n);
    api_reply(c, 200);
}
#endif

/* The routes */

static void device_route(struct http_conn *c, const struct http_req *r,
                         const struct api_path *p)
{
    const char *what = p->n >= 2 ? p->seg[1] : "";
    int screen_row = -1;

    if(p->n == 1) {
        if(api_method(c, r, HTTP_GET))
            reply_device(c);
    } else if(strcmp(what, "mode") == 0 && p->n == 2) {
        if(!api_method(c, r, HTTP_PUT))
            return;
        if(!json_is(r->body, "mode", "disk")) {
            api_problem(c, 400, "bad-request",
                        "Only {\"mode\":\"disk\"}: eject the disk on the "
                        "computer to come back.");
            return;
        }
        http_stream_send(mode_event, sizeof(mode_event) - 1);
        disk_at = current_tick + DISK_SWITCH_DELAY;
        http_reply(c, 202, NULL, NO_STORE, NULL, 0);
    } else if(strcmp(what, "power") == 0 && p->n == 2) {
        if(!api_method(c, r, HTTP_POST))
            return;
        if(!json_is(r->body, "action", "off")
           && !json_is(r->body, "action", "reboot"))
            api_problem(c, 400, "bad-request",
                        "Give \"action\": \"off\" or \"reboot\".");
        else if(!web_ui_post(json_is(r->body, "action", "off")
                             ? WEB_UI_POWER_OFF : WEB_UI_REBOOT, NULL, NULL))
            api_problem(c, 503, "busy", "Another change is being made.");
        else
            http_reply(c, 202, NULL, NO_STORE, NULL, 0);
    } else if(strcmp(what, "screen") == 0 && p->n == 2) {
        if(api_method(c, r, HTTP_GET))
            http_reply_gen(c, 200, "image/bmp", NO_STORE, screen_piece,
                           &screen_row, sizeof(screen_row));
    } else if(strcmp(what, "backlight") == 0 && p->n == 2) {
        const char *on = json_value(r->body, "on");

        if(!api_method(c, r, HTTP_PUT))
            return;
        if(!on || (strncmp(on, "true", 4) && strncmp(on, "false", 5))) {
            api_problem(c, 400, "bad-request", "Give \"on\": true or false.");
            return;
        }
        if(on[0] == 't') {
            backlight_on();
            reset_poweroff_timer();
        } else {
            backlight_off();
        }
        http_reply(c, 204, NULL, NO_STORE, NULL, 0);
    } else if(strcmp(what, "buttons") == 0 && p->n == 2) {
        if(api_method(c, r, HTTP_POST))
            post_button(c, r);
    } else if(strcmp(what, "logs") == 0) {
        static char rest[MAX_PATH];

        /* The logs folder, through /files, with the lines held in memory
         * written out first */
        debug_log_flush();
        snprintf(rest, sizeof(rest), LIB_LOGS_DIR "%s%s", p->n == 3 ? "/" : "",
                 p->n == 3 ? p->seg[2] : "");
        if(p->n > 3)
            api_problem(c, 404, "not-found", "No such resource.");
        else if(api_method(c, r, HTTP_GET))
            api_files(c, r, rest);
    } else {
        api_problem(c, 404, "not-found", "No such resource.");
    }
}

bool api_device(struct http_conn *c, const struct http_req *r,
                const struct api_path *p)
{
    const char *what = p->seg[0];

    if(strcmp(what, "settings") == 0)
        settings_route(c, r, p);
    else if(strcmp(what, "sound") == 0)
        sound_route(c, r, p);
    else if(strcmp(what, "device") == 0)
        device_route(c, r, p);
    else if(strcmp(what, "tasks") == 0)
        tasks_route(c, r, p);
#ifdef HAVE_ARCADE
    else if(strcmp(what, "games") == 0)
        games_route(c, r, p);
#endif
    else
        return false;
    return true;
}
