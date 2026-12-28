/***************************************************************************
 * Original code from RockBox
 * was: apps/debug_menu.c
 * Copyright (C) 2002 Heikki Hannikainen
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The debug menu and its screens: hardware state, buffers, threads, disk,
 * battery and view-log entries. Development aid, not user-facing.
 *
 * Almost every entry is one self-contained dbg_*() function that puts up a
 * list and returns when the user backs out, so entries are largely
 * independent of one another and of everything else -- read only the one you
 * care about. Screens that refresh live rebuild their lines from the list's
 * action callback, which the list calls on every timeout, rather than drawing.
 * A list keeps the theme; the few that draw on the LCD are marked in the menu
 * and get the screen to themselves.
 *
 * The menu itself is assembled at the very bottom of the file; that is the
 * index to what is here.
 *
 * Parts, in order:
 *   - threads, OS and CPU state
 *   - buffering, buflib allocations and partitions
 *   - power: battery history
 *   - disk: SMART attributes, identify data, dircache and tagcache stats
 *   - toggles: screendump, metadata log
 *   - input, USB and stored config
 *   - the menu declaration tying them together
 ****************************************************************************/

#include "config.h"
#include "timefuncs.h"
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string-extra.h>
#include "lcd.h"
#include "lang.h"
#include "rbpaths.h"
#include "widgets/menu.h"
#include "root_menu.h"          /* MENU_ATTACHED_USB */
#include "debug_menu.h"
#include "kernel.h"
#include "input/action.h"
#include "system/shutdown.h"   /* default_event_handler */
#include "debug.h"
#include "thread.h"
#include "powermgmt.h"
#include "system.h"
#include "font.h"
#include "audio.h"
#include "settings/settings.h"
#include "widgets/list.h"
#include "dir.h"
#include "panic.h"
#include "system/strutil.h"
#include "widgets/splash.h"
#include "screens/shortcuts.h"
#include "screens/system/beat_debug.h"
#include "screens/system/probe_debug.h"
#ifdef HAVE_BCMFW_VIDEO
#include "screens/system/bcm_carousel_bench.h"
#endif
#ifdef HAVE_LCD_SHADOW_GREY
#include "screens/system/lcd_lab.h"
#endif
#ifdef HAVE_LCD_PHOTO_LAB
#include "screens/system/photo_lab.h"
#endif
#if defined(HAVE_ATA_POWER_OFF) && (CONFIG_PLATFORM & PLATFORM_NATIVE)
#include "screens/system/wake_test.h"
#endif
#ifdef HAVE_USB_HOST_AUDIO
#include "screens/system/dsd_output.h"
#endif
#include "screens/system/codec_cop_check.h"
#include "dircache.h"
#include "draw/viewport.h"
#include "database/tagcache.h"
#include "system/app_buffer.h"
#include "database/db_featured.h"
#include "database/db_names.h"
#include "crc32.h"
#include "logf.h"
#include "disk.h"
#include "adc.h"
#include "usb.h"
#include "rtc.h"
#include "storage.h"
#include "fs_defines.h"
#include "eeprom_24cxx.h"
#include "ata.h"
#include "power.h"
#if defined(EROS_QN) && !defined(SIMULATOR)
#include "devicedata.h"
#include "power-erosqnative.h"
#include "lcd-erosqnative.h"
#include "eros_qn_codec.h"
#include "x1000/gpio.h"
#endif


#include "audio/peak_meter.h"
#include "skin/skin_engine.h"
#include "log_viewer.h"
#include "core_alloc.h"
#include "audio/pcmbuf.h"
#include "audio/buffering.h"
#include "audio/playback.h"
#include "hwcompat.h"
#include "button.h"
#include "system/appevents.h"




/* Both headers describe the USB stack, which only exists where it is built --
 * usb_drv.h declares an array sized by USB_NUM_ENDPOINTS, and a simulator has
 * no endpoints to count. The USB screens use the usb_drv_* host probe. */
#ifdef HAVE_USBSTACK
#include "usb_core.h"
#include "usb_drv.h"
#include "usb_log.h"
#include "usb_ch9.h"
#include "system/usb_log_file.h"
#endif
#ifdef HAVE_USB_HOST
#include "screens/system/hid_probe.h"
#endif
#include "system/debug_log.h"
#ifdef HAVE_USB_HOST_AUDIO
#include "usb_host_audio.h"
#endif
#ifdef USB_ENABLE_AUDIO
#include "../usbstack/usb_audio.h"
#endif

#include "speech/talk.h"
#include "system/library_files.h"
#include "system/output_sound.h"


/* The SysCfg and bootflash screens below, and this header, reach the 6G's NOR
 * flash through the S5L crypto block. None of it exists in a simulator. */
#if defined(IPOD_6G) && !defined(SIMULATOR)
#include "norboot-target.h"
#endif

#include "iap.h"
#ifdef HAVE_BLUETOOTH
#include "bluetooth/bt.h"
#endif


#define SCREEN_MAX_CHARS (LCD_WIDTH / SYSFONT_WIDTH)

static const char* threads_getname(int selected_item, void *data,
                                   char *buffer, size_t buffer_len)
{
    int *x_offset = (int*) data;

#if NUM_CORES > 1
    if (selected_item < (int)NUM_CORES)
    {
        struct core_debug_info coreinfo;
        core_get_debug_info(selected_item, &coreinfo);
        snprintf(buffer, buffer_len, "Idle (%2d): %2d%%", selected_item,
                 coreinfo.idle_stack_usage);
        return buffer;
    }

    selected_item -= NUM_CORES;
#endif

    const char *fmtstr = "%2d: ---";

    struct thread_debug_info threadinfo;
    if (thread_get_debug_info(selected_item, &threadinfo) > 0)
    {
        fmtstr = "%2d:" IF_COP(" (%d)") " %s%n" IF_PRIO(" %2d %2d")
                 IFN_SDL(" %2d%% %2d%%") " %s";
    }
    int status_len;
    size_t len = snprintf(buffer, buffer_len, fmtstr,
             selected_item,
             IF_COP(threadinfo.core,)
             threadinfo.statusstr,
             &status_len,
             IF_PRIO(threadinfo.base_priority, threadinfo.current_priority,)
             IFN_SDL(threadinfo.stack_usage_cur, threadinfo.stack_usage,)
             threadinfo.name);

    int start = 0;
    (void) x_offset;
    (void) len;
    return &buffer[start];
}

static int dbg_threads_action_callback(int action, struct gui_synclist *lists)
{

    if (action == ACTION_NONE)
    {
        return ACTION_REDRAW;
    }
    (void) lists;
    return action;
}

#if defined(CPU_PP502x) || CONFIG_CPU == S5L8702
/* Blocks the UI thread for good, as a deadlock does: press a key and the
 * hang catcher's screen follows in twenty seconds */
static bool dbg_deadlock_test(void)
{
    struct semaphore never;

    splash(HZ * 3, "Press a key: the hang screen follows in 20 s");
    semaphore_init(&never, 1, 0);
    semaphore_wait(&never, TIMEOUT_BLOCK);
    return false;
}
#endif

/* Test code!!! */
static bool dbg_os(void)
{
    struct simplelist_info info;
    int xoffset = 0;

    simplelist_info_init(&info, IF_COP("Core and ") "Stack usage:",
                         MAXTHREADS IF_COP( + NUM_CORES ), &xoffset);
    info.scroll_all = false;
    info.action_callback = dbg_threads_action_callback;
    info.get_name = threads_getname;
    return simplelist_show_list(&info);
}

#ifdef __linux__
#include "cpuinfo-linux.h"

#define MAX_STATES 16
static struct time_state states[MAX_STATES];

static const char* get_cpuinfo(int selected_item, void *data,
                                   char *buffer, size_t buffer_len)
{
    (void)data;(void)buffer_len;
    const char* text;
    long time, diff;
    struct cpuusage us;
    static struct cpuusage last_us;
    int state_count = *(int*)data;

    if (cpuusage_linux(&us) != 0)
        return NULL;

    switch(selected_item)
    {
        case 0:
            diff = abs(last_us.usage - us.usage);
            sprintf(buffer, "Usage: %ld.%02ld%% (%c %ld.%02ld)",
                                    us.usage/100, us.usage%100,
                                    (us.usage >= last_us.usage) ? '+':'-',
                                    diff/100, diff%100);
            last_us.usage = us.usage;
            return buffer;
        case 1:
            text = "User";
            time = us.utime;
            diff = us.utime - last_us.utime;
            last_us.utime = us.utime;
            break;
        case 2:
            text = "Sys";
            time = us.stime;
            diff = us.stime - last_us.stime;
            last_us.stime = us.stime;
            break;
        case 3:
            text = "Real";
            time = us.rtime;
            diff = us.rtime - last_us.rtime;
            last_us.rtime = us.rtime;
            break;
        case 4:
            return "*** Per CPU freq stats ***";
        default:
        {
            int cpu = (selected_item - 5) / (state_count + 1);
            int cpu_line = (selected_item - 5) % (state_count + 1);

            /* scaling info */
            int min_freq = min_scaling_frequency(cpu);
            int cur_freq = current_scaling_frequency(cpu);
            /* fallback if scaling frequency is not available */
            if(cur_freq <= 0)
                cur_freq = frequency_linux(cpu);
            int max_freq = max_scaling_frequency(cpu);
            char governor[20];
            bool have_governor = current_scaling_governor(cpu, governor, sizeof(governor));
            if(cpu_line == 0)
            {
                sprintf(buffer,
                        " CPU%d: %s: %d/%d/%d MHz",
                        cpu,
                        have_governor ? governor : "Min/Cur/Max freq",
                        min_freq > 0 ? min_freq/1000 : -1,
                        cur_freq > 0 ? cur_freq/1000 : -1,
                        max_freq > 0 ? max_freq/1000 : -1);
            }
            else
            {
                cpustatetimes_linux(cpu, states, ARRAYLEN(states));
                snprintf(buffer, buffer_len, "   %ld %ld",
                            states[cpu_line-1].frequency,
                            states[cpu_line-1].time);
            }
            return buffer;
        }
    }
    sprintf(buffer, "%s: %ld.%02lds (+ %ld.%02ld)", text,
                    time / us.hz, time % us.hz,
                    diff / us.hz, diff % us.hz);
    return buffer;
}

static int cpuinfo_cb(int action, struct gui_synclist *lists)
{
    (void)lists;
    if (action == ACTION_NONE)
        action = ACTION_REDRAW;
    return action;
}

static bool dbg_cpuinfo(void)
{
    struct simplelist_info info;
    int cpu_count = MAX(cpucount_linux(), 1);
    int state_count = cpustatetimes_linux(0, states, ARRAYLEN(states));
    printf("%s(): %d %d\n", __func__, cpu_count, state_count);
    simplelist_info_init(&info, "CPU info:", 5 + cpu_count*(state_count+1), &state_count);
    info.get_name = get_cpuinfo;
    info.action_callback = cpuinfo_cb;
    info.timeout = HZ;
    info.scroll_all = true;
    return simplelist_show_list(&info);
}

#endif

static unsigned int ticks, freq_sum;
static unsigned int boost_ticks;

