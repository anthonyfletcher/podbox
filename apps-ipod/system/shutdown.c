/***************************************************************************
 * Original code from RockBox
 * was: apps/misc.c (shutdown, events, car adapter)
 * Copyright (C) 2002 by Daniel Stenberg
 * GNU General Public License (version 2+)
 *
 * Orderly shutdown and system events: flushing state to disk, the poweroff
 * path, the default event handler, and the car-adapter and
 * headphone-unplug behaviours.
 ****************************************************************************/

#include <stdlib.h>
#include <stdio.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "pathfuncs.h"
#include "lang.h"
#include "power.h"
#include "powermgmt.h"
#include "idle_sleep.h"
#include "backlight.h"
#include "audio.h"
#include "audio/playback.h" /* add_playbacklog */
#include "storage.h"
#include "usb_core.h"       /* usb_core_host_wrote_storage */
#include "iap-usb.h"        /* iap_on_power_off */
#ifdef IPOD_ACCESSORY_PROTOCOL
#include "iap.h"            /* iap_prepare_shutdown */
#endif
#include "ata_idle_notify.h"
#include "dircache.h"
#include "sound.h"
#include "debug.h"
#include "rolo.h"
#include "input/action.h"
#include "settings/settings.h"
#include "settings/cfg_staged.h"
#include "speech/talk.h"
#include "speech/announce.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "widgets/list.h"
#include "playlist/playlist.h"
#include "database/tagcache.h"
#include "system/bg_task.h"    /* bg_task_halt */
#include "screens/system/usb_screen.h"
#include "input/pad.h"
#ifdef HAVE_ARCADE
#include "games/arcade/shell.h"   /* shell_power_off */
#endif
#include "metadata/book_resume.h"
#ifdef USB_ENABLE_NCM
#include "net/web_ui.h"
#endif
#if defined(HAVE_USB_POWER) && (defined(USB_ENABLE_NCM) || defined(USB_ENABLE_IAP))
#include "screens/system/usb_choice.h"
#endif
#include "screens/playback/wps.h"      /* pause_action, unpause_action */
#include "screens/browse/browser.h"  /* browser_flush, browser_restore */
#include "audio/voice_thread.h" /* voice_wait */
#include "volume.h"      /* adjust_volume */
#include "activity.h"
#include "app_util.h"
#include "shutdown.h"
#include "output_pause.h"
#include "output_sound.h"
#ifdef HAVE_HOTSWAP_STORAGE_AS_MAIN
#include "storage.h"
#include "screens/system/card_screen.h"
#endif
#include "disk_commit.h"
#include "system/debug_log.h"

/* Long enough for a background pass to finish the file it is writing: the
 * slowest step between its checks is one cover decode. */
#define BG_HALT_TIMEOUT (HZ * 10)

#ifdef BOOTFILE
/* True once this cable session's "before" BOOTFILE mtime has been recorded. */
static bool bootfile_baseline_taken = false;
/* A cable session ended before the cable was seen to be out: its comparison
 * waits for the first event that sees it out or the disk ejected. */
static bool bootfile_check_pending = false;
/* Cleared as a cable session starts, set once its end-of-session checks have
 * run */
static bool session_checks_done = true;
/* A reload the owner or a host asked for that could not start yet: tried
 * again from later events, no sooner than restart_next_try */
static bool restart_owed = false;
static const char *restart_reason = ""; /* for the log's line */
static long restart_next_try;
#define RESTART_RETRY (HZ * 5)
#endif

bool usb_session_checks_pending(void)
{
#ifdef BOOTFILE
    return usb_storage_is_ejected() && !session_checks_done;
#else
    return false;
#endif
}

static void system_flush(void)
{
    playlist_shutdown();
    browser_flush();
    call_storage_idle_notifys(true); /*doesnt work on usb and shutdown from ata thread */
}

static void system_restore(void)
{
    browser_restore();
}

