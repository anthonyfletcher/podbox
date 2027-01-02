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
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#ifndef _USB_H_
#define _USB_H_

#include "config.h"
#include "kernel.h"
#include "button.h"

/** USB introduction
 * Targets which do not have any hardware support for USB, and cannot even detect
 * it must define USB_NONE. Otherwise, they must at least implement USB
 * detection.
 *
 * USB architecture
 * The USB code is split into several parts:
 * - usb: manages the USB connection
 * - usb_core: implements a software USB stack based on usb_drv
 * - usb_drv: implements the USB protocol based on some hardware transceiver/core
 * - usb_{hid,storage,...}: implement USB functionalities based on usb_core
 * Note that not all those are compiled in, in particular in the case of a
 * hardware USB stack, or when the driver doesn't support all types of transfers.
 *
 * Software versus hardware USB stack
 * A very important thing to keep in mind is that there are two very different
 * situations:
 * - software USB stack: the device only provides a USB transceiver and the
 *   USB stack must be implemented entirely in software. In this case the target
 *   must define HAVE_USBSTACK, correctly set CONFIG_USBOTG and implement a driver
 *   for the transceiver.
 * - hardware USB stack: the device has a dedicated chip which implements the
 *   USB stack in hardware. In this case the target must *NOT* define HAVE_USBSTACK
 *   but can still define CONFIG_USBOTG and implement a driver to enable/disable
 *   the USB hardware.
 *
 * USB ignore buttons
 * In some cases, the user wants to prevent Rockbox from entering USB mode. It
 * can do so by holding a button while inserting the cable. By default any button
 * will prevent the USB mode from kicking-in, so targets can optionally define
 * USBPOWER_BTN_IGNORE to a mask of buttons to ignore in this check.
 *
 * USB states
 * It is important to understand that the usb code can be in one of three states:
 * - extracted: no USB cable is plugged
 * - powered-only: a USB cable is plugged but the USB mode will not be entered,
 *   either because no host was detected or because the user requested so.
 * - inserted: a USB cable is plugged and the USB mode has been entered, either
 *   the software or hardware stack is running.
 *
 * USB exclusive mode
 * Either in hardware or software stack, if the USB was configured to run in
 * mass storage mode, it will require exclusive access to the disk and ask all
 * threads to release any file handle and stop using the disks. It does so by
 * broadcasting a SYS_USB_CONNECTED message, which threads must acknowledge using
 * usb_acknowledge(SYS_USB_CONNECTED_ACK, ev.data). They must not access the disk
 * until SYS_USB_DISCONNECTED is broadcast. To ease waiting, threads can call
 * usb_wait_for_disconnect() or usb_wait_for_disconnect_w_tmo() on their waiting
 * queue.
 *
 * USB detection
 * Except when no usb code is compiled at all (USB_NONE), the usb thread keeps
 * track of the USB insertion state, which can be either USB_INSERTED (meaning
 * 5v is present) or USB_EXTRACTED. Each target must implement usb_detect()
 * to report the insertion state.
 * Targets which support insertion/extraction interrupts must define
 * USB_STATUS_BY_EVENT and notify the thread on changes by calling
 * usb_status_event() with the new state. Other targets must *not* define
 * USB_STATUS_BY_EVENT and the usb thread by regularly poll the insertion state
 * using usb_detect().
 *
 * USB powering & charging
 * Device which can be powered from USB must define HAVE_USB_POWER. Note that
 * powering doesn't imply charging (for example a AA-powered device can be
 * powered from USB but not charged), charging sources are reported by the
 * power subsystem (see power.h). The USB specification mandates the maximum
 * current which can be drawn under which cirmcunstances. Device which cannot
 * control the charge current should make sure it is always <100mA to meet the
 * USB specification. Device with configurable charging current which support
 * >=100mA must define HAVE_USB_CHARGING_ENABLE and implement
 * usb_charging_maxcurrent_change() to let the usb thread control the maximum
 * charging control.
 * */

#if defined(IPOD_COLOR) || defined(IPOD_4G) \
 || defined(IPOD_MINI)  || defined(IPOD_MINI2G)
#define USB_FIREWIRE_HANDLING
#endif