static void dbg_audio_task(void)
{
#ifdef CPUFREQ_NORMAL
    if(FREQ > CPUFREQ_NORMAL)
        boost_ticks++;
    freq_sum += FREQ/1000000; /* in MHz */
#endif
    ticks++;
}

/* A reading of all the counters above at one instant. The tick task keeps
 * running once started, so differencing the live counters against a snapshot
 * gives the rates over any chosen window. The window that matters is the one
 * between leaving this screen and returning to it, since that is the only way
 * to measure a screen you cannot be sitting in while you read the numbers. */
struct cpu_sample
{
    unsigned int ticks;
    unsigned int boost_ticks;
    unsigned int freq_sum;
    unsigned int flushes;
    unsigned int render_usec;
    unsigned int flush_usec;
};

static struct cpu_sample sample_on_close;
static struct cpu_sample sample_on_open;

/* Fixed for the whole visit: what happened while the screen was shut. */
static unsigned int away_ticks, away_frames;
static int away_boost, away_clock, away_flush;
static int away_render_ms, away_flush_ms;

static void cpu_sample_take(struct cpu_sample *s)
{
    s->ticks = ticks;
    s->boost_ticks = boost_ticks;
    s->freq_sum = freq_sum;
    s->flushes = skin_flush_count();
    s->render_usec = skin_render_usec();
    s->flush_usec = skin_flush_usec();
}

static void buffering_addline_used(const char *name, long used, long size)
{
    /* A long so a bad count shows as negative rather than as huge. */
    simplelist_addline("%s: %ld/%ld %d%%", name, used, size,
                       size > 0 ? (int)((long long)used * 100 / size) : 0);
}

/* SELECT skips to the next track, to watch the buffer refill. */
static int buffering_callback(int action, struct gui_synclist *lists)
{
    struct buffering_debug d;
    size_t bufsize = pcmbuf_get_bufsize();
    size_t filebuflen = audio_get_filebuflen();
    unsigned int here_ticks = ticks - sample_on_open.ticks;
    (void)lists;

    if (action == ACTION_STD_OK)
    {
        audio_next();
        action = ACTION_REDRAW;
    }

    buffering_get_debugdata(&d);
    simplelist_reset_lines();

    buffering_addline_used("pcm", bufsize - pcmbuf_free(), bufsize);
    buffering_addline_used("alloc", audio_filebufused(), filebuflen);
    buffering_addline_used("real", d.buffered_data, filebuflen);
    buffering_addline_used("useful", d.useful_data, filebuflen);
    simplelist_addline("data_rem: %ld", (long)d.data_rem);
    simplelist_addline("tracks: %u handles: %d",
                       audio_track_count(), (int)d.num_handles);
    simplelist_addline("pcmbufdesc: %d/%d", pcmbuf_used_descs(),
                       pcmbuf_descs());
    simplelist_addline("watermark: %d", (int)d.watermark);
    simplelist_addline("cpu freq: %dMHz", (int)((FREQ + 500000) / 1000000));

    if (here_ticks > 0)
    {
        /* in 100 kHz */
        int avgclock   = (freq_sum - sample_on_open.freq_sum)
                         * 10 / here_ticks;
        /* in 0.1 % */
        int boostquota = (boost_ticks - sample_on_open.boost_ticks)
                         * 1000 / here_ticks;
        simplelist_addline("boost: %d.%d%% (%d.%dMHz)",
                           boostquota/10, boostquota%10,
                           avgclock/10, avgclock%10);
    }
    if (away_ticks > 0)
    {
        simplelist_addline("away: %d.%d%% %d.%dMHz %d.%dfl/s",
                           away_boost/10, away_boost%10,
                           away_clock/10, away_clock%10,
                           away_flush/10, away_flush%10);
    }
    if (away_frames > 0)
    {
        simplelist_addline("frame: rnd %d.%dms fls %d.%dms",
                           away_render_ms/10, away_render_ms%10,
                           away_flush_ms/10, away_flush_ms%10);
    }

    if (action == ACTION_NONE)
        action = ACTION_REDRAW;
    return action;
}

static bool dbg_buffering_thread(void)
{
    struct simplelist_info info;
    static bool task_running = false;
    bool to_root;

    /* Added once and never removed: the counters have to keep running while
     * this screen is closed, or there is nothing to report on return. */
    if (!task_running)
    {
        tick_add_task(dbg_audio_task);
        task_running = true;
    }

    cpu_sample_take(&sample_on_open);

    away_boost = away_clock = away_flush = 0;
    away_render_ms = away_flush_ms = 0;
    away_ticks = sample_on_open.ticks - sample_on_close.ticks;
    if (away_ticks > 0)
    {
        away_boost = (sample_on_open.boost_ticks - sample_on_close.boost_ticks)
                     * 1000 / away_ticks;                  /* in 0.1 % */
        away_clock = (sample_on_open.freq_sum - sample_on_close.freq_sum)
                     * 10 / away_ticks;                    /* in 100 kHz */
        away_flush = (sample_on_open.flushes - sample_on_close.flushes)
                     * 10 * HZ / away_ticks;               /* in 0.1 /s */
    }

    /* Averaged per frame rather than per second, so the split does not move
     * just because the screen was busier: what matters is where the time in
     * one redraw goes. Both in 0.1 ms. */
    away_frames = sample_on_open.flushes - sample_on_close.flushes;
    if (away_frames > 0)
    {
        away_render_ms = (sample_on_open.render_usec
                          - sample_on_close.render_usec) / away_frames / 100;
        away_flush_ms = (sample_on_open.flush_usec
                         - sample_on_close.flush_usec) / away_frames / 100;
    }

    simplelist_info_init(&info, "Buffers and CPU", 0, NULL);
    info.action_callback = buffering_callback;
    info.scroll_all = true;
    info.timeout = HZ/5;
    /* The list sizes itself from the lines before it first calls back. */
    buffering_callback(ACTION_REDRAW, NULL);
    to_root = simplelist_show_list(&info);

    /* Mark the point of departure rather than stopping the counters, so the
     * next visit can report on whatever screen was used in between. */
    cpu_sample_take(&sample_on_close);

    return to_root;
}

#ifdef BUFLIB_DEBUG_PRINT
static const char* bf_getname(int selected_item, void *data,
                                   char *buffer, size_t buffer_len)
{
    (void)data;
    core_print_block_at(selected_item, buffer, buffer_len);
    return buffer;
}

static int bf_action_cb(int action, struct gui_synclist* list)
{
    if (action == ACTION_STD_OK)
    {
        if (gui_synclist_get_sel_pos(list) == 0 && core_test_free())
        {
            splash(HZ, "Freed test handle. New alloc should trigger compact");
        }
        else
        {
            splash(HZ, "Attempting a 64k allocation");
            int handle = core_alloc(64<<10);
            splash(HZ/2, (handle > 0) ? "Success":"Fail");
            /* for some reason simplelist doesn't allow adding items here if
             * info.get_name is given, so use normal list api */
            gui_synclist_set_nb_items(list, core_get_num_blocks());
            core_free(handle);
        }
        action = ACTION_REDRAW;
    }
    return action;
}

static bool dbg_buflib_allocs(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "mem allocs", core_get_num_blocks(), NULL);
    info.get_name = bf_getname;
    info.action_callback = bf_action_cb;
    info.timeout = HZ;
    return simplelist_show_list(&info);
}
#endif /* BUFLIB_DEBUG_PRINT */

/* Reads the partition table, which a simulator does not have. */
#if (CONFIG_PLATFORM & PLATFORM_NATIVE)
static const char* dbg_partitions_getname(int selected_item, void *data,
                                          char *buffer, size_t buffer_len)
{
    (void)data;
    int partition = selected_item/2;

    struct partinfo p;
    if (!disk_partinfo(partition, &p))
        return buffer;

    /* XXX fix this up to use logical sector size */
    /* XXX and if mounted, show free info... */
    if (selected_item%2)
    {
        snprintf(buffer, buffer_len, "   T:%x %lu MB", p.type,
                 (unsigned long)(p.size / ( 2048 / ( SECTOR_SIZE / 512 ))));
    }
    else
    {
        snprintf(buffer, buffer_len, "P%d: S:%llx", partition, (unsigned long long)p.start);
    }
    return buffer;
}

static bool dbg_partitions(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Partition Info", NUM_DRIVES * MAX_PARTITIONS_PER_DRIVE, NULL);
    info.selection_size = 2;
    info.scroll_all = true;
    info.get_name = dbg_partitions_getname;
    return simplelist_show_list(&info);
}
#endif /* CONFIG_PLATFORM & PLATFORM_NATIVE */


/* Not in a simulator: the per-target half of this screen reads the PP GPIO
 * registers and probed_ramsize directly, and there is no battery to graph. */
#if (CONFIG_BATTERY_MEASURE != 0) && !defined(SIMULATOR)
/*
 * view_battery() shows a automatically scaled graph of the battery voltage
 * over time. Usable for estimating battery life / charging rate.
 * The power_history array is updated in power_thread of powermgmt.c.
 */

#define BAT_LAST_VAL  MIN(LCD_WIDTH, POWER_HISTORY_LEN)
#define BAT_TSPACE    20
#define BAT_YSPACE    (LCD_HEIGHT - BAT_TSPACE)


