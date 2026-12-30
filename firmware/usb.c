/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Linus Nielsen Feltzing
 *
 * iPod driver based on code from the ipodlinux project - http://ipodlinux.org
 * Adapted for Rockbox in January 2006
 * Original file: podzilla/usb.c
 * Copyright (C) 2005 Adam Johnston
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#include "config.h"
#include "cpu.h"
#include "kernel.h"
#include "thread.h"
#include "system.h"
#include "debug.h"
#include "storage.h"
#include "disk.h"
#include "disk_commit.h"
#include "panic.h"
#include "lcd.h"
#include "usb.h"
#include "button.h"
#include "string.h"
#ifdef HAVE_USBSTACK
#include "usb_core.h"
#ifdef USB_ENABLE_IAP
#include "usbstack/usb_iap.h"
#endif
#include "usb_log.h"
#ifdef USB_ENABLE_NCM
#include "usb_ncm.h"
#endif
#endif
#ifdef HAVE_USB_HOST_AUDIO
#include "usb_drv.h"
#include "usb_host_audio.h"
#endif
#include "logf.h"
#include "screendump.h"
#include "powermgmt.h"

#ifndef BOOTLOADER
#include "misc.h"
#include "gui/yesno.h"
#include "settings.h"
#include "lang_enum.h"
#include "gui/skin_engine/skin_engine.h"
#endif

#if defined(HIBY_R3PROII) || defined(HIBY_R1) || defined(HIDIZS_AP80MAX)
#include "usb-hiby-gadget.h"
#endif
#if defined(DX50) || defined(DX90)
#include "usb-ibasso.h"
#endif

#if defined(IPOD_ACCESSORY_PROTOCOL)
#include "iap.h"
#endif

#if (!defined(BOOTLOADER) || defined(HAVE_BOOTLOADER_USB_MODE))
#define USB_FULL_INIT
#endif

/* USB detect debouncing interval (200ms taken from the usb polling code) */
#ifndef USB_DEBOUNCE_POLL
#define USB_DEBOUNCE_POLL (200*HZ/1000)
#endif
/* NOTE: "usb_dw_gonak_effective:failed!" *PANIC*s can be observed when
         disconnecting the FiiO M3K from USB with the debounce interval
         for USB_STATUS_BY_EVENT set to 200ms, as above (see e75a3fb).
         Adjusting the interval to 10ms reduces likelihood of a panic. */
#define USB_DEBOUNCE_TIME (10*HZ/1000)

bool do_screendump_instead_of_usb = false;

#if !defined(SIMULATOR) && !defined(USB_NONE)
/* We assume that the USB cable is extracted */
static int usb_state = USB_EXTRACTED;
#if CONFIG_STORAGE_HAS(MMC) && defined(USB_FULL_INIT) && !defined(HAVE_USBSTACK)
static int usb_mmc_countdown = 0;
#endif
#if defined(HAVE_USB_POWER) || defined(HAVE_USB_ADB)
static int usb_mode = USBMODE_DEFAULT;
#ifdef USB_FULL_INIT
static bool usb_power_only = false;
static bool usb_drive_only_now = false;
#ifdef USB_ENABLE_NCM
static bool usb_network_now = false;
/* Plugged in as Network: Disk Mode and its eject switch within it */
static bool usb_network_session = false;
/* Plugged in as Auto, and nothing has asked for an address yet */
static volatile bool usb_auto_waiting = false;
static long usb_auto_since;
#endif

static bool usb_mode_drive_only(void)
{
#ifdef USB_MODE_DRIVE_ONLY
    return usb_mode == USB_MODE_DRIVE_ONLY;
#else
    return false;
#endif
}

/* Auto, or Ask, which connects as Auto does before it asks */
static bool usb_mode_auto(void)
{
    return usb_mode == USB_MODE_AUTO || usb_mode == USB_MODE_ASK;
}

/* Network, or Auto or Ask, which begin as it */
static bool usb_mode_network(void)
{
    return usb_mode == USB_MODE_NETWORK || usb_mode_auto();
}

/* A USB_CHOICE_* the next USB_INSERTED applies, or -1 */
static int usb_choice_pending = -1;
/* A computer or a car has been reported since the cable went in */
static bool usb_told_computer, usb_told_car;
#endif

void usb_set_mode(int mode)
{
    usb_mode = mode;
#if defined(DX50) || defined(DX90)
    ibasso_set_usb_mode(mode);
#elif defined(HIBY_R3PROII) || defined(HIBY_R1) || defined(HIDIZS_AP80MAX)
    hiby_set_usb_mode(mode);
#endif
}
#endif

#ifdef USB_FULL_INIT
/* Make sure there's enough stack space for screendump */
#ifndef USB_EXTRA_STACK
#   define USB_EXTRA_STACK 0x0 /*Define in firmware/export/config/[target].h*/
#endif
#ifdef USB_ENABLE_IAP
#define IAP_EXTRA_STACK DEFAULT_STACK_SIZE*2
#else
#define IAP_EXTRA_STACK 0
#endif
static long usb_stack[(DEFAULT_STACK_SIZE*4 + DUMP_BMP_LINESIZE + IAP_EXTRA_STACK + USB_EXTRA_STACK)/sizeof(long)];
static const char usb_thread_name[] = "usb";
static unsigned int usb_thread_entry = 0;
static bool usb_monitor_enabled = false;
static bool exclusive_storage_enabled = false;
static bool exclusive_storage_requested = false;
static struct event_queue usb_queue SHAREDBSS_ATTR;
#ifdef USB_ENABLE_HID
static bool usb_hid = true;
#endif
#ifdef USB_ENABLE_SERIAL
static bool usb_serial = false;
#endif
#ifdef USB_ENABLE_AUDIO
static int usb_audio = 0;
#endif
#ifdef USB_ENABLE_IAP
static bool usb_iap = true;
static int usb_iap2_mode = USB_IAP2_MODE_AUTO;
/* A car that finds the sound card beside the disk goes no further than
 * Apple's 0x53, and reports an authentication error (a Mazda CX-30), where
 * without it the car moves on to the iAP configuration at once. So once a
 * host proves a car, the player leaves the bus and comes back without the
 * card, for as long as the cable stays in. */
static bool usb_car_no_audio = false;
/* USB_CAR_SETTINGS posted and not yet taken: further changes ride on it */
static volatile bool usb_car_settings_pending = false;
#endif
static bool usb_host_present = false;
/* The host ejected the disk and it is back with the player, which goes on
 * charging; it is not handed over again until the cable is replugged. */
static bool usb_disk_ejected = false;
/* The host probe owns the controller: cable events are not acted on. */
static bool usb_host_probe_on = false;
#ifdef HAVE_USB_HOST_AUDIO
/* Looking for a DAC. A cable that no computer has spoken on within
 * USB_DAC_WAIT gets one try as a host: poll for a device, and play to it if
 * it is USB audio, else give the port back. Once per insertion -- any end
 * of host mode counts as the try, so only a real extraction re-arms it. */
#define USB_DAC_WAIT        (2*HZ)
#define USB_DAC_POLL        (HZ/10)
#define USB_DAC_MAX_POLLS   15
static bool usb_dac_auto = true;
static bool usb_dac_tried = false;
static int usb_dac_polls = 0;           /* >0 while a try is polling */
static volatile bool usb_dac_requested; /* Turn On posted, not yet taken */
/* This try came from Turn On, so no 5V is no reason to stop: a DAC on its
 * own power puts none on the cable */
static bool usb_dac_turned_on;
static struct timeout usb_dac_tmo;
static struct timeout usb_hub_tmo;
static struct usb_dac_auto_record usb_dac_rec = { .step = "no cable yet" };
/* The last poll of the port, for the log: USB_LOG_HOST_DAC's b and d */
static int usb_dac_port_bits;
static uint32_t usb_dac_port_reg;

