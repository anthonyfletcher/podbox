/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * See debug_log.h. A file is opened per write rather than held open: the
 * writers run on background threads across USB connects and unmounts, and a
 * handle kept open over one of those stops the disk being released.
 *
 * Parts: the table of logs and their own header lines; the file (rotation,
 * the common header); the held lines and their flush; the switches; the
 * count towards switching off.
 ****************************************************************************/
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "config.h"
#include "system/library_files.h"
#include "system.h"
#include "file.h"
#include "kernel.h"
#include "rbpaths.h"
#include "timefuncs.h"
#include "version.h"
#include "powermgmt.h"
#include "power.h"
#include "ata_idle_notify.h"
#include "dircache.h"
#include "settings/settings.h"
#include "lang.h"
#include "widgets/splash.h"
#include "system/appevents.h"
#include "database/tagcache.h"
#include "system/usb_log_file.h"
#include "system/battery_log.h"
#include "system/hash.h"
#include "fat_report.h"
#include "debug_log.h"

/* ---- the table ---------------------------------------------------------- */

static void tagcache_state(int fd, const char *m)
{
    const struct tagcache_stat *st = tagcache_get_stat();

    fdprintf(fd, "%s %d entries, %s, ramcache %s (%dKB), dircache %s\n", m,
             st->total_entries, st->ready ? "ready" : "not ready",
             st->ramcache ? "loaded" : "not loaded", st->ramcache_used / 1024,
             !global_settings.dircache ? "off"
             : dircache_is_ready() ? "built" : "not built");
    fdprintf(fd, "%s scan at startup %d, after USB %d, audiobooks apart %d, "
             "layout %d%s\n", m, (int)global_settings.tagcache_scan_on_startup,
             (int)global_settings.tagcache_scan_on_eject,
             (int)global_settings.segregate_audiobooks, LIBRARY_FORMAT,
             library_files_need_upgrade() ? ", format.dat older" : "");
    fdprintf(fd, "%s scan paths %s\n", m, global_settings.tagcache_scan_paths);
}

static void art_state(int fd, const char *m)
{
    fdprintf(fd, "%s album art %d, artist art %d, book art %d, author art %d, "
             "fast build %d, album source %d, car artwork %d\n", m,
             (int)global_settings.db_albumart,
             (int)global_settings.db_artistart,
             (int)global_settings.db_bookart,
             (int)global_settings.db_authorart,
             (int)global_settings.art_cache_fast_build,
             global_settings.art_cache_album_source,
             global_settings.car_artwork);
}

#if defined(HAVE_MIKEY_REMOTE) && !defined(SIMULATOR)
static void mikey_state(int fd, const char *m)
{
    fdprintf(fd, "%s count centre clicks %d\n", m,
             (int)global_settings.remote_track_skip);
}
#endif

/* The upstream metadata parser's switch, from the debug menu; not saved */
extern bool write_metadata_log;

/* Held lines: enough for some fifty, so a scan reaches the disk every fifty
 * files rather than every one. A hang loses what is held. */
#define HELD_SIZE 4096

static char tagcache_held[HELD_SIZE];
static char art_held[HELD_SIZE];
static char playback_held[HELD_SIZE];
static char tasks_held[HELD_SIZE];
#ifdef USB_ENABLE_NCM
static char network_held[HELD_SIZE];
#endif