static bool view_battery(void)
{
    extern struct battery_tables_t device_battery_tables; /* powermgmt.c */
    unsigned short *power_history = device_battery_tables.history;
    int view = 0;
    int i, x, y, z, y1, y2, grid, graph;
    unsigned short maxv, minv;
    lcd_setfont(FONT_SYSFIXED);

    while(1)
    {
        lcd_clear_display();
        switch (view) {
            case 0: /* voltage history graph */
                /* Find maximum and minimum voltage for scaling */
                minv = power_history[0];
                maxv = minv + 1;
                for (i = 1; i < BAT_LAST_VAL && power_history[i]; i++) {
                    if (power_history[i] > maxv)
                        maxv = power_history[i];
                    if (power_history[i] < minv)
                        minv = power_history[i];
                }
                /* print header */
                /* adjust grid scale */
                if ((maxv - minv) > 50)
                    grid = 50;
                else
                    grid = 5;

                lcd_putsf(0, 0, "%s %d.%03dV", "Battery", power_history[0] / 1000,
                         power_history[0] % 1000);
                lcd_putsf(0, 1, "%d.%03d-%d.%03dV (%2dmV)",
                          minv / 1000, minv % 1000, maxv / 1000, maxv % 1000,
                          grid);

                i = 1;
                while ((y = (minv - (minv % grid)+i*grid)) < maxv)
                {
                    graph = ((y-minv)*BAT_YSPACE)/(maxv-minv);
                    graph = LCD_HEIGHT-1 - graph;

                    /* draw dotted horizontal grid line */
                    for (x=0; x<LCD_WIDTH;x=x+2)
                        lcd_drawpixel(x,graph);

                    i++;
                }

                x = 0;
                /* draw plot of power history
                 * skip empty entries
                 */
                for (i = BAT_LAST_VAL - 1; i > 0; i--)
                {
                    if (power_history[i] && power_history[i-1])
                    {
                        y1 = (power_history[i] - minv) * BAT_YSPACE /
                            (maxv - minv);
                        y1 = MIN(MAX(LCD_HEIGHT-1 - y1, BAT_TSPACE),
                                 LCD_HEIGHT-1);
                        y2 = (power_history[i-1] - minv) * BAT_YSPACE /
                            (maxv - minv);
                        y2 = MIN(MAX(LCD_HEIGHT-1 - y2, BAT_TSPACE),
                                 LCD_HEIGHT-1);

                        lcd_set_drawmode(DRMODE_SOLID);

                        /* make line thicker */
                        lcd_drawline(((x*LCD_WIDTH)/(BAT_LAST_VAL)),
                                     y1,
                                     (((x+1)*LCD_WIDTH)/(BAT_LAST_VAL)),
                                     y2);
                        lcd_drawline(((x*LCD_WIDTH)/(BAT_LAST_VAL))+1,
                                     y1+1,
                                     (((x+1)*LCD_WIDTH)/(BAT_LAST_VAL))+1,
                                     y2+1);
                        x++;
                    }
                }
                break;

            case 1: /* status: */
                lcd_putsf(0, 0, "Pwr status: %s",
                         charging_state() ? "charging" : "discharging");
                battery_read_info(&y, &z);
                if (y > 0)
                    lcd_putsf(0, 1, "%s: %d.%03d V (%d %%)", "Battery", y / 1000, y % 1000, z);
                else if (z > 0)
                    lcd_putsf(0, 1, "%s: %d %%", "Battery", z);
#if defined IPOD_VIDEO
                int usb_pwr  = (GPIOL_INPUT_VAL & 0x10)?true:false;
                int ext_pwr  = (GPIOL_INPUT_VAL & 0x08)?false:true;
                int dock     = (GPIOA_INPUT_VAL & 0x10)?true:false;
                int charging = (GPIOB_INPUT_VAL & 0x01)?false:true;
                int headphone= (GPIOA_INPUT_VAL & 0x80)?true:false;

                lcd_putsf(0, 3, "USB pwr:   %s",
                            usb_pwr ? "present" : "absent");
                lcd_putsf(0, 4, "EXT pwr:   %s",
                            ext_pwr ? "present" : "absent");
                lcd_putsf(0, 5, "%s:   %s", "Battery",
                    charging ? "charging" : (usb_pwr||ext_pwr) ? "charged" : "discharging");
                lcd_putsf(0, 6, "Dock mode: %s",
                         dock    ? "enabled" : "disabled");
                lcd_putsf(0, 7, "Headphone: %s",
                         headphone ? "connected" : "disconnected");
#ifdef IPOD_VIDEO
                if(probed_ramsize == 64)
                    x = (adc_read(ADC_4066_ISTAT) * 2400) / (1024 * 2);
                else
#endif
                    x = (adc_read(ADC_4066_ISTAT) * 2400) / (1024 * 3);
                lcd_putsf(0, 8, "Ibat: %d mA", x);
                lcd_putsf(0, 9, "Vbat * Ibat: %d mW", x * y / 1000);
#else
                lcd_putsf(0, 3, "Charger: %s",
                         charger_inserted() ? "present" : "absent");
                lcd_putsf(0, 4, "USB current limit: %d mA",
                          usb_charging_maxcurrent());
#endif /* target type */
                break;
            case 2: /* voltage deltas: */
                lcd_puts(0, 0, "Voltage deltas:");
                for (i = 0; i < POWER_HISTORY_LEN-1; i++) {
                    y = power_history[i] - power_history[i+1];
                    lcd_putsf(0, i+1, "-%d min: %c%d.%03d V", i,
                             (y < 0) ? '-' : ' ', ((y < 0) ? y * -1 : y) / 1000,
                             ((y < 0) ? y * -1 : y ) % 1000);
                }
                break;

            case 3: /* remaining time estimation: */

                lcd_putsf(0, 5, "Last PwrHist: %d.%03dV",
                    power_history[0] / 1000,
                    power_history[0] % 1000);

                lcd_putsf(0, 6, "%s level: %d%%", "Battery", battery_level());

                int time_left = battery_time();
                if (time_left >= 0)
                    lcd_putsf(0, 7, "Est. remain: %d m", time_left);
                else
                    lcd_puts(0, 7, "Estimation n/a");

#if (CONFIG_BATTERY_MEASURE & CURRENT_MEASURE)
                lcd_putsf(0, 8, "%s current: %d mA", "Battery", battery_current());
#endif
                break;
        }

        lcd_update();

        switch(get_action(CONTEXT_STD,HZ/2))
        {
            case ACTION_STD_PREV:
                if (view)
                    view--;
                break;

            case ACTION_STD_NEXT:
                if (view < 3)
                    view++;
                break;

            case ACTION_STD_CANCEL:
                lcd_setfont(FONT_UI);
                return false;

            case ACTION_STD_MENU:
                lcd_setfont(FONT_UI);
                return true;
        }
    }
    lcd_setfont(FONT_UI);
    return false;
}

#endif /* (CONFIG_BATTERY_MEASURE != 0) && !SIMULATOR */

/* The disk screens, from here to dbg_disk_info(): every one of them reads the
 * ATA driver, the partition table or S.M.A.R.T. directly. A simulator's
 * storage is the host filesystem and has none of that. */
#if (CONFIG_PLATFORM & PLATFORM_NATIVE)

#if CONFIG_STORAGE_HAS(ATA)
static int disk_callback(int btn, struct gui_synclist *lists)
{
    static const char atanums[] = { " 0 1 2 3 4 5 6" };

    (void)lists;
    int i;
    char buf[128];
    unsigned short* identify_info = ata_get_identify();
    bool timing_info_present = false;

    if (btn != ACTION_REDRAW)
        return btn;

    simplelist_reset_lines();

    for (i=0; i < 20; i++)
        ((unsigned short*)buf)[i]=htobe16(identify_info[i+27]);
    buf[40]=0;
    /* kill trailing space */
    for (i=39; i && buf[i]==' '; i--)
        buf[i] = 0;
    simplelist_addline("Model: %s", buf);
    for (i=0; i < 10; i++)
        ((unsigned short*)buf)[i]=htobe16(identify_info[i+10]);
    buf[20]=0;
    /* kill trailing space */
    for (i=19; i && buf[i]==' '; i--)
        buf[i] = 0;
    simplelist_addline("Serial number: %s", buf);
    for (i=0; i < 4; i++)
        ((unsigned short*)buf)[i]=htobe16(identify_info[i+23]);
    buf[8]=0;
    simplelist_addline(
             "Firmware: %s", buf);

    uint64_t total_sectors = (identify_info[61] << 16) | identify_info[60];
    if (identify_info[83] & 0x0400 && total_sectors == 0x0FFFFFFF)
        total_sectors = ((uint64_t)identify_info[103] << 48) |
                ((uint64_t)identify_info[102] << 32) |
                ((uint64_t)identify_info[101] << 16) |
                identify_info[100];

    uint32_t sector_size;

    /* Logical sector size > 512B ? */
    if ((identify_info[106] & 0xd000) == 0x5000) /* B14, B12 */
        sector_size = (identify_info[117] | (identify_info[118] << 16)) * 2;
    else
        sector_size = 512;

    total_sectors *= sector_size;   /* Convert to bytes */
    total_sectors /= (1024 * 1024); /* Convert to MB */

    simplelist_addline("Size: %lu MB", (unsigned long)total_sectors);
    simplelist_addline("Logical sector size: %lu B", sector_size);
#ifdef MAX_VIRT_SECTOR_SIZE
    simplelist_addline("Sector multiplier: %u", disk_get_sector_multiplier());
#endif

    if((identify_info[106] & 0xe000) == 0x6000) /* B14, B13 */
        sector_size *= BIT_N(identify_info[106] & 0x000f);
    simplelist_addline(
            "Physical sector size: %lu B", sector_size);


    simplelist_addline("SSD detected: %s", ata_disk_isssd() ? "yes" : "no");
    simplelist_addline(
             "Spinup time: %d ms", storage_spinup_time() * (1000/HZ));
    i = identify_info[82] & (1<<3);
    simplelist_addline(
             "Power mgmt: %s", i ? "enabled" : "unsupported");
    i = identify_info[83] & (1<<3);
    simplelist_addline(
             "Adv Power mgmt: %s", i ? "enabled" : "unsupported");
    i = identify_info[83] & (1<<9);
    simplelist_addline(
             "Noise mgmt: %s", i ? "enabled" : "unsupported");
    i = identify_info[85] & (1<<0);
    simplelist_addline(
             "SMART: %s", i ? "enabled" : "unsupported");
    simplelist_addline(
             "Flush cache: %s", identify_info[83] & (1<<13) ? "extended" : identify_info[83] & (1<<12) ? "standard" : identify_info[80] >= (1<<5) ? "ATA-5" : "unsupported");
    i = identify_info[82] & (1<<6);
    simplelist_addline(
             "Read-ahead: %s", i ? "enabled" : "unsupported");
    timing_info_present = identify_info[53] & (1<<1);
    if(timing_info_present) {
        simplelist_addline(
                 "PIO modes: 0 1 2%.*s%.*s",
                 (identify_info[64] & (1<<0)) << 1, &atanums[3*2],
                 (identify_info[64] & (1<<1))     , &atanums[4*2]);
    }
    else {
        simplelist_setline(
                 "No PIO mode info");
    }
    timing_info_present = identify_info[53] & (1<<1);
    if(timing_info_present) {
        simplelist_addline(
                 "Cycle times %dns/%dns",
                 identify_info[67],
                 identify_info[68] );
    } else {
        simplelist_setline(
                 "No timing info");
    }

    if (identify_info[63] & (1<<0)) {
        simplelist_addline(
                 "MDMA modes:%.*s%.*s%.*s",
                  (identify_info[63] & (1<<0)) << 1, &atanums[0*2],
                  (identify_info[63] & (1<<1))     , &atanums[1*2],
                  (identify_info[63] & (1<<2)) >> 1, &atanums[2*2]);
        simplelist_addline(
                 "MDMA Cycle times %dns/%dns",
                 identify_info[65],
                 identify_info[66] );
    }
    else {
        simplelist_setline(
                "No MDMA mode info");
    }
    if (identify_info[53] & (1<<2)) {
        simplelist_addline(
                 "UDMA modes:%.*s%.*s%.*s%.*s%.*s%.*s%.*s",
                 (identify_info[88] & (1<<0)) << 1, &atanums[0*2],
                 (identify_info[88] & (1<<1))     , &atanums[1*2],
                 (identify_info[88] & (1<<2)) >> 1, &atanums[2*2],
                 (identify_info[88] & (1<<3)) >> 2, &atanums[3*2],
                 (identify_info[88] & (1<<4)) >> 3, &atanums[4*2],
                 (identify_info[88] & (1<<5)) >> 4, &atanums[5*2],
                 (identify_info[88] & (1<<6)) >> 5, &atanums[6*2]);
    }
    else {
        simplelist_setline("No UDMA mode info");
    }
    timing_info_present = identify_info[53] & (1<<1);
    if(timing_info_present) {
        i = identify_info[49] & (1<<11);
        simplelist_addline(
            "IORDY support: %s", i ? "yes" : "no");
        i = identify_info[49] & (1<<10);
        simplelist_addline(
                "IORDY disable: %s", i ? "yes" : "no");
    } else {
        simplelist_setline("No timing info");
    }
    simplelist_addline(
             "Cluster size: %d bytes", volume_get_cluster_size(IF_MV(0)));
    i = ata_get_dma_mode();
    if (i == 0) {
        simplelist_setline("DMA not enabled");
    } else if (i == 0xff) {
        simplelist_setline("CE-ATA mode");
    } else {
        simplelist_addline(
                 "DMA mode: %s %c",
                (i & 0x40) ? "UDMA" : "MDMA",
                '0' + (i & 7));
    }
    i = identify_info[83] & (1 << 2);
    simplelist_addline(
            "CFA compatible: %s", i ? "yes" : "no");
    i = identify_info[0] & (1 << 6);
    simplelist_addline(
            "Fixed device: %s", i ? "yes" : "no");
    i = identify_info[0] & (1 << 7);
    simplelist_addline(
            "Removeable media: %s", i ? "yes" : "no");

    return btn;
}