static void usb_dac_note(const char *step)
{
    usb_dac_rec.step = step;
    usb_dac_rec.tick = current_tick;
    usb_dac_rec.polls = usb_dac_polls;
    usb_log(USB_LOG_HOST_DAC, usb_dac_polls, usb_dac_port_bits,
            (uintptr_t)step, usb_dac_port_reg);
}
#endif
static int usb_num_acks_to_expect = 0;
static uint32_t usb_broadcast_seqnum = 0x80000000;

#ifndef BOOTLOADER
/* Diagnostic only: what happened at the last cable insertion. A connect that
 * appears to do nothing is either charging-only or a handover that never
 * completed, and nothing on screen distinguishes them. Shown by the debug
 * menu's "USB info". Written outside the timing-critical path -- plain
 * stores, no allocation, no disk. */
static struct usb_insert_record usb_record = { .acks_expected = -1 };

/* Waypoints, called from usb_core.c as enumeration proceeds. Plain counters. */
void usb_record_waypoint(enum usb_waypoint w, int a, int b)
{
    switch(w)
    {
        case USB_WP_BUS_RESET:  usb_record.bus_resets++;  break;
        case USB_WP_SETUP:
            usb_record.setups++;
            usb_record.last_setup = a;
            break;
        case USB_WP_SET_ADDR:   usb_record.set_addr++;    break;
        case USB_WP_SET_CONFIG:
            usb_record.set_config++;
            usb_record.last_config = a;
            break;
        case USB_WP_DRIVERS:
            usb_record.drv_active = a;
            usb_record.drv_error = b;
            break;
        case USB_WP_EXCLUSIVE:
            usb_record.exclusive_required = (a != 0);
            break;
    }
}

const struct usb_insert_record *usb_get_insert_record(void)
{
    /* Writes the live half into the record on every call, so a handover still
     * waiting on a thread shows a non-zero count here. Two plain stores, safe
     * from any thread. */
    usb_record.acks_remaining = usb_num_acks_to_expect;
    usb_record.storage_handed_over = exclusive_storage_enabled;
    return &usb_record;
}
#endif /* !BOOTLOADER */
#if defined(USB_FIREWIRE_HANDLING)
static void try_reboot(void)
{
#ifdef HAVE_DISK_STORAGE
    storage_sleepnow(); /* Immediately spindown the disk. */
    sleep(HZ*2);
#endif

#ifdef IPOD_ARCH  /* The following code is based on ipodlinux */
#if CONFIG_CPU == PP5020
    memcpy((void *)0x40017f00, "diskmode\0\0hotstuff\0\0\1", 21);
#elif CONFIG_CPU == PP5022
    memcpy((void *)0x4001ff00, "diskmode\0\0hotstuff\0\0\1", 21);
#endif /* CONFIG_CPU */
#endif /* IPOD_ARCH */

#ifdef IPOD_NANO2G
    memcpy((void *)0x0002bf00, "diskmodehotstuff\1\0\0\0", 20);
#endif

    system_reboot(); /* Reboot */
}
#endif /* USB_FIRWIRE_HANDLING */

/* Screen dump */
static inline bool usb_do_screendump(void)
{
    if(do_screendump_instead_of_usb)
    {
        screen_dump();
#ifdef HAVE_REMOTE_LCD
        remote_screen_dump();
#endif /* HAVE_REMOTE_LCD */
        return true;
    }
    return false;
}

#ifdef USB_FIREWIRE_HANDLING
static inline bool usb_reboot_button(void)
{
#ifdef HAVE_USB_POWER
    return (button_status() & ~USBPOWER_BTN_IGNORE);
#else
    return false;
#endif
}
#endif /* USB_FIREWIRE_HANDLING */


/*--- Routines that differ depending upon the presence of a USB stack ---*/

#ifdef HAVE_USBSTACK
/* Enable / disable USB when the stack is enabled - otherwise a noop */
static inline void usb_stack_enable(bool enable)
{
    usb_enable(enable);
}

#ifdef HAVE_HOTSWAP
static inline void usb_handle_hotswap(long id)
{
    switch(id)
    {
    case SYS_HOTSWAP_INSERTED:
    case SYS_HOTSWAP_EXTRACTED:
        usb_core_hotswap_event(1, id == SYS_HOTSWAP_INSERTED);
        break;
    }
    /* Note: No MMC storage handling is needed with the stack atm. */
}
#endif /* HAVE_HOTSWAP */

#ifdef USB_ENABLE_AUDIO
/* The buffers are claimed only at boot, so a setting switched on since then
 * advertises nothing until the player restarts */
static bool usb_audio_wanted(void)
{
#ifdef USB_ENABLE_IAP
    if(usb_car_no_audio)
        return false;
#endif
    return usb_audio != 0 && usb_audio_buffers_ready();
}
#endif

#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
/* How long Auto waits for the host to open the link, and then to ask for an
 * address. A computer does both within seconds; a car opens nothing, or,
 * with a network driver of its own, asks for nothing. */
#define USB_AUTO_OPEN_WAIT      (6 * HZ)
#define USB_AUTO_ANSWER_WAIT    (20 * HZ)
static struct timeout usb_auto_tmo;

static int usb_auto_tmo_cb(struct timeout *tmo)
{
    long left = usb_auto_since + USB_AUTO_ANSWER_WAIT - current_tick;

    (void)tmo;
    if(!usb_auto_waiting)
        return 0;
    if(usb_ncm_link_up() && left > 0)
        return left;
    queue_post(&usb_queue, USB_NETWORK_AUTO_END, 0);
    return 0;
}

/* Auto ends, answered or not: the wait's time since it began, in ms */
static long usb_auto_waited_ms(void)
{
    return (current_tick - usb_auto_since) * (1000 / HZ);
}

/* Auto ends on the host's answer (how 1, data 1) or a vendor request
 * (how 2, data the request); false when it had ended already */
static bool usb_auto_stop(int how, int data)
{
    if(!usb_auto_waiting)
        return false;
    usb_auto_waiting = false;
    timeout_cancel(&usb_auto_tmo);
    usb_log(USB_LOG_NCM, USB_LOG_NCM_AUTO, how, usb_auto_waited_ms(), data);
    return true;
}
#endif

/* USB Mode is Network, and this connection is not charge only: fixed at
 * insertion, as usb_drive_only() is */
static inline bool usb_network(void)
{
#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
    return usb_network_now;
#else
    return false;
#endif
}