#ifdef HAVE_IDLE_SLEEP
/* Falling asleep (idle_sleep.c): what a power-off writes, so that a reset
 * while asleep loses nothing, unless the screen showing then drops the event
 * (the USB screen). Not on a battery too low to write safely, as the
 * power-off does not either. */
static void sleep_flush(void)
{
    if (!battery_level_safe())
        return;
    if (audio_status() == (AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE))
    {
        struct mp3entry *id3 = audio_current_track();
        if (id3)
            playlist_update_resume_info(id3);
    }
    status_save(true);
    output_sound_save();
    book_resume_save();
    add_playbacklog(NULL);
    debug_log(DEBUG_LOG_TASKS, "sleep: going to sleep");
    call_storage_idle_notifys(true);
    disk_commit_all();
}
#endif

static bool clean_shutdown(enum shutdown_type sd_type,
                           void (*callback)(void *), void *parameter)
{
    long msg_id = -1;

    if (!global_settings.show_shutdown_message && get_sleep_timer_active())
        talk_disable(true);

    status_save(true);

#if CONFIG_CHARGING && !defined(HAVE_POWEROFF_WHILE_CHARGING)
    if(!charger_inserted())
#endif
    {
        bool batt_safe = battery_level_safe();

        FOR_NB_SCREENS(i)
        {
            screens[i].clear_display();
            screens[i].update();
        }

        /* The passes stop writing before anything is saved, as for
         * restart_firmware() */
        bool halted = bg_task_halt(BG_HALT_TIMEOUT);

        if (batt_safe)
        {
            int level;
            if (!tagcache_prepare_shutdown())
            {
                bg_task_resume();
                cancel_shutdown();
                splash(HZ, ID2P(LANG_TAGCACHE_BUSY));
                return false;
            }
            level = battery_level();
            if (level > 10 || level < 0)
            {
                if (global_settings.show_shutdown_message)
                    splash(0, str(LANG_SHUTTINGDOWN));
            }
            else
            {
                msg_id = LANG_WARNING_BATTERY_LOW;
                splashf(0, "%s %s", str(LANG_WARNING_BATTERY_LOW),
                                    str(LANG_SHUTTINGDOWN));
            }
        }
        else
        {
            msg_id = LANG_WARNING_BATTERY_EMPTY;
            splashf(0, "%s %s", str(LANG_WARNING_BATTERY_EMPTY),
                                str(LANG_SHUTTINGDOWN));
        }

        /* A USB dock is told now, while the saves below give the USB
         * thread time to send it */
        iap_on_power_off();

        if (batt_safe) /* do not save on critical battery */
        {
            output_sound_save();
            book_resume_save();
#ifdef HAVE_ARCADE
            shell_power_off();
#endif

            /* audio_stop_recording == audio_stop for HWCODEC */
            audio_stop();

            if (callback != NULL)
                callback(parameter);

#ifdef IPOD_ACCESSORY_PROTOCOL
            /* the settings are written by system_flush() */
            iap_prepare_shutdown(true);
#endif
            system_flush();
        }
        else
        {
#ifdef IPOD_ACCESSORY_PROTOCOL
            /* the settings may still be written; the playlist is not */
            iap_prepare_shutdown(false);
#endif
            /* Queued play counts and ratings, and the buffered playback log,
             * are a few sector writes -- but only to a disk already spinning.
             * A spin-up on an empty battery can brown out mid-write and
             * damage the filesystem. */
            if (storage_disk_is_active())
            {
                tagcache_shutdown();
                add_playbacklog(NULL);
            }
            dircache_disable();
        }

        if(global_settings.talk_menu)
        {
            bool enqueue = false;
            if(msg_id != -1)
            {
                talk_id(msg_id, enqueue);
                enqueue = true;
            }
            talk_id(LANG_SHUTTINGDOWN, enqueue);
            voice_wait();
        }

        /* Not on an empty battery unless the disk is already awake, as the
         * saves above */
        if (batt_safe || storage_disk_is_active())
        {
            debug_log_sync(DEBUG_LOG_TASKS, "power: %s%s%s",
                           sd_type == SHUTDOWN_REBOOT ? "restarting"
                                                      : "switching off",
                           halted ? "" : ", a background pass not stopped",
                           batt_safe ? "" : ", battery empty");
            disk_commit_all();
        }
        shutdown_hw(sd_type);
    }
    return false;
}

