/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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
#ifndef USB_NCM_H
#define USB_NCM_H

#include <stdbool.h>
#include <stdint.h>
#include "usb_core.h"

/* The player as a USB network adapter (CDC-NCM). The driver ends at
 * Ethernet frames: the stack above takes them with usb_ncm_rx_get() and
 * gives them with usb_ncm_tx(), both on its own thread. */

#define USB_NCM_FRAME_MAX 1514  /* an Ethernet frame without its CRC */

/* The device's IDs in network mode. 1209:2D0D is the ID PodBox has asked
 * pid.codes for, for this network adapter (pidcodes.github.com pull 1525,
 * not yet merged). A project that presents something else takes its own
 * from pid.codes, free for open-source work. */
#define USB_VENDOR_ID_NCM       0x1209
#define USB_PRODUCT_ID_NCM      0x2D0D

/* The adapter's MAC address string; after the iAP configuration's name */
#define USB_STRING_INDEX_NCM_MAC (USB_STRING_INDEX_MAX + 1)

struct usb_class_driver;
extern struct usb_class_driver usb_cdrv_ncm;

const struct usb_string_descriptor *usb_ncm_mac_string(void);
/* The player's own address on the link; the host's is the string's */
void usb_ncm_device_mac(uint8_t mac[6]);

/* The host has opened the data interface: frames can flow */
bool usb_ncm_link_up(void);
/* Called on the USB thread when a frame arrives or the link changes. With
 * none set, received frames are logged and dropped. */
void usb_ncm_set_notify(void (*notify)(void));

/* The oldest received frame and its length, or 0 when there is none. It
 * stays valid until usb_ncm_rx_done(). */
int usb_ncm_rx_get(const uint8_t **frame);
void usb_ncm_rx_done(void);
/* Queues one frame to the host; false when the link is down or the queue
 * is full, and the frame is dropped. */
bool usb_ncm_tx(const void *frame, int len);

#endif