/* Messages from usb_tick and thread states */
enum
{
    USB_SCREENDUMP = -1,     /* State */
    USB_EXTRACTED = 0,       /* Event+State */
    USB_INSERTED,            /* Event+State */
    USB_POWERED,             /* State - transitional indicator if no host */
#if CONFIG_STORAGE_HAS(MMC)
    USB_REENABLE,            /* Event */
#endif
#ifdef HAVE_USBSTACK
    USB_TRANSFER_COMPLETION, /* Event */
    USB_NOTIFY_SET_ADDR,     /* Event */
    USB_NOTIFY_SET_CONFIG,   /* Event */
    USB_NOTIFY_BUS_RESET,    /* Event */
    USB_NOTIFY_CLASS_DRIVER, /* Event - notify_event() of specified class driver */
    USB_HOST_PROBE,          /* Event - data: port to the host probe or back */
#ifdef HAVE_USB_HOST_AUDIO
    USB_HOST_AUTO,           /* Event - the next step of looking for a DAC */
    USB_HOST_DAC,            /* Event - data: DAC output on now, or off */
    USB_HOST_HUB,            /* Event - read the hub port a DAC is on */
    USB_HOST_STREAM,         /* Event - data: stream to the probe's DAC, or stop */
    USB_HOST_VOLUME,         /* Event - set the DAC's volume to the player's */
#endif
#ifdef USB_ENABLE_IAP
    USB_CAR_RECONNECT,       /* Event - a car: again without the sound card */
    USB_CAR_SETTINGS,        /* Event - a car setting changed: again with it */
#endif
#ifdef USB_ENABLE_NCM
    USB_NETWORK_SWITCH,      /* Event - data: the network again, or the disk */
#endif
#ifdef HAVE_USB_POWER
    USB_CHOICE,              /* Event - data: a USB_CHOICE_*, and the insertion
                              * it was asked for << 8 */
    USB_CONNECT_STEP,        /* Event - a step of Automatic went unanswered */
    USB_CONNECT_HEARD,       /* Event - data: the USB_HEARD_* the host used */
    USB_CAR_FOUND,           /* Event - data: the request that proved a car */
#endif
#ifdef HAVE_USB_POWER
    USB_MODE_CHANGED,        /* Event - the USB Mode setting stood a second */
#endif
#endif
#ifdef USB_FIREWIRE_HANDLING
    USB_REQUEST_REBOOT,      /* Event */
#endif
    USB_QUIT,                /* Event */
#if defined(HAVE_USB_CHARGING_ENABLE) && defined(HAVE_USBSTACK)
    USB_CHARGER_UPDATE,      /* Event */
#endif
#ifdef HAVE_BOOTLOADER_USB_MODE
    USB_HANDLED,             /* Bootloader status code */
#endif
};

/* With a Computer (the USB Mode setting): what any host but a car gets */
enum
{
    USB_MODE_AUTO,      /* the network, Disk Mode, the disk alone, then
                         * charging, each until the host uses it */
    USB_MODE_NETWORK,   /* the network adapter in place of the disk */
    USB_MODE_MASS_STORAGE, /* with the sound card while usb_set_audio() is on */
    USB_MODE_SOUND_CARD, /* the sound card and no disk */
    USB_MODE_ADB,
    USB_MODE_CHARGE,
};

/* When Connected */
enum
{
    USB_CONNECT_AUTO,   /* a car gets In a Car's, any other host USB Mode's */
    USB_CONNECT_ASK,    /* off the bus while a card asks what to connect
                         * as */
    USB_CONNECT_CHARGE, /* HID alone, whatever the host */
};

/* In a Car: what a host that proves a car gets */
enum
{
    USB_CAR_AUTO,       /* Play from Car, the disk alone, then charging, each
                         * until the car uses it */
    USB_CAR_PLAY,       /* the player, with its accessory protocols */
    USB_CAR_DRIVE,      /* Drive Only */
    USB_CAR_CHARGE,     /* HID alone */
};

/* What Ask's card connects its insertion as */
enum
{
    USB_CHOICE_CAR,     /* In a Car's Play from Car */
    USB_CHOICE_DISK,
    USB_CHOICE_SOUND_CARD,
    USB_CHOICE_NETWORK,
    USB_CHOICE_DRIVE,   /* Drive Only */
    USB_CHOICE_CHARGE,  /* HID alone */
};

