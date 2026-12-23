/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * System Info: the player's state as info_cards.c's cards. Battery, CPU,
 * memory and storage are gauges, their bars filled by charge, how busy
 * the processor is, RAM (the player's own, then music buffered) and space
 * used; then running time with
 * the clock, and the version. A player with two processors has a card for
 * each, Main and Secondary.
 *
 * Select on Running Time offers to clear it.
 *
 * The CPU's share of time boosted is counted by a tick task while the
 * screen is open, over the last WINDOW seconds. Each core's load is its
 * time awake, from the scheduler's own count of time asleep (cpu_load.h),
 * scaled by the clock that tick task averaged, over the second between two
 * collects: a share of the core at full speed, so a core that never sleeps
 * unboosted shows CPUFREQ_NORMAL / CPUFREQ_MAX, not 100%.
 *
 * Parts, in order:
 *   - the cards
 *   - speech
 *   - the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "rbpaths.h"
#include "lang.h"
#include "audio.h"
#include "power.h"
#include "cpu_load.h"
#include "powermgmt.h"
#include "disk.h"
#include "timefuncs.h"
#include "version.h"
#include "settings/settings.h"
#include "speech/talk.h"
#include "system/app_util.h"
#include "audio/buffering.h"
#include "core_alloc.h"
#include "audio/playback.h"
#include "widgets/yesno.h"
#include "info_cards.h"
#include "system_info.h"

/** the cards **/

/* Glyph order in the icon files, from 0x21 */
enum icon
{
    IC_BATTERY, IC_CHARGING, IC_CPU, IC_MEMORY, IC_STORAGE, IC_RUNTIME,
    IC_VERSION, IC_COUNT
};

enum card
{
    C_BATTERY, C_CPU,
#if NUM_CORES > 1
    C_COP,
#endif
    C_MEMORY, C_STORAGE, C_RUNTIME, C_VERSION, C_COUNT
};

#if LCD_HEIGHT >= 176
#define ICON_PATH   ROCKBOX_DIR "/fonts/33-system-info.fnt"
#else
#define ICON_PATH   ROCKBOX_DIR "/fonts/20-system-info.fnt"
#endif

#define WINDOW      10          /* seconds the boost share is taken over */

static struct info_card card[C_COUNT];

static struct
{
    unsigned long ticks[WINDOW + 1], boosted[WINDOW + 1];
    int filled;
    int last;                   /* the share the card shows, for speech */
} boost;
static volatile unsigned long ticks_now, boosted_now, mhz_now;

#define MHZ(hz)     (((hz) + 500000) / 1000000)

static void boost_tick(void)
{
    ticks_now++;
    mhz_now += MHZ(FREQ);
#ifdef CPUFREQ_NORMAL
    if (FREQ > CPUFREQ_NORMAL)
        boosted_now++;
#endif
}

/* The share of the last WINDOW seconds boosted, of 256; -1 until a second
 * has passed, and always on a player whose clock never changes */
static int boost_share(void)
{
#ifndef CPUFREQ_NORMAL
    return -1;
#else
    memmove(&boost.ticks[1], &boost.ticks[0], WINDOW * sizeof boost.ticks[0]);
    memmove(&boost.boosted[1], &boost.boosted[0],
            WINDOW * sizeof boost.boosted[0]);
    boost.ticks[0] = ticks_now;
    boost.boosted[0] = boosted_now;
    if (boost.filled < WINDOW)
        boost.filled++;

    unsigned long t = boost.ticks[0] - boost.ticks[boost.filled];
    if (!t)
        return -1;
    return (boost.boosted[0] - boost.boosted[boost.filled]) * 256 / t;
#endif
}

/* Hours and minutes, or under an hour minutes and seconds */
static void duration(char *buf, size_t len, long secs)
{
    if (secs >= 3600)
        snprintf(buf, len, "%ldh %02ldm", secs / 3600, secs / 60 % 60);
    else
        snprintf(buf, len, "%ldm %02lds", secs / 60, secs % 60);
}

static void size_text(char *buf, size_t len, sector_t kib)
{
    output_dyn_value(buf, len, kib, kibyte_units, 3, true);
}

static void battery_card(struct info_card *c)
{
    int level = battery_level();

    c->name = str(LANG_BATTERY_MENU);
    c->icon = charging_state() ? IC_CHARGING : IC_BATTERY;
    c->gauge = level >= 0 ? level * 256 / 100 : -1;
    if (level < 0)
    {
        strlcpy(c->detail[0], str(LANG_UNKNOWN), INFO_DETAIL_LEN);
        return;
    }
    snprintf(c->detail[0], INFO_DETAIL_LEN, "%d%%", level);
    if (charging_state())
        strlcpy(c->detail[1], str(LANG_SYSINFO_CHARGING), INFO_DETAIL_LEN);
    else if (battery_time() >= 0)
    {
        char t[24];
        duration(t, sizeof t, battery_time() * 60L);
        snprintf(c->detail[1], INFO_DETAIL_LEN, str(LANG_SYSINFO_TIME_LEFT),
                 t);
    }
}

/* Shorter than this since the last sample, a collect keeps the last
 * answer: Select collects again at once */
#define LOAD_MIN_USEC   250000

static struct
{
    unsigned long slept, at;    /* the last sample */
    unsigned long ticks, mhz;   /* boost_tick()'s counts at it */
    bool sampled;
    int used;                   /* of 256 of the core at full speed over
                                 * the last span; -1 unknown */
} load[NUM_CORES];

/* A core's load since the last sample, of 256; -1 until a span has
 * passed */
static int core_load(unsigned int core)
{
    unsigned long slept, now, span, idle, ticks, mhz;

    cpu_load_read(core, &slept, &now);
    ticks = ticks_now;
    mhz = mhz_now;
    span = now - load[core].at;
    if (load[core].sampled && span < LOAD_MIN_USEC)
        return load[core].used;
    if (load[core].sampled)
    {
        idle = slept - load[core].slept;
        unsigned long long awake = idle >= span ? 0 : span - idle;
#ifdef CPUFREQ_MAX
        unsigned long t = ticks - load[core].ticks;
        /* Awake time at the span's average clock, against full speed */
        if (t)
            load[core].used = (int)(awake * 256 * (mhz - load[core].mhz)
                                    / ((unsigned long long)span * t
                                       * MHZ(CPUFREQ_MAX)));
        else
#endif
            load[core].used = (int)(awake * 256 / span);
        if (load[core].used > 256)
            load[core].used = 256;
    }
    load[core].slept = slept;
    load[core].at = now;
    load[core].ticks = ticks;
    load[core].mhz = mhz;
    load[core].sampled = true;
    return load[core].used;
}

static int percent(int of256)
{
    return (of256 * 100 + 128) / 256;
}

/* The main core: its load, at what clock, and how long boosted */
static void cpu_card(struct info_card *c)
{
    int share = boost.last = boost_share();
    int used = core_load(0);
    long mhz = (long)MHZ(FREQ);

    c->name = str(NUM_CORES > 1 ? LANG_SYSINFO_CPU_MAIN : LANG_SYSINFO_CPU);
    c->icon = IC_CPU;
    c->gauge = used;
    if (used >= 0)
    {
        char b[INFO_DETAIL_LEN];
        snprintf(b, sizeof b, str(LANG_SYSINFO_LOAD), percent(used));
        snprintf(c->detail[0], INFO_DETAIL_LEN, "%s, %ld MHz", b, mhz);
    }
    else
        snprintf(c->detail[0], INFO_DETAIL_LEN, "%ld MHz", mhz);
    if (share >= 0)
        snprintf(c->detail[1], INFO_DETAIL_LEN, str(LANG_SYSINFO_BOOSTED),
                 percent(share));
}

#if NUM_CORES > 1
/* The second core, which shares the first one's clock */
static void cop_card(struct info_card *c)
{
    int used = core_load(1);

    c->name = str(LANG_SYSINFO_CPU_SECONDARY);
    c->icon = IC_CPU;
    c->gauge = used;
    if (used >= 0)
        snprintf(c->detail[0], INFO_DETAIL_LEN, str(LANG_SYSINFO_LOAD),
                 percent(used));
    else
        strlcpy(c->detail[0], str(LANG_UNKNOWN), INFO_DETAIL_LEN);
}
#endif

/* The player's RAM, in KiB. The 5G is built for 64 MB and probes at boot:
 * the 30 GB model has 32. */
static long ram_kib(void)
{
#if defined(IPOD_VIDEO) && (CONFIG_PLATFORM & PLATFORM_NATIVE)
    if (probed_ramsize)
        return probed_ramsize * 1024L;
#endif
    return MEMORYSIZE * 1024L;
}

/* The bar is the whole RAM: the player's own share (firmware, theme,
 * fonts, the database in RAM, art), then the music buffered, then the
 * buffer still empty as the track */
static void memory_card(struct info_card *c)
{
    struct buffering_debug d;
    unsigned long long ram = ram_kib() * 1024ULL;
    size_t len = audio_get_filebuflen(), spare = core_available();
    unsigned long long player = ram > len + spare ? ram - len - spare : 0;
    char s[24], t[24];

    buffering_get_debugdata(&d);
    c->name = str(LANG_SYSINFO_MEMORY);
    c->icon = IC_MEMORY;
    c->gauge_base = (int)(player * 256 / ram);
    c->gauge = (int)((unsigned long long)d.buffered_data * 256 / ram);
    size_text(s, sizeof s, audio_buffer_size() >> 10);
    size_text(t, sizeof t, ram_kib());
    snprintf(c->detail[0], INFO_DETAIL_LEN, str(LANG_SYSINFO_MUSIC_BUFFER), s,
             t);
    size_text(s, sizeof s, d.buffered_data >> 10);
    snprintf(c->detail[1], INFO_DETAIL_LEN, str(LANG_SYSINFO_BUFFERED), s);
}

static void storage_card(struct info_card *c)
{
    sector_t size = 0, avail = 0;
    char s[24];

    volume_size(IF_MV(0,) &size, &avail);
    c->name = str(LANG_STORAGE);
    c->icon = IC_STORAGE;
    c->gauge = size ? (int)((unsigned long long)(size - avail) * 256 / size)
                    : -1;
    if (!size)
    {
        strlcpy(c->detail[0], str(LANG_NOT_PRESENT), INFO_DETAIL_LEN);
        return;
    }
    size_text(s, sizeof s, avail);
    snprintf(c->detail[0], INFO_DETAIL_LEN, str(LANG_SYSINFO_FREE), s);
    size_text(s, sizeof s, size);
    snprintf(c->detail[1], INFO_DETAIL_LEN, str(LANG_SYSINFO_OF), s);
}

static void runtime_card(struct info_card *c)
{
    char run[24], top[24], longest[32];
    struct tm *tm = get_time();
    bool h24 = global_settings.timeformat == 0;

    update_runtime();
    c->name = str(LANG_RUNNING_TIME);
    c->icon = IC_RUNTIME;
    c->gauge = -1;
    /* The top time is the longest run before a reset, not a total */
    duration(run, sizeof run, global_status.runtime);
    duration(top, sizeof top, global_status.topruntime);
    snprintf(longest, sizeof longest, str(LANG_SYSINFO_LONGEST), top);
    snprintf(c->detail[0], INFO_DETAIL_LEN, "%s, %s", run, longest);
    if (valid_time(tm))
        snprintf(c->detail[1], INFO_DETAIL_LEN, "%d %s %d, %02d:%02d%s",
                 tm->tm_mday, str(LANG_MONTH_JANUARY + tm->tm_mon),
                 tm->tm_year + 1900,
                 h24 ? tm->tm_hour : (tm->tm_hour + 11) % 12 + 1, tm->tm_min,
                 h24 ? "" : tm->tm_hour > 11 ? " PM" : " AM");
}

static void version_card(struct info_card *c)
{
    c->name = str(LANG_VERSION);
    c->icon = IC_VERSION;
    c->gauge = -1;
    strlcpy(c->detail[0], rbversion, INFO_DETAIL_LEN);
    strlcpy(c->detail[1], MODEL_NAME, INFO_DETAIL_LEN);
}

static struct info_cards screen;

static void collect(void)
{
    static void (*const make[C_COUNT])(struct info_card *) = {
        battery_card, cpu_card,
#if NUM_CORES > 1
        cop_card,
#endif
        memory_card, storage_card, runtime_card, version_card,
    };

    for (int i = 0; i < C_COUNT; i++)
    {
        card[i].detail[0][0] = card[i].detail[1][0] = '\0';
        make[i](&card[i]);
    }
    screen.count = C_COUNT;
}

static bool card_select(int i)
{
    static const char *lines[] = { ID2P(LANG_RUNNING_TIME),
                                   ID2P(LANG_CLEAR_TIME) };
    static const struct text_message message = { lines, 2 };

    if (i != C_RUNTIME)
        return false;
    switch (gui_syncyesno_run(&message, NULL, NULL))
    {
    case YESNO_YES:
        global_status.runtime = 0;
        break;
    case YESNO_USB:
        screen.to_root = true;
        break;
    default:
        break;
    }
    return true;
}

/** speech **/

/* In the voice file's words, talk_id() and talk_value(), which a voice
 * file says and the synthesiser does too */
static void speak(int i)
{
    switch (i)
    {
    case C_BATTERY:
        if (charging_state())
        {
            talk_id(LANG_BATTERY_CHARGE, false);
            if (battery_level() >= 0)
                talk_value(battery_level(), UNIT_PERCENT, true);
        }
        else if (battery_level() >= 0)
        {
            talk_id(LANG_BATTERY_MENU, false);
            talk_value(battery_level(), UNIT_PERCENT, true);
            if (battery_time() >= 0)
                talk_value(battery_time() * 60, UNIT_TIME, true);
        }
        break;
    case C_CPU:
        talk_id(NUM_CORES > 1 ? LANG_SYSINFO_CPU_MAIN : LANG_SYSINFO_CPU,
                false);
        if (load[0].used >= 0)
        {
            talk_value(percent(load[0].used), UNIT_PERCENT, true);
            talk_id(LANG_SYSINFO_LOAD, true);
        }
        talk_number(MHZ(FREQ), true);
        if (boost.last >= 0)
        {
            talk_id(LANG_SYSINFO_BOOSTED, true);
            talk_value(percent(boost.last), UNIT_PERCENT, true);
        }
        break;
#if NUM_CORES > 1
    case C_COP:
        talk_id(LANG_SYSINFO_CPU_SECONDARY, false);
        if (load[1].used >= 0)
        {
            talk_value(percent(load[1].used), UNIT_PERCENT, true);
            talk_id(LANG_SYSINFO_LOAD, true);
        }
        break;
#endif
    case C_MEMORY:
    {
        struct buffering_debug d;
        buffering_get_debugdata(&d);
        talk_id(LANG_SYSINFO_MEMORY, false);
        output_dyn_value(NULL, 0, audio_buffer_size() >> 10, kibyte_units,
                         3, true);
        talk_id(LANG_SYSINFO_OF, true);
        output_dyn_value(NULL, 0, ram_kib(), kibyte_units, 3, true);
        talk_id(LANG_SYSINFO_MUSIC_BUFFER, true);
        output_dyn_value(NULL, 0, d.buffered_data >> 10, kibyte_units, 3,
                         true);
        talk_id(LANG_SYSINFO_BUFFERED, true);
        break;
    }
    case C_STORAGE:
    {
        sector_t size = 0, avail = 0;
        volume_size(IF_MV(0,) &size, &avail);
        talk_id(LANG_STORAGE, false);
        output_dyn_value(NULL, 0, avail, kibyte_units, 3, true);
        talk_id(LANG_SYSINFO_FREE, true);
        talk_id(LANG_SYSINFO_OF, true);
        output_dyn_value(NULL, 0, size, kibyte_units, 3, true);
        break;
    }
    case C_RUNTIME:
        talk_ids(false, LANG_RUNNING_TIME,
                 TALK_ID(global_status.runtime, UNIT_TIME));
        talk_ids(true, LANG_TOP_TIME,
                 TALK_ID(global_status.topruntime, UNIT_TIME));
        break;
    case C_VERSION:
        talk_id(LANG_VERSION, false);
        talk_spell(rbversion, true);
        break;
    }
}

/** the screen **/

static void leave(void)
{
    tick_remove_task(boost_tick);
}

bool system_info_screen(void)
{
    memset(load, 0, sizeof load);
    for (int i = 0; i < NUM_CORES; i++)
        load[i].used = -1;
    memset(&boost, 0, sizeof boost);
    ticks_now = boosted_now = mhz_now = 0;
    tick_add_task(boost_tick);

    screen = (struct info_cards){
        .icon_file = ICON_PATH, .icon_count = IC_COUNT,
        .card = card,
        .collect = collect, .select = card_select, .speak = speak,
        .leave = leave,
    };
    return info_cards_screen(&screen);
}