static inline void usb_configure_drivers(int for_state)
{
#ifdef USB_ENABLE_AUDIO
    // FIXME: doesn't seem to get set when loaded at boot...
    usb_audio = global_settings.usb_audio;
#endif
    switch(for_state)
    {
    case USB_POWERED:
#ifdef USB_ENABLE_STORAGE
        usb_core_enable_driver(USB_DRIVER_MASS_STORAGE, false);
#endif
#ifdef USB_ENABLE_NCM
        usb_core_enable_driver(USB_DRIVER_NCM, false);
#endif
#ifdef USB_ENABLE_HID
#ifdef USB_ENABLE_CHARGING_ONLY
        usb_core_enable_driver(USB_DRIVER_HID, false);
#else
        usb_core_enable_driver(USB_DRIVER_HID, true);
#endif /* USB_ENABLE_CHARGING_ONLY */
#endif /* USB_ENABLE_HID */
#ifdef USB_ENABLE_SERIAL
        usb_core_enable_driver(USB_DRIVER_SERIAL, usb_serial);
#endif
#ifdef USB_ENABLE_AUDIO
        usb_core_enable_driver(USB_DRIVER_AUDIO, usb_audio_wanted());
#endif /* USB_ENABLE_AUDIO */
#ifdef USB_ENABLE_IAP
        /* Charge only keeps the disk from a computer, not the audio from a
         * dock, which has a configuration of its own (Gerrit 7940). */
        usb_core_enable_driver(USB_DRIVER_IAP, usb_iap);
#endif

#ifdef USB_ENABLE_CHARGING_ONLY
        usb_core_enable_driver(USB_DRIVER_CHARGING_ONLY, true);
#endif

        usb_attach();
        break;
        /* USB_POWERED: */

    case USB_INSERTED:
        /* Drive Only overrides the settings below rather than changing
         * them, so switching back to Mass Storage restores each as set */
#ifdef USB_ENABLE_STORAGE
        /* Answering iAP2, no disk: a car selects configuration 1 before the
         * iAP one, and an iPhone's is PTP, so it takes nothing. Handing the
         * disk over unmounts it, stops playback and remounts it as the car
         * moves on. Accessory Protocol off answers no iAP2 at all. */
        usb_core_enable_driver(USB_DRIVER_MASS_STORAGE, !usb_network() &&
#ifdef USB_ENABLE_IAP
                               (usb_drive_only() || !usb_iap ||
                                !usb_iap_answer_iap2())
#else
                               true
#endif
                               );
#endif
#ifdef USB_ENABLE_NCM
        /* Network takes the disk's place, and like it stays out of a car's
         * way */
        usb_core_enable_driver(USB_DRIVER_NCM, usb_network() &&
#ifdef USB_ENABLE_IAP
                               (!usb_iap || !usb_iap_answer_iap2())
#else
                               true
#endif
                               );
#endif
#ifdef USB_ENABLE_HID
        usb_core_enable_driver(USB_DRIVER_HID, usb_hid && !usb_drive_only());
#endif
#ifdef USB_ENABLE_SERIAL
        usb_core_enable_driver(USB_DRIVER_SERIAL,
                               usb_serial && !usb_drive_only());
#endif
#ifdef USB_ENABLE_AUDIO
        usb_core_enable_driver(USB_DRIVER_AUDIO,
                               usb_audio_wanted() && !usb_drive_only());
#endif /* USB_ENABLE_AUDIO */
#ifdef USB_ENABLE_IAP
        usb_core_enable_driver(USB_DRIVER_IAP, usb_iap && !usb_drive_only());
#endif
#ifdef USB_ENABLE_CHARGING_ONLY
        usb_core_enable_driver(USB_DRIVER_CHARGING_ONLY, false);
#endif

        usb_attach();
        break;
        /* USB_INSERTED: */

    case USB_EXTRACTED:
#ifdef USB_ENABLE_IAP
        usb_iap2_host_new();    /* the next host is not known to be a car */
        usb_car_no_audio = false;
#endif
        /* do not call usb_release_exclusive_storage.
         * usb core handles it */
        break;
        /* USB_EXTRACTED: */
    }
}

static inline void usb_slave_mode(bool on)
{
    int rc;

    if(on)
    {
        disk_commit_all();      /* the unmount drops the cache */
        disk_unmount_all();
    }
    else
    {
        /* Entered exclusive mode */
        rc = disk_mount_all();
        if(rc <= 0) /* no partition */
            panicf("mount: %d",rc);
    }
}

void usb_signal_transfer_completion(
    struct usb_transfer_completion_event_data* event_data)
{
    queue_post(&usb_queue, USB_TRANSFER_COMPLETION, (intptr_t)event_data);
}

void usb_clear_pending_transfer_completion_events(void)
{
#ifdef HAVE_EXTENDED_MESSAGING_AND_NAME
    while (queue_peek_ex(&usb_queue, NULL,
                         1 | QPEEK_REMOVE_EVENTS,
                         QPEEK_FILTER1(USB_TRANSFER_COMPLETION)));
#endif
}

void usb_signal_notify(long id, intptr_t data)
{
    queue_post(&usb_queue, id, data);
}

#else  /* !HAVE_USBSTACK */

static inline void usb_stack_enable(bool enable)
{
    (void)enable;
}

#ifdef HAVE_HOTSWAP
static inline void usb_handle_hotswap(long id)
{
#if CONFIG_STORAGE_HAS(MMC)
    switch(id)
    {
    case SYS_HOTSWAP_INSERTED:
    case SYS_HOTSWAP_EXTRACTED:
        if(usb_state == USB_INSERTED)
        {
            usb_enable(false);
            usb_mmc_countdown = HZ/2; /* re-enable after 0.5 sec */
        }
        break;
    case USB_REENABLE:
        if(usb_state == USB_INSERTED)
            usb_enable(true);  /* reenable only if still inserted */
        break;
    }
#endif /* CONFIG_STORAGE_HAS(MMC) */
    (void)id;
}
#endif /* HAVE_HOTSWAP */

static inline void usb_configure_drivers(int for_state)
{
    switch(for_state)
    {
    case USB_POWERED:
        exclusive_storage_requested = false;
        break;
    case USB_INSERTED:
        usb_request_exclusive_storage();
        break;
    case USB_EXTRACTED:
        usb_release_exclusive_storage();
        break;
    }
}

static inline void usb_slave_mode(bool on)
{
    int rc;

    if(on)
    {
        DEBUGF("Entering USB slave mode\n");
        disk_unmount_all();
        storage_soft_reset();
        storage_init();
        storage_enable(false);
        usb_enable(true);
        cpu_idle_mode(true);
    }
    else
    {
        DEBUGF("Leaving USB slave mode\n");

        cpu_idle_mode(false);

        /* Let the ISDx00 settle */
        sleep(HZ*1);

        usb_enable(false);

        rc = storage_init();
        if(rc)
            panicf("storage: %d",rc);

        sleep(HZ/10);
        rc = disk_mount_all();
        if(rc <= 0) /* no partition */
            panicf("mount: %d",rc);
    }
}
#endif /* HAVE_USBSTACK */

#if !defined(HAVE_PRIORITY_SCHEDULING)
#define thread_set_priority(...)
#endif

static void usb_set_host_present(bool present)
{
    if(usb_host_present == present)
        return;

    usb_host_present = present;

    if(!usb_host_present)
    {
#ifdef USB_ENABLE_IAP
        usb_iap_end_reset_hold(true);
#endif
        usb_configure_drivers(USB_EXTRACTED);
        /* The boost a configuration took is the thread's, and the thread
         * goes on to host a DAC: dropped here, as no SET_CONFIG follows */
        thread_set_priority(thread_self(), PRIORITY_SYSTEM);
        cancel_cpu_boost();
        return;
    }

    /* usb_core_do_set_config() raises this too, but SET_CONFIGURATION is late:
     * until then the thread sits at PRIORITY_SYSTEM (18), below the UI thread
     * at PRIORITY_USER_INTERFACE (16), so UI-thread disk work can hold it off
     * for the whole of enumeration. Raised only once a host has spoken, so a
     * charger costs nothing. */
    thread_set_priority(thread_self(), PRIORITY_REALTIME);

#ifdef USB_ENABLE_IAP
    usb_iap_set_iap2_mode(usb_iap2_mode);
#endif

#ifdef HAVE_USB_POWER
    if (usb_power_only)
    {
        /* Only charging is desired */
        usb_configure_drivers(USB_POWERED);
        return;
    }
#endif

    usb_configure_drivers(USB_INSERTED);
}

static void usb_extract(void)
{
    if(usb_state == USB_EXTRACTED)
        return;

    if(usb_state == USB_POWERED || usb_state == USB_INSERTED)
        usb_stack_enable(false);

#ifdef IPOD_ACCESSORY_PROTOCOL
    iap_power_reset();
#endif

    usb_state = USB_EXTRACTED;
#ifndef BOOTLOADER
    send_event(SYS_EVENT_USB_EXTRACTED, NULL);
#endif
    usb_disk_ejected = false;
#ifdef USB_ENABLE_IAP
    usb_car_settings_pending = false;   /* a post lost to a full queue */
#endif
#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
    usb_network_session = false;
    usb_auto_waiting = false;
#endif
    usb_set_host_present(false);
}

#if defined(HAVE_USBSTACK) && !defined(BOOTLOADER)
void usb_set_host_probe(bool on)
{
    queue_post(&usb_queue, USB_HOST_PROBE, on);
}

