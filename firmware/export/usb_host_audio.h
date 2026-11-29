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
#ifndef USB_HOST_AUDIO_H
#define USB_HOST_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

/* Playback to a USB Audio Class 1 or 2 DAC on the host probe's port, as
 * the PCM_SINK_USB_HOST sink. Start moves playback to the DAC, stop moves
 * it back to the headphone socket. */
struct usb_host_audio_status {
    const char *state;      /* "off", "on", or the step that failed */
    int uac;                /* audio class, 1 or 2 */
    int iface, alt;         /* the streaming interface setting in use */
    int ac_iface, clock;    /* where a class 2 rate is set */
    int ep_rate;            /* where a class 1 rate is set, 0 if fixed */
    int channels, subslot, bits;
    uint32_t rate_set, rate_read;
    uint32_t ctrl_status;   /* controller status of a failed step, raw */
    int gain_cb;            /* the player's volume, centibels */
    bool dac_volume;        /* the DAC's own volume follows it */
    int dac_cb;             /* what the DAC's volume gives, centibels */
    int sample_cb;          /* what the samples are scaled by, centibels */
};

bool usb_host_audio_start(void);
void usb_host_audio_stop(void);
/* USB thread: set the DAC's volume to the player's */
void usb_host_audio_volume(void);
const struct usb_host_audio_status *usb_host_audio_get_status(void);

#endif /* USB_HOST_AUDIO_H */