bool list_stop_handler(void)
{
    bool ret = false;


    /* Stop the music if it is playing */
    if(audio_status())
    {
        if (!global_settings.party_mode)
        {
            book_resume_save();
            audio_stop();
            ret = true;
        }
    }
#ifndef HAVE_POWEROFF_WHILE_CHARGING
    {
        static long last_off = 0;

        if (TIME_BEFORE(current_tick, last_off + HZ/2))
        {
            if (charger_inserted())
            {
                charging_splash();
                ret = true;  /* screen is dirty, caller needs to refresh */
            }
        }
        last_off = current_tick;
    }
#endif
    return ret;
}

static bool waiting_to_resume_play = false;
static bool paused_on_unplugged = false;
static long play_resume_tick;

static void car_adapter_mode_processing(bool inserted)
{
    if (global_settings.car_adapter_mode)
    {
        if(inserted)
        {
            /*
             * Just got plugged in, delay & resume if we were playing
             */
            if ((audio_status() & AUDIO_STATUS_PAUSE) && paused_on_unplugged)
            {
                /* delay resume a bit while the engine is cranking */
                play_resume_tick = current_tick + HZ*global_settings.car_adapter_mode_delay;
                waiting_to_resume_play = true;
            }
        }
        else
        {
            /*
             * Just got unplugged, pause if playing
             */
            if ((audio_status() & AUDIO_STATUS_PLAY) &&
                !(audio_status() & AUDIO_STATUS_PAUSE))
            {
                pause_action(true);
                paused_on_unplugged = true;
            }
            else if (!waiting_to_resume_play)
                paused_on_unplugged = false;
            waiting_to_resume_play = false;
        }
    }
}

static void car_adapter_tick(void)
{
    if (waiting_to_resume_play)
    {
        if ((audio_status() & AUDIO_STATUS_PLAY) &&
                !(audio_status() & AUDIO_STATUS_PAUSE))
                waiting_to_resume_play = false;
        if (TIME_AFTER(current_tick, play_resume_tick))
        {
            if (audio_status() & AUDIO_STATUS_PAUSE)
            {
                queue_broadcast(SYS_CAR_ADAPTER_RESUME, 0);
            }
            waiting_to_resume_play = false;
        }
    }
}

void car_adapter_mode_init(void)
{
    tick_add_task(car_adapter_tick);
}

#ifdef BOOTFILE
/* Starts the firmware on disk again, once every background pass and the
 * database's scan or commit have stopped, since a write cut off by the reload
 * leaves clusters the filesystem cannot account for. An open database search
 * only reads and is not waited for: the caller can be holding one. The disk
 * stays mounted, as the load reads through it; the bus is let go before it,
 * because a sound card host still talking after an eject reports a
 * controller that stops answering as a malfunction. False, with nothing
 * done, when they would not stop in time; true once the load was tried, and
 * a load that fails returns with the passes and the bus back. */
static bool restart_firmware(void)
{
    long until = current_tick + BG_HALT_TIMEOUT;

    if (!bg_task_halt(BG_HALT_TIMEOUT))
    {
        bg_task_resume();
        return false;
    }
    tagcache_stop_scan();
    while (!tagcache_shutdown_ready())
    {
        if (TIME_AFTER(current_tick, until))
        {
            bg_task_resume();
            return false;
        }
        sleep(HZ / 10);
    }
    audio_hard_stop();
    usb_enable(false);
    /* The held log lines, the line saying why, then the disk cache: a reload
     * drops all three */
    call_storage_idle_notifys(true);
    debug_log_sync(DEBUG_LOG_TASKS, "reload: %s", restart_reason);
    disk_commit_all();
    rolo_load(BOOTDIR "/" BOOTFILE);
    bg_task_resume();
    if (usb_inserted())
        usb_enable(true);
    return true;
}