bool usb_host_probe_active(void)
{
    return usb_host_probe_on;
}

static void usb_host_probe_switch(bool on)
{
    if(on == usb_host_probe_on)
        return;
    usb_host_probe_on = on;
    usb_log(USB_LOG_HOST_MODE, on, 0, 0, 0);
    if(on)
    {
        usb_extract();
        usb_host_probe_enable(true);
#ifdef HAVE_USB_CHARGING_ENABLE
        /* usb_extract() dropped the charge current with the device stack,
         * which on the 6G also stops the battery charging;
         * usb_charging_maxcurrent() answers for the probe */
        usb_charging_maxcurrent_change(usb_charging_maxcurrent());
#endif
        return;
    }

#ifdef HAVE_USB_HOST_AUDIO
    usb_host_audio_stop();
    usb_dac_tried = true;
    usb_dac_polls = 0;
    usb_dac_port_bits = 0;
#endif
    usb_host_probe_enable(false);
    /* Insertions were dropped meanwhile; replay the cable. */
    queue_post(&usb_queue, usb_detect(), 0);
}
#endif

#ifdef HAVE_USB_HOST_AUDIO
void usb_set_dac_output(int mode)
{
    usb_dac_auto = mode != 0;
}

void usb_set_dac_active(bool on)
{
    if(on)
        usb_dac_requested = true;
    queue_post(&usb_queue, USB_HOST_DAC, on);
}

void usb_host_stream(bool on)
{
    queue_post(&usb_queue, USB_HOST_STREAM, on);
}

void usb_host_volume_changed(void)
{
    queue_post(&usb_queue, USB_HOST_VOLUME, 0);
}

bool usb_dac_searching(void)
{
    return usb_dac_requested || usb_dac_polls > 0;
}

bool usb_dac_playing(void)
{
    return !strcmp(usb_host_audio_get_status()->state, "on");
}

static void usb_dac_auto_step(void);

/* USB thread: Turn On starts the search at its polling step, past the
 * setting and once-per-cable checks. It never takes the port from a
 * computer, car or dock that is using it, nor from a serial accessory. */
static void usb_dac_turn(bool on)
{
    if(on && !usb_host_probe_on)
    {
        if(usb_state == USB_INSERTED)
            usb_dac_note("refused: a host answered");
#ifdef IPOD_ACCESSORY_PROTOCOL
        else if(iap_accessory_present())
            usb_dac_note("refused: serial accessory");
#endif
        else
        {
            usb_host_probe_switch(true);
            usb_dac_polls = 1;
            usb_dac_port_bits = 0;
            usb_dac_turned_on = true;
            usb_dac_note("polling (turned on)");
            usb_dac_requested = false;
            usb_dac_auto_step();
            return;
        }
    }
    usb_dac_requested = false;
    if(!on && usb_host_probe_on)
        usb_host_probe_switch(false);
}

static int usb_hub_tmo_cb(struct timeout *tmo)
{
    (void)tmo;
    queue_post(&usb_queue, USB_HOST_HUB, 0);
    return 0;
}

void usb_host_hub_watch(bool on)
{
    if(on)
        timeout_register(&usb_hub_tmo, usb_hub_tmo_cb, HZ, 0);
    else
        timeout_cancel(&usb_hub_tmo);
}

/* USB thread: the DAC gone from its hub port ends host mode, as unplugging
 * it from the player does. */
static void usb_hub_check(void)
{
    if(!usb_dac_playing())
        return;
    if(usb_host_hub_device_present())
        usb_host_hub_watch(true);
    else
        usb_host_probe_switch(false);
}

const struct usb_dac_auto_record *usb_get_dac_auto_record(void)
{
    return &usb_dac_rec;
}

static int usb_dac_tmo_cb(struct timeout *tmo)
{
    (void)tmo;
    queue_post(&usb_queue, USB_HOST_AUTO, 0);
    return 0;
}

/* The first step is the USB_DAC_WAIT timer. A computer, or a car or dock
 * that reads the player as a disk or over iAP, has sent a request by then,
 * which under USB_DETECT_BY_REQUEST moves the state on from USB_POWERED. A
 * bus reset alone does not count: plugging in the Fosi DS2 makes one, and a
 * computer follows its reset with a request within milliseconds. Each later step
 * is one poll of the port, which resets and enumerates a device as soon as
 * one connects. */
static void usb_dac_auto_step(void)
{
    const struct usb_drv_host_enum *e;
    struct usb_drv_host_status st;

    if(usb_dac_polls == 0)
    {
        usb_dac_port_bits = 0;
        usb_dac_turned_on = false;
        usb_dac_rec.bus_resets = usb_record.bus_resets;
        if(!usb_dac_auto)
            usb_dac_note("skipped: setting off");
        else if(usb_dac_tried)
            usb_dac_note("skipped: tried this cable");
        else if(usb_host_probe_on)
            usb_dac_note("skipped: probe screen open");
        else if(usb_state == USB_INSERTED)
            usb_dac_note("skipped: a host answered");
        else if(usb_state != USB_POWERED)
            usb_dac_note("skipped: cable out");
#ifdef IPOD_ACCESSORY_PROTOCOL
        else if(iap_accessory_present())
            usb_dac_note("skipped: serial accessory");
#endif
        else
        {
            usb_host_probe_switch(true);
            usb_dac_polls = 1;
            usb_dac_note("polling");
        }
        if(usb_dac_polls == 0)
            return;
    }

    usb_drv_host_poll(&st);
    usb_dac_port_bits = USB_LOG_HOST_PORT_READ | (st.vbus ? 1 : 0) |
                        (st.connected ? 2 : 0) | (st.enabled ? 4 : 0);
    usb_dac_port_reg = st.nregs ? st.regs[0].val : 0;
    e = usb_host_get_enum();
    if(e->result == 1)
    {
        bool ok = usb_host_audio_start();
        usb_dac_note(ok ? "started" : usb_host_audio_get_status()->state);
        if(ok)
        {
            usb_dac_polls = 0;
            return;
        }
    }
    else if(e->result < 0)
        usb_dac_note(e->step);
#ifdef IPOD_ACCESSORY_PROTOCOL
    else if(iap_accessory_present())
        usb_dac_note("stopped: serial accessory");
#endif
    else if(usb_dac_polls >= USB_DAC_MAX_POLLS)
        usb_dac_note("no device");
    else if(!usb_dac_turned_on && usb_detect() == USB_EXTRACTED)
        usb_dac_note("cable out");
    else
    {
        usb_dac_polls++;
        usb_dac_note("polling");
        timeout_register(&usb_dac_tmo, usb_dac_tmo_cb, USB_DAC_POLL, 0);
        return;
    }
    usb_host_probe_switch(false);
}
#endif

#ifdef USB_ENABLE_IAP
/* Off the bus and back with the drivers as the settings now say, so the host
 * enumerates them as at an unplug and a plug-in. Half a second: a hub may
 * poll its port status only every 255 ms, and misses a shorter absence. */
static void usb_reenumerate(void)
{
    usb_stack_enable(false);
    sleep(HZ / 2);
    usb_iap_set_iap2_mode(usb_iap2_mode);
    usb_stack_enable(true);
#ifdef HAVE_USB_POWER
    /* charge only stays charge only */
    usb_configure_drivers(usb_power_only ? USB_POWERED : USB_INSERTED);
#else
    usb_configure_drivers(USB_INSERTED);
#endif
}
#endif

#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
/* USB thread: off the bus for half a second, as a reconnect for a car is,
 * and back with the drivers usb_network_now now picks */
static void usb_network_rejoin(void)
{
    usb_disk_ejected = false;
    usb_stack_enable(false);
    sleep(HZ / 2);
    usb_stack_enable(true);
    usb_configure_drivers(USB_INSERTED);
}
#endif

