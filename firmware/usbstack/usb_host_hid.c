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

/* The media keys of a HID interface on the device on the host port. A
 * Bluetooth dongle passes a headset's play, skip and volume presses to its
 * host this way, as Consumer page usages in an input report.
 *
 * Parts:
 *   - the report descriptor: where each key sits in which report, as a
 *     one-bit variable field or as an array of usage codes
 *   - the reports, from the stream's interrupt: the keys held, and a short
 *     press held long enough for the button driver; with Remote Track Skip,
 *     a play/pause button that is the device's only skip counted into next
 *     and previous, as the inline remote's centre button is
 *   - start and stop: the first HID interface whose descriptor has keys,
 *     polled on its interrupt IN endpoint */

#include <string.h>
#include "system.h"
#include "kernel.h"
#include "button.h"
#include "usb_ch9.h"
#include "usb_drv.h"
#include "usb_log.h"
#include "usb_host_hid.h"

#define USB_DT_REPORT   0x22

#define PAGE_CONSUMER   0x0c
#define MAX_VARS        16
#define MAX_ARRAYS      2
#define MAX_LISTED      8
#define MAX_USAGES      16
#define MAX_REPORT_IDS  16
/* Button ticks a press is held for at least: the driver takes a button
 * after two identical reads */
#define PRESS_TICKS     4
/* Two clicks are next, three previous, as the inline remote's: a click
 * waits this long for the next before it is reported */
#define CLICK_WINDOW    (HZ*36/100)
#define CLICKS_MAX      3

/* A key that is one bit of a report */
struct hid_var {
    uint8_t id;
    uint16_t bit;
    int key;                /* BUTTON_MULTIMEDIA_* without the flag bit */
};

/* An array of usage codes, any of which may be a key: a value is an offset
 * into a range from usage_min, or an index into the usages listed */
struct hid_array {
    uint8_t id;
    uint16_t bit;
    uint8_t size, count, nlisted;
    uint16_t usage_min;
    uint16_t listed[MAX_LISTED];
    int32_t logical_min;
    uint16_t keys;          /* those it names; all, for a range with no end */
};

static struct hid_var vars[MAX_VARS];
static struct hid_array arrays[MAX_ARRAYS];
static int nvars, narrays;
static bool uses_ids;
static uint8_t rdesc[1024];

static volatile int keys_held;          /* from the latest reports */
static volatile int keys_pulsed;        /* pressed and held for the driver */
static volatile long pulse_end;
static int reports_logged;
static bool volume_keys;                /* passed on, or left to the headset */
static bool track_skip;                 /* Remote Track Skip */
static bool skip_keys;                  /* the device has next or previous */
static volatile int clicks;             /* play/pause clicks in the window */
static volatile long click_tick;        /* when the last was */
static bool click_down;                 /* play/pause held, as last reported */

/* The key a Consumer page usage is, 0 for none */
static int consumer_key(unsigned int usage)
{
    switch (usage)
    {
        case 0xcd: return BUTTON_MULTIMEDIA_PLAYPAUSE;
        case 0xb0: return BUTTON_MULTIMEDIA_PLAY;
        case 0xb1: return BUTTON_MULTIMEDIA_PAUSE;
        case 0xb3: return BUTTON_MULTIMEDIA_FFWD;
        case 0xb4: return BUTTON_MULTIMEDIA_REW;
        case 0xb5: return BUTTON_MULTIMEDIA_NEXT;
        case 0xb6: return BUTTON_MULTIMEDIA_PREV;
        case 0xb7: return BUTTON_MULTIMEDIA_STOP;
        case 0xe9: return BUTTON_MULTIMEDIA_VOLUME_UP;
        case 0xea: return BUTTON_MULTIMEDIA_VOLUME_DOWN;
    }
    return 0;
}

static uint8_t ids[MAX_REPORT_IDS];
static uint16_t bits[MAX_REPORT_IDS];
static int nids;

/* The next free bit of an input report, by report ID */
static uint16_t *report_bits(uint8_t id)
{
    for (int i = 0; i < nids; i++)
        if (ids[i] == id)
            return &bits[i];
    if (nids == MAX_REPORT_IDS)
        return NULL;
    ids[nids] = id;
    bits[nids] = 0;
    return &bits[nids++];
}