static struct ata_smart_values smart_data STORAGE_ALIGN_ATTR;

static const char * ata_smart_get_attr_name(unsigned char id)
{
    if (id == 1)    return "Raw Read Error Rate";
    if (id == 2)    return "Throughput Performance";
    if (id == 3)    return "Spin-Up Time";
    if (id == 4)    return "Start/Stop Count";
    if (id == 5)    return "Reallocated Sector Count";
    if (id == 7)    return "Seek Error Rate";
    if (id == 8)    return "Seek Time Performance";
    if (id == 9)    return "Power-On Hours Count";
    if (id == 10)   return "Spin-Up Retry Count";
    if (id == 12)   return "Power Cycle Count";
    if (id == 191)  return "G-Sense Error Rate";
    if (id == 192)  return "Power-Off Retract Count";
    if (id == 193)  return "Load/Unload Cycle Count";
    if (id == 194)  return "HDA Temperature";
    if (id == 195)  return "Hardware ECC Recovered";
    if (id == 196)  return "Reallocated Event Count";
    if (id == 197)  return "Current Pending Sector Count";
    if (id == 198)  return "Uncorrectable Sector Count";
    if (id == 199)  return "UDMA CRC Error Count";
    if (id == 200)  return "Write Error Rate";
    if (id == 201)  return "TA Counter Detected";
    if (id == 220)  return "Disk Shift";
    if (id == 222)  return "Loaded Hours";
    if (id == 223)  return "Load/Unload Retry Count";
    if (id == 224)  return "Load Friction";
    if (id == 225)  return "Load Cycle Count";
    if (id == 226)  return "Load-In Time";
    if (id == 240)  return "Transfer Error Rate";   /* Fujitsu */
    return "Unknown Attribute";
};

static int ata_smart_get_attr_rawfmt(unsigned char id)
{
    if (id == 3)      /* Spin-up time */
        return RAWFMT_RAW16_OPT_AVG16;

    if (id == 5 ||    /* Reallocated sector count */
        id == 196)    /* Reallocated event count */
        return RAWFMT_RAW16_OPT_RAW16;

    if (id == 190 ||  /* Airflow Temperature */
        id == 194)    /* HDA Temperature */
        return RAWFMT_TEMPMINMAX;

    return RAWFMT_RAW48;
};

static int ata_smart_attr_to_string(
                struct ata_smart_attribute *attr, char *str, int size)
{
    uint16_t w[3]; /* 3 words to store 6 bytes of raw data */
    char buf[size]; /* temp string to store attribute data */
    int len, slen;
    int id = attr->id;

    if (id == 0)
        return 0; /* null attribute */

    /* align and convert raw data */
    memcpy(w, attr->raw, 6);
    w[0] = letoh16(w[0]);
    w[1] = letoh16(w[1]);
    w[2] = letoh16(w[2]);

    len = snprintf(buf, size, ": %u,%u ", attr->current, attr->worst);

    switch (ata_smart_get_attr_rawfmt(id))
    {
        case RAWFMT_RAW16_OPT_RAW16:
            len += snprintf(buf+len, size-len, "%u", w[0]);
            if ((w[1] || w[2]) && (len < size))
                len += snprintf(buf+len, size-len, " %u %u", w[1],w[2]);
            break;

        case RAWFMT_RAW16_OPT_AVG16:
            len += snprintf(buf+len, size-len, "%u", w[0]);
            if (w[1] && (len < size))
                len += snprintf(buf+len, size-len, " Avg: %u", w[1]);
            break;

        case RAWFMT_TEMPMINMAX:
            len += snprintf(buf+len, size-len, "%u -/+: %u/%u", w[0],w[1],w[2]);
            break;

        case RAWFMT_RAW48:
        default: {
            uint32_t tmp;
            memcpy(&tmp, w, sizeof(tmp));
            /* shows first 4 bytes of raw data as uint32 LE,
               and the ramaining 2 bytes as uint16 LE */
            len += snprintf(buf+len, size-len, "%lu", letoh32(tmp));
            if (w[2] && (len < size))
                len += snprintf(buf+len, size-len, " %u", w[2]);
            break;
        }
    }
    /* ignore trailing \0 when truncated */
    if (len >= size) len = size-1;

    /* fill return string; when max. size is exceded: first truncate
       attribute name, then attribute data and finally attribute id */
    slen = snprintf(str, size, "%d ", id);
    if (slen < size) {
        /* maximum space disponible for attribute name,
           including initial space separator */
        int name_sz = size - (slen + len);
        if (name_sz > 1) {
            len = snprintf(str+slen, name_sz, " %s",
                           ata_smart_get_attr_name(id));
            if (len >= name_sz) len = name_sz-1;
            slen += len;
        }

        strmemccpy(str+slen, buf, size-slen);
    }

    return 1; /* ok */
}

static bool ata_smart_dump(void)
{
    int fd;

    fd = creat("/smart_data.bin", 0666);
    if(fd >= 0)
    {
        write(fd, &smart_data, sizeof(struct ata_smart_values));
        close(fd);
    }

    fd = creat("/smart_data.txt", 0666);
    if(fd >= 0)
    {
        int i;
        char buf[128];
        for (i = 0; i < NUMBER_ATA_SMART_ATTRIBUTES; i++)
        {
            if (ata_smart_attr_to_string(
                    &smart_data.vendor_attributes[i], buf, sizeof(buf)))
            {
                write(fd, buf, strlen(buf));
                write(fd, "\n", 1);
            }
        }
        close(fd);
    }

    return false;
}

static int ata_smart_callback(int btn, struct gui_synclist *lists)
{
    (void)lists;
    static bool read_done = false;

    if (btn == ACTION_STD_CANCEL || btn == ACTION_STD_MENU)
    {
        read_done = false;
        return btn;
    }

    /* read S.M.A.R.T. data only on first redraw */
    if (!read_done)
    {
        int rc;
        memset(&smart_data, 0, sizeof(struct ata_smart_values));
        rc = ata_read_smart(&smart_data, ATA_SMART_READ_DATA);
        simplelist_reset_lines();
        if (rc == 0)
        {
            int i;
            char buf[SIMPLELIST_MAX_LINELENGTH];
            simplelist_setline("Id  Name:  Current,Worst  Raw");
            for (i = 0; i < NUMBER_ATA_SMART_ATTRIBUTES; i++)
            {
                if (ata_smart_attr_to_string(
                        &smart_data.vendor_attributes[i], buf, sizeof(buf)))
                {
                    simplelist_addline(buf);
                }
            }
        }
        else
        {
            simplelist_addline("ATA SMART error: %#x", rc);
        }
        read_done = true;
    }

    if (btn == ACTION_STD_CONTEXT)
    {
        splash(0, "Dumping data...");
        ata_smart_dump();
        splash(HZ, "SMART data dumped");
    }

    return btn;
}

static bool dbg_ata_smart(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "S.M.A.R.T. Data [CONTEXT to dump]", 1, NULL);
    info.action_callback = ata_smart_callback;
    info.scroll_all = true;
    return simplelist_show_list(&info);
}

static bool dbg_identify_info(void)
{
    int fd = creat("/identify_info.bin", 0666);
    if(fd >= 0)
    {
        const unsigned short *identify_info = ata_get_identify();
        /* this is a pointer to a driver buffer so we can't modify it */
        for (int i = 0; i < ATA_IDENTIFY_WORDS; ++i)
        {
            unsigned short word = swap16(identify_info[i]);
            write(fd, &word, 2);
        }
        close(fd);
    }
    return false;
}

static bool dbg_disk_info(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Disk Info", 1, NULL);
    info.action_callback = disk_callback;
    info.scroll_all = true;
    return simplelist_show_list(&info);
}
#endif /* CONFIG_STORAGE_HAS(ATA) */

#ifdef CPU_ARM
/* The firmware supplies the lines, so they stay beside the hardware they
 * read; refreshed twice a second for the ones that change. */
static int hw_info_callback(int action, struct gui_synclist *lists)
{
    (void)lists;
    simplelist_reset_lines();
    dbg_hw_info_lines(simplelist_addline, false);
    if (action == ACTION_NONE)
        action = ACTION_REDRAW;
    return action;
}

static bool dbg_hw_info_list(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Hardware info", 0, NULL);
    info.action_callback = hw_info_callback;
    info.timeout = HZ/2;
    simplelist_reset_lines();
    dbg_hw_info_lines(simplelist_addline, true);
    return simplelist_show_list(&info);
}
#endif /* CPU_ARM */

#endif /* CONFIG_PLATFORM & PLATFORM_NATIVE -- the disk screens */

static int dircache_callback(int btn, struct gui_synclist *lists)
{
    (void)lists;
    struct dircache_info info;
    dircache_get_info(&info);

    if (global_settings.dircache)
    {
        switch (btn)
        {
        case ACTION_STD_CONTEXT:
            splash(HZ/2, "Rebuilding cache");
            dircache_suspend();
            *(int *)lists->data = dircache_resume();
            /* Fallthrough */
        case ACTION_UNKNOWN:
            btn = ACTION_NONE;
            break;
    #ifdef DIRCACHE_DUMPSTER
        case ACTION_STD_OK:
            splash(0, "Dumping cache");
            dircache_dump();
            btn = ACTION_NONE;
            break;
    #endif /* DIRCACHE_DUMPSTER */
        case ACTION_STD_CANCEL:
        case ACTION_STD_MENU:
            if (*(int *)lists->data > 0 && info.status == DIRCACHE_SCANNING)
            {
                splash(HZ, ID2P(LANG_SCANNING_DISK));
                btn = ACTION_NONE;
            }
            break;
        }
    }

    simplelist_reset_lines();

    simplelist_addline("Cache status: %s", info.statusdesc);
    simplelist_addline("Last size: %zu B", info.last_size);
    simplelist_addline("Size: %zu B", info.size);
    unsigned int utilized = info.size ? 1000ull*info.sizeused / info.size : 0;
    simplelist_addline("Used: %zu B (%u.%u%%)", info.sizeused,
                       utilized / 10, utilized % 10);
    simplelist_addline("Limit: %zu B", info.size_limit);
    simplelist_addline("Reserve: %zu/%zu B", info.reserve_used, info.reserve);
    long ticks = ALIGN_UP(info.build_ticks, HZ / 10);
    simplelist_addline("Scanning took: %ld.%ld s",
                       ticks / HZ, (ticks*10 / HZ) % 10);
    simplelist_addline("Entry count: %u", info.entry_count);

    return btn;
}