/*--- General driver code ---*/
static void NORETURN_ATTR usb_thread(void)
{
    struct queue_event ev;

    while(1)
    {
        queue_wait(&usb_queue, &ev);

        reset_poweroff_timer(); /* Any USB event counts */

        switch(ev.id)
        {
        /*** Main USB thread duties ***/

#ifdef HAVE_USBSTACK
        case USB_NOTIFY_SET_ADDR:
#ifdef USB_DETECT_BY_REQUEST
            /* first sign of a host that addresses before anything else;
             * the class drivers must be on before interfaces are assigned */
            if(usb_state > USB_EXTRACTED) {
                usb_state = USB_INSERTED;
                usb_set_host_present(true);
            }
#endif
            /* intentional fallthrough */
        case USB_NOTIFY_SET_CONFIG:
        case USB_NOTIFY_BUS_RESET:
        case USB_NOTIFY_CLASS_DRIVER:
            if(usb_state <= USB_EXTRACTED)
                break;
            usb_core_handle_notify(ev.id, ev.data);
            break;
        case USB_TRANSFER_COMPLETION:
            if(usb_state <= USB_EXTRACTED)
                break;

#ifdef USB_DETECT_BY_REQUEST
            usb_state = USB_INSERTED;
            usb_set_host_present(true);
#endif

            usb_core_handle_transfer_completion(
                (struct usb_transfer_completion_event_data*)ev.data);
            break;
#endif /* HAVE_USBSTACK */

        case USB_INSERTED:
            if(usb_state != USB_EXTRACTED || usb_host_probe_on)
                break;
            /* data 1 is the return a choice or a USB Mode change posts:
             * a cable pulled meanwhile has had its extraction already */
            if(ev.data && usb_detect() != USB_INSERTED)
                break;

            if(usb_do_screendump())
            {
                usb_state = USB_SCREENDUMP;
                break;
            }

            usb_state = USB_POWERED;

            usb_stack_enable(true);
#ifndef BOOTLOADER
#ifndef HAVE_USB_POWER
            int usb_mode = -1;
#endif
            send_event(SYS_EVENT_USB_INSERTED, &usb_mode);
#endif
#ifdef HAVE_USB_POWER
            /* Power (charging-only) button */
            usb_power_only = usb_mode != USB_MODE_MASS_STORAGE
                             && !usb_mode_drive_only()
                             && !usb_mode_network();
            if(!ev.data && (button_status() & ~USBPOWER_BTN_IGNORE)) {
                usb_power_only = !usb_power_only;
            }
            usb_drive_only_now = usb_mode_drive_only() && !usb_power_only;
            /* A choice made for this connection, as it comes back */
            int choice = usb_choice_pending;
            usb_choice_pending = -1;
            if(choice >= 0) {
                usb_power_only = choice == USB_CHOICE_CHARGE;
                usb_drive_only_now = choice == USB_CHOICE_DRIVE;
            }
            if(!ev.data)
                usb_told_computer = usb_told_car = false;
#ifdef USB_ENABLE_NCM
            usb_network_now = usb_mode_network() && choice < 0
                              && !usb_power_only;
            usb_network_session = usb_network_now;
            usb_auto_waiting = usb_network_now && usb_mode_auto();
            if(usb_auto_waiting) {
                usb_auto_since = current_tick;
                timeout_register(&usb_auto_tmo, usb_auto_tmo_cb,
                                 USB_AUTO_OPEN_WAIT, 0);
            }
#endif
#endif

#ifndef BOOTLOADER
            /* Zero the counters first: a reading has to describe this
             * insertion, not every one since boot. */
            memset(&usb_record, 0, sizeof(usb_record));
            usb_record.tick = current_tick;
            usb_record.btn_status = button_status();
            usb_record.btn_ignore = ~USBPOWER_BTN_IGNORE;
            usb_record.usb_mode = usb_mode;
#ifdef HAVE_USB_POWER
            usb_record.power_only = usb_power_only;
#else
            usb_record.power_only = false;
#endif
            usb_record.acks_expected = -1;   /* no broadcast yet this session */
#ifdef HAVE_USBSTACK
            usb_log(USB_LOG_INSERT, usb_record.power_only, 0, 0, 0);
#endif
#endif

#ifndef USB_DETECT_BY_REQUEST
            usb_state = USB_INSERTED;
            usb_set_host_present(true);
#endif
#ifdef HAVE_USB_HOST_AUDIO
            if(usb_dac_auto && !usb_dac_tried && !usb_drive_only())
            {
                timeout_register(&usb_dac_tmo, usb_dac_tmo_cb,
                                 USB_DAC_WAIT, 0);
                usb_dac_note("waiting for a host");
            }
#endif
            break;
            /* USB_INSERTED */

        case SYS_USB_CONNECTED_ACK:
            if((uint32_t)ev.data != usb_broadcast_seqnum) {
                DEBUGF("usb: late ack %lX < %lX", ev.data, usb_broadcast_seqnum);
                usb_log(USB_LOG_HANDOVER, USB_LOG_HANDOVER_IGNORED, 0,
                        ev.data, usb_broadcast_seqnum);
                break;
            }
            if(usb_num_acks_to_expect == 0) {
                DEBUGF("usb: unexpected ack");
                usb_log(USB_LOG_HANDOVER, USB_LOG_HANDOVER_IGNORED, 1,
                        ev.data, usb_broadcast_seqnum);
                break;
            }
            if(--usb_num_acks_to_expect > 0) {
                DEBUGF("usb: got ack, %d to go...\n", usb_num_acks_to_expect);
                break;
            }

            DEBUGF("usb: all threads have acknowledged the connect.\n");
            usb_log(USB_LOG_HANDOVER, USB_LOG_HANDOVER_DONE,
                    usb_host_present && exclusive_storage_requested, 0, 0);
            if(usb_host_present && exclusive_storage_requested) {
                usb_slave_mode(true);
                exclusive_storage_enabled = true;
#ifdef USB_ENABLE_STORAGE
                usb_signal_class_notify(USB_DRIVER_MASS_STORAGE, 0);
#endif
            }
            break;
            /* SYS_USB_CONNECTED_ACK */

        case USB_EXTRACTED:
#ifdef HAVE_USB_HOST_AUDIO
            usb_dac_tried = false;
#endif
            usb_extract();
            break;
            /* USB_EXTRACTED: */

#ifdef USB_ENABLE_IAP
        case USB_CAR_RECONNECT:
            if(usb_state != USB_INSERTED || usb_car_no_audio)
                break;
            usb_car_no_audio = true;
            usb_log(USB_LOG_IAP2_EVENT, USB_LOG_IAP2_RECONNECT, 0, 0, 0);
            usb_reenumerate();
            break;

        /* A car setting changed with a host connected: it is shown the new
         * offer at once. Not with the disk handed over or about to be, nor
         * once the computer has ejected it: it would be offered an empty
         * drive. */
        case USB_CAR_SETTINGS:
            usb_car_settings_pending = false;
            if(usb_state != USB_INSERTED || !usb_host_present ||
               usb_disk_ejected || exclusive_storage_enabled ||
               usb_host_wants_storage())
                break;
            usb_log(USB_LOG_IAP2_EVENT, USB_LOG_IAP2_RECONNECT, 1, 0, 0);
            usb_reenumerate();
            break;
#endif

#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
        /* Off the bus for half a second, as a reconnect for a car is, and
         * back with the disk or the network in the other's place */
        case USB_NETWORK_SWITCH:
            if(usb_state != USB_INSERTED || !usb_network_session ||
               usb_network_now == (bool)ev.data)
                break;
            usb_network_now = ev.data;
            usb_network_rejoin();
            break;

        /* Auto, and nothing asked for an address: back as the player
         * itself, with the disk, the car's protocols and its own IDs, as
         * Mass Storage would have been. Not when the setting has moved to
         * Network meanwhile. */
        /* data: 1 when a vendor request proved a car, which is then shown
         * the player without the sound card, as a car is */
        case USB_NETWORK_AUTO_END:
            if(usb_state != USB_INSERTED || (!ev.data && !usb_auto_waiting))
                break;
            usb_auto_waiting = false;
            if(!usb_mode_auto())
                break;
            if(!ev.data)
                usb_log(USB_LOG_NCM, USB_LOG_NCM_AUTO, 0,
                        usb_auto_waited_ms(), usb_ncm_link_up());
#ifdef USB_ENABLE_IAP
            else
                usb_car_no_audio = true;
#endif
            usb_network_now = false;
            usb_network_session = false;
            usb_network_rejoin();
            break;
#endif

#if defined(HAVE_USB_POWER) && defined(USB_FULL_INIT) && !defined(BOOTLOADER)
        /* A choice for this connection: off the bus and back as the disk,
         * charging only or Drive Only, for as long as the cable stays in.
         * Not with the disk handed over. */
        case USB_CHOICE:
            if(usb_state != USB_INSERTED || exclusive_storage_enabled)
                break;
            usb_choice_pending = ev.data;
            usb_extract();
            sleep(HZ / 2);
            queue_post(&usb_queue, USB_INSERTED, 1);
            break;

        /* The USB Mode the menu settled on: off the bus long enough for the
         * host to see the player go, and back in it, as a replug would be.
         * Not when the player is in that mode already, nor with the disk
         * handed over. */
        case USB_MODE_CHANGED:
        {
            bool power = usb_mode != USB_MODE_MASS_STORAGE
                         && !usb_mode_drive_only()
                         && !usb_mode_network();

            if(usb_state != USB_INSERTED || exclusive_storage_enabled
               || (power == usb_power_only
                   && (usb_mode_drive_only() && !power) == usb_drive_only_now
#ifdef USB_ENABLE_NCM
                   && usb_mode_network() == usb_network_session
#endif
                   ))
                break;
            usb_extract();
            sleep(HZ / 2);
            queue_post(&usb_queue, USB_INSERTED, 1);
            break;
        }
#endif

#if defined(HAVE_USBSTACK) && !defined(BOOTLOADER)
        case USB_HOST_PROBE:
            usb_host_probe_switch(ev.data);
            break;
#endif
#ifdef HAVE_USB_HOST_AUDIO
        case USB_HOST_AUTO:
            usb_dac_auto_step();
            break;
        case USB_HOST_DAC:
            usb_dac_turn(ev.data);
            break;
        case USB_HOST_HUB:
            usb_hub_check();
            break;
        case USB_HOST_STREAM:
            if(!usb_host_probe_on)
                break;
            if(ev.data)
                usb_host_audio_start();
            else
                usb_host_audio_stop();
            break;
        case USB_HOST_VOLUME:
            usb_host_audio_volume();
            break;
#endif

        /*** Miscellaneous USB thread duties ***/

        /* HOTSWAP */
#ifdef HAVE_HOTSWAP
        case SYS_HOTSWAP_INSERTED:
        case SYS_HOTSWAP_EXTRACTED:
#if CONFIG_STORAGE_HAS(MMC)
        case USB_REENABLE:
#endif
            usb_handle_hotswap(ev.id);
            break;
#endif

        /* FIREWIRE */
#ifdef USB_FIREWIRE_HANDLING
        case USB_REQUEST_REBOOT:
            if(usb_reboot_button())
                try_reboot();
            break;
#endif

        /* CHARGING */
#if defined(HAVE_USB_CHARGING_ENABLE) && defined(HAVE_USBSTACK)
        case USB_CHARGER_UPDATE:
            usb_charging_maxcurrent_change(usb_charging_maxcurrent());
            break;
#endif

        /* CLOSE */
#ifdef USB_DRIVER_CLOSE
        case USB_QUIT:
            thread_exit();
            break;
#endif
        } /* switch */
    } /* while */
}