/* One Input item: its fields, starting at *bit, and any keys among them */
static void parse_input(uint8_t id, uint16_t *bit, uint32_t flags,
                        unsigned int page, int size, int count,
                        const uint32_t *usages, int nusages,
                        uint32_t usage_min, uint32_t usage_max, bool ranged,
                        int32_t lmin)
{
    if (flags & 1)
        ;                               /* constant: padding */
    else if (flags & 2)
    {
        for (int k = 0; k < count && size == 1; k++)
        {
            /* a list cut at MAX_USAGES names none of the bits past it */
            uint32_t u = ranged ? usage_min + k
                       : k < nusages ? usages[k]
                       : nusages && nusages < MAX_USAGES ? usages[nusages - 1]
                       : 0;
            unsigned int upage = u >> 16 ? u >> 16 : page;
            int key = upage == PAGE_CONSUMER ? consumer_key(u & 0xffff) : 0;

            if (key && nvars < MAX_VARS)
            {
                vars[nvars].id = id;
                vars[nvars].bit = *bit + k;
                vars[nvars].key = key & ~BUTTON_MULTIMEDIA;
                nvars++;
            }
        }
    }
    else
    {
        uint32_t first = ranged ? usage_min : nusages ? usages[0] : 0;

        if ((first >> 16 ? first >> 16 : page) == PAGE_CONSUMER &&
            size >= 1 && size <= 16 && narrays < MAX_ARRAYS)
        {
            struct hid_array *a = &arrays[narrays++];

            a->id = id;
            a->bit = *bit;
            a->size = size;
            a->count = count;
            a->usage_min = ranged ? first & 0xffff : 0;
            a->nlisted = ranged ? 0 : MIN(nusages, MAX_LISTED);
            for (int k = 0; k < a->nlisted; k++)
                a->listed[k] = usages[k] >> 16 == PAGE_CONSUMER
                               ? usages[k] & 0xffff : 0;
            a->logical_min = lmin;
            a->keys = 0;
            /* a range without a Usage Maximum, or one below its minimum */
            if (ranged && ((usage_max & 0xffff) == 0 ||
                           (usage_max & 0xffff) < a->usage_min))
                a->keys = BUTTON_MULTIMEDIA_ALL & ~BUTTON_MULTIMEDIA;
            /* every key's usage is below 0x100 */
            for (unsigned int u = a->usage_min;
                 ranged && u <= MIN(usage_max & 0xffff, 0xffu); u++)
                a->keys |= consumer_key(u) & ~BUTTON_MULTIMEDIA;
            for (int k = 0; k < a->nlisted; k++)
                a->keys |= consumer_key(a->listed[k]) & ~BUTTON_MULTIMEDIA;
        }
    }
    *bit += size * count;
}

/* Short items only; a long item is stepped over. Push and Pop are not
 * followed. */
static void parse_rdesc(const uint8_t *p, int n)
{
    unsigned int page = 0;
    int size = 0, count = 0, nusages = 0;
    int32_t lmin = 0;
    uint8_t id = 0;
    uint32_t usages[MAX_USAGES], usage_min = 0, usage_max = 0;
    bool ranged = false;

    nvars = narrays = nids = 0;
    uses_ids = false;
    for (int i = 0; i < n; )
    {
        int b = p[i], len, tag;
        uint32_t v = 0;

        if (b == 0xfe)
        {
            if (i + 1 >= n)
                break;
            i += 3 + p[i + 1];
            continue;
        }
        len = (b & 3) == 3 ? 4 : b & 3;
        tag = b & 0xfc;
        if (i + 1 + len > n)
            break;
        for (int k = 0; k < len; k++)
            v |= (uint32_t)p[i + 1 + k] << (8 * k);
        i += 1 + len;

        switch (tag)
        {
            case 0x04: page = v; break;                 /* Usage Page */
            case 0x14:                                  /* Logical Minimum */
                lmin = len == 1 ? (int8_t)v : len == 2 ? (int16_t)v
                                                       : (int32_t)v;
                break;
            case 0x74: size = v; break;                 /* Report Size */
            case 0x84: id = v; uses_ids = true; break;  /* Report ID */
            case 0x94: count = v; break;                /* Report Count */
            case 0x08:                                  /* Usage */
                if (nusages < MAX_USAGES)
                    usages[nusages++] = len == 4 ? v : (page << 16) | v;
                break;
            case 0x18:                                  /* Usage Minimum */
                usage_min = len == 4 ? v : (page << 16) | v;
                ranged = true;
                break;
            case 0x28:                                  /* Usage Maximum */
                usage_max = len == 4 ? v : (page << 16) | v;
                break;
            case 0x80:                                  /* Input */
            {
                uint16_t *bit = report_bits(id);

                if (bit)
                    parse_input(id, bit, v, page, size, count, usages,
                                nusages, usage_min, usage_max, ranged, lmin);
            }
                /* fall through: locals end at every main item */
            case 0x90: case 0xb0: case 0xa0: case 0xc0:
                nusages = 0;
                usage_max = 0;
                ranged = false;
                break;
        }
    }
}