static bool dbg_dircache_info(void)
{
    struct simplelist_info info;
    int syncbuild = 0;
    simplelist_info_init(&info, "Dircache Info", 0, &syncbuild);
    info.action_callback = dircache_callback;
    info.scroll_all = true;
    return simplelist_show_list(&info);
}


static int database_callback(int btn, struct gui_synclist *lists)
{
    (void)lists;
    struct tagcache_stat *stat = tagcache_get_stat();
    static bool synced = false;
    static int update_entries = 0;

    simplelist_reset_lines();

    simplelist_addline("Initialized: %s",
             stat->initialized ? "Yes" : "No");
    simplelist_addline("DB %s: %s", "Ready",
             stat->ready ? "Yes" : "No");
    simplelist_addline("DB Path: %s", stat->db_path);
    simplelist_addline("RAM Cache: %s",
             stat->ramcache ? "Yes" : "No");
    simplelist_addline("RAM: %d/%d B",
             stat->ramcache_used, stat->ramcache_allocated);
    simplelist_addline("Total entries: %d",
                       stat->total_entries);
    {
        int slots, found, missed;

        if (tagcache_path_index_info(&slots, &found, &missed))
            simplelist_addline("Path index: %d entries, %d found, %d missed",
                               slots, found, missed);
        else
            simplelist_addline("Path index: not loaded");
    }
    simplelist_setline("Progress:");
    simplelist_addline(" %d%% (%d entries)",
                       stat->progress, stat->processed_entries);
    simplelist_setline("Curfile:");
    simplelist_addline(" %s", stat->curentry ? stat->curentry : "---");
    simplelist_addline("Commit step: %d",
             stat->commit_step);
    simplelist_addline("Commit delayed: %s",
             stat->commit_delayed ? "Yes" : "No");

    simplelist_addline("Queue length: %d",
             stat->queue_length);

    if (synced)
    {
        synced = false;
        tagcache_screensync_event();
    }

    if (!btn && stat->curentry)
    {
        synced = true;
        if (update_entries <= stat->processed_entries)
        {
            update_entries = stat->processed_entries + 100;
            return ACTION_REDRAW;
        }
        return ACTION_NONE;
    }

    if (btn == ACTION_STD_CANCEL || btn == ACTION_STD_MENU)
    {
        update_entries = 0;
        tagcache_screensync_enable(false);
    }
    return btn;
}
/* What the last cable insertion did. Reads the record firmware/usb.c keeps;
 * see struct usb_insert_record for why each field is here.
 *
 * The driver-mask line names the stack's own driver ids, so this screen goes
 * where the stack goes -- a simulator has neither. */
#ifdef HAVE_USBSTACK
static int usb_info_callback(int btn, struct gui_synclist *lists)
{
    (void)lists;
    const struct usb_insert_record *r = usb_get_insert_record();

    simplelist_reset_lines();

    simplelist_addline("Last insert: %ld tick", r->tick);
    simplelist_addline("Mode wanted: %s",
                       r->usb_mode == USB_MODE_MASS_STORAGE ? "Mass storage" :
#ifdef USB_MODE_DRIVE_ONLY
                       r->usb_mode == USB_MODE_DRIVE_ONLY ? "Drive only" :
#endif
                       r->usb_mode == USB_MODE_NETWORK ? "Network" :
                       r->usb_mode == USB_MODE_AUTO ? "Automatic" :
                       "Charge");
    simplelist_addline("Buttons: %08x (mask %08x)",
                       (unsigned)r->btn_status, (unsigned)r->btn_ignore);
    simplelist_addline("  -> inverted: %s",
                       (r->btn_status & r->btn_ignore) ? "YES" : "no");
    simplelist_addline("Charge only: %s", r->power_only ? "YES" : "no");
    simplelist_addline("Host present: %s", usb_host_is_present() ? "Yes" : "No");

    const struct usb_drv_hw_info *hw = usb_drv_get_hw_info();
    simplelist_setline("Controller:");
    if (hw->nregs == 0)
        simplelist_addline("  not read yet (plug in once)");
    else
    {
        simplelist_addline("  can be host: %s (%d)",
                           hw->host_capable ? "YES" : "no", hw->host_units);
        for (int i = 0; i < hw->nregs; i++)
            simplelist_addline("  %s: %08lx", hw->regs[i].name,
                               (unsigned long)hw->regs[i].val);
    }

    simplelist_setline("Enumeration:");
    simplelist_addline("  bus resets: %d", r->bus_resets);
    simplelist_addline("  setups: %d (last req %02x)",
                       r->setups, (unsigned)r->last_setup);
    simplelist_addline("  set addr: %d", r->set_addr);
    simplelist_addline("  set config: %d (cfg %d)",
                       r->set_config, r->last_config);
    simplelist_addline("  drivers active: %02x err %02x",
                       (unsigned)r->drv_active, (unsigned)r->drv_error);
    simplelist_addline("   (storage=%02x hid=%02x audio=%02x)",
                       1 << USB_DRIVER_MASS_STORAGE,
#ifdef USB_ENABLE_HID
                       1 << USB_DRIVER_HID,
#else
                       0,
#endif
#ifdef USB_ENABLE_AUDIO
                       1 << USB_DRIVER_AUDIO
#else
                       0
#endif
                       );
    simplelist_addline("  wants disk: %s",
                       r->exclusive_required ? "Yes" : "No");

    simplelist_setline("Handover:");
    if (r->acks_expected < 0)
        simplelist_addline("  no broadcast sent");
    else
    {
        simplelist_addline("  acks expected: %d", r->acks_expected);
        simplelist_addline("  acks left: %d", r->acks_remaining);
        simplelist_addline("  broadcast at: %ld tick", r->broadcast_tick);
    }
    simplelist_addline("Storage given up: %s",
                       r->storage_handed_over ? "Yes" : "No");
#ifdef HAVE_USB_HOST_AUDIO
    const struct usb_dac_auto_record *d = usb_get_dac_auto_record();
    simplelist_addline("DAC auto: %s", d->step);
    simplelist_addline("  at %ld tick, resets %d, polls %d",
                       d->tick, d->bus_resets, d->polls);
#endif
    simplelist_addline("Now: %ld tick", current_tick);

    return btn;
}

static bool dbg_usb_info(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "USB Info", 0, NULL);
    info.action_callback = usb_info_callback;
    info.scroll_all = true;
    info.timeout = HZ/2;
    return simplelist_show_list(&info);
}

/* The USB log (usb_log.h), newest first, appended to USB_LOG_FILE for as long
 * as this screen is open. Open it before plugging in, or switch on Write
 * Debug Log under the USB settings to have the file kept without it. */
static int usb_log_callback(int btn, struct gui_synclist *lists)
{
    struct usb_log_entry e;
    char line[112];
    unsigned long head;
    (void)lists;

    usb_log_file_write();

    head = usb_log_head();
    simplelist_reset_lines();
    simplelist_addline("%lu entries, all in %s", head, USB_LOG_FILE);
    for (unsigned long i = 0; i < 30 && i < head; i++)
    {
        if (!usb_log_read(head - 1 - i, &e))
            break;
        usb_log_file_format(&e, line, sizeof line);
        simplelist_addline("%s", line);
    }
    return btn == ACTION_NONE ? ACTION_REDRAW : btn;
}

static bool dbg_usb_log(void)
{
    struct simplelist_info info;
    bool ret;

    usb_log_file_screen(true);
    simplelist_info_init(&info, "USB Log", 0, NULL);
    info.action_callback = usb_log_callback;
    info.scroll_all = true;
    info.timeout = HZ/10;
    ret = simplelist_show_list(&info);
    usb_log_file_screen(false);
    usb_log_file_write();
    return ret;
}

/* The enumerated device, one line per interface setting with its endpoints
 * on the same line. Endpoints read as address, type and max packet size;
 * "fb" marks an isochronous feedback endpoint. */
static void usb_host_probe_descriptors(const struct usb_drv_host_enum *e)
{
    static const char * const types[] = { "ctl", "iso", "bulk", "int" };
    const uint8_t *d = e->dev;
    char line[128];
    int len = 0;

    simplelist_addline("ID %02x%02x:%02x%02x  USB %x.%02x  ep0 %d",
                       d[9], d[8], d[11], d[10], d[3], d[2], d[7]);
    simplelist_addline("Maker: %s", e->manufacturer);
    simplelist_addline("Product: %s", e->product);
    simplelist_addline("Class %02x/%02x/%02x  configs %d",
                       d[4], d[5], d[6], d[17]);
    simplelist_addline("Config: %d of %d bytes, %d ifaces",
                       e->cfg_len, e->cfg_total,
                       e->cfg_len > 4 ? e->cfg[4] : 0);

    for (int i = 0; i + 2 <= e->cfg_len && e->cfg[i] >= 2; i += e->cfg[i])
    {
        const uint8_t *c = &e->cfg[i];
        if (i + c[0] > e->cfg_len)
            break;
        if (c[1] == USB_DT_INTERFACE && c[0] >= 9)
        {
            if (len)
                simplelist_addline("%s", line);
            len = snprintf(line, sizeof line, "IF%d.%d %02x/%02x/%02x",
                           c[2], c[3], c[5], c[6], c[7]);
        }
        else if (c[1] == USB_DT_ENDPOINT && c[0] >= 7 && len &&
                 len < (int)sizeof line)
        {
            len += snprintf(line + len, sizeof line - len, " %02x %s%s %d",
                            c[2], types[c[3] & 3],
                            ((c[3] >> 4) & 3) == 1 ? "fb" : "",
                            (c[4] | (c[5] << 8)) & 0x7ff);
        }
    }
    if (len)
        simplelist_addline("%s", line);
}

#ifdef HAVE_USB_HOST_AUDIO
/* Playback to the DAC. Feedback is the DAC's own rate, as it reports it. */
static void usb_host_probe_dac_lines(void)
{
    const struct usb_host_audio_status *a = usb_host_audio_get_status();
    struct usb_drv_host_iso_stats iso;

    usb_drv_host_iso_get_stats(&iso);
    simplelist_addline("DAC output (SELECT): %s", a->state);
    if (strcmp(a->state, "on") && strcmp(a->state, "off"))
        simplelist_addline("  control status %08lx",
                           (unsigned long)a->ctrl_status);
    if (a->alt == 0)
        return;
    simplelist_addline("  UAC%d IF%d.%d %dch %d/%d bit, clock %d", a->uac,
                       a->iface, a->alt,
                       a->channels, a->bits, a->subslot * 8, a->clock);
    simplelist_addline("  Rate: set %lu, reads %lu%s",
                       (unsigned long)a->rate_set,
                       (unsigned long)a->rate_read,
                       a->sending == USB_DSD_DOP ? ", DoP" :
                       a->sending >= USB_DSD_NATIVE ? ", native DSD" : "");
    simplelist_addline("  Volume: %d dB", a->gain_cb / 10);
    if (a->dac_volume)
        simplelist_addline("  DAC volume %d dB, samples %d dB",
                           a->dac_cb / 10, a->sample_cb / 10);
    else
        simplelist_addline("  No DAC volume, samples %d dB",
                           a->sample_cb / 10);
    simplelist_addline("  Feedback: %lu Hz (%u ok, %u bad) %08lx",
                       (unsigned long)(((uint64_t)iso.feedback * 8000) >> 16),
                       iso.fb_ok, iso.fb_bad, (unsigned long)iso.fb_raw);
    simplelist_addline("  Frames %u, underruns %u, errors %u",
                       iso.frames, iso.underruns, iso.errors);
}
#endif