static const struct debug_log_info {
    const char *path;
    const char *name;
    const char *mark;           /* starts every header line */
    bool *setting;              /* NULL: written only while a screen is open */
    void (*state)(int fd, const char *mark);   /* the log's own header */
    void (*switched)(bool on);  /* the owner's, after the module's part */
    char *held;                 /* NULL: written through */
} log_info[DEBUG_LOG_COUNT] = {
    [DEBUG_LOG_TAGCACHE] = { LIB_TAGCACHE_LOG, "tagcache", "==",
                             &global_settings.debug_log_tagcache,
                             tagcache_state, NULL, tagcache_held },
    [DEBUG_LOG_ARTCACHE] = { LIB_ART_LOG, "art cache", "==",
                             &global_settings.debug_log_artcache,
                             art_state, NULL, art_held },
#ifdef HAVE_USBSTACK
    [DEBUG_LOG_USB]      = { LIB_USB_LOG, "USB", "==",
                             &global_settings.debug_log_usb,
                             usb_log_file_state, usb_log_file_enable, NULL },
#endif
    [DEBUG_LOG_BATTERY]  = { LIB_BATTERY_LOG, "battery", "#",
                             &global_settings.debug_log_battery,
                             battery_log_state, battery_log_enable, NULL },
    [DEBUG_LOG_PLAYBACK] = { LIB_PLAYBACK_ERRORS_LOG, "playback errors", "==",
                             &global_settings.debug_log_playback,
                             NULL, NULL, playback_held },
#if defined(HAVE_MIKEY_REMOTE) && !defined(SIMULATOR)
    [DEBUG_LOG_MIKEY]    = { LIB_LOGS_DIR "/mikey.log", "Mikey remote", "==",
                             NULL, mikey_state, NULL, NULL },
#endif
    /* Written by the parser itself: the header is all that comes from here */
    [DEBUG_LOG_METADATA] = { LIB_METADATA_LOG, "metadata", "==",
                             &write_metadata_log, NULL, NULL, NULL },
    /* Written through: a theme change that runs out of memory can panic,
     * and the lines before it are the ones wanted */
    [DEBUG_LOG_SKIN]     = { LIB_SKIN_LOG, "theme", "==",
                             &global_settings.debug_log_skin,
                             NULL, NULL, NULL },
    [DEBUG_LOG_TASKS]    = { LIB_TASKS_LOG, "background tasks", "==",
                             &global_settings.debug_log_tasks,
                             NULL, NULL, tasks_held },
#ifdef HAVE_BLUETOOTH
    /* Written through, by bt_log(): the line before a hang is the one
     * wanted */
    [DEBUG_LOG_BLUETOOTH] = { LIB_LOGS_DIR "/bluetooth.log", "Bluetooth", "==",
                              &global_settings.debug_log_bluetooth,
                              NULL, NULL, NULL },
#endif
#if defined(HAVE_VIDEO_DECODER) || defined(HAVE_BCMFW_VIDEO)
    /* Written by the player as each video ends (video_log.c) */
    [DEBUG_LOG_VIDEO]    = { LIB_VIDEO_LOG, "video", "==",
                             &global_settings.debug_log_video,
                             NULL, NULL, NULL },
#endif
#ifdef USB_ENABLE_NCM
    [DEBUG_LOG_NETWORK]  = { LIB_NETWORK_LOG, "network", "==",
                             &global_settings.debug_log_network,
                             NULL, NULL, network_held },
#endif
};

/* The lines left out as repeats (repeat_check()) */
struct repeats {
    uint32_t last[3];           /* the last lines' texts, hashed, newest first */
    int period;                 /* lines left out repeat the last 1 or 2; 0 */
    unsigned long count;        /* left out since the last note */
    long since, tick;           /* the first and last of those */
};

static struct {
    struct mutex lock;
    size_t used;                /* of held */
    unsigned long lost;         /* held lines dropped */
    bool on;                    /* the setting, as last applied */
    struct repeats rep;
} logs[DEBUG_LOG_COUNT];

static bool ready;              /* debug_log_init() has run */
static struct mutex rotate_lock; /* rotate_path, rotate_to */

/* Minutes from switching on, by Switch Off After's index; 0 never */
static const unsigned short expiry_minutes[] = { 60, 6*60, 24*60, 7*24*60, 0 };

static int expiry_limit(void)
{
    unsigned i = global_settings.debug_log_expiry;

    return i < ARRAYLEN(expiry_minutes) ? expiry_minutes[i] : 0;
}

bool debug_log_any_on(void)
{
    for (int id = 0; id < DEBUG_LOG_COUNT; id++)
        if (debug_log_enabled(id))
            return true;
    return false;
}

int debug_log_minutes_left(void)
{
    int limit = expiry_limit();
    long now;

    if (!limit || !debug_log_any_on())
        return -1;
    now = mktime(get_time());
    /* A clock moved back, or reset to 2000, ends the logs rather than
     * keeping them on */
    if (now < global_status.debug_log_since)
        return 0;
    return MAX(limit - (now - global_status.debug_log_since) / 60, 0);
}

bool debug_log_enabled(enum debug_log_id id)
{
    return id < DEBUG_LOG_COUNT && log_info[id].setting
           && *log_info[id].setting;
}

/* ---- the file ----------------------------------------------------------- */