static unsigned int field(const uint8_t *p, int len, int bit, int size)
{
    unsigned int v = 0;

    for (int k = 0; k < size; k++, bit++)
        if (bit >> 3 < len && (p[bit >> 3] >> (bit & 7)) & 1)
            v |= 1u << k;
    return v;
}

/* Stream interrupt: one report. Keys this report ID carries are replaced
 * by what it says now; a key newly down is also pulsed. A NULL report may
 * have been a lost release, so nothing stays held after it. */
static void hid_report(const uint8_t *data, int len)
{
    uint8_t id = 0;
    int keys = 0, owned = 0, pressed;

    if (!data)
    {
        keys_held = 0;
        click_down = false;
        return;
    }
    if (reports_logged < 200)
    {
        uint32_t lo = 0, hi = 0;

        for (int k = 0; k < len && k < 8; k++)
            *(k < 4 ? &lo : &hi) |= (uint32_t)data[k] << (8 * (k & 3));
        usb_log(USB_LOG_HOST_HID, USB_LOG_HOST_HID_REPORT, len, lo, hi);
        reports_logged++;
    }
    if (uses_ids)
    {
        if (len < 1)
            return;
        id = *data++;
        len--;
    }
    for (int i = 0; i < nvars; i++)
    {
        if (vars[i].id != id)
            continue;
        owned |= vars[i].key;
        if (field(data, len, vars[i].bit, 1))
            keys |= vars[i].key;
    }
    for (int i = 0; i < narrays; i++)
    {
        const struct hid_array *a = &arrays[i];

        if (a->id != id)
            continue;
        owned = BUTTON_MULTIMEDIA_ALL & ~BUTTON_MULTIMEDIA;
        for (int k = 0; k < a->count; k++)
        {
            int32_t v = field(data, len, a->bit + k * a->size, a->size);
            int32_t n = v - a->logical_min;
            int key = n < 0 ? 0
                    : !a->nlisted ? consumer_key(a->usage_min + n)
                    : n < a->nlisted ? consumer_key(a->listed[n]) : 0;

            keys |= key & ~BUTTON_MULTIMEDIA;
        }
    }
    if (!owned)
        return;
    /* The window's deadline moves only on a click that counts, so clicking
     * on past three cannot hold it open */
    if (track_skip && !skip_keys &&
        (owned & BUTTON_MULTIMEDIA_PLAYPAUSE & ~BUTTON_MULTIMEDIA))
    {
        bool down = keys & BUTTON_MULTIMEDIA_PLAYPAUSE & ~BUTTON_MULTIMEDIA;

        if (down && !click_down && clicks < CLICKS_MAX)
        {
            clicks++;
            click_tick = current_tick;
        }
        click_down = down;
        keys &= ~BUTTON_MULTIMEDIA_PLAYPAUSE;
    }
    pressed = keys & ~keys_held;
    keys_held = (keys_held & ~owned) | keys;
    if (pressed)
    {
        keys_pulsed |= pressed;
        pulse_end = current_tick + PRESS_TICKS;
    }
}

int usb_host_hid_buttons(void)
{
    int keys;

    if (keys_pulsed && TIME_AFTER(current_tick, pulse_end))
        keys_pulsed = 0;
    if (clicks && TIME_AFTER(current_tick, click_tick + CLICK_WINDOW))
    {
        keys_pulsed |= (clicks >= 3 ? BUTTON_MULTIMEDIA_PREV :
                        clicks == 2 ? BUTTON_MULTIMEDIA_NEXT :
                        BUTTON_MULTIMEDIA_PLAYPAUSE) & ~BUTTON_MULTIMEDIA;
        pulse_end = current_tick + PRESS_TICKS;
        clicks = 0;
    }
    keys = keys_held | keys_pulsed;
    if (!volume_keys)
        keys &= ~(BUTTON_MULTIMEDIA_VOLUME_UP | BUTTON_MULTIMEDIA_VOLUME_DOWN);
    return keys ? BUTTON_MULTIMEDIA | keys : BUTTON_NONE;
}