#if defined(HAVE_USB_CHARGING_ENABLE) && defined(HAVE_USBSTACK)
void usb_charger_update(void)
{
    queue_post(&usb_queue, USB_CHARGER_UPDATE, 0);
}
#endif

#ifdef USB_STATUS_BY_EVENT
#if 0 /* usb_dw_gonak_effective: failed! PANIC */
static int usb_status_tmo_callback(struct timeout* tmo)
{
    if(usb_monitor_enabled)
    {
        int current_status = usb_detect();
        int* last_status = (int*)tmo->data;

        if(current_status != *last_status)
        {
            /* Signal changed during the timeout; wait longer */
            *last_status = current_status;
            return USB_DEBOUNCE_TIME;
        }

        /* Signal is stable, post the event. The thread will deal with
         * any spurious transitions (like inserted -> inserted). */
        queue_post(&usb_queue, current_status, 0);
    }

    return 0;
}
#endif

void usb_status_event(int current_status)
{
#if 0 /* usb_dw_gonak_effective: failed! PANIC */
    static struct timeout tmo;
    static int last_status = USB_EXTRACTED;
#endif

    /* Caller isn't expected to filter for changes in status.
     * current_status:
     *   USB_INSERTED, USB_EXTRACTED
     */
    if(usb_monitor_enabled)
    {
        int oldstatus = disable_irq_save(); /* Dual-use function */
#if 0 /* usb_dw_gonak_effective: failed! PANIC */
        last_status = current_status;
        timeout_register(&tmo, usb_status_tmo_callback, USB_DEBOUNCE_TIME,
                         (intptr_t)&last_status);
#else
        queue_remove_from_head(&usb_queue, current_status);
        queue_post(&usb_queue, current_status, 0);
#endif
        restore_irq(oldstatus);
    }
}

void usb_start_monitoring(void)
{
    int oldstatus = disable_irq_save(); /* Sync to event */
    int status = usb_detect();

    usb_monitor_enabled = true;

    /* An event may have been missed because it was sent before monitoring
     * was enabled due to the connector already having been inserted before
     * before or during boot. */
    usb_status_event(status);

#ifdef USB_FIREWIRE_HANDLING
    if(firewire_detect())
        usb_firewire_connect_event();
#endif

    restore_irq(oldstatus);
}

#ifdef USB_FIREWIRE_HANDLING
void usb_firewire_connect_event(void)
{
    queue_post(&usb_queue, USB_REQUEST_REBOOT, 0);
}
#endif /* USB_FIREWIRE_HANDLING */

#else /* !USB_STATUS_BY_EVENT */

static void usb_tick(void)
{
    static int usb_countdown = -1;
    static int last_usb_status = USB_EXTRACTED;
#ifdef USB_FIREWIRE_HANDLING
    static int firewire_countdown = -1;
    static int last_firewire_status = false;
#endif

    if(usb_monitor_enabled)
    {
#ifdef USB_FIREWIRE_HANDLING
        int current_firewire_status = firewire_detect();
        if(current_firewire_status != last_firewire_status)
        {
            last_firewire_status = current_firewire_status;
            firewire_countdown = USB_DEBOUNCE_POLL;
        }
        else
        {
            /* Count down until it gets negative */
            if(firewire_countdown >= 0)
                firewire_countdown--;

            /* Report status when the signal has been stable long enough */
            if(firewire_countdown == 0)
            {
                queue_post(&usb_queue, USB_REQUEST_REBOOT, 0);
            }
        }
#endif /* USB_FIREWIRE_HANDLING */

        int current_status = usb_detect();

        /* Only report when the status has changed */
        if(current_status != last_usb_status)
        {
            last_usb_status = current_status;
            usb_countdown = USB_DEBOUNCE_POLL;
        }
        else
        {
            /* Count down until it gets negative */
            if(usb_countdown >= 0)
                usb_countdown--;

            /* Report status when the signal has been stable long enough */
            if(usb_countdown == 0)
            {
                queue_post(&usb_queue, current_status, 0);
            }
        }
    }
#if CONFIG_STORAGE_HAS(MMC)
    if(usb_mmc_countdown > 0)
    {
        usb_mmc_countdown--;
        if(usb_mmc_countdown == 0)
            queue_post(&usb_queue, USB_REENABLE, 0);
    }
#endif
}
void usb_start_monitoring(void)
{
    usb_monitor_enabled = true;
}
#endif /* USB_STATUS_BY_EVENT */

