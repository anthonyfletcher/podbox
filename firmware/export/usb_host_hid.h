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
#ifndef USB_HOST_HID_H
#define USB_HOST_HID_H

#include <stdbool.h>

/* The media keys of the device on the host port -- a Bluetooth dongle's or
 * a USB headset's -- as the inline remote's BUTTON_MULTIMEDIA codes.
 * Start and stop run on the USB thread, start once the DAC's stream runs,
 * since the keys are read from its interrupt. */
void usb_host_hid_start(void);
void usb_host_hid_stop(void);

/* The keys held, as BUTTON_MULTIMEDIA codes, or BUTTON_NONE. A press is
 * reported for at least a few ticks however short it was, so the button
 * driver's debounce sees it. Safe from the button tick. */
int usb_host_hid_buttons(void);

/* Whether the volume keys are passed on. A Bluetooth headset sets its own
 * volume as it sends them, so passing them changes both. */
void usb_host_hid_set_volume_keys(bool pass);

/* Whether a play/pause button, on a device with no skip keys, counts two
 * clicks as next and three as previous: Remote Track Skip */
void usb_host_hid_set_track_skip(bool count);

#endif /* USB_HOST_HID_H */