/* An owed reload, while the database is idle: asking with a scan or commit
 * running would hold the UI for the whole of BG_HALT_TIMEOUT */
static void restart_when_ready(void)
{
    if (!restart_owed || tagcache_is_busy()
        || TIME_BEFORE(current_tick, restart_next_try))
        return;
    restart_next_try = current_tick + RESTART_RETRY;
    if (restart_firmware())
        restart_owed = false;
}

/* A computer rewrote the database (tools/database_pb). This run holds the old
 * one's track numbers, in the playlist and the buffered tracks, so start
 * again. Owed once: a load that fails leaves the database closed to this
 * run. */
static void restart_if_database_replaced(void)
{
    static bool seen = false;

    if (!seen && tagcache_changed_over_usb())
    {
        seen = true;
        restart_owed = true;
        restart_reason = "the computer changed the database";
    }
}

/* Once the host has let go of the disk: a prompt any earlier would pop while
 * the disk is still mounted */
static void bootfile_session_end(void)
{
    bootfile_check_pending = false;
    bootfile_baseline_taken = false;
    if (usb_core_host_wrote_storage())
    {
        cfg_staged_rename();
        check_bootfile(true);
    }
    session_checks_done = true;
}
#endif

long default_event_handler_ex(long event, void (*callback)(void *), void *parameter)
{
#ifdef BOOTFILE
    /* The end-of-session tests below can run before the cable is seen to be
     * out, so every event looks again once it is. */
    if (!usb_inserted() || usb_storage_is_ejected())
    {
        if (bootfile_check_pending && event != SYS_USB_CONNECTED)
            bootfile_session_end();
        restart_if_database_replaced();
        restart_when_ready();
    }
#endif

    switch(event)
    {
        case SYS_BATTERY_UPDATE:
            if(global_settings.talk_battery_level)
            {
                talk_ids(true, VOICE_PAUSE, VOICE_PAUSE,
                         LANG_BATTERY_TIME,
                         TALK_ID(battery_level(), UNIT_PERCENT),
                         VOICE_PAUSE);
                talk_force_enqueue_next();
            }
            break;
#ifdef HAVE_HOTSWAP_STORAGE_AS_MAIN
        /* The card the player runs from was taken out */
        case SYS_HOTSWAP_EXTRACTED:
        case SYS_FS_CHANGED:
            if (!storage_present(0) && !card_screen_showing())
                card_screen_run();
            return event;
#endif
        case SYS_USB_CONNECTED:
        {
            intptr_t seqnum = button_get_data();
            if (callback != NULL)
                callback(parameter);
            system_flush();
#ifdef BOOTFILE
            /* Take the "before" mtime once per cable session. Windows
             * unconfigures and reconfigures us mid-connect, so this runs several
             * times per plug-in; re-recording it would move the baseline past a
             * firmware file the host had already replaced, and the comparison
             * below would then see no change. */
            if (!bootfile_baseline_taken)
            {
                bootfile_baseline_taken = true;
                check_bootfile(false); /* gets initial size */
            }
            /* This session's end compares against the same baseline */
            bootfile_check_pending = false;
            session_checks_done = false;
#endif
            gui_usb_screen_run(false, seqnum);
#ifdef BOOTFILE
            /* Only once the cable is really out or the host has ejected the
             * disk, and only if the host could have replaced the firmware.
             * Otherwise a mid-connect blip scans /.rockbox for nothing -- and
             * can pop the "Boot changed, reboot now?" prompt while the device
             * is still mounted. */
            if (!usb_inserted() || usb_storage_is_ejected())
            {
                bootfile_session_end();
                restart_if_database_replaced();
                restart_when_ready();
            }
            else
                bootfile_check_pending = true;
#endif
            system_restore();
            return SYS_USB_CONNECTED;
        }

        case SYS_POWEROFF:
        case SYS_REBOOT:
        {
            enum shutdown_type sd_type;
            if (event == SYS_POWEROFF)
                sd_type = SHUTDOWN_POWER_OFF;
            else
                sd_type = SHUTDOWN_REBOOT;

            if (!clean_shutdown(sd_type, callback, parameter))
                return event;
        }
            break;
#ifdef HAVE_IDLE_SLEEP
        case SYS_SLEEP_FLUSH:
        {
#ifdef HAVE_SLEEP_32KHZ
            const long flush = button_get_data();
#endif
            sleep_flush();
#ifdef HAVE_SLEEP_32KHZ
            idle_sleep_flushed(flush);
#endif
            return 0;
        }
#endif
        case SYS_CHARGER_CONNECTED:
            car_adapter_mode_processing(true);
            return SYS_CHARGER_CONNECTED;

        case SYS_CHARGER_DISCONNECTED:
            car_adapter_mode_processing(false);
            reset_runtime();
            return SYS_CHARGER_DISCONNECTED;

        case SYS_CAR_ADAPTER_RESUME:
            unpause_action(true);
            return SYS_CAR_ADAPTER_RESUME;
        case SYS_PHONE_PLUGGED:
            output_pause_headphones(true);
            return SYS_PHONE_PLUGGED;

        case SYS_PHONE_UNPLUGGED:
            output_pause_headphones(false);
            return SYS_PHONE_UNPLUGGED;

        case SYS_OUTPUT_RESUME:
            output_pause_resume();
            return SYS_OUTPUT_RESUME;

        case SYS_OUTPUT_CHANGED:
            output_sound_changed();
            return SYS_OUTPUT_CHANGED;

        case SYS_ANNOUNCE_TRACK:
        case SYS_ANNOUNCE_DONE:
            announce_event(event, button_get_data());
            return event;
#ifdef HAVE_USB_HOST_AUDIO
        case SYS_USB_DAC_ON:
            splash(HZ*2, ID2P(LANG_USB_DAC_ON));
            return SYS_USB_DAC_ON;

        case SYS_USB_DAC_OFF:
            splash(HZ*2, ID2P(LANG_USB_DAC_OFF));
            return SYS_USB_DAC_OFF;
#endif
#ifdef __EMSCRIPTEN__
        /* A theme, settings or folder from the Theme IDE; sim/theme_ide.c */
        case SYS_THEME_IDE:
            theme_ide_event(button_get_data());
            return SYS_THEME_IDE;
#endif
#ifdef USB_ENABLE_NCM
        /* A change the web page asked for; net/web_ui.c */
        case SYS_WEB_CALL:
            web_ui_event(button_get_data());
            return SYS_WEB_CALL;
#endif
#if defined(HAVE_USB_POWER) && (defined(USB_ENABLE_NCM) || defined(USB_ENABLE_IAP))
        /* A computer or a car is at the other end: what it gets */
        case SYS_USB_COMPUTER:
        case SYS_USB_CAR:
            usb_choice_event(event);
            return event;
#endif
        /* An iAP accessory -- a dock, a car kit -- has identified itself */
        case SYS_ACCESSORY_CONNECTED:
            splash(HZ, ID2P(LANG_ACCESSORY_CONNECTED));
            return SYS_ACCESSORY_CONNECTED;
#ifdef HAVE_MULTIMEDIA_KEYS
        /* Multimedia keys bypass the action system entirely -- action.c lets
         * them through as raw button codes, so every screen reaches them here
         * through its default case. The 6G's inline earphone remote produces
         * PLAYPAUSE, the two volume codes, and -- with Remote Track Skip on --
         * NEXT and PREV from two and three clicks of its centre button. STOP
         * is a dock or head unit over iAP. */
        case BUTTON_MULTIMEDIA_PLAYPAUSE:
        {
            int status = audio_status();
            if (status & AUDIO_STATUS_PLAY)
            {
                if (status & AUDIO_STATUS_PAUSE)
                    unpause_action(true);
                else
                    pause_action(true);
            }
            else if (playlist_resume() != -1)
            {
                playlist_start(global_status.resume_index,
                               global_status.resume_elapsed,
                               global_status.resume_offset);
            }
            return event;
        }
        /* Explicit, never a toggle: Bluetooth headphones' in-ear
         * detection sends these */
        case BUTTON_MULTIMEDIA_PLAY:
            if ((audio_status() & (AUDIO_STATUS_PLAY|AUDIO_STATUS_PAUSE))
                == (AUDIO_STATUS_PLAY|AUDIO_STATUS_PAUSE))
                unpause_action(true);
            return event;
        case BUTTON_MULTIMEDIA_PAUSE:
            if ((audio_status() & (AUDIO_STATUS_PLAY|AUDIO_STATUS_PAUSE))
                == AUDIO_STATUS_PLAY)
                pause_action(true);
            return event;
        case BUTTON_MULTIMEDIA_NEXT:
            audio_next();
            return event;
        case BUTTON_MULTIMEDIA_PREV:
            audio_prev();
            return event;
        case BUTTON_MULTIMEDIA_STOP:
            list_stop_handler();
            return event;
        case BUTTON_MULTIMEDIA_VOLUME_UP:
        case BUTTON_MULTIMEDIA_VOLUME_UP|BUTTON_REPEAT:
            adjust_volume(1);
            return event;
        case BUTTON_MULTIMEDIA_VOLUME_DOWN:
        case BUTTON_MULTIMEDIA_VOLUME_DOWN|BUTTON_REPEAT:
            adjust_volume(-1);
            return event;
        case BUTTON_MULTIMEDIA_REW:
        case BUTTON_MULTIMEDIA_FFWD:
            /* seeking would have to be driven from the WPS */
            return 0;
#endif
    }
    return 0;
}

