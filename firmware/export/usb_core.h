/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2007 by Björn Stenberg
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
#ifndef USB_CORE_H
#define USB_CORE_H

#include "usb_ch9.h"
#include "usb.h"

/* endpoints */
#define EP_CONTROL 0

#define DIR_OUT 0
#define DIR_IN 1

/* The USB core is a device, and OUT is RX from that P.O.V */
#define DIR_RX DIR_OUT
#define DIR_TX DIR_IN

#define EP_DIR(ep) (((ep) & USB_ENDPOINT_DIR_MASK) ? DIR_IN : DIR_OUT)
#define EP_NUM(ep) ((ep) & USB_ENDPOINT_NUMBER_MASK)

extern int usb_max_pkt_size;

enum usb_control_response {
    USB_CONTROL_ACK,
    USB_CONTROL_STALL,
};

enum {
    USB_STRING_INDEX_LANGUAGE,
    USB_STRING_INDEX_MANUFACTURER,
    USB_STRING_INDEX_PRODUCT,
    USB_STRING_INDEX_SERIAL,
    USB_STRING_INDEX_MAX,
};

struct usb_class_driver;

#if defined(HAVE_USB_CHARGING_ENABLE) && defined(HAVE_USB_CHARGER_DETECTION)
/* The budget a configured host negotiated in mA, or -1 before that */
int usb_core_host_current(void);
#endif

void usb_core_init(void);
void usb_core_exit(void);
/* True if the host wrote to mass storage during the connect that just ended.
 * False means the disk is byte-for-byte as we left it, so the post-USB
 * database and dircache rebuild can be skipped entirely. */
bool usb_core_host_wrote_storage(void);
/* True while the host may yet ask for the disk without a new configuration:
 * none is selected, or this one's storage handover is still held */
bool usb_core_storage_pending(void);
/* IRQ context, after both EP0 directions and their stale completions have
 * been cancelled. Does not release a request buffer still owned by a handler. */
void usb_core_control_cancelled(void);
void usb_core_setup_received(struct usb_ctrlrequest* req);
void usb_core_control_response(enum usb_control_response response, const void* data, size_t size);
void usb_core_transfer_complete(int endpoint,int dir,int status,int length);
void usb_core_bus_reset(void);
/* True while a host's bus reset is pending or closing class drivers. */
bool usb_core_bus_resetting(void);
void usb_core_enable_driver(int driver,bool enabled);
/* The serial number string the host is given */
const struct usb_string_descriptor* usb_core_serial_string(void);
bool usb_core_driver_enabled(int driver);
#ifdef HAVE_USBSTACK
void usb_core_handle_transfer_completion(
        struct usb_transfer_completion_event_data* event);
#endif
void usb_core_handle_notify(long id, intptr_t data);
/* For controllers which handle SET ADDR and/or SET CONFIG in hardware */
/* Address state only; hardware programming and status timing belong to drivers. */
void usb_core_notify_set_address(uint8_t addr); /* IRQ-safe notification */
void usb_core_notify_set_config(uint8_t config);

#ifdef HAVE_HOTSWAP
void usb_core_hotswap_event(int volume,bool inserted);
#endif

#if defined(USB_ENABLE_STORAGE) && !defined(BOOTLOADER)
/* Claim the mass-storage transfer buffers. Call once at boot, from usb_init(),
 * *before* audio_init() takes the rest of the RAM -- see the definition in
 * usbstack/usb_storage.c for why it must not happen any later. Idempotent, and
 * a no-op where the buffers are static BSS. Declared here rather than in
 * usbstack/usb_storage.h so usb.c can reach it. */
void usb_storage_alloc_buffers(void);
/* USB thread: the host has ejected the disk, so drop the CPU boost and thread
 * priority unless another active driver needs them */
void usb_core_storage_ejected(void);
#endif

#endif