void usb_acknowledge(long id, intptr_t seqnum)
{
    if(id == SYS_USB_CONNECTED_ACK)
        usb_log(USB_LOG_HANDOVER, USB_LOG_HANDOVER_ACK, 0, thread_self(),
                seqnum);
    queue_post(&usb_queue, id, seqnum);
}
#endif /* USB_FULL_INIT */

void usb_init(void)
{
    /* Do required hardware inits first. For software USB the driver has
     * to make sure this won't trigger a transfer completion before the
     * queue and thread are created. */
    usb_init_device();

#ifdef USB_FULL_INIT
    usb_enable(false);

    queue_init(&usb_queue, true);
#ifdef BOOTLOADER
    usb_thread_entry = create_thread(usb_thread, usb_stack,
                       sizeof(usb_stack), 0, usb_thread_name
                       IF_PRIO(, PRIORITY_REALTIME) IF_COP(, CPU));
#else
    usb_thread_entry = create_thread(usb_thread, usb_stack,
                       sizeof(usb_stack), 0, usb_thread_name
                       IF_PRIO(, PRIORITY_SYSTEM) IF_COP(, CPU));
#endif
#ifndef USB_STATUS_BY_EVENT
    tick_add_task(usb_tick);
#endif
#endif /* USB_FULL_INIT */

#if defined(USB_ENABLE_STORAGE) && !defined(BOOTLOADER)
    /* Here and nowhere later: this runs before audio_init() claims the rest of
     * the RAM, so the mass-storage transfer buffers cost nothing to obtain.
     * Asked for once a host is talking to us, the same allocation stalls the
     * USB thread long enough to lose the connection -- see the function. */
    usb_storage_alloc_buffers();
#endif
}

void usb_wait_for_disconnect(struct event_queue *q)
{
#ifdef USB_FULL_INIT
    struct queue_event ev;

    /* Don't return until we get SYS_USB_DISCONNECTED */
    while(1)
    {
        queue_wait(q, &ev);
        if(ev.id == SYS_USB_DISCONNECTED)
            return;
    }
#endif /* USB_FULL_INIT */
    (void)q;
}

int usb_wait_for_disconnect_w_tmo(struct event_queue *q, int ticks)
{
#ifdef USB_FULL_INIT
    struct queue_event ev;

    /* Don't return until we get SYS_USB_DISCONNECTED or SYS_TIMEOUT */
    while(1)
    {
        queue_wait_w_tmo(q, &ev, ticks);
        switch(ev.id)
        {
            case SYS_USB_DISCONNECTED:
                return 0;
            case SYS_TIMEOUT:
                return 1;
        }
    }
#endif /* USB_FULL_INIT */
    (void)q; (void)ticks;
    return 0;
}

#ifdef USB_DRIVER_CLOSE
void usb_close(void)
{
    unsigned int thread = usb_thread_entry;
    usb_thread_entry = 0;

    if(thread == 0)
        return;

#ifndef USB_STATUS_BY_EVENT
    tick_remove_task(usb_tick);
#endif
    usb_monitor_enabled = false;
    queue_post(&usb_queue, USB_QUIT, 0);
    thread_wait(thread);
}
#endif /* USB_DRIVER_CLOSE */

bool usb_inserted(void)
{
    return usb_state == USB_INSERTED || usb_state == USB_POWERED;
}

#if defined(USB_FULL_INIT)
/* Whether a host has spoken to us, rather than a cable merely supplying 5V.
 * usb_inserted() covers USB_POWERED too, so a charger satisfies it.
 *
 * Where USB_DETECT_BY_REQUEST is defined this turns true on the first
 * completed control transfer -- before SET_ADDRESS, so callers have time to
 * stand down and leave the controller the CPU it needs to answer. Elsewhere it
 * follows cable detect. False again once the host has ejected the disk: from
 * then on it is a charger, and work that waits for the host to go can run. */
bool usb_host_is_present(void)
{
    return usb_host_present && !usb_disk_ejected;
}

/* Storage is requested at a configuration that needs it, or when that
 * configuration's handover hold ends, and released at one without it. Until
 * the host has settled it counts as wanting the disk: one that unconfigures
 * us mid-session releases it before it asks again. */
bool usb_host_wants_storage(void)
{
#if defined(HAVE_USBSTACK) && !defined(BOOTLOADER)
    return usb_host_is_present()
           && (exclusive_storage_requested || usb_core_storage_pending());
#else
    return usb_host_is_present();
#endif
}

/* Fixed at insertion, as the drivers are: a setting changed mid-session would
 * otherwise re-enumerate with a configuration count the enabled drivers do
 * not match. A cable held to charge only stays charge only. */
bool usb_drive_only(void)
{
#if defined(HAVE_USB_POWER) && defined(USB_FULL_INIT)
    return usb_drive_only_now;
#else
    return false;
#endif
}

bool usb_exclusive_storage(void)
{
    /* Storage isn't actually exclusive until slave mode has been entered */
    return exclusive_storage_enabled;
}

/* exclusive storage mode transision
 * HAVE_USBSTACK:
 * (inserted)
 * usb_set_host_present(true)
 *   usb_configure_drivers(USB_INSERTED)
 * ...
 * (SET_CONFIG(n) which requires exclusive storage)
 * usb_core_do_set_config(n)
 *   usb_request_exclusive_storage()
 *     exclusive_storage_requested = true
 * ...
 * (all threads acked)
 * usb_slave_mode(true)
 *   disk_unmount_all()
 * exclusive_storage_enabled = true
 * (exclusive mode done)
 * ...
 * (extracted, or SET_CONFIG(m) which does not require exclusive storage)
 * usb_core_do_set_config(m)
 *   usb_release_exclusive_storage()
 *     exclusive_storage_requested = false
 *     exclusive_storage_enabled = false
 *       usb_slave_mode(false)
 *         disk_mount_all()
 *
 * !HAVE_USBSTACK:
 * (inserted)
 * usb_set_host_present(true)
 *   usb_configure_drivers(USB_INSERTED)
 *     usb_request_exclusive_storage()
 *       exclusive_storage_requested = true
 * ...
 * (all threads acked)
 * usb_slave_mode(true)
 *   disk_unmount_all()
 * exclusive_storage_enabled = true
 * ...
 * (extracted)
 *    usb_set_host_present(false)
 *      usb_configure_drivers(USB_EXTRACTED)
 *          usb_release_exclusive_storage()
 *          ..
 * */

void usb_request_exclusive_storage(void)
{
    if(exclusive_storage_requested || usb_disk_ejected) {
        usb_log(USB_LOG_HANDOVER, USB_LOG_HANDOVER_REFUSED, 0,
                exclusive_storage_requested, usb_disk_ejected);
        return;
    }

    exclusive_storage_requested = true;
    usb_broadcast_seqnum += 1;
    usb_num_acks_to_expect = queue_broadcast(SYS_USB_CONNECTED, usb_broadcast_seqnum) - 1;
    DEBUGF("usb: waiting for %d acks...\n", usb_num_acks_to_expect);
    usb_log(USB_LOG_HANDOVER, USB_LOG_HANDOVER_ASKED, usb_num_acks_to_expect,
            usb_broadcast_seqnum, 0);
#ifndef BOOTLOADER
    usb_record.acks_expected = usb_num_acks_to_expect;
    usb_record.broadcast_tick = current_tick;
#endif
    if(usb_num_acks_to_expect == 0 && usb_host_present) {
        usb_slave_mode(true);
        exclusive_storage_enabled = true;
#ifdef USB_ENABLE_STORAGE
        usb_signal_class_notify(USB_DRIVER_MASS_STORAGE, 0);
#endif
    }
}