long default_event_handler(long event)
{
    return default_event_handler_ex(event, NULL, NULL);
}

#ifdef BOOTFILE
/*
    memorize/compare details about the BOOTFILE
    we don't use dircache because it may not be up to date after
    USB disconnect (scanning in the background)
*/
void check_bootfile(bool do_rolo)
{
    static time_t mtime = 0;
    DIR* dir = NULL;
    struct dirent* entry = NULL;
    bool restart = false;

    /* 1. open BOOTDIR and find the BOOTFILE dir entry */
    dir = opendir(BOOTDIR);

    if(!dir) return; /* do we want an error splash? */

    /* loop all files in BOOTDIR */
    while(0 != (entry = readdir(dir)))
    {
        if(!strcasecmp(entry->d_name, BOOTFILE))
        {
            struct dirinfo info = dir_get_info(dir, entry);
            /* found the bootfile */
            if(mtime && do_rolo)
            {
                if(info.mtime != mtime)
                {
                    static const char *lines[] = { ID2P(LANG_BOOT_CHANGED),
                                                   ID2P(LANG_REBOOT_NOW) };
                    static const struct text_message message={ lines, 2 };
                    button_clear_queue(); /* Empty the keyboard buffer */
                    if(gui_syncyesno_run(&message, NULL, NULL) == YESNO_YES)
                    {
                        restart = true;
                        /* or the prompt's box shows past the restart card */
                        FOR_NB_SCREENS(i)
                        {
                            screens[i].clear_viewport();
                            screens[i].update_viewport();
                        }
                    }
                }
            }
            mtime = info.mtime;
            break;
        }
    }
    closedir(dir);

    if (restart)
    {
        restart_owed = true;
        restart_reason = "the firmware file changed";
        restart_next_try = current_tick;
        restart_when_ready();
        if (restart_owed)               /* it reloads once the database is */
            splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
    }
}
#endif