/* What a host used of what it was offered, which ends a step of Automatic */
#define USB_HEARD_DISK      1   /* a command to the disk */
#define USB_HEARD_NETWORK   2   /* the network link opened */
#define USB_HEARD_ACCESSORY 4   /* an iAP report */

#ifndef HAVE_USB_ADB
/* Drive Only: mass storage and nothing else -- one configuration, the
 * player's own product ID, no accessory, audio or HID interface. The USB
 * Mode setting stores its place in the list, which is ADB's value; a target
 * with ADB has no Drive Only. */
#define USB_MODE_DRIVE_ONLY USB_MODE_ADB
#endif

#ifdef HAVE_USB_POWER
/*allow people to define this in config-target.h if they need it*/
#if !defined(USBPOWER_BTN_IGNORE)
#define USBPOWER_BTN_IGNORE 0
#endif

#if defined(BOOTLOADER)
#define USBMODE_DEFAULT USB_MODE_MASS_STORAGE
#else
#define USBMODE_DEFAULT USB_MODE_MASS_STORAGE
#endif

#endif

#ifdef HAVE_USBSTACK
/* USB class drivers */
enum {
#ifdef USB_ENABLE_STORAGE
    USB_DRIVER_MASS_STORAGE,
#endif
#ifdef USB_ENABLE_SERIAL
    USB_DRIVER_SERIAL,
#endif
#ifdef USB_ENABLE_CHARGING_ONLY
    USB_DRIVER_CHARGING_ONLY,
#endif
#ifdef USB_ENABLE_HID
    USB_DRIVER_HID,
#endif
#ifdef USB_ENABLE_AUDIO
    USB_DRIVER_AUDIO,
#endif
#ifdef USB_ENABLE_IAP
    USB_DRIVER_IAP,
#endif
#ifdef USB_ENABLE_NCM
    USB_DRIVER_NCM,
#endif
    USB_NUM_DRIVERS
};

struct usb_transfer_completion_event_data;
#endif /* HAVE_USBSTACK */

/* initialise the usb code and thread */
void usb_init(void) INIT_ATTR;
/* target must implement this to enable/disable the usb transceiver/core */
void usb_enable(bool on);
#ifdef HAVE_USBSTACK
/* target: clock the controller for the host probe, and start or stop it */
void usb_host_probe_enable(bool on);
#ifdef HAVE_USB_HOST_VBUS
/* Whether the 5 V on the port is the player's own, for the device it hosts */
bool usb_host_vbus_on(void);
#endif
#endif
/* called after host has been detected */
void usb_attach(void);
/* enable usb detection monitoring; before this function is called, all usb
 * detection changes are ignored */
void usb_start_monitoring(void) INIT_ATTR;
void usb_close(void);
/* acknowledge usb connection, typically with SYS_USB_CONNECTED_ACK */
void usb_acknowledge(long id, intptr_t seqnum);
/* block the current thread until SYS_USB_DISCONNECTED has been broadcast */
void usb_wait_for_disconnect(struct event_queue *q);
/* same as usb_wait_for_disconnect() but with a timeout, returns 1 on timeout */
int usb_wait_for_disconnect_w_tmo(struct event_queue *q, int ticks);
/* check whether USB is plugged, note that this is the official value which has
 * been reported to the thread */
bool usb_inserted(void);

/* True only once a host has issued a request, where the target can tell --
 * unlike usb_inserted(), which a charger also satisfies. Use this to decide
 * whether to stand work down for an enumeration that is about to happen. */
bool usb_host_is_present(void);
/* Whether the host may yet take the disk: a host is present and has either
 * asked for storage or not settled on a configuration. False through a
 * session with a car, a dock or Charge Only, which usb_host_is_present()
 * spans whole. Work that would hold the disk or the CPU waits on this. */
bool usb_host_wants_storage(void);
/* USB Mode is Drive Only, and this connection is not charge only */
bool usb_drive_only(void);
/* check whether USB is plugged, note that this is the raw hardware value */
int usb_detect(void);

#ifndef BOOTLOADER
/* What the last cable insertion decided, and how far the handover got.
 *
 * Diagnostic only. A connect that appears to do nothing is either charging-only
 * (no broadcast, the UI stays live) or a handover waiting on a thread that has
 * not acknowledged -- and nothing on screen tells those apart. Read by the
 * debug menu's "USB info". */