/* The USB host probe: the controller turned round to be a host, and what
 * its root port sees. The port belongs to the probe from entry to exit, so
 * a cable does not start USB mode while this screen is open. */
static int usb_host_probe_callback(int btn, struct gui_synclist *lists)
{
    static const char * const lines[] = { "SE0", "J", "K", "SE1" };
    struct usb_drv_host_status st;
    (void)lists;

#ifdef HAVE_USB_HOST_AUDIO
    /* SELECT moves playback to the DAC and back, rather than leaving. A
     * stream the driver ended, the DAC unplugged, sends playback back too. */
    bool dac_on = !strcmp(usb_host_audio_get_status()->state, "on");
    struct usb_drv_host_iso_stats iso;
    usb_drv_host_iso_get_stats(&iso);
    if (dac_on && !iso.running)
        usb_host_stream(false);
    else if (btn == ACTION_STD_OK)
        usb_host_stream(!dac_on);
    if (btn == ACTION_STD_OK)
        btn = ACTION_REDRAW;
#endif

    usb_drv_host_poll(&st);
    simplelist_reset_lines();
    if (!st.active)
    {
        simplelist_addline("Starting...");
        return btn == ACTION_NONE ? ACTION_REDRAW : btn;
    }

    simplelist_addline("Host mode: %s", st.host_mode ? "Yes" : "NO");
    simplelist_addline("VBUS: %s", st.vbus ? "Yes" : "no");
    simplelist_addline("Connected: %s", st.connected ? "YES" : "no");
    simplelist_addline("Enabled: %s", st.enabled ? "YES" : "no");
    simplelist_addline("Speed: %s", st.speed);
    simplelist_addline("Line: %s", lines[st.line & 3]);
    simplelist_addline("Resets: %d", st.resets);

    const struct usb_drv_host_enum *e = usb_host_get_enum();
    if (e->hub_ports)
        simplelist_addline("Hub %04x:%04x, %d ports, TT %d: port %d",
                           e->hub_vid, e->hub_pid, e->hub_ports, e->hub_tt,
                           e->hub_port);
#ifdef HAVE_USB_HOST_AUDIO
    if (e->result == 1)
        usb_host_probe_dac_lines();
#endif
    if (e->result == 1)
        usb_host_probe_descriptors(e);
    else
    {
        if (e->result < 0)
        {
            simplelist_addline("Enumerate FAILED: %s", e->step);
            simplelist_addline("  status %08lx", (unsigned long)e->token);
        }
        for (int i = 0; i < st.nregs; i++)
            simplelist_addline("%s: %08lx", st.regs[i].name,
                               (unsigned long)st.regs[i].val);
    }
    return btn == ACTION_NONE ? ACTION_REDRAW : btn;
}

static bool dbg_usb_host_probe(void)
{
    struct simplelist_info info;
    bool ret;

    usb_set_host_probe(true);
    simplelist_info_init(&info, "USB Host Probe", 0, NULL);
    info.action_callback = usb_host_probe_callback;
    info.scroll_all = true;
    info.timeout = HZ/2;
    ret = simplelist_show_list(&info);
#ifdef HAVE_USB_HOST_AUDIO
    /* Playback to the DAC outlives the screen, so the rest of the player
     * can be used: the port stays a host until SELECT here turns the
     * output off or the DAC is unplugged. */
    if (!strcmp(usb_host_audio_get_status()->state, "on"))
        return ret;
#endif
    usb_set_host_probe(false);
    return ret;
}

#endif /* HAVE_USBSTACK */

/* The guest table (database/db_featured.c): what a build finds, and how long
 * it takes.
 *
 * Timed because the case for rebuilding it at every entry to Music rather
 * than persisting it rests on the crawl being fast, and nothing else measures
 * that. The sizes are reported beside it because they are a guess too: the
 * table is a set of fixed arrays, what does not fit is dropped without a
 * word, and this screen is the only thing that says so. A library that has
 * grown past one of them looks exactly like a library with fewer guests. */
static bool dbg_featured(void)
{
    struct simplelist_info info;
    struct db_featured_stats st;
    long tick;
    int n, shown;

    if (!global_settings.featured_artists)
    {
        splash(HZ * 3, "Off: Settings > Library > Music");
        return false;
    }
    if (!tagcache_is_in_ram())
    {
        splash(HZ * 3, "Needs the database loaded to RAM");
        return false;
    }

    splash(0, "Reading credits...");
    tick = current_tick;
    if (!db_featured_build())
    {
        splash(HZ * 3, "Database busy");
        return false;
    }
    tick = current_tick - tick;

    db_featured_get_stats(&st);
    n = db_featured_count();

    /* info_init resets the line count, so it has to come before the lines
     * rather than after them. */
    simplelist_info_init(&info, "Featured artists", 0, NULL);
    info.scroll_all = true;
    simplelist_reset_lines();

    /* Going over SIMPLELIST_MAX_LINES wraps the count to zero and shows an
     * empty screen -- hence the ceiling on the names. */
    simplelist_addline("Build %ld ms%s", tick * 1000 / HZ,
                       st.truncated ? " TRUNCATED" : "");
    simplelist_addline("%d titles, %d album artists", st.titles, st.artists);
    simplelist_addline("%d guests/%d, %d tracks/%d",
                       n, DB_FEATURED_GUEST_MAX, st.tracks,
                       DB_FEATURED_PAIR_MAX);
    simplelist_addline("Names %d/%d B", st.arena_used, DB_FEATURED_ARENA);

    shown = MIN(n, 24);
    for (int i = 0; i < shown; i++)
        simplelist_addline("%s (%d)", db_featured_name(i),
                           db_featured_track_count(i));
    if (shown < n)
        simplelist_addline("... and %d more", n - shown);

    return simplelist_show_list(&info);
}

/* Split Album Artists' table (database/db_names.c), for the guest table's
 * reason: its sizes are fixed, and a joint string that does not fit stays
 * one artist without a word anywhere else. */
static bool dbg_split_artists(void)
{
    struct simplelist_info info;
    struct db_names_stats st;
    int n, shown;

    if (!global_settings.split_album_artists)
    {
        splash(HZ * 3, "Off: Settings > Library > Music");
        return false;
    }
    if (!tagcache_is_in_ram())
    {
        splash(HZ * 3, "Needs the database loaded to RAM");
        return false;
    }

    db_names_ensure();
    db_names_get_stats(&st);
    n = db_names_count();

    simplelist_info_init(&info, "Split album artists", 0, NULL);
    info.scroll_all = true;
    simplelist_reset_lines();

    simplelist_addline("Build %ld ms%s", st.build_ticks * 1000 / HZ,
                       st.truncated ? " TRUNCATED" : "");
    simplelist_addline("Joint strings %d/%d", st.joints, DB_NAMES_JOINTS_MAX);
    simplelist_addline("Artists %d/%d, links %d/%d", st.parts,
                       DB_NAMES_PARTS_MAX, st.links, DB_NAMES_LINKS_MAX);
    simplelist_addline("Names %d/%d B", st.arena_used, DB_NAMES_ARENA);

    shown = MIN(n, 24);
    for (int i = 0; i < shown; i++)
        simplelist_addline("%s%s", db_names_name(i),
                           db_names_own_seek(i) < 0 ? " (joint only)" : "");
    if (shown < n)
        simplelist_addline("... and %d more", n - shown);

    return simplelist_show_list(&info);
}

static bool dbg_tagcache_info(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Database Info", 0, NULL);
    info.action_callback = database_callback;
    info.scroll_all = true;

    /* Don't do nonblock here, must give enough processing time
       for tagcache thread. */
    /* info.timeout = TIMEOUT_NOBLOCK; */
    info.timeout = 1;
    tagcache_screensync_enable(true);
    /* Off however the list is left -- SELECT and a USB connect leave it too,
     * past the callback -- or the next scan waits for this screen for ever. */
    bool ret = simplelist_show_list(&info);
    tagcache_screensync_enable(false);
    return ret;
}

extern bool do_screendump_instead_of_usb;

static bool dbg_screendump(void)
{
    do_screendump_instead_of_usb = !do_screendump_instead_of_usb;
    splashf(HZ, "Screendump %sabled", do_screendump_instead_of_usb?"en":"dis");
    return false;
}

extern bool write_metadata_log;

static bool dbg_metadatalog(void)
{
    write_metadata_log = !write_metadata_log;
    debug_log_apply();
    splashf(HZ, "Metadata log %sabled", write_metadata_log ? "en" : "dis");
    return false;
}


/* The click wheel's own driver state. A simulator sends button events from a
 * keyboard and has no wheel to instrument, and the mini 1G's wheel driver
 * keeps none of it. */
#if !defined(SIMULATOR) && (CONFIG_KEYPAD == IPOD_4G_PAD) && !defined(IPOD_MINI)
extern bool wheel_is_touched;
extern int old_wheel_value;
extern int new_wheel_value;
extern int wheel_delta;
extern unsigned int accumulated_wheel_delta;
extern unsigned int wheel_velocity;

/* Turning the wheel also moves the selection, which is harmless: every line
 * fits on the screen. */
static int scrollwheel_callback(int action, struct gui_synclist *lists)
{
    (void)lists;
    simplelist_reset_lines();
    simplelist_addline("wheel touched: %s", wheel_is_touched ? "yes" : "no");
    simplelist_addline("new position: %d", new_wheel_value);
    simplelist_addline("old position: %d", old_wheel_value);
    simplelist_addline("wheel delta: %d", wheel_delta);
    simplelist_addline("accumulated delta: %u", accumulated_wheel_delta);
    simplelist_addline("velocity: %u deg/s", wheel_velocity);
    simplelist_addline("accel. speed: %d",
            button_apply_acceleration((1<<31)|(1<<24)|wheel_velocity));
    if (action == ACTION_NONE)
        action = ACTION_REDRAW;
    return action;
}

static bool dbg_scrollwheel(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Click wheel", 0, NULL);
    info.action_callback = scrollwheel_callback;
    scrollwheel_callback(ACTION_REDRAW, NULL);
    return simplelist_show_list(&info);
}
#endif /* !SIMULATOR -- the scroll wheel */

/* The earphone remote's registers, from the polling thread's own reads (see
 * mikey_scope in button.h). Values on top, eight to a line with "--" for a
 * NAK, each over the OR of every value it has held since the last clear;
 * then the changes, newest first. Every change is also appended to
 * mikey.log while the screen is open. Long SELECT clears the OR. */