static void write_header(int fd, enum debug_log_id id, const char *what)
{
    const struct debug_log_info *li = &log_info[id];
    const char *m = li->mark;
    struct tm *tm = get_time();
    long up = current_tick / HZ;

    fdprintf(fd, "%s %s log %s: %s %s\n", m, li->name, what, MODEL_NAME,
             rbversion);
    /* A 6G whose clock reset reads 2000-01-01, which passes for a date */
    fdprintf(fd, "%s %04d-%02d-%02d %02d:%02d:%02d%s, tick %ld, up %ld:%02ld\n",
             m, tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour,
             tm->tm_min, tm->tm_sec,
             tm->tm_year + 1900 < 2020 ? " (clock not set)" : "",
             (long)current_tick, up / 3600, up / 60 % 60);
    if (debug_log_enabled(id))
    {
        int left = debug_log_minutes_left();

        if (left >= 0)
            fdprintf(fd, "%s switches itself off in %d:%02d\n", m,
                     left / 60, left % 60);
        else
            fdprintf(fd, "%s does not switch itself off\n", m);
    }
    fdprintf(fd, "%s battery %d%% %d mV, %s\n", m, battery_level(),
             battery_voltage(),
             charging_state() ? "charging"
             : charger_inserted() ? "on the charger" : "on battery");
    if (li->state)
        li->state(fd, m);
}

/* <name>.<n>.<ext> beside the file */
static void old_path(enum debug_log_id id, int n, char *buf, size_t size)
{
    const char *path = log_info[id].path;
    const char *dot = strrchr(path, '.');

    snprintf(buf, size, "%.*s.%d%s", (int)(dot - path), path, n, dot);
}

static void end_repeats(enum debug_log_id id, int fd);

static int open_locked(enum debug_log_id id)
{
    int fd = open(log_info[id].path, O_WRONLY | O_CREAT | O_APPEND, 0666);

    if (fd >= 0 && ffilesize(fd) >= DEBUG_LOG_CAP)
    {
        /* Static: the storage thread rotates too, from disk_idle_cb(), and
         * its stack has no room for two paths beside the rename */
        static char rotate_path[MAX_PATH], rotate_to[MAX_PATH];

        end_repeats(id, fd);
        close(fd);
        mutex_lock(&rotate_lock);
        old_path(id, DEBUG_LOG_KEEP, rotate_to, sizeof rotate_to);
        remove(rotate_to);
        for (int n = DEBUG_LOG_KEEP - 1; n > 0; n--)
        {
            old_path(id, n, rotate_path, sizeof rotate_path);
            rename(rotate_path, rotate_to);
            strcpy(rotate_to, rotate_path);
        }
        rename(log_info[id].path, rotate_to);
        mutex_unlock(&rotate_lock);
        fd = open(log_info[id].path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd >= 0)
            write_header(fd, id, "rotated");
    }
    return fd;
}

int debug_log_open(enum debug_log_id id)
{
    int fd;

    if (!ready || id >= DEBUG_LOG_COUNT || !log_info[id].path)
        return -1;
    mutex_lock(&logs[id].lock);
    fd = open_locked(id);
    if (fd < 0)
        mutex_unlock(&logs[id].lock);
    return fd;
}

void debug_log_close(enum debug_log_id id, int fd)
{
    close(fd);
    mutex_unlock(&logs[id].lock);
}

void debug_log_lost(enum debug_log_id id, int fd, unsigned long n,
                    const char *why)
{
    fdprintf(fd, "%s %lu lines lost%s%s\n", log_info[id].mark, n,
             why ? ": " : "", why ? why : "");
}

/* ---- the held lines ----------------------------------------------------- */

/* With the log's lock held. Lines stay held if the file will not open --
 * the disk is with a USB host -- until the next try. */
static void flush_into(enum debug_log_id id, int fd)
{
    if (logs[id].lost)
    {
        debug_log_lost(id, fd, logs[id].lost, "the buffer filled");
        logs[id].lost = 0;
    }
    if (logs[id].used)
    {
        write(fd, log_info[id].held, logs[id].used);
        logs[id].used = 0;
    }
}

static void flush_locked(enum debug_log_id id)
{
    int fd;

    if (!logs[id].used && !logs[id].lost)
        return;
    fd = open_locked(id);
    if (fd < 0)
        return;
    flush_into(id, fd);
    close(fd);
}

static void flush_all(void)
{
    for (int id = 0; id < DEBUG_LOG_COUNT; id++)
    {
        if (!log_info[id].held || !logs[id].used)
            continue;
        mutex_lock(&logs[id].lock);
        flush_locked(id);
        mutex_unlock(&logs[id].lock);
    }
}