struct usb_insert_record
{
    long tick;               /* current_tick at insertion */
    long broadcast_tick;     /* ...and when SYS_USB_CONNECTED went out */
    int  btn_status;         /* button_status() at insertion */
    int  btn_ignore;         /* the mask it is tested against; nonzero AND
                              * inverts the mass-storage/charge decision */
    int  usb_mode;           /* USB_MODE_* the settings asked for */
    bool power_only;         /* charging only: no broadcast, no mass storage */
    int  acks_expected;      /* threads owing an ack at broadcast, -1 = none sent */
    int  acks_remaining;     /* still owed -- nonzero here is a stuck handover */
    bool storage_handed_over;/* disk_unmount_all() ran; the host has the disk */

    /* Enumeration waypoints, counted since insertion. Which of these stops
     * moving says where the connection died:
     *   set_addr 0            -> never enumerated at all
     *   set_config 0          -> descriptors rejected; never configured
     *   drv_active no storage -> the driver was not enabled or not in this
     *                            config
     *   drv_error has storage -> its init_connection() failed
     *   exclusive_required 0  -> nothing asked for the disk, hence no broadcast
     *   bus_resets climbing   -> the host keeps giving up and retrying */
    int  bus_resets;
    int  setups;             /* control requests received from the host */
    int  last_setup;         /* bRequest of the last one */
    int  set_addr;           /* SET_ADDRESS handled */
    int  set_config;         /* SET_CONFIGURATION handled */
    int  last_config;        /* value of the last one (0 = deconfigured) */
    int  drv_active;         /* bitmask by USB_DRIVER_*, at last set_config */
    int  drv_error;          /* ...those whose init_connection() failed */
    bool exclusive_required; /* a driver asked for the disk */
};

enum usb_waypoint
{
    USB_WP_BUS_RESET,
    USB_WP_SETUP,        /* a = bRequest */
    USB_WP_SET_ADDR,
    USB_WP_SET_CONFIG,   /* a = config value */
    USB_WP_DRIVERS,      /* a = active mask, b = errored mask */
    USB_WP_EXCLUSIVE,    /* a = require_exclusive */
};

void usb_record_waypoint(enum usb_waypoint w, int a, int b);
/* Also refreshes the record's acks_remaining and storage_handed_over */
const struct usb_insert_record *usb_get_insert_record(void);
#ifdef HAVE_USBSTACK
/* Give the port to the USB host probe (true) or back to the device stack.
 * While the probe has it, an insertion is ignored and a removal only re-arms
 * the DAC check. */
void usb_set_host_probe(bool on);
bool usb_host_probe_active(void);
#endif
#ifdef HAVE_USB_HOST_AUDIO
/* Whether a cable that no computer answers is tried as a USB DAC:
 * 0 off, 1 auto */
void usb_set_dac_output(int mode);

/* Play through a USB DAC now, or stop: the automatic check's search without
 * its conditions, for a DAC on its own power that puts no 5V on the cable
 * to start one. Whether a search is still running, and whether playback is
 * on a DAC. */
void usb_set_dac_active(bool on);
bool usb_dac_searching(void);
/* Start or stop the stream to a DAC the host probe already sees, on the USB
 * thread, which owns the role. For the host probe's debug screen. */
void usb_host_stream(bool on);
bool usb_dac_playing(void);
/* The player's volume moved while a DAC plays: set the DAC's to match, on
 * the USB thread. Safe from an interrupt. */
void usb_host_volume_changed(void);
/* While a DAC behind a hub plays, read its hub port once a second: taking
 * the DAC off the hub leaves the player's own port connected. */
void usb_host_hub_watch(bool on);

/* Diagnostic only: what the automatic DAC check last decided, and why */
struct usb_dac_auto_record {
    const char *step;
    long tick;
    int bus_resets;         /* counted when the wait ended */
    int polls;
};
const struct usb_dac_auto_record *usb_get_dac_auto_record(void);
#endif
#endif /* !BOOTLOADER */
#ifdef USB_STATUS_BY_EVENT
/* Notify USB insertion state (USB_INSERTED or USB_EXTRACTED) */
void usb_status_event(int current_status);
#endif
#ifdef HAVE_USB_POWER
/* returns whether the USB is in powered-only state */
bool usb_powered_only(void);
#ifdef HAVE_USB_CHARGING_ENABLE
enum {
    USB_CHARGING_DISABLE, /* the USB code will never ask for more than 100mA */
    USB_CHARGING_ENABLE, /* the code will ask for the maximum possible value */
    USB_CHARGING_FORCE /* the code will always ask for 500mA */
};
/* select the USB charging mode, typically used by apps/ to reflect user setting,
 * implemented by usb_core on targets with a software stack, and by target code
 * on targets with a hardware stack */