#if defined(HAVE_MIKEY_REMOTE) && !defined(SIMULATOR)
static struct {
    long opened;
    unsigned long written;      /* log entries already in the file */
} mikey_dbg;

static void mikey_dbg_out(char *buf, size_t size, unsigned char out)
{
    snprintf(buf, size, "%s%s%s%s%s%s",
             out ? "" : "none",
             (out & MIKEY_OUT_PLAY) ? "play " : "",
             (out & MIKEY_OUT_NEXT) ? "next " : "",
             (out & MIKEY_OUT_PREV) ? "prev " : "",
             (out & MIKEY_OUT_VOLUP) ? "vol+ " : "",
             (out & MIKEY_OUT_VOLDN) ? "vol- " : "");
}

static void mikey_dbg_change(char *buf, size_t size,
                             const struct mikey_scope_change *c)
{
    long t = c->tick - mikey_dbg.opened;
    if (c->reg == MIKEY_SCOPE_OUT)
    {
        char out[32];
        mikey_dbg_out(out, sizeof out, c->to);
        snprintf(buf, size, "%4ld.%02lds out %s",
                 t / HZ, t % HZ * 100 / HZ, out);
    }
    else
        snprintf(buf, size, "%4ld.%02lds r%02x %02x>%02x",
                 t / HZ, t % HZ * 100 / HZ, c->reg, c->from, c->to);
}

static void mikey_dbg_regs(char *buf, size_t size, const char *label,
                           const unsigned char *v, unsigned long nak, int base)
{
    int n = snprintf(buf, size, "%s %02x:", label, base);
    for (int r = base; r < base + 8 && n < (int)size; r++)
        n += snprintf(buf + n, size - n, (nak & (1ul << r)) ? " --" : " %02x",
                      v[r]);
}

/* Appends the changes logged since the last call. The ring holds only the
 * last MIKEY_SCOPE_LOG, so anything older is counted rather than written. */
static void mikey_dbg_write(void)
{
    const struct mikey_scope *s = mikey_scope_get();
    unsigned long head = s->head;
    char line[64];
    int fd;

    if (mikey_dbg.written == head)
        return;
    fd = debug_log_open(DEBUG_LOG_MIKEY);
    if (fd < 0)
        return;
    if (head - mikey_dbg.written > MIKEY_SCOPE_LOG)
    {
        debug_log_lost(DEBUG_LOG_MIKEY, fd,
                       head - mikey_dbg.written - MIKEY_SCOPE_LOG, NULL);
        mikey_dbg.written = head - MIKEY_SCOPE_LOG;
    }
    for (; mikey_dbg.written < head; mikey_dbg.written++)
    {
        mikey_dbg_change(line, sizeof line,
                         &s->log[mikey_dbg.written % MIKEY_SCOPE_LOG]);
        fdprintf(fd, "%s\n", line);
    }
    debug_log_close(DEBUG_LOG_MIKEY, fd);
}

static int mikey_dbg_callback(int action, struct gui_synclist *lists)
{
    const struct mikey_scope *s = mikey_scope_get();
    unsigned long head = s->head;
    char line[64];
    (void)lists;

    if (action == ACTION_STD_CONTEXT)
    {
        mikey_scope_clear();
        action = ACTION_REDRAW;
    }
    mikey_dbg_write();

    simplelist_reset_lines();
    simplelist_addline("jack %d  sweep %ld ms  %lu changes",
                       headphones_inserted() ? 1 : 0,
                       s->sweep_ticks * 1000 / HZ, head);
    for (int base = 0; base < MIKEY_SCOPE_REGS; base += 8)
    {
        mikey_dbg_regs(line, sizeof line, "now ", s->regs, s->nak, base);
        simplelist_addline("%s", line);
        mikey_dbg_regs(line, sizeof line, "seen", s->seen, 0, base);
        simplelist_addline("%s", line);
    }
    mikey_dbg_out(line, sizeof line, s->out);
    simplelist_addline("reporting: %s", line);
    for (unsigned long i = 0; i < 20 && i < head; i++)
    {
        mikey_dbg_change(line, sizeof line,
                         &s->log[(head - 1 - i) % MIKEY_SCOPE_LOG]);
        simplelist_addline("%s", line);
    }

    return action == ACTION_NONE ? ACTION_REDRAW : action;
}

static bool dbg_mikey(void)
{
    struct simplelist_info info;
    bool ret;

    mikey_dbg.opened = current_tick;
    mikey_dbg.written = mikey_scope_get()->head;
    /* Times are from this header's tick; changes from the values before */
    debug_log_header(DEBUG_LOG_MIKEY, "opened");
    mikey_scope_clear();
    mikey_scope_enable(true);

    simplelist_info_init(&info, "Mikey remote", 0, NULL);
    info.action_callback = mikey_dbg_callback;
    info.scroll_all = true;
    info.timeout = HZ/10;
    ret = simplelist_show_list(&info);

    mikey_scope_enable(false);
    mikey_dbg_write();
    return ret;
}
#endif /* HAVE_MIKEY_REMOTE && !SIMULATOR */

#ifdef USB_ENABLE_AUDIO
static int dbg_usb_audio_cb(int action, struct gui_synclist *lists)
{
    (void)lists;
    simplelist_reset_lines();
    simplelist_addline("%sabled", usb_core_driver_enabled(USB_DRIVER_AUDIO)?"En":"Dis");
    simplelist_addline("%sPlaying", usb_audio_get_playing()?"":"Not ");
    simplelist_addline("iface: %d alt: %d", usb_audio_get_main_intf(), usb_audio_get_alt_intf());
    simplelist_addline("out ep: 0x%X in ep: 0x%X", usb_audio_get_out_ep(), usb_audio_get_in_ep());
    simplelist_addline("Volume: %d", usb_audio_get_cur_volume());
    simplelist_addline("Sink Frequency: %lu", usb_audio_get_playback_sampling_frequency());
    simplelist_addline("Frames dropped: %d", usb_audio_get_frames_dropped());
    simplelist_addline("Buffers filled: %f", (double)usb_audio_get_prebuffering_avg()/(1<<16)); /* convert from 16.16 fixed to float */
    simplelist_addline("Min: %d / Max: %d", usb_audio_get_prebuffering_maxmin(false), usb_audio_get_prebuffering_maxmin(true));
    simplelist_addline("Samples used per Frame: %f", (double)usb_audio_get_samplesperframe()/(1<<16)); /* convert from 16.16 fixed to float */
    simplelist_addline("Samples received per frame: %f", (double)usb_audio_get_samples_rx_perframe()/(1<<16)); /* convert from 16.16 fixed to float */
    simplelist_addline("Samples diff: %f", (double)(usb_audio_get_samplesperframe()-usb_audio_get_samples_rx_perframe())/(1<<16)); /* convert from 16.16 fixed to float */
    simplelist_addline("%s", usb_audio_get_underflow()?"UNDERFLOW!":" ");
    simplelist_addline("%s", usb_audio_get_overflow()?"OVERFLOW!":" ");
    simplelist_addline("%s", usb_audio_get_alloc_failed()?"ALLOC FAILED!":" ");
    if (action == ACTION_NONE)
    {
        action = ACTION_REDRAW;
    }
    return action;
}
static bool dbg_usb_audio(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "USB Audio", 0, NULL);
    info.scroll_all = true;
    info.action_callback = dbg_usb_audio_cb;
    return simplelist_show_list(&info);
}
#endif /* USB_ENABLE_AUDIO */



#if defined(IPOD_6G) && !defined(SIMULATOR)
static bool dbg_syscfg(void) {
    struct simplelist_info info;
    struct SysCfg syscfg;

    simplelist_info_init(&info, "SysCfg NOR contents", 0, NULL);
    simplelist_reset_lines();

    const ssize_t result = syscfg_read(&syscfg);

    if (result == -1) {
        simplelist_setline("SCfg magic not found");
        return simplelist_show_list(&info);
    }

    simplelist_addline("Total size: %lu bytes, %lu entries", syscfg.header.size, syscfg.header.num_entries);

    if (result > 0) {
        simplelist_addline("Wrong size: expected %ld, got %lu", result, syscfg.header.size);
        return simplelist_show_list(&info);
    }

    if (syscfg.header.num_entries > SYSCFG_MAX_ENTRIES) {
        simplelist_addline("Too many entries, showing only first %u", SYSCFG_MAX_ENTRIES);
    }

    const size_t syscfg_num_entries = MIN(syscfg.header.num_entries, SYSCFG_MAX_ENTRIES);

    for (size_t i = 0; i < syscfg_num_entries; i++) {
        const struct SysCfgEntry* entry = &syscfg.entries[i];
        const char* tag = (char *)&entry->tag;
        const uint32_t* data32 = (uint32_t *)entry->data;

        switch (entry->tag) {
            case SYSCFG_TAG_SRNM:
                simplelist_addline("Serial number (SrNm): %s", entry->data);
                break;
            case SYSCFG_TAG_FWID:
                simplelist_addline("Firmware ID (FwId): %07lX", data32[1] & 0x0FFFFFFF);
                break;
            case SYSCFG_TAG_HWID:
                simplelist_addline("Hardware ID (HwId): %08lX", data32[0]);
                break;
            case SYSCFG_TAG_HWVR:
                simplelist_addline("Hardware version (HwVr): %06lX", data32[1]);
                break;
            case SYSCFG_TAG_CODC:
                simplelist_addline("Codec (Codc): %s", entry->data);
                break;
            case SYSCFG_TAG_SWVR:
                simplelist_addline("Software version (SwVr): %s", entry->data);
                break;
            case SYSCFG_TAG_MLBN:
                simplelist_addline("Logic board serial number (MLBN): %s", entry->data);
                break;
            case SYSCFG_TAG_MODN:
                simplelist_addline("Model number (Mod#): %s", entry->data);
                break;
            case SYSCFG_TAG_REGN:
                simplelist_addline("Sales region (Regn): %08lX %08lX", data32[0], data32[1]);
                break;
            default:
                simplelist_addline("%c%c%c%c: %08lX %08lX %08lX %08lX",
                    tag[3], tag[2], tag[1], tag[0],
                    data32[0], data32[1], data32[2], data32[3]
                );
                break;
        }
    }

    return simplelist_show_list(&info);
}

#define FLASH_PAGES (FLASH_SIZE >> 12)
#define FLASH_PAGE_SIZE (FLASH_SIZE >> 8)

static bool dbg_bootflash_dump(void) {
    splash(HZ, "Please wait...");

    int fd;

    fd = creat("/bootflash.bin", 0666);

    if (fd < 0)
    {
        splash(HZ * 3, "Error opening file");
        return false;
    }

    uint8_t page[FLASH_PAGE_SIZE];
    bootflash_init(SPI_PORT);

    for (int i = 0; i < FLASH_PAGES; i++) {
        bootflash_read(SPI_PORT, i << 12, FLASH_PAGE_SIZE, page);
        write(fd, page, FLASH_PAGE_SIZE);
    }

    bootflash_close(SPI_PORT);
    close(fd);
    splash(HZ * 3, "Dump saved to /bootflash.bin");

    return false;
}
#endif