/* DISK_EVENT_SPINUP is sent as the disk is about to sleep, despite its name,
 * and at shutdown and USB connect */
static void disk_idle_cb(unsigned short id, void *data)
{
    (void)id;
    (void)data;
    flush_all();
}

void debug_log_flush(void)
{
    if (ready)
        flush_all();
}

/* One line, stamped and ended, in `line`; its length, or -1 */
static int format_line(char *line, size_t size, const char *fmt, va_list ap)
{
    int len, n;

    /* Ticks since boot rather than the clock: what matters here is how long
     * something took and in what order, and every header gives the tick
     * against the clock. */
    len = snprintf(line, size, "[%8ld] ", (long)current_tick);
    n = vsnprintf(line + len, size - len, fmt, ap);
    if (n < 0)
        return -1;
    len += MIN(n, (int)(size - len - 1));
    line[len++] = '\n';
    return len;
}

static uint32_t text_hash(const char *s, size_t len)
{
    uint32_t h = fnv1a_bytes(s, len);

    return h ? h : 1;
}

/* A line, or a pair of lines, that keeps coming round -- a retry that never
 * succeeds -- is written once and its repeats counted, the count going in
 * when another line comes and every ten minutes while it goes on: a night of
 * one retry leaves the files room for what came before it. With the log's
 * lock held; whether the line is left out, and in `note` the note of those
 * left out if one is due, its length in *note_len or 0. */
#define REPEAT_NOTE_TICKS (10*60*HZ)

/* The note of the repeats counted, into `note`; its length */
static int repeat_note(struct repeats *r, char *note, size_t size, bool still)
{
    int n = snprintf(note, size, "[%8ld] %lu more of the %s above, "
                     "the last at [%ld]%s\n", (long)current_tick, r->count,
                     r->period == 1 ? "line" : "two lines", r->tick,
                     still ? ", and still coming" : "");

    r->count = 0;
    return MIN(n, (int)size - 1);
}

static bool repeat_check(enum debug_log_id id, const char *line, int len,
                         char *note, size_t size, int *note_len)
{
    struct repeats *r = &logs[id].rep;
    const char *text = strchr(line, ']') + 2;
    uint32_t h = text_hash(text, len - (text - line));
    bool skip = false, still = false;

    *note_len = 0;
    if (r->period)
        skip = h == r->last[r->period - 1];
    else if (h == r->last[0])
    {
        skip = true;
        r->period = 1;
    }
    else if (h == r->last[1] && r->last[0] == r->last[2])
    {
        skip = true;
        r->period = 2;
    }

    if (skip)
    {
        if (!r->count)
            r->since = current_tick;
        r->count++;
        r->tick = current_tick;
        still = TIME_AFTER(current_tick, r->since + REPEAT_NOTE_TICKS);
    }
    if (r->count && (still || !skip))
        *note_len = repeat_note(r, note, size, still);
    if (!skip)
        r->period = 0;

    r->last[2] = r->last[1];
    r->last[1] = r->last[0];
    r->last[0] = h;
    return skip;
}

/* With the log's lock held, before a header, the switched-off line or a
 * rotation: the held lines and the note of any repeats go in first, and
 * nothing after it counts as a repeat of what came before */
static void end_repeats(enum debug_log_id id, int fd)
{
    struct repeats *r = &logs[id].rep;

    if (log_info[id].held)
        flush_into(id, fd);
    if (r->count)
    {
        char note[96];

        write(fd, note, repeat_note(r, note, sizeof note, false));
    }
    memset(r, 0, sizeof(*r));
}

/* With the log's lock held; below the held lines, so the file stays in
 * order */
static bool write_through_locked(enum debug_log_id id, const char *note,
                                 int note_len, const char *line, int len)
{
    int fd = open_locked(id);
    bool ok = true;

    if (fd < 0)
        return false;
    if (log_info[id].held)
        flush_into(id, fd);
    if (note_len && write(fd, note, note_len) != note_len)
        ok = false;
    if (len && write(fd, line, len) != len)
        ok = false;
    close(fd);
    return ok;
}

/* With the log's lock held */
static void hold_locked(enum debug_log_id id, const char *line, int len)
{
    if (logs[id].used + len > HELD_SIZE)
        flush_locked(id);
    if (logs[id].used + len > HELD_SIZE)
        logs[id].lost++;
    else
    {
        memcpy(log_info[id].held + logs[id].used, line, len);
        logs[id].used += len;
        if (logs[id].used >= HELD_SIZE * 3 / 4)
            flush_locked(id);
    }
}