void usb_charging_enable(int state);
#ifdef HAVE_USBSTACK
/* update the USB charging value based on the current USB state */
void usb_charger_update(void);
#endif /* HAVE_USBSTACK */
/* limit the maximum USB current the charger can draw */
void usb_charging_maxcurrent_change(int maxcurrent);
/* returns the maximum allowed USB current, based on USB charging mode and state */
int usb_charging_maxcurrent(void);
#endif /* HAVE_USB_CHARGING_ENABLE */
void usb_set_mode(int mode);
void usb_set_mode_now(int mode);
/* When Connected, In a Car, and how long each step of Automatic waits. The
 * _now forms are the menus': a connected player changes once the value has
 * stood a second. */
void usb_set_connect(int connect);
void usb_set_connect_now(int connect);
void usb_set_car_mode(int mode);
void usb_set_car_mode_now(int mode);
void usb_set_step_wait(int seconds);
#endif /* HAVE_USB_POWER */
#ifdef HAVE_USBSTACK
/* USB driver call this function to notify that a transfer has completed */
void usb_signal_transfer_completion(
    struct usb_transfer_completion_event_data *event_data);

/* Clear all signaled transfer completion events from event queue */
void usb_clear_pending_transfer_completion_events(void);

/* notify the USB code that some important event has occurred which influences the
 * USB state (like USB_NOTIFY_SET_ADDR). USB drivers should call usb_core_notify_*
 * functions and not this function.
 * for USB_NOTIFY_CLASS_DRIVER, use usb_signal_class_notify() instead */
void usb_signal_notify(long id, intptr_t data);

/* wrapper for usb_signal_notify(USB_NOTIFY_CLASS_DRIVER)
 * class_num: target driver. USB_DRIVER_*
 * data: optional data. note that its upper 8 bits will be masked */
static inline void usb_signal_class_notify(int8_t class_num, uint32_t data) {
    usb_signal_notify(USB_NOTIFY_CLASS_DRIVER, class_num << 24 | (data & 0x00ffffff));
}

/* returns whether a USB_DRIVER_* is enabled (like HID, mass storage, ...) */
bool usb_driver_enabled(int driver);
/* returns whether exclusive storage is available for USB */
bool usb_exclusive_storage(void);
/* the host ejected the disk: give it back to the player until unplug */
void usb_storage_ejected(void);
#ifdef USB_ENABLE_NCM
/* A session plugged in as Network offers the disk in its place (false), or
 * the network again (true), by leaving the bus and enumerating anew. Any
 * thread; nothing in any other session. Ejecting the disk in such a session
 * brings the network back by itself. */
void usb_network_switch(bool network);
#endif
#ifdef HAVE_USB_POWER
/* Ask's answer, a USB_CHOICE_*, for the insertion SYS_USB_ASK's data names:
 * the player leaves the bus and enumerates anew as it. Nothing for another
 * insertion, nor with the disk handed over. Any thread. */
void usb_choose(int choice, int insertion);
/* The connection now as a USB_CHOICE_*, and its insertion for
 * usb_choose(): false with no host on the cable, or with the disk handed to
 * it, when there is nothing Change Connection can change. Any thread. */
bool usb_connection_now(int *choice, int *insertion);
/* The latest insertion, as SYS_USB_ASK's data names it. Any thread. */
int usb_insertion_now(void);
/* The host used what it is offered, a USB_HEARD_*. Any context. */
void usb_connect_heard(int what);
/* The host chose a configuration. The USB thread. */
void usb_connect_configured(void);
/* The host asked for Android Auto, as a car does and no computer. Any
 * context. */
void usb_car_hint(void);
#endif
#endif /* HAVE_USBSTACK */

/* broadcast usb insertion event to enable exclusive storage */
void usb_request_exclusive_storage(void);
/* finish exclusive storage access if enabled and mount volumes */
void usb_release_exclusive_storage(void);
/* whether the host ejected the disk since the cable went in; it stays with the
 * player, and the cable is only charging it, until unplug */