void usb_release_exclusive_storage(void)
{
    int bccount;
    if(!exclusive_storage_requested) {
        return;
    }
    exclusive_storage_requested = false;
    usb_num_acks_to_expect = 0;

    if(exclusive_storage_enabled) {
        usb_slave_mode(false);
    }
    exclusive_storage_enabled = false;

    /* Tell all threads that we are back in business */
    bccount = queue_broadcast(SYS_USB_DISCONNECTED, 0) - 1;
#ifdef DEBUG
    DEBUGF("USB extracted. Broadcast to %d threads...\n", bccount);
#else
    (void)bccount;
#endif
    return;
}

/* USB thread, once the host has ejected every drive. The player stays
 * configured, so it keeps the current the host granted and goes on charging. */
void usb_storage_ejected(void)
{
    usb_disk_ejected = true;
    usb_release_exclusive_storage();
#if defined(USB_ENABLE_STORAGE) && !defined(BOOTLOADER)
    usb_core_storage_ejected();
#endif
#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
    /* Disk Mode from a Network session ends at the eject */
    if(usb_network_session && !usb_network_now)
        queue_post(&usb_queue, USB_NETWORK_SWITCH, true);
#endif
}

#if defined(USB_ENABLE_NCM) && defined(USB_FULL_INIT)
void usb_network_switch(bool network)
{
    queue_post(&usb_queue, USB_NETWORK_SWITCH, network);
}

void usb_network_answered(void)
{
    if(!usb_auto_stop(1, 1))
        return;
#ifdef HAVE_USB_POWER
    if(usb_mode == USB_MODE_ASK && !usb_told_computer) {
        usb_told_computer = true;
        usb_log(USB_LOG_NCM, USB_LOG_NCM_ASK, 0, 0, 0);
        queue_broadcast(SYS_USB_COMPUTER, 0);
    }
#endif
}

void usb_network_vendor_request(int request)
{
    if(!usb_auto_stop(2, request))
        return;
    queue_post(&usb_queue, USB_NETWORK_AUTO_END, 1);
}
#endif

#ifdef HAVE_USB_POWER
#if defined(USB_FULL_INIT) && !defined(BOOTLOADER)
static struct timeout usb_mode_tmo;

static int usb_mode_tmo_cb(struct timeout *tmo)
{
    (void)tmo;
    queue_post(&usb_queue, USB_MODE_CHANGED, 0);
    return 0;
}
#endif

/* The USB Mode setting as its menu sets it, at every step through the
 * values: once a choice has stood a second, a connected player changes to
 * it */
void usb_set_mode_now(int mode)
{
    usb_set_mode(mode);
#if defined(USB_FULL_INIT) && !defined(BOOTLOADER)
    timeout_register(&usb_mode_tmo, usb_mode_tmo_cb, HZ, 0);
#endif
}

void usb_choose(int choice)
{
#if defined(USB_FULL_INIT) && !defined(BOOTLOADER)
    queue_post(&usb_queue, USB_CHOICE, choice);
#else
    (void)choice;
#endif
}
#endif

bool usb_storage_is_ejected(void)
{
    return usb_disk_ejected;
}

#ifdef USB_ENABLE_HID
void usb_set_hid(bool enable)
{
    usb_hid = enable;
    usb_core_enable_driver(USB_DRIVER_HID, usb_hid && !usb_drive_only());
}
#endif /* USB_ENABLE_HID */

#ifdef USB_ENABLE_IAP
/* What a host is offered changed: one connected now is shown it at once
 * (USB_CAR_SETTINGS), else the next connection takes it. One post at a time:
 * the handler reads the values as they are when it runs. */
static void usb_car_setting_changed(void)
{
    if(usb_car_settings_pending)
        return;
    usb_car_settings_pending = true;
    queue_post(&usb_queue, USB_CAR_SETTINGS, 0);
}

/* Takes effect at the next enumeration, either way: off mid-connection would
 * skip the driver's disconnect at unplug, leaving the mixer on the iAP
 * sink. */
void usb_set_iap(bool enable)
{
    if(usb_iap == enable)
        return;
    usb_iap = enable;
    usb_car_setting_changed();
}

/* At the next enumeration too: off mid-session would leave a car's link
 * running with nothing answering it */
void usb_set_iap2_mode(int mode)
{
    if(usb_iap2_mode == mode)
        return;
    usb_iap2_mode = mode;
    usb_car_setting_changed();
}

/* The iPod Classic's are the 160 GB model's, which serial iAP reports where
 * USB has no setting; the iPhone 4's are those ipod-gadget answers cars with.
 * The iPod Video's model ID is the one Rockbox's first serial iAP code sent,
 * with the 30 GB 5G's part number. Every Lightning iPhone reports 0x12a8,
 * which head units that take only "iPhone 5 and later" (Uconnect 5) look for;
 * no source gives a Lightning model ID, so it sends the iPhone 4's */
static const struct usb_identity identities[] = {
    [USB_IDENTITY_OWN]          = { 0,      0x00130200, "MC293", false },
    [USB_IDENTITY_IPOD_VIDEO]   = { 0x1209, 0x000B0010, "MA002", false },
    [USB_IDENTITY_IPOD_CLASSIC] = { 0x1261, 0x00130200, "MC293", false },
    [USB_IDENTITY_IPHONE_4]     = { 0x1297, 0x00111349, "MC676", true  },
    [USB_IDENTITY_IPHONE_5]     = { 0x12a8, 0x00111349, "MD297", true  },
};
#ifdef USB_IAP_IDENTITY_ONLY
static int identity = USB_IDENTITY_IPOD_CLASSIC;
#else
static int identity = USB_IDENTITY_OWN;
#endif

void usb_set_identity(int new_identity)
{
    if(new_identity >= USB_IDENTITY_FIRST &&
       new_identity < (int)ARRAYLEN(identities) &&
       new_identity != identity)
    {
        identity = new_identity;
        usb_car_setting_changed();
    }
}

const struct usb_identity* usb_identity(void)
{
    return &identities[identity];
}

/* Any thread or an interrupt */
void usb_car_found(void)
{
    if(usb_audio_wanted())
        queue_post(&usb_queue, USB_CAR_RECONNECT, 0);
#ifdef HAVE_USB_POWER
    /* once a connection: the car asks again each time it reconnects */
    if(!usb_told_car) {
        usb_told_car = true;
        usb_log(USB_LOG_NCM, USB_LOG_NCM_ASK, 0, 1, 0);
        queue_broadcast(SYS_USB_CAR, 0);
    }
#endif
}
#endif /* USB_ENABLE_IAP */

#ifdef USB_ENABLE_SERIAL
void usb_set_serial(bool enable)
{
    usb_serial = enable;
    usb_core_enable_driver(USB_DRIVER_SERIAL, usb_serial && !usb_drive_only());
}

bool usb_get_serial(void)
{
    return usb_serial;
}
#endif /* USB_ENABLE_SERIAL */

#ifdef USB_ENABLE_AUDIO
void usb_set_audio(int value)
{
    usb_audio = value;
}
#endif /* USB_ENABLE_AUDIO */

#ifdef HAVE_USB_POWER
bool usb_powered_only(void)
{
    return usb_power_only;
}
#endif /* HAVE_USB_POWER */

#endif /* HAVE_USBSTACK && defined(USB_FULL_INIT) */

#elif defined(USB_NONE)
/* Dummy functions for USB_NONE  */

bool usb_inserted(void)
{
    return false;
}

bool usb_host_is_present(void)
{
    return false;
}

void usb_acknowledge(long id, intptr_t seqnum)
{
    (void)id;
    (void)seqnum;
}

void usb_init(void)
{
}

void usb_start_monitoring(void)
{
}

int usb_detect(void)
{
    return USB_EXTRACTED;
}

void usb_wait_for_disconnect(struct event_queue *q)
{
   (void)q;
}
#endif /* USB_NONE */