/* One formatted line, written through or held; false when a write
 * through failed */
static bool log_put(enum debug_log_id id, const char *line, int len,
                    bool sync)
{
    char note[96];
    int note_len;
    bool ok = true;

    mutex_lock(&logs[id].lock);
    if (repeat_check(id, line, len, note, sizeof note, &note_len))
        len = 0;
    /* A log with nothing held is on disk before the caller goes on */
    if (sync || !log_info[id].held)
    {
        if (note_len || len)
            ok = write_through_locked(id, note, note_len, line, len);
    }
    else
    {
        if (note_len)
            hold_locked(id, note, note_len);
        if (len)
            hold_locked(id, line, len);
    }
    mutex_unlock(&logs[id].lock);
    return ok;
}

bool debug_log_sync(enum debug_log_id id, const char *fmt, ...)
{
    char line[256];
    int len;
    va_list ap;

    if (!ready || !debug_log_enabled(id))
        return true;
    va_start(ap, fmt);
    len = format_line(line, sizeof line, fmt, ap);
    va_end(ap);
    if (len < 0)
        return true;
    return log_put(id, line, len, true);
}

void debug_log(enum debug_log_id id, const char *fmt, ...)
{
    char line[256];
    int len;
    va_list ap;

    if (!ready || !debug_log_enabled(id))
        return;

    va_start(ap, fmt);
    len = format_line(line, sizeof line, fmt, ap);
    va_end(ap);
    if (len < 0)
        return;
    log_put(id, line, len, false);
}

void debug_log_take_fat_reports(void)
{
    struct fat_report r;
    unsigned int dropped;
    bool ok = true;

    /* At most a ring's worth, and none after a line fails to write: on a
     * failing card each line written adds reports as fast as they are
     * taken, and each failed write waits out the driver's retries */
    for (int n = 0;
         ok && n < FAT_REPORT_HELD && fat_report_take(&r, &dropped); n++)
    {
        switch (r.what)
        {
        case FAT_REPORT_READ:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: sector %lu would not read (error %ld)"
                                " at [%ld]", r.a, r.b, r.tick);
            break;
        case FAT_REPORT_DIRENTRIES:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: a file's folder entries only partly"
                                " cleared (folder at cluster %lu, entry %ld)"
                                " at [%ld]",
                                r.a, r.b, r.tick);
            break;
        case FAT_REPORT_ATA_READ:
        case FAT_REPORT_ATA_WRITE:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: card %s of %ld sectors at %lu failed"
                                " (error %ld) at [%ld]",
                                r.what == FAT_REPORT_ATA_WRITE ? "write"
                                                               : "read",
                                r.c, r.a, r.b, r.tick);
            break;
        case FAT_REPORT_ATA_RETRIED:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: retried a sector at a time from %lu: %s"
                                " (%ld) at [%ld]", r.a,
                                r.b ? "still failed" : "went through", r.b,
                                r.tick);
            break;
        case FAT_REPORT_ATA_RESET:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: card reset: %s (%ld) at [%ld]",
                                r.b == 0 ? "soft reset" :
                                r.b == 1 ? "hard reset" : "failed",
                                r.b, r.tick);
            break;
        case FAT_REPORT_ATA_FLUSH:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: card would not save its cache"
                                " (error %ld), kept powered, at [%ld]",
                                r.b, r.tick);
            break;
        case FAT_REPORT_ATA_POWER:
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: card powered off and on again to answer:"
                                " %s (%ld) at [%ld]",
                                r.b ? "still no answer" : "answered", r.b,
                                r.tick);
            break;
        }
        if (ok && dropped)
            ok = debug_log_sync(DEBUG_LOG_TASKS,
                                "disk: %u more not kept", dropped);
    }
}

void debug_log_header(enum debug_log_id id, const char *what)
{
    int fd = debug_log_open(id);

    if (fd < 0)
        return;
    end_repeats(id, fd);
    write_header(fd, id, what);
    debug_log_close(id, fd);
}

/* ---- the switches ------------------------------------------------------- */

/* Why the next log to go off went off, for its last line */
static const char *off_reason = "";