#if defined(EROS_QN) && !defined(SIMULATOR)
/* What the firmware found at boot: the board's revision and which DAC, PMU
 * and LCD it has, which tell the H2's revisions apart */
static bool dbg_device_data(void)
{
    struct simplelist_info info;

    simplelist_info_init(&info, "Device data", 0, NULL);
    info.scroll_all = true;
    simplelist_reset_lines();

    simplelist_addline("Hardware Revision: %d", (int)device_data.hw_rev);
    simplelist_addline("DAC type: %s",
                       es9018k2m_present_flag ? "ES9018K2M" : "PCM5102A");
    simplelist_addline("PMU Type: %s",
                       eros_qn_pmu_type == EROS_QN_PMU_AXP192 ? "AXP192" :
                       eros_qn_pmu_type == EROS_QN_PMU_AXP2101 ? "AXP2101" :
                       "unknown!");
    simplelist_addline("LCD autodetected: %s",
                       eros_qn_lcd_autodetected ? "yes" : "no");
    simplelist_addline("LCD ID: %06lx", (unsigned long)eros_qn_lcd_id);
    simplelist_addline("LCD ID4: %06lx", (unsigned long)eros_qn_lcd_id4);
    for (int i = 0; i < 4; ++i)
        simplelist_addline("GPIO_%c: %08lx", "ABCD"[i],
                           (unsigned long)(REG_GPIO_PIN(i) & REG_GPIO_PAT1(i) &
                                           REG_GPIO_MSK(i) &
                                           ~REG_GPIO_INT(i)));
    simplelist_addline("Struct Ver: %d", (int)device_data.version);

    return simplelist_show_list(&info);
}
#endif

#ifdef HAVE_OUTPUT_SOUND
/* The sound settings, their menus and Signal Path act as though a USB DAC
 * or a dock were playing, while the sound stays where it is: Off and Own
 * can then be heard on headphones, and checked in the simulator */
static bool dbg_pretend_output(void)
{
    /* In enum output_sound_to's order */
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
    MENUITEM_STRINGLIST(menu, "Pretend output", NULL,
                        "Nothing (real output)", "USB DAC", "Dock or car",
                        "Bluetooth");
    const int last = OUTPUT_TO_BLUETOOTH;
#else
    MENUITEM_STRINGLIST(menu, "Pretend output", NULL,
                        "Nothing (real output)", "USB DAC", "Dock or car");
    const int last = OUTPUT_TO_DOCK;
#endif
    int sel = output_sound_pretending();
    int choice = do_menu(&menu, &sel, NULL, false);

    if (choice == MENU_ATTACHED_USB || choice == GO_TO_ROOT)
        return true;
    if (choice >= OUTPUT_TO_HEADPHONES && choice <= last)
        output_sound_pretend(choice);
    return false;
}
#endif

/** The menu **/
/* Grouped, in this order: playback, library, display, accessories, hardware.
 * A saved shortcut names its screen by desc, so renaming one strands it. */
static const struct {
    unsigned char *desc; /* string or ID */
    /* True if the screen was left for the root menu -- MENU, or a USB
     * attach. menu_action_callback() takes this list out with it. */
    bool (*function) (void);
    /* Draws on the LCD rather than putting up a list. */
    bool lcd;
    /* Flipped by function; its state is shown after desc. */
    bool *toggle;
} menuitems[] = {
        { "Threads", dbg_os, false, NULL },
#if defined(CPU_PP502x) || CONFIG_CPU == S5L8702
        { "Deadlock test", dbg_deadlock_test, false, NULL },
#endif
#ifdef __linux__
        { "View CPU stats", dbg_cpuinfo, false, NULL },
#endif
        { "Buffers and CPU", dbg_buffering_thread, false, NULL },
        { "Beat analysis", beat_debug_screen, true, NULL },
        { "Sound probe", probe_debug_screen, false, NULL },
#if NUM_CORES > 1 && (CONFIG_PLATFORM & PLATFORM_NATIVE)
        { "Codec on COP Check", codec_cop_check_screen, false, NULL },
#endif
#ifdef PM_DEBUG
        { "pm histogram", peak_meter_histogram, true, NULL },
#endif /* PM_DEBUG */
#ifdef BUFLIB_DEBUG_PRINT
        { "View buflib allocs", dbg_buflib_allocs, false, NULL },
#endif

        { "Database", dbg_tagcache_info, false, NULL },
        { "Directory cache", dbg_dircache_info, false, NULL },
#if defined(HAVE_ATA_POWER_OFF) && (CONFIG_PLATFORM & PLATFORM_NATIVE)
        { "Storage wake test", wake_test_screen, true, NULL },
#endif
        { "Featured artists", dbg_featured, false, NULL },
        { "Split album artists", dbg_split_artists, false, NULL },
        { "Metadata log", dbg_metadatalog, false, &write_metadata_log },

        { "Skin memory", dbg_skin_engine, false, NULL },
        { "Screendump on USB", dbg_screendump, false,
          &do_screendump_instead_of_usb },
#ifdef HAVE_BCMFW_VIDEO
        { "BCM carousel bench", bcm_carousel_bench_screen, true, NULL },
#endif
#ifdef HAVE_LCD_SHADOW_GREY
        { "LCD lab", lcd_lab_screen, true, NULL },
#endif
#ifdef HAVE_LCD_PHOTO_LAB
        { "LCD lab", photo_lab_screen, true, NULL },
#endif

#ifdef HAVE_USBSTACK
        { "USB info", dbg_usb_info, false, NULL },
        { "USB log", dbg_usb_log, false, NULL },
        { "USB host probe", dbg_usb_host_probe, false, NULL },
#endif
#ifdef HAVE_USB_HOST
        { "USB HID probe", hid_probe_screen, false, NULL },
#endif
#ifdef HAVE_USB_HOST_AUDIO
        { "DSD Output", dsd_output_screen, false, NULL },
#endif
#if defined(USB_ENABLE_AUDIO)
        { "USB sound card", dbg_usb_audio, false, NULL },
#endif
#ifdef IPOD_ACCESSORY_PROTOCOL
        { "Serial iAP", dbg_iap, false, NULL },
#endif
#ifdef HAVE_BLUETOOTH
        { "Bluetooth", bt_heap_info, false, NULL },
#endif
#ifdef HAVE_OUTPUT_SOUND
        { "Pretend output", dbg_pretend_output, false, NULL },
#endif

#if (CONFIG_BATTERY_MEASURE != 0) && !defined(SIMULATOR)
        { "Battery", view_battery, true, NULL },
#endif
#if !defined(SIMULATOR) && (CONFIG_KEYPAD == IPOD_4G_PAD) && !defined(IPOD_MINI)
        { "Click wheel", dbg_scrollwheel, false, NULL },
#endif
#if defined(HAVE_MIKEY_REMOTE) && !defined(SIMULATOR)
        { "Mikey remote", dbg_mikey, false, NULL },
#endif
/* Every one of these reads the ATA driver or the partition table. Guarding
 * the entries is enough -- the screens themselves are static and the compiler
 * drops them once nothing names them. */
#if (CONFIG_PLATFORM & PLATFORM_NATIVE)
#if CONFIG_STORAGE_HAS(ATA)
        { "Disk info", dbg_disk_info, false, NULL },
#endif
        { "Partitions", dbg_partitions, false, NULL },
#if CONFIG_STORAGE_HAS(ATA)
        { "S.M.A.R.T.", dbg_ata_smart, false, NULL },
        { "Dump ATA identify", dbg_identify_info, false, NULL },
#endif
#ifdef CPU_ARM
        { "Hardware info", dbg_hw_info_list, false, NULL },
#else
        { "Hardware info", dbg_hw_info, false, NULL },
#endif
#endif
#if defined(EROS_QN) && !defined(SIMULATOR)
        { "Device data", dbg_device_data, false, NULL },
#endif
#if defined(IPOD_6G) && !defined(SIMULATOR)
        { "SysCfg", dbg_syscfg, false, NULL },
        { "Dump boot flash", dbg_bootflash_dump, false, NULL },
#endif
#ifdef ROCKBOX_HAS_LOGF
        { "Log file", log_viewer_show, true, NULL },
        { "Dump log file", log_viewer_dump, false, NULL },
#endif
};

/* A list screen keeps the theme. One that draws on the LCD gets the whole
 * screen in fixed black on white, since the theme's colours can leave its
 * text unreadable. */
static bool run_item(int i)
{
    struct viewport vp;
    unsigned fg, bg;
    bool to_root;

    if (!menuitems[i].lcd)
        return menuitems[i].function();

    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);
    lcd_set_backdrop(NULL);
    fg = lcd_get_foreground();
    bg = lcd_get_background();
    lcd_set_foreground(LCD_BLACK);
    lcd_set_background(LCD_WHITE);

    to_root = menuitems[i].function();

    lcd_set_foreground(fg);
    lcd_set_background(bg);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
    return to_root;
}

static int menu_action_callback(int btn, struct gui_synclist *lists)
{
    int selection = gui_synclist_get_sel_pos(lists);
    if (btn == ACTION_STD_OK)
    {
        /* A screen returns true when it was left for the root menu -- MENU, or
         * a USB attach. Handing that back as ACTION_STD_MENU takes this list
         * out with it rather than redrawing underneath. */
        btn = run_item(selection) ? ACTION_STD_MENU : ACTION_REDRAW;
    }
    else if (btn == ACTION_STD_CONTEXT)
    {
        MENUITEM_STRINGLIST(menu_items, "Debug", NULL, ID2P(LANG_ADD_TO_FAVES));
        if (do_menu(&menu_items, NULL, NULL, false) == 0)
            shortcuts_add(SHORTCUT_DEBUGITEM, menuitems[selection].desc);
        return ACTION_STD_CANCEL;
    }
    return btn;
}

static const char* menu_get_name(int item, void * data,
                                    char *buffer, size_t buffer_len)
{
    (void)data;
    if (!menuitems[item].toggle)
        return menuitems[item].desc;
    snprintf(buffer, buffer_len, "%s: %s", menuitems[item].desc,
             *menuitems[item].toggle ? "on" : "off");
    return buffer;
}

static int menu_get_talk(int item, void *data)
{
    (void)data;
    if (global_settings.talk_menu && menuitems[item].desc)
    {
        talk_number(item + 1, true);
        talk_id(VOICE_PAUSE, true);
        talk_name(menuitems[item].desc, true);
     }
    return 0;
}

int debug_menu(void)
{
    struct simplelist_info info;

    simplelist_info_init(&info, "Debug", ARRAYLEN(menuitems), NULL);
    info.action_callback = menu_action_callback;
    info.get_name        = menu_get_name;
    info.get_talk        = menu_get_talk;
    return simplelist_show_list(&info) ? MENU_ATTACHED_USB : 0;
}

bool run_debug_screen(char* screen)
{
    for (unsigned i=0; i<ARRAYLEN(menuitems); i++)
        if (!strcasecmp(screen, menuitems[i].desc))
            return run_item(i);

    splash(HZ, ID2P(LANG_FILE_NOT_FOUND));
    return false;
}