void usb_host_hid_set_volume_keys(bool pass)
{
    volume_keys = pass;
}

void usb_host_hid_set_track_skip(bool count)
{
    track_skip = count;
}

/* The interface's interrupt IN endpoint, as a poll; false if it has none */
static bool find_endpoint(const struct usb_drv_host_enum *e, int start,
                          struct usb_drv_host_intr *in)
{
    for (int i = start; i + 2 <= e->cfg_len && e->cfg[i] >= 2;
         i += e->cfg[i])
    {
        const uint8_t *c = &e->cfg[i];

        if (i + c[0] > e->cfg_len || c[1] == USB_DT_INTERFACE)
            break;
        if (c[1] == USB_DT_ENDPOINT && c[0] >= 7 && (c[2] & USB_DIR_IN) &&
            (c[3] & 3) == USB_ENDPOINT_XFER_INT)
        {
            int interval = MAX(c[6], 1);

            in->ep = c[2] & 0xf;
            in->mps = (c[4] | c[5] << 8) & 0x7ff;
            in->interval = e->high_speed ? 1 << (MIN(interval, 16) - 1)
                                         : interval;
            return true;
        }
    }
    return false;
}

void usb_host_hid_start(void)
{
    const struct usb_drv_host_enum *e = usb_host_get_enum();
    struct usb_drv_host_intr in;
    int looked = 0;

    usb_host_hid_stop();
    if (e->result != 1)
        return;
    for (int i = 0; i + 2 <= e->cfg_len && e->cfg[i] >= 2; i += e->cfg[i])
    {
        const uint8_t *c = &e->cfg[i];
        int n, keys = 0, named;

        if (i + c[0] > e->cfg_len)
            break;
        if (c[1] != USB_DT_INTERFACE || c[0] < 9 ||
            c[5] != USB_CLASS_HID || c[3] != 0)
            continue;
        memset(&in, 0, sizeof in);
        if (!find_endpoint(e, i + c[0], &in))
            continue;
        looked++;
        n = usb_drv_host_control(e->addr, USB_DIR_IN | USB_RECIP_INTERFACE,
                                 USB_REQ_GET_DESCRIPTOR, USB_DT_REPORT << 8,
                                 c[2], rdesc, sizeof rdesc);
        if (n <= 0)
            continue;
        parse_rdesc(rdesc, n);
        for (int k = 0; k < nvars; k++)
            keys |= vars[k].key;
        named = keys;
        for (int k = 0; k < narrays; k++)
            named |= arrays[k].keys;
        if (narrays)
            keys |= BUTTON_MULTIMEDIA_ALL & ~BUTTON_MULTIMEDIA;
        if (!keys)
            continue;

        in.addr = e->addr;
        in.report = hid_report;
        reports_logged = 0;
        skip_keys = named & (BUTTON_MULTIMEDIA_NEXT | BUTTON_MULTIMEDIA_PREV) &
                    ~BUTTON_MULTIMEDIA;
        /* the endpoint's toggle back to DATA0, which polling starts from */
        usb_drv_host_control(e->addr, USB_DIR_OUT | USB_RECIP_ENDPOINT,
                             USB_REQ_CLEAR_FEATURE, USB_ENDPOINT_HALT,
                             USB_DIR_IN | in.ep, NULL, 0);
        if (!usb_drv_host_intr_start(&in))
            continue;
        usb_log(USB_LOG_HOST_HID, USB_LOG_HOST_HID_START, c[2],
                in.ep | in.mps << 8 | in.interval << 16, keys);
        return;
    }
    nvars = narrays = 0;
    usb_log(USB_LOG_HOST_HID, USB_LOG_HOST_HID_NONE, looked, 0, 0);
}

void usb_host_hid_stop(void)
{
    usb_drv_host_intr_stop();
    keys_held = keys_pulsed = 0;
    clicks = 0;
    click_down = false;
}