bool usb_storage_is_ejected(void);

#ifdef USB_FIREWIRE_HANDLING
bool firewire_detect(void);
void usb_firewire_connect_event(void);
#endif

#ifdef USB_ENABLE_HID
/* enable or disable the HID driver */
void usb_set_hid(bool enable);
#endif
#ifdef USB_ENABLE_IAP
/* usb_set_iap(), usb_set_iap2_mode() and usb_set_identity() take effect at
 * once with a host connected that has not been given the disk, which sees
 * the player leave the bus and come back; else at the next connection. */
/* enable or disable USB iAP */
void usb_set_iap(bool enable);
/* Support iPhone Accessories: 0 off, 1 auto, 2 on (USB_IAP2_MODE_*) */
void usb_set_iap2_mode(int mode);
/* The host has sent Apple's 0x53, as a car does; from the USB stack */
void usb_car_found(void);
/* The USB iAP accessory starts and stops playback itself, as a car does */
bool usb_iap_drives_playback(void);

/* Identify As: what an accessory is told the player is -- the USB product ID
 * and names, and the iAP model number over USB and serial. Saved by name, so
 * the order is the menu's. */
enum {
    USB_IDENTITY_OWN,           /* the player's own product ID and names */
    USB_IDENTITY_IPOD_VIDEO,
    USB_IDENTITY_IPOD_CLASSIC,
    USB_IDENTITY_IPHONE_4,
    USB_IDENTITY_IPHONE_5,      /* Lightning iPhones: 5 and later */
};
/* The first the Identify As setting offers: a player whose own vendor ID is
 * not Apple's has no "this player" */
#ifdef USB_IAP_IDENTITY_ONLY
#define USB_IDENTITY_FIRST USB_IDENTITY_IPOD_VIDEO
#else
#define USB_IDENTITY_FIRST USB_IDENTITY_OWN
#endif
struct usb_identity {
    uint16_t    product_id;     /* 0 for the player's own */
    uint32_t    model_id;       /* ReturniPodModelNum's */
    const char* model;
    bool        phone;          /* product string "iPhone", else "iPod" */
};
void usb_set_identity(int identity);
const struct usb_identity* usb_identity(void);
#endif

#ifdef USB_ENABLE_SERIAL
void usb_set_serial(bool enable);
bool usb_get_serial(void);
#endif

#if defined(USB_ENABLE_AUDIO) || defined(HAVE_HOST_USB_AUDIO)
/* Native targets: Sound Card with Disk Mode, nonzero for on; usb_set_audio_now()
 * is the menu's, as usb_set_mode_now() is. Hosted targets (HiBy) drive their
 * configfs gadget with the old values: 0 never, 1 always. */
void usb_set_audio(int value);
void usb_set_audio_now(int value);

/* true while host-PCM (USB-DAC) playback is active */
bool usb_audio_get_active(void);

/* While the host has the player muted, the volume unmuting brings back,
 * which the player's own volume control moves instead of the silence */
bool usb_audio_get_muted(void);
int usb_audio_get_unmute_volume(void);
void usb_audio_set_unmute_volume(int vol);

/* Claim the USB-DAC receive and DSP buffers, ~129K. Call once at boot, before
 * audio_init(), so nothing has to be shrunk to make room. It must not happen
 * on the USB thread: see the definition in usbstack/usb_audio.c. Idempotent. */
int usb_audio_alloc_buffers(void);

/* Whether that call has happened and succeeded; the driver stays inactive
 * while it has not. */
bool usb_audio_buffers_ready(void);
#endif

#if defined(USB_ENABLE_STORAGE) && defined(HAVE_MULTIDRIVE)
/* when the target has several drives, decide whether mass storage should
 * skip the first drive. This is useful when the second drive is a SD card
 * and the host only supports access to the first USB drive (this is very common
 * in car tuners and USB speakers) */
void usb_set_skip_first_drive(bool skip);
#endif

#if !defined(SIMULATOR) && !defined(USB_NONE)
/* initialise the USB hardware, this is a one-time init and it should setup what
 * is necessary to do proper USB detection, and it should call usb_drv_startup()
 * to do the one-time initialisation of the USB driver */
void usb_init_device(void);
#endif

#endif
