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
    /* DSD to the DAC: the DAC's USB ID; its raw-DSD setting, 0 if none; the
     * ways it can take DSD (bits 1 << enum usb_dsd_mode); the way the rule
     * picks; the way this session uses; the way the stream sends now,
     * USB_DSD_DECODE while it sends PCM */
    uint16_t vid, pid;
    int raw_alt;
    unsigned dsd_can;
    int dsd_rule, dsd_mode, sending;
};

/* How DSD goes to a DAC. Native is the DAC's raw-DSD setting, 32 DSD bits
 * of a channel in each 32-bit slot: bytes in time order (the earliest first
 * on the wire) or reversed, each byte's earliest bit highest or lowest. */
enum usb_dsd_mode {
    USB_DSD_DECODE,             /* decoded to PCM on the player */
    USB_DSD_DOP,                /* DSD over PCM, on a PCM setting */
    USB_DSD_NATIVE,
    USB_DSD_NATIVE_REVERSED,    /* bytes reversed */
    USB_DSD_NATIVE_BITS,        /* bits reversed */
    USB_DSD_NATIVE_BOTH,        /* bytes and bits reversed */
    USB_DSD_MODES
};

/* One DAC's way of taking DSD where it is not the rule's */
struct usb_dsd_choice {
    uint16_t vid, pid;
    uint8_t mode;               /* enum usb_dsd_mode */
    uint8_t pad[3];
};

bool usb_host_audio_start(void);
void usb_host_audio_stop(void);
/* USB thread: set the DAC's volume to the player's */
void usb_host_audio_volume(void);
const struct usb_host_audio_status *usb_host_audio_get_status(void);

/* DSD to the DAC, both read at the next start: the Send DSD to DAC setting,
 * and the DACs whose way is not the rule's (the table stays the caller's).
 * The rule: native where the DAC has a raw-DSD setting, otherwise DoP. */
void usb_host_audio_set_dsd(bool on);
void usb_host_audio_set_dsd_choices(const struct usb_dsd_choice *choices,
                                    int count);
/* Whether rate is one the mixer keeps for DSD to the DAC, never for PCM */
bool usb_host_audio_is_dsd_rate(unsigned long rate);
/* Whether the DAC playing takes DSD at the mixer rate rate now: the setting
 * on and the rate offered */
bool usb_host_audio_dsd_rate(unsigned long rate);

#endif /* USB_HOST_AUDIO_H */