void debug_log_apply(void)
{
    if (!ready)
        return;
    for (int id = 0; id < DEBUG_LOG_COUNT; id++)
    {
        bool on = debug_log_enabled(id);
        int fd;

        if (!log_info[id].setting || on == logs[id].on)
            continue;
        logs[id].on = on;
        if (on)
        {
            /* A log switched on late in another's time gets its own */
            global_status.debug_log_since = mktime(get_time());
            status_save(false);
            debug_log_header(id, "switched on");
            if (log_info[id].switched)
                log_info[id].switched(true);
            continue;
        }
        /* Off: what it was still holding, then the line saying so */
        if (log_info[id].switched)
            log_info[id].switched(false);
        fd = debug_log_open(id);
        if (fd < 0)
            continue;
        end_repeats(id, fd);
        fdprintf(fd, "%s %s log switched off%s\n", log_info[id].mark,
                 log_info[id].name, off_reason);
        debug_log_close(id, fd);
    }
    off_reason = "";
}

static void settings_all_off(void)
{
    for (int id = 0; id < DEBUG_LOG_COUNT; id++)
        if (log_info[id].setting)
            *log_info[id].setting = false;
    settings_save();
}

static void all_off(const char *reason)
{
    off_reason = reason;
    settings_all_off();
    debug_log_apply();
}

void debug_log_all_off(void)
{
    all_off(" from the menu");
}

/* ---- the count towards switching off ------------------------------------ */

static struct timeout minute_tmo;
static volatile bool check_due;
static bool expired_notice;     /* a splash is owed */

/* In the tick interrupt, where the clock cannot be read: leaves the check to
 * the UI thread */
static int minute_cb(struct timeout *tmo)
{
    (void)tmo;
    check_due = true;
    return 60*HZ;
}

/* Every get_action(), so a log expires within a moment of its time even on a
 * screen left open for hours */
static void action_cb(unsigned short id, void *data)
{
    (void)id;
    (void)data;
    if (check_due)
    {
        static char reason[40];
        int limit = expiry_limit();

        check_due = false;
        if (debug_log_minutes_left() == 0)
        {
            snprintf(reason, sizeof reason, ", expired after %d:%02d on",
                     limit / 60, limit % 60);
            all_off(reason);
            expired_notice = true;
        }
    }
}

void debug_log_notice(void)
{
    if (expired_notice)
    {
        expired_notice = false;
        splash(2*HZ, ID2P(LANG_DEBUG_LOG_EXPIRED));
    }
}

unsigned long debug_log_files_size(void)
{
    unsigned long total = 0;
    char old[MAX_PATH];

    for (int id = 0; id < DEBUG_LOG_COUNT; id++)
    {
        if (!log_info[id].path)
            continue;
        for (int n = 0; n <= DEBUG_LOG_KEEP; n++)
        {
            const char *path = log_info[id].path;
            int fd;

            if (n)
            {
                old_path(id, n, old, sizeof old);
                path = old;
            }
            fd = open(path, O_RDONLY);

            if (fd >= 0)
            {
                total += ffilesize(fd);
                close(fd);
            }
        }
    }
    return total;
}

void debug_log_init(void)
{
    /* A log left on by a build that counted minutes instead */
    if (debug_log_any_on() && !global_status.debug_log_since)
    {
        global_status.debug_log_since = mktime(get_time());
        status_save(false);
    }
    /* The count runs while the player is off, so it may have ended there:
     * the logs then start off, and the splash says why */
    if (debug_log_minutes_left() == 0)
    {
        settings_all_off();
        expired_notice = true;
    }
    for (int id = 0; id < DEBUG_LOG_COUNT; id++)
    {
        mutex_init(&logs[id].lock);
        logs[id].on = debug_log_enabled(id);
    }
    mutex_init(&rotate_lock);
    add_event(DISK_EVENT_SPINUP, disk_idle_cb);
    add_event(GUI_EVENT_ACTIONUPDATE, action_cb);
    timeout_register(&minute_tmo, minute_cb, 60*HZ, 0);
    ready = true;
    /* The other logs' owners write their own when they start */
    if (debug_log_enabled(DEBUG_LOG_PLAYBACK))
        debug_log_header(DEBUG_LOG_PLAYBACK, "started");
    if (debug_log_enabled(DEBUG_LOG_SKIN))
        debug_log_header(DEBUG_LOG_SKIN, "started");
    if (debug_log_enabled(DEBUG_LOG_TASKS))
        debug_log_header(DEBUG_LOG_TASKS, "started");
    if (debug_log_enabled(DEBUG_LOG_NETWORK))
        debug_log_header(DEBUG_LOG_NETWORK, "started");
}
