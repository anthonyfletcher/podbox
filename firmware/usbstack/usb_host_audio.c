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

/* Playback to a USB Audio Class 1 or 2 DAC that the host probe has
 * enumerated, on its port or behind a hub, as a PCM sink. Starting reads
 * the class descriptors, chooses a 16-bit PCM streaming setting, selects it
 * and starts an isochronous stream, then switches the mixer to this sink.
 * Class 2 sets its rate on a clock source, class 1 on the endpoint; a class
 * 1 DAC is offered only the rates it lists. The stream's fill runs from the
 * stream's interrupt: it copies the mixer's buffers out, scaled by the
 * volume setting, asks the PCM core for the next buffer when one runs dry,
 * and sends silence while nothing plays. The DAC's clock follows the sink's
 * sample rate.
 *
 * Volume is capped at 0 dB. Where the DAC has a volume control the USB
 * thread sets it to the player's volume and the samples go out untouched;
 * the samples are scaled, with dither, only by what the DAC's control does
 * not give: below its range, or for the moment before it is set. A DAC
 * with no control has the whole volume in the samples. Balance and the
 * tone controls, which the headphone codec does in hardware, do not apply
 * here.
 *
 * DSD: with Send DSD to DAC on, a class 2 DAC that can take DSD is also
 * offered the mixer rates 176.4 and 352.8 kHz (DSD64 and DSD128), which
 * carry DSD and nothing else: at one, each of the mixer's 16-bit samples is
 * the next 16 DSD bits of its channel. A DAC takes it one way a session
 * (enum usb_dsd_mode): its saved choice, or by the rule native where it has
 * a raw-DSD setting, otherwise DoP. DoP stays on the PCM setting at the
 * mixer's rate, the fill putting a marker byte above the bits, 0x05 and
 * 0xFA frame by frame. Native moves to the raw setting, the DAC's clock at
 * half the mixer's rate, two mixer frames a slot. A buffer the mixer does
 * not mark as DSD, or nothing to send, goes out as DSD silence, so the DAC
 * stays in DSD and never plays the samples as PCM. The samples cannot be
 * scaled: the volume is the DAC's own control, set by the player where the
 * DAC lets it, otherwise the DAC's knob, and the lowest volume sends
 * silence. */

#include <string.h>
#include "system.h"
#include "fixedpoint.h"
#include "kernel.h"
#include "pcm-internal.h"
#include "pcm_mixer.h"
#include "pcm_sampr.h"
#include "pcm_sink.h"
#include "sound.h"
#include "usb.h"
#include "usb_ch9.h"
#include "usb_drv.h"
#include "usb_host_audio.h"
#ifdef HAVE_USB_HOST_HID
#include "usb_host_hid.h"
#endif
#include "usb_log.h"

#define UAC_CS_INTERFACE    0x24
#define UAC_CS_ENDPOINT     0x25
#define UAC2_CLOCK_SOURCE   0x0a
#define UAC2_AS_GENERAL     0x01
#define UAC2_FORMAT_TYPE    0x02
#define UAC2_CUR            0x01
#define UAC2_SAM_FREQ       (0x01 << 8)
#define UAC1_EP_GENERAL     0x01
#define UAC1_GET_CUR        0x81
#define UAC1_GET_MIN        0x82
#define UAC1_GET_MAX        0x83
#define UAC1_GET_RES        0x84
#define UAC2_RANGE          0x02
#define UAC_FEATURE_UNIT    0x06
#define UAC1_FU_MUTE        0x01
#define UAC1_FU_VOLUME      0x02

/* Rates a DAC's clock can run at. The mixer plays PCM at the first two and
 * DSD at the next two; 88.2 kHz is only the clock's, for native DSD64. */
#define RATE_48             (1 << 0)
#define RATE_44             (1 << 1)
#define RATE_176            (1 << 2)
#define RATE_352            (1 << 3)
#define RATE_88             (1 << 4)
#define RATES_PCM           (RATE_48 | RATE_44)
#define SAMPR_352           352800
#define SAMPR_88            88200

#define DOP_MARKER_A        0x05
#define DOP_MARKER_B        0xfa
#define DSD_SILENCE         0x69

struct as_setting {
    int uac;
    int iface, alt;
    int format_type;
    uint32_t formats;
    int channels, subslot, bits;
    int rates;
    bool rate_ctl;              /* class 1: the endpoint takes SET_CUR */
    int ep_out, mps_out, interval_out;
    int ep_fb, mps_fb, interval_fb;
};

static struct usb_host_audio_status status = { .state = "off" };

/* Every rate, as its bit and in hertz, descending: pcm_set_frequency()
 * rounds against the list made from it */
static const struct {
    int bit;
    unsigned long hz;
} all_rates[] = {
    { RATE_352, SAMPR_352 }, { RATE_176, SAMPR_176 }, { RATE_88, SAMPR_88 },
    { RATE_48, SAMPR_48 }, { RATE_44, SAMPR_44 },
};
static unsigned long samprs[ARRAYLEN(all_rates)] = { SAMPR_48, SAMPR_44 };
extern struct pcm_sink usb_host_pcm_sink;

static bool dsd_wanted;             /* the Send DSD to DAC setting */
static const struct usb_dsd_choice *dsd_choices;
static int dsd_choice_count;
static int dsd_rates;               /* DSD mixer rates this session offers */
/* The two settings a session streams on: PCM, and raw DSD if the DAC has
 * one (alt 0 if not) */
static struct as_setting pcm_as, raw_as;
static bool dop;                    /* at a DSD rate on the PCM setting */
static bool native;                 /* on the raw setting */
static bool src_dsd;                /* the mixer marks the buffer as DSD */
static uint8_t dop_marker = DOP_MARKER_A;   /* the next frame's */

/* The rate at index freq of those the sink offers */
static unsigned long sink_rate(int freq)
{
    return usb_host_pcm_sink.caps.samprs[freq];
}

static unsigned long sof_per_second = 8000;
static int dev_addr;                /* the DAC's, from the enumeration */

/* The DAC's first feature unit, and the controls it lets the host set on
 * the master channel and the first two: bit 0 mute, bit 1 volume */
static int fu_unit;
static uint8_t fu_ctl[3];

/* A volume control's range in 1/256 dB: its lowest value, its highest at
 * or below 0 dB, and its step (0 for any value) */
struct vol_range {
    int low, high, step;
};

/* The feature unit's volume as the player drives it: the channels it is
 * set on (bit 0 master, 1 and 2 left and right), the range, and the value
 * last set */
static struct {
    int channels;
    struct vol_range range;
    int value;
} dac_vol;

static const int16_t *src;          /* the mixer buffer being sent */
static size_t src_frames;           /* stereo frames left in it */
static bool playing;
static int locked;
static int32_t gain;                /* 16.16 */
static uint32_t dither_rnd;         /* last random value of the dither */

/* Samples per start-of-(micro)frame, 16.16 */
static uint32_t nominal(unsigned long rate)
{
    return ((uint64_t)rate << 16) / sof_per_second;
}

/* False when the DAC read back a rate other than the one just set */
static bool rate_taken(void)
{
    return status.rate_read == 0 || status.rate_read == status.rate_set;
}

/* Class 1: SET_CUR on the endpoint, then read it back */
static bool set_dac_rate_uac1(unsigned long rate)
{
    uint8_t b[3] = { rate, rate >> 8, rate >> 16 };

    if (status.ep_rate == 0)
        return true;
    if (usb_drv_host_control(dev_addr, USB_DIR_OUT | USB_TYPE_CLASS |
                             USB_RECIP_ENDPOINT, UAC2_CUR, UAC2_SAM_FREQ,
                             status.ep_rate, b, 3) != 3)
        return false;
    status.rate_set = rate;
    status.rate_read = 0;
    if (usb_drv_host_control(dev_addr, USB_DIR_IN | USB_TYPE_CLASS |
                             USB_RECIP_ENDPOINT, UAC1_GET_CUR, UAC2_SAM_FREQ,
                             status.ep_rate, b, 3) == 3)
        status.rate_read = b[0] | (b[1] << 8) | (b[2] << 16);
    return rate_taken();
}

/* Class 2: SET_CUR on the clock source, then read it back */
static bool set_dac_rate(unsigned long rate)
{
    int index = (status.clock << 8) | status.ac_iface;
    uint8_t b[4] = { rate, rate >> 8, rate >> 16, rate >> 24 };

    if (status.uac == 1)
        return set_dac_rate_uac1(rate);
    if (status.clock < 0)
        return true;
    if (usb_drv_host_control(dev_addr, USB_DIR_OUT | USB_TYPE_CLASS |
                             USB_RECIP_INTERFACE, UAC2_CUR, UAC2_SAM_FREQ,
                             index, b, 4) != 4)
        return false;
    status.rate_set = rate;
    status.rate_read = 0;
    if (usb_drv_host_control(dev_addr, USB_DIR_IN | USB_TYPE_CLASS |
                             USB_RECIP_INTERFACE, UAC2_CUR, UAC2_SAM_FREQ,
                             index, b, 4) == 4)
        status.rate_read = b[0] | (b[1] << 8) | (b[2] << 16) |
                           ((uint32_t)b[3] << 24);
    return rate_taken();
}

static uint32_t get_le32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Class 2: the rates the clock's RANGE lists, as wNumSubRanges then dMIN,
 * dMAX and dRES each. A clock that will not say is taken to have both. */
static int uac2_rates(void)
{
    static uint8_t b[2 + 12 * 16];
    int index = (status.clock << 8) | status.ac_iface;
    int got, n, i, rates = 0;

    if (status.clock < 0)
        return RATES_PCM;
    got = usb_drv_host_control(dev_addr, USB_DIR_IN | USB_TYPE_CLASS |
                               USB_RECIP_INTERFACE, UAC2_RANGE,
                               UAC2_SAM_FREQ, index, b, sizeof b);
    if (got < 2)
        return RATES_PCM;
    n = b[0] | (b[1] << 8);
    for (i = 0; i < n && 2 + 12 * i + 12 <= got; i++)
    {
        const uint8_t *r = &b[2 + 12 * i];
        uint32_t lo = get_le32(r), hi = get_le32(r + 4);
        uint32_t res = get_le32(r + 8);

        for (size_t k = 0; k < ARRAYLEN(all_rates); k++)
        {
            uint32_t want = all_rates[k].hz;
            if (lo <= want && want <= hi &&
                (res == 0 || (want - lo) % res == 0))
                rates |= all_rates[k].bit;
        }
    }
    return i ? rates : RATES_PCM;
}

/* The sink's rates from a setting's PCM rates and the session's DSD
 * rates, 44.1 kHz the default where there is a choice */
static void offer_rates(int rates)
{
    int n = 0;

    rates = (rates & RATES_PCM) | dsd_rates;
    usb_host_pcm_sink.caps.default_freq = 0;
    for (size_t k = 0; k < ARRAYLEN(all_rates); k++)
    {
        if (!(rates & all_rates[k].bit))
            continue;
        if (all_rates[k].bit == RATE_44 ||
            (all_rates[k].bit == RATE_48 && !(rates & RATE_44)))
            usb_host_pcm_sink.caps.default_freq = n;
        samprs[n++] = all_rates[k].hz;
    }
    usb_host_pcm_sink.caps.samprs = samprs;
    usb_host_pcm_sink.caps.num_samprs = n;
}

static int get_le16s(const uint8_t *p)
{
    return (int16_t)(p[0] | p[1] << 8);
}

/* The highest step of low..high at or below 0 dB, false when there is none */
static bool step_at_0db(int low, int high, unsigned step, int *target)
{
    int ceiling = MIN(high, 0);
    if (low > ceiling)
        return false;
    *target = step ? low + (int)((unsigned)(ceiling - low) / step * step)
                   : ceiling;
    return true;
}

/* The volume control's range, its high end the highest step at or below
 * 0 dB: a DAC's maximum can be above it, and more clips. Class 1 needs only
 * GET_MAX, and without GET_MIN and GET_RES has the single value MIN(max,
 * 0 dB); class 2 takes the subrange of the RANGE with the best high end. A
 * control that answers otherwise is left as it is. */
static bool dac_volume_range(int ch, struct vol_range *r)
{
    int index = (fu_unit << 8) | status.ac_iface;
    int selector = (UAC1_FU_VOLUME << 8) | ch;
    int type = USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_INTERFACE;
    bool found = false;
    if (status.uac == 1)
    {
        uint8_t lo[2], hi[2], res[2];
        if (usb_drv_host_control(dev_addr, type, UAC1_GET_MAX, selector,
                                 index, hi, 2) != 2)
            return false;
        r->step = 0;
        if (usb_drv_host_control(dev_addr, type, UAC1_GET_MIN, selector,
                                 index, lo, 2) == 2
            && usb_drv_host_control(dev_addr, type, UAC1_GET_RES, selector,
                                    index, res, 2) == 2)
        {
            r->low = get_le16s(lo);
            r->step = res[0] | res[1] << 8;
            found = step_at_0db(r->low, get_le16s(hi), r->step, &r->high);
        }
        else
        {
            r->low = r->high = MIN(get_le16s(hi), 0);
            found = true;
        }
    }
    else
    {
        uint8_t b[2 + 6 * 8];
        int got = usb_drv_host_control(dev_addr, type, UAC2_RANGE, selector,
                                       index, b, sizeof b);
        int n = got >= 2 ? b[0] | b[1] << 8 : 0;
        for (int i = 0; i < n && 2 + 6 * i + 6 <= got; i++)
        {
            const uint8_t *p = &b[2 + 6 * i];
            int t, step = p[4] | p[5] << 8;
            if (step_at_0db(get_le16s(p), get_le16s(p + 2), step, &t) &&
                (!found || t > r->high))
            {
                r->low = get_le16s(p);
                r->high = t;
                r->step = step;
                found = true;
            }
        }
    }
    return found;
}

/* SET_CUR of a volume on one channel, read back. A DAC may round it to a step
 * it does not report: half a dB is let pass. */
static bool dac_set_channel_volume(int ch, int value)
{
    int index = (fu_unit << 8) | status.ac_iface;
    int selector = (UAC1_FU_VOLUME << 8) | ch;
    int get_cur = status.uac == 1 ? UAC1_GET_CUR : UAC2_CUR;
    uint8_t b[2] = { (unsigned)value & 0xff, ((unsigned)value >> 8) & 0xff };
    uint8_t actual[2];

    if (usb_drv_host_control(dev_addr, USB_DIR_OUT | USB_TYPE_CLASS |
                             USB_RECIP_INTERFACE, UAC2_CUR, selector,
                             index, b, 2) != 2 ||
        usb_drv_host_control(dev_addr, USB_DIR_IN | USB_TYPE_CLASS |
                             USB_RECIP_INTERFACE, get_cur, selector,
                             index, actual, 2) != 2)
        return false;
    int off = get_le16s(actual) - value;
    return off >= -128 && off <= 128;
}

/* A feature unit can start muted or low: unmute it and set its volume to
 * the top of dac_volume_range(). Each control is set on the master channel
 * where the unit has it there, and on channels 1 and 2 where it does not.
 * A volume is read back, and the log says whether it took; the channels it
 * took on are the ones the player's volume then drives. */
static void dac_unmute(void)
{
    int index = (fu_unit << 8) | status.ac_iface;
    struct vol_range range;
    memset(&dac_vol, 0, sizeof dac_vol);
    if (fu_unit == 0)
        return;
    for (int bit = 0; bit < 2; bit++)
    {
        for (int ch = 0; ch < 3; ch++)
        {
            uint8_t b[2] = { 0 };
            int n;
            if (!(fu_ctl[ch] & (1 << bit)))
                continue;
            if (bit == 0)
            {
                n = usb_drv_host_control(dev_addr, USB_DIR_OUT |
                                         USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                                         UAC2_CUR, (UAC1_FU_MUTE << 8) | ch,
                                         index, b, 1);
                usb_log(USB_LOG_HOST_ENUM, n == 1, ch,
                        (uintptr_t)"dac unmute", usb_drv_host_last_status());
            }
            else if (dac_volume_range(ch, &range))
            {
                bool verified = dac_set_channel_volume(ch, range.high);
                usb_log(USB_LOG_HOST_ENUM, verified, ch,
                        (uintptr_t)"dac volume", range.high & 0xffff);
                if (verified)
                {
                    dac_vol.channels |= 1 << ch;
                    dac_vol.range = range;
                    dac_vol.value = range.high;
                }
            }
            else
                usb_log(USB_LOG_HOST_ENUM, 0, ch,
                        (uintptr_t)"dac volume unchanged", 0);
            if (ch == 0)
                break;
        }
    }
}

/* A volume setting value in centibels */
static int volume_cb(int value)
{
    int shift = 1 - sound_numdecimals(SOUND_VOLUME);

    for (; shift < 0; shift++)
        value /= 10;
    for (; shift > 0; shift--)
        value *= 10;
    return value;
}

/* Whether the DAC's volume can follow the player's: set on some channel,
 * with more than one value */
static bool dac_volume_follows(void)
{
    return dac_vol.channels && dac_vol.range.low < dac_vol.range.high;
}

/* The control's value nearest to cb, and in *served the player volume that
 * value stands for: cb itself within the range, the range's end outside
 * it */
static int dac_volume_for(int cb, int *served)
{
    const struct vol_range *r = &dac_vol.range;
    int value = cb * 256 / 10;

    if (value >= r->high)
    {
        *served = r->high * 10 / 256;
        return r->high;
    }
    if (value <= r->low)
    {
        *served = r->low * 10 / 256;
        return r->low;
    }
    *served = cb;
    if (r->step)
        value = r->low + (value - r->low + r->step / 2) / r->step * r->step;
    return MIN(value, r->high);
}

/* Held from a rate's SET_CUR to the stream's nominal: the USB thread's sink
 * switch and the audio thread's rate change can both arrive here, and the
 * driver releases its own lock between transfers. A volume's SET_CUR holds
 * it too. */
static struct mutex rate_mutex;

/* Set by the stream interrupt when it asks for a volume change, cleared
 * here before status.gain_cb is read: one request covers every step taken
 * meanwhile, so turning the wheel cannot flood the USB queue */
static volatile bool volume_asked;

/* USB thread. The samples are scaled meanwhile by what the DAC's volume
 * does not yet give, so turning down is heard at once. */
void usb_host_audio_volume(void)
{
    int served, value;
    bool ok = true;

    volume_asked = false;
    if (!dac_volume_follows())
        return;
    value = dac_volume_for(status.gain_cb, &served);
    if (value != dac_vol.value)
    {
        mutex_lock(&rate_mutex);
        for (int ch = 0; ch < 3; ch++)
            if (dac_vol.channels & (1 << ch))
                ok = dac_set_channel_volume(ch, value) && ok;
        mutex_unlock(&rate_mutex);
        if (!ok)
        {
            usb_log(USB_LOG_HOST_ENUM, 0, 0, (uintptr_t)"dac volume",
                    value & 0xffff);
            return;
        }
        dac_vol.value = value;
    }
    status.dac_cb = served;
}

/* Stream interrupt: skipped while the PCM core holds the lock, and the one
 * place the volume is read. A change asks the USB thread to move the DAC's
 * volume. */
static bool sink_begin(void)
{
    int cb, sample_cb, min_cb;

    if (locked)
        return false;
    cb = volume_cb(sound_current(SOUND_VOLUME));
    if (cb != status.gain_cb && status.dac_volume && !volume_asked)
    {
        volume_asked = true;
        usb_host_volume_changed();
    }
    sample_cb = MIN(status.dac_volume ? cb - status.dac_cb : cb, 0);
    if (cb != status.gain_cb || sample_cb != status.sample_cb || gain == 0)
    {
        min_cb = volume_cb(sound_min(SOUND_VOLUME));
        status.gain_cb = cb;
        status.sample_cb = sample_cb;
        gain = cb <= min_cb ? 0 : sample_cb == 0 ? 1 << 16 :
               fp_factor(((long)sample_cb << 16) / 10, 16);
    }
    return true;
}

/* A sample scaled by gain below unity, rounded with high-pass triangular
 * dither and clipped */
static int32_t scaled(int32_t s)
{
    uint32_t r = dither_rnd * 1664525u + 1013904223u;
    int32_t x = s * gain + 0x8000 +
                (int32_t)(r >> 16) - (int32_t)(dither_rnd >> 16);

    dither_rnd = r;
    x >>= 16;
    return MAX(-32768, MIN(x, 32767));
}

/* Stream interrupt: the next mixer buffer into src, false when there is
 * none and playing has stopped */
static bool next_buffer(void)
{
    const void *addr;
    size_t size;

    if (!playing ||
        !pcm_play_dma_complete_callback(PCM_DMAST_OK, &addr, &size))
    {
        playing = false;
        return false;
    }
    pcm_play_dma_status_callback(PCM_DMAST_STARTED);
    src = addr;
    src_frames = size / 4;
    src_dsd = mixer_passthrough_on();
    return true;
}

/* Stream interrupt, at a DoP rate: each mixer sample is the next 16 DSD
 * bits of its channel, written under the frame's marker at the top of the
 * subslot. A buffer the mixer does not mark as DoP, the lowest volume, a
 * third channel and the end of playing all send DSD silence instead. */
static void dop_fill(uint8_t *dst, int frames)
{
    for (; frames > 0; frames--)
    {
        bool have = src_frames > 0 || (playing && next_buffer());

        for (int ch = 0; ch < status.channels; ch++)
        {
            uint32_t bits = have && src_dsd && gain != 0 && ch < 2 ?
                            (uint16_t)src[ch] :
                            DSD_SILENCE << 8 | DSD_SILENCE;
            uint32_t v = (uint32_t)dop_marker << 24 | bits << 8;

            for (int b = 4 - status.subslot; b < 4; b++)
                *dst++ = v >> (8 * b);
        }
        dop_marker ^= DOP_MARKER_A ^ DOP_MARKER_B;
        if (have)
        {
            src += 2;
            src_frames--;
        }
    }
}

/* Each byte's bits reversed */
static uint32_t reverse_bits(uint32_t x)
{
    x = (x >> 1 & 0x55555555) | (x & 0x55555555) << 1;
    x = (x >> 2 & 0x33333333) | (x & 0x33333333) << 2;
    return (x >> 4 & 0x0f0f0f0f) | (x & 0x0f0f0f0f) << 4;
}

/* Native DSD: a channel's 32 bits from its samples s0 then s1, as the
 * subslot's bytes from the lowest, in the session's layout */
static uint32_t native_word(uint32_t s0, uint32_t s1)
{
    uint32_t w;

    if (status.dsd_mode == USB_DSD_NATIVE ||
        status.dsd_mode == USB_DSD_NATIVE_BITS)
        w = (s0 >> 8) | (s0 & 0xff) << 8 | (s1 >> 8) << 16 |
            (s1 & 0xff) << 24;
    else
        w = s1 | s0 << 16;
    if (status.dsd_mode >= USB_DSD_NATIVE_BITS)
        w = reverse_bits(w);
    return w;
}

/* Stream interrupt, on the raw setting: two mixer frames to a frame, each
 * channel's 32 DSD bits in its 32-bit subslot, with silence as dop_fill()
 * sends it. A mixer buffer may end between the two. */
/* Frames of DSD silence the raw setting sends before the mixer's, once
 * switched to: time for the DAC to settle into DSD */
static volatile int preroll;

static void native_fill(uint8_t *dst, int frames)
{
    for (; frames > 0; frames--)
    {
        uint32_t s[2][2];

        if (preroll > 0)
        {
            preroll--;
            memset(dst, DSD_SILENCE, status.channels * 4);
            dst += status.channels * 4;
            continue;
        }

        for (int half = 0; half < 2; half++)
        {
            bool have = src_frames > 0 || (playing && next_buffer());

            for (int ch = 0; ch < 2; ch++)
                s[half][ch] = have && src_dsd && gain != 0 ?
                              (uint16_t)src[ch] :
                              DSD_SILENCE << 8 | DSD_SILENCE;
            if (have)
            {
                src += 2;
                src_frames--;
            }
        }
        for (int ch = 0; ch < status.channels; ch++)
        {
            uint32_t w = ch < 2 ? native_word(s[0][ch], s[1][ch]) :
                                  DSD_SILENCE * 0x01010101u;
            for (int b = 0; b < 4; b++)
                *dst++ = w >> (8 * b);
        }
    }
}

/* Stream interrupt: stereo 16-bit from the mixer into the DAC's subslots,
 * sample at the top of each little-endian subslot. */
static void sink_fill(uint8_t *dst, int frames)
{
    if (native)
    {
        native_fill(dst, frames);
        return;
    }
    if (dop)
    {
        dop_fill(dst, frames);
        return;
    }
    while (frames > 0)
    {
        if (src_frames == 0)
        {
            if (!next_buffer())
            {
                memset(dst, 0, frames * status.channels * status.subslot);
                return;
            }
            continue;
        }

        for (int ch = 0; ch < status.channels; ch++)
        {
            int32_t s = ch >= 2 || gain == 0 ? 0 :
                        gain == 1 << 16 ? src[ch] : scaled(src[ch]);
            uint32_t v = (uint32_t)s << 16;
            for (int b = 4 - status.subslot; b < 4; b++)
                *dst++ = v >> (8 * b);
        }
        src += 2;
        src_frames--;
        frames--;
    }
}

static void sink_lost(void);

static bool set_interface(int alt)
{
    return usb_drv_host_control(dev_addr, USB_DIR_OUT | USB_RECIP_INTERFACE,
                                USB_REQ_SET_INTERFACE, alt, status.iface,
                                NULL, 0) == 0;
}

/* Some DACs take a new rate only across an alternate setting change */
static bool set_dac_rate_idle(unsigned long rate)
{
    bool ok;

    if (!set_interface(0))
        return false;
    ok = set_dac_rate(rate);
    return set_interface(status.alt) && ok;
}

static void sink_init(void)
{
    mutex_init(&rate_mutex);
}

/* The stream's parameters for setting s at the DAC's rate */
static void iso_for(const struct as_setting *s, unsigned long rate,
                    struct usb_drv_host_iso *iso)
{
    memset(iso, 0, sizeof *iso);
    iso->addr = dev_addr;
    iso->ep_out = s->ep_out & 0xf;
    iso->mps_out = s->mps_out;
    iso->interval_out = s->interval_out;
    iso->ep_fb = s->ep_fb;
    iso->mps_fb = s->mps_fb;
    iso->interval_fb = s->interval_fb;
    iso->frame_bytes = s->channels * s->subslot;
    iso->nominal = nominal(rate);
    iso->begin = sink_begin;
    iso->fill = sink_fill;
    iso->lost = sink_lost;
}

static void use_setting(const struct as_setting *s)
{
    status.alt = s->alt;
    status.channels = s->channels;
    status.subslot = s->subslot;
    status.bits = s->bits;
}

/* Between the PCM and raw settings, and between rates on the raw one: the
 * stream stops, the DAC moves to the setting at rate, and the stream starts
 * again on it. Trap: a DAC (Fosi DS2) switched straight into DSD stays
 * silent on some starts, so into the raw setting goes by the idle one. */
static bool switch_setting(bool to_raw, unsigned long rate)
{
    const struct as_setting *s = to_raw ? &raw_as : &pcm_as;
    struct usb_drv_host_iso iso;
    int oldlevel;

    usb_drv_host_iso_stop();
    if (to_raw)
    {
        /* Into DSD: the rate set with the DAC idle, a pause, the raw
         * setting, then DSD silence before the music */
        if (!set_interface(0) || !set_dac_rate(rate))
            return false;
        sleep(HZ/10);
        if (!set_interface(s->alt))
            return false;
        use_setting(s);
        preroll = rate / 10;
    }
    else
    {
        if (!set_interface(s->alt))
            return false;
        use_setting(s);
        if (!set_dac_rate(rate) && !set_dac_rate_idle(rate))
            return false;
    }
    iso_for(s, rate, &iso);
    oldlevel = disable_irq_save();
    native = to_raw;
    dop = false;
    restore_irq(oldlevel);
    usb_log(USB_LOG_HOST_STREAM, status.iface, s->alt, iso.nominal,
            iso.mps_out | iso.interval_out << 16 |
            (uint32_t)usb_host_get_enum()->high_speed << 24);
    return usb_drv_host_iso_start(&iso);
}

/* A DSD rate on a native session goes to the raw setting, at half the
 * mixer's rate; any other rate to the PCM setting. A rate the DAC refuses
 * twice would have it play the mixer's samples at its own rate, so playback
 * goes back to the headphones as for an unplugged DAC; the debug screen
 * keeps the rate set and read. */
static void sink_set_freq(uint16_t freq)
{
    unsigned long rate = sink_rate(freq);
    bool at_dsd = usb_host_audio_is_dsd_rate(rate);
    bool to_raw = at_dsd && status.dsd_mode >= USB_DSD_NATIVE;
    unsigned long dac_rate = to_raw ? rate / 2 : rate;
    bool ok;
    int oldlevel;

    /* Marker frames sent during the rate change would reach the DAC as PCM */
    if (!at_dsd)
    {
        oldlevel = disable_irq_save();
        dop = false;
        restore_irq(oldlevel);
    }
    mutex_lock(&rate_mutex);
    /* A DSD rate change goes through the idle setting too */
    if (to_raw || native)
        ok = switch_setting(to_raw, dac_rate);
    else
    {
        ok = set_dac_rate(dac_rate) || set_dac_rate_idle(dac_rate);
        if (ok)
            usb_drv_host_iso_set_nominal(nominal(dac_rate));
    }
    if (!ok)
        sink_lost();
    mutex_unlock(&rate_mutex);
    oldlevel = disable_irq_save();
    dop = at_dsd && !to_raw;
    restore_irq(oldlevel);
    status.sending = !at_dsd ? USB_DSD_DECODE : status.dsd_mode;
}

static void sink_lock(void)
{
    int oldlevel = disable_irq_save();
    locked++;
    restore_irq(oldlevel);
}

static void sink_unlock(void)
{
    int oldlevel = disable_irq_save();
    locked--;
    restore_irq(oldlevel);
}

static void sink_play(const void *addr, size_t size)
{
    int oldlevel = disable_irq_save();
    src = addr;
    src_frames = size / 4;
    src_dsd = mixer_passthrough_on();
    playing = true;
    restore_irq(oldlevel);
}

static void sink_stop(void)
{
    int oldlevel = disable_irq_save();
    playing = false;
    src_frames = 0;
    restore_irq(oldlevel);
}

/* The DAC unplugged (stream interrupt) or refusing a rate (thread): the USB
 * thread shuts the probe down, which stops this sink and returns playback to
 * the headphone socket. */
static void sink_lost(void)
{
    usb_set_host_probe(false);
}

static void sink_nop(void)
{
}

/* The rates offered are the DAC's, set by usb_host_audio_start() */
struct pcm_sink usb_host_pcm_sink = {
    .caps = {
        .samprs       = samprs,
        .num_samprs   = 2,
        .default_freq = 1,
        .volume_type  = PCM_SINK_HWVOL,
    },
    .ops = {
        .init     = sink_init,
        .postinit = sink_nop,
        .set_freq = sink_set_freq,
        .lock     = sink_lock,
        .unlock   = sink_unlock,
        .play     = sink_play,
        .stop     = sink_stop,
    },
};

/* An isochronous bInterval is 2^(n-1) microframes at high speed, frames
 * at full. */
static int hs_interval(int b)
{
    return (b >= 1 && b <= 16) ? 1 << (b - 1) : 0;
}

/* USB_LOG_HOST_SETTING_* reasons the setting cannot be played to, 0 if
 * none */
static int unusable(const struct as_setting *s)
{
    return (s->ep_out ? 0 : USB_LOG_HOST_SETTING_NO_OUT) |
           (s->format_type == 1 ? 0 : USB_LOG_HOST_SETTING_NOT_TYPE_I) |
           (s->formats & 1 ? 0 : USB_LOG_HOST_SETTING_NOT_PCM) |
           (s->channels > 0 ? 0 : USB_LOG_HOST_SETTING_NO_CHANNELS) |
           (s->subslot >= 2 && s->subslot <= 4 ?
                0 : USB_LOG_HOST_SETTING_SUBSLOT) |
           (s->interval_out >= 1 && s->interval_out <= 8 ?
                0 : USB_LOG_HOST_SETTING_INTERVAL) |
           (s->rates ? 0 : USB_LOG_HOST_SETTING_NO_RATE);
}

/* How find_setting() walks: preferring a setting that carries DoP, and
 * logging each setting's verdict (once a start) */
static bool walk_dop, walk_log;

/* The verdict on a streaming setting, into the USB log. Alternate 0, with
 * no endpoints, is the idle setting every streaming interface has. */
static bool usable(const struct as_setting *s)
{
    int why = unusable(s);

    if (s->alt != 0 && walk_log)
        usb_log(USB_LOG_HOST_SETTING, s->iface, s->alt, why,
                s->channels | s->subslot << 8 | s->bits << 16 |
                s->uac << 24);
    return why == 0;
}

/* Whether a packet at rate fits the endpoint and the controller. With
 * headroom, a stream with a feedback endpoint also has room for the one
 * extra frame a DAC running fast asks for; a stream without one only ever
 * sends the nominal rate. A setting that fails without headroom is cut short
 * every packet, and the DAC plays slow. */
static bool fits_rate(const struct as_setting *s, unsigned long rate,
                      bool headroom)
{
    bool hs = usb_host_get_enum()->high_speed;
    int sof = hs ? 8000 : 1000;
    int frames = (rate * (hs ? s->interval_out : 1) + sof - 1) / sof +
                 (headroom && s->ep_fb ? 1 : 0);
    int limit = MIN(s->mps_out,
                    usb_drv_host_iso_max_packet(hs, s->interval_out));

    return frames * s->channels * s->subslot <= limit;
}

static bool fits(const struct as_setting *s, bool headroom)
{
    return fits_rate(s, SAMPR_48, headroom);
}

/* Whether a setting can carry DoP at all: class 2 PCM of 24 bits or more */
static bool dop_capable(const struct as_setting *s)
{
    return s->uac == 2 && s->subslot >= 3 && s->bits >= 24;
}

/* 0, 1 or 2: fits neither way, only at the nominal rate, or with headroom */
static int fit_level(const struct as_setting *s)
{
    return fits(s, false) + fits(s, true);
}

/* Class 2: a 16-bit setting where there is one, but for DoP one
 * that can carry it, 32 bits before 24: desktop players send DoP in 32,
 * and some DACs look for it only there. Class 1: the widest samples, the
 * format a desktop host streams in and so the one a class 1 DAC's firmware
 * is tested with -- a Fosi DAC-Q4's 16-bit setting plays noise on its left
 * channel. The player's samples go in the top of the slot. A setting that
 * fits better comes first, by fit_level(). */
static bool better(const struct as_setting *cur,
                   const struct as_setting *best, bool found)
{
    if (!found)
        return true;
    if (fit_level(cur) != fit_level(best))
        return fit_level(cur) > fit_level(best);
    if (cur->uac == 1)
        return cur->subslot > best->subslot;
    if (walk_dop && dop_capable(cur) != dop_capable(best))
        return dop_capable(cur);
    if (walk_dop && dop_capable(cur))
        return best->bits != 32 && cur->bits == 32;
    return best->subslot != 2 && cur->subslot == 2;
}

/* The DoP rates a setting carries of those the DAC's clock lists */
static int dop_rates_of(const struct as_setting *s, int rates)
{
    int ok = 0;

    if (!dop_capable(s))
        return 0;
    if ((rates & RATE_176) && fits_rate(s, SAMPR_176, true))
        ok |= RATE_176;
    if ((rates & RATE_352) && fits_rate(s, SAMPR_352, true))
        ok |= RATE_352;
    return ok;
}

/* Whether a setting is raw DSD as native_fill() writes it: class 2 type I
 * raw data (bmFormats bit 31), two channels or more in 32-bit subslots,
 * usable but for not being PCM */
static bool raw_dsd(const struct as_setting *s)
{
    return s->uac == 2 && (s->formats & (1u << 31)) && s->subslot == 4 &&
           unusable(s) == USB_LOG_HOST_SETTING_NOT_PCM && s->channels >= 2;
}

/* The DSD mixer rates the raw setting carries, its clock at half each, of
 * those the DAC's clock lists */
static int native_rates_of(const struct as_setting *s, int rates)
{
    int ok = 0;

    if (s->alt == 0)
        return 0;
    if ((rates & RATE_88) && fits_rate(s, SAMPR_88, true))
        ok |= RATE_176;
    if ((rates & RATE_176) && fits_rate(s, SAMPR_176, true))
        ok |= RATE_352;
    return ok;
}

/* Class 1 type I rates: a list, or a range when the count is 0 */
static int uac1_rates(const uint8_t *c, int len)
{
    int n = c[7], rates = 0;

    if (n == 0 && len >= 14)
    {
        unsigned long lo = c[8] | (c[9] << 8) | (c[10] << 16);
        unsigned long hi = c[11] | (c[12] << 8) | (c[13] << 16);
        if (lo <= SAMPR_48 && hi >= SAMPR_48)
            rates |= RATE_48;
        if (lo <= SAMPR_44 && hi >= SAMPR_44)
            rates |= RATE_44;
    }
    for (int i = 0; i < n && 8 + 3 * i + 3 <= len; i++)
    {
        const uint8_t *r = &c[8 + 3 * i];
        unsigned long rate = r[0] | (r[1] << 8) | (r[2] << 16);
        if (rate == SAMPR_48)
            rates |= RATE_48;
        else if (rate == SAMPR_44)
            rates |= RATE_44;
    }
    return rates;
}

/* The end of a streaming setting's descriptors: kept as best if better()
 * prefers it, as raw if it is the first raw-DSD setting */
static void setting_done(const struct as_setting *cur,
                         struct as_setting *best, bool *found,
                         struct as_setting *raw)
{
    if (usable(cur))
    {
        if (better(cur, best, *found))
        {
            *best = *cur;
            *found = true;
        }
    }
    else if (raw->alt == 0 && raw_dsd(cur))
        *raw = *cur;
}

/* Walk the configuration for the AC interface's clock source or feature
 * unit, the usable PCM streaming setting better() prefers, and the first
 * raw-DSD setting (alt 0 if none). */
static bool find_setting(const struct usb_drv_host_enum *e,
                         struct as_setting *best, struct as_setting *raw)
{
    struct as_setting cur;
    bool in_ac = false, in_as = false, found = false, ac_uac1 = false;

    memset(&cur, 0, sizeof cur);
    memset(best, 0, sizeof *best);
    memset(raw, 0, sizeof *raw);
    status.clock = -1;
    fu_unit = 0;
    memset(fu_ctl, 0, sizeof fu_ctl);
    for (int i = 0; i + 2 <= e->cfg_len && e->cfg[i] >= 2; i += e->cfg[i])
    {
        const uint8_t *c = &e->cfg[i];
        int len = c[0];

        if (i + len > e->cfg_len)
            break;
        if (c[1] == USB_DT_INTERFACE && len >= 9)
        {
            if (in_as)
                setting_done(&cur, best, &found, raw);
            memset(&cur, 0, sizeof cur);
            cur.iface = c[2];
            cur.alt = c[3];
            cur.uac = c[7] == 0x20 ? 2 : 1;
            /* class 2 rates are the clock's, asked for at start */
            cur.rates = cur.uac == 2 ? RATE_48 | RATE_44 : 0;
            in_ac = c[5] == 1 && c[6] == 1;
            in_as = c[5] == 1 && c[6] == 2 && (c[7] == 0x20 || c[7] == 0);
            ac_uac1 = in_ac ? c[7] == 0 : ac_uac1;
            if (in_ac)
                status.ac_iface = c[2];
        }
        else if (c[1] == UAC_CS_INTERFACE && len >= 3 && in_as &&
                 cur.uac == 1)
        {
            if (c[2] == UAC2_AS_GENERAL && len >= 7)
            {
                /* wFormatTag 1 is PCM */
                cur.formats = (c[5] | (c[6] << 8)) == 1;
            }
            else if (c[2] == UAC2_FORMAT_TYPE && len >= 8)
            {
                cur.format_type = c[3];
                cur.channels = c[4];
                cur.subslot = c[5];
                cur.bits = c[6];
                cur.rates = uac1_rates(c, len);
            }
        }
        else if (c[1] == UAC_CS_ENDPOINT && len >= 4 && in_as &&
                 cur.uac == 1 && c[2] == UAC1_EP_GENERAL)
        {
            cur.rate_ctl = c[3] & 1;
        }
        else if (c[1] == UAC_CS_INTERFACE && len >= 3)
        {
            if (in_ac && ac_uac1 && c[2] == UAC_FEATURE_UNIT && len >= 7 &&
                fu_unit == 0 && c[5] >= 1)
            {
                /* bControlSize, then one control bitmap per channel from
                 * the master; the low byte holds mute and volume */
                fu_unit = c[3];
                for (int ch = 0; ch < 3 && 6 + ch * c[5] < len; ch++)
                    fu_ctl[ch] = c[6 + ch * c[5]];
            }
            else if (in_ac && !ac_uac1 && c[2] == UAC_FEATURE_UNIT &&
                     len >= 10 && fu_unit == 0)
            {
                /* four bytes a channel from the master, two bits a
                 * control: mute in bits 0-1, volume in 2-3, and 3 is
                 * settable by the host */
                fu_unit = c[3];
                for (int ch = 0; ch < 3 && 5 + ch * 4 < len - 1; ch++)
                    fu_ctl[ch] = ((c[5 + ch * 4] & 3) == 3) |
                                 (((c[5 + ch * 4] >> 2) & 3) == 3) << 1;
            }
            else if (in_ac && c[2] == UAC2_CLOCK_SOURCE && len >= 4 &&
                status.clock < 0)
                status.clock = c[3];
            else if (in_as && c[2] == UAC2_AS_GENERAL && len >= 11)
            {
                cur.format_type = c[5];
                cur.formats = c[6] | (c[7] << 8) | (c[8] << 16) |
                              ((uint32_t)c[9] << 24);
                cur.channels = c[10];
            }
            else if (in_as && c[2] == UAC2_FORMAT_TYPE && len >= 6)
            {
                cur.subslot = c[4];
                cur.bits = c[5];
            }
        }
        else if (c[1] == USB_DT_ENDPOINT && len >= 7 && in_as &&
                 (c[3] & 3) == USB_ENDPOINT_XFER_ISOC)
        {
            int mps = (c[4] | (c[5] << 8)) & 0x7ff;

            if ((c[2] & USB_DIR_IN) && ((c[3] >> 4) & 3) == 1 &&
                cur.uac == 2)
            {
                cur.ep_fb = c[2];
                cur.mps_fb = mps;
                cur.interval_fb = hs_interval(c[6]);
            }
            else if (!(c[2] & USB_DIR_IN))
            {
                cur.ep_out = c[2];
                cur.mps_out = mps;
                cur.interval_out = hs_interval(c[6]);
            }
        }
    }
    if (in_as)
        setting_done(&cur, best, &found, raw);
    if (found && raw->iface != best->iface)
        memset(raw, 0, sizeof *raw);
    return found;
}

/* The DAC's saved way of taking DSD, -1 for none */
static int saved_dsd_mode(void)
{
    for (int i = 0; i < dsd_choice_count; i++)
        if (dsd_choices[i].vid == status.vid &&
            dsd_choices[i].pid == status.pid &&
            dsd_choices[i].mode < USB_DSD_MODES)
            return dsd_choices[i].mode;
    return -1;
}

/* The session's way of taking DSD, from the DAC's settings and the rates
 * its clock lists (as->rates), and the DSD mixer rates it offers: none with
 * the setting off. For DoP, *as becomes the PCM setting that carries it. */
static void choose_dsd(const struct usb_drv_host_enum *e,
                       struct as_setting *as)
{
    struct as_setting dop_as, raw;
    int dop_rates, native_rates, saved;

    walk_dop = true;
    find_setting(e, &dop_as, &raw);
    walk_dop = false;
    dop_as.rates = as->rates;
    dop_rates = dop_rates_of(&dop_as, as->rates);
    native_rates = native_rates_of(&raw_as, as->rates);
    status.raw_alt = raw_as.alt;
    status.dsd_can = 1 << USB_DSD_DECODE |
                     (dop_rates ? 1 << USB_DSD_DOP : 0) |
                     (native_rates ? 1 << USB_DSD_NATIVE |
                                     1 << USB_DSD_NATIVE_REVERSED |
                                     1 << USB_DSD_NATIVE_BITS |
                                     1 << USB_DSD_NATIVE_BOTH : 0);
    status.dsd_rule = native_rates ? USB_DSD_NATIVE :
                      dop_rates ? USB_DSD_DOP : USB_DSD_DECODE;
    saved = saved_dsd_mode();
    status.dsd_mode = !dsd_wanted ? USB_DSD_DECODE :
                      saved >= 0 && (status.dsd_can & (1u << saved)) ?
                      saved : status.dsd_rule;
    dsd_rates = status.dsd_mode == USB_DSD_DOP ? dop_rates :
                status.dsd_mode >= USB_DSD_NATIVE ? native_rates : 0;
    if (status.dsd_mode == USB_DSD_DOP)
        *as = dop_as;
    usb_log(USB_LOG_HOST_ENUM, dop_rates != 0, 0, (uintptr_t)"dop rates",
            dop_rates);
    usb_log(USB_LOG_HOST_ENUM, native_rates != 0, raw_as.alt,
            (uintptr_t)"native rates", native_rates);
    usb_log(USB_LOG_HOST_ENUM, dsd_rates != 0, saved >= 0,
            (uintptr_t)"dsd mode", status.dsd_mode);
}

bool usb_host_audio_start(void)
{
    const struct usb_drv_host_enum *e = usb_host_get_enum();
    struct as_setting as;
    struct usb_drv_host_iso iso;

#define STEP(name, cond) \
    do { \
        if (!(cond)) { \
            status.state = name; \
            status.ctrl_status = usb_drv_host_last_status(); \
            return false; \
        } \
    } while (0)

    usb_host_audio_stop();
    STEP("no device", e->result == 1);
    dev_addr = e->addr;
    status.vid = e->dev[8] | e->dev[9] << 8;
    status.pid = e->dev[10] | e->dev[11] << 8;
    walk_log = true;
    STEP("no PCM setting", find_setting(e, &as, &raw_as));
    walk_log = false;
    status.uac = as.uac;
    status.iface = as.iface;
    use_setting(&as);
    status.ep_rate = as.uac == 1 && as.rate_ctl ? as.ep_out : 0;
    STEP("too many channels", fits(&as, false));
    sof_per_second = e->high_speed ? 8000 : 1000;

    if (as.uac == 2)
        as.rates = uac2_rates();
    STEP("no 44.1 or 48 kHz", as.rates & RATES_PCM);
    choose_dsd(e, &as);
    pcm_as = as;
    use_setting(&as);
    offer_rates(as.rates);
#define DEFAULT_FREQ (usb_host_pcm_sink.caps.default_freq)

    STEP("set interface",
         usb_drv_host_control(dev_addr, USB_DIR_OUT | USB_RECIP_INTERFACE,
                              USB_REQ_SET_INTERFACE, as.alt, as.iface,
                              NULL, 0) == 0);

    /* A clock can list 44.1 kHz and still refuse it: then 48 alone */
    if (!set_dac_rate(sink_rate(DEFAULT_FREQ)))
    {
        STEP("set rate", (as.rates & RATES_PCM) == RATES_PCM);
        offer_rates(RATE_48);
        STEP("set rate", set_dac_rate(sink_rate(DEFAULT_FREQ)));
    }
    /* Trap: left at the last session's rate, the switch below finds nothing
     * to change and never sets the DAC to the mixer's rate. It also indexes
     * this session's rate table, which can be shorter. */
    usb_host_pcm_sink.configured_freq = DEFAULT_FREQ;
    dac_unmute();
    status.dac_volume = dac_volume_follows();
    status.dac_cb = dac_vol.range.high * 10 / 256;
    status.gain_cb = volume_cb(sound_current(SOUND_VOLUME));
    usb_host_audio_volume();

    iso_for(&as, sink_rate(DEFAULT_FREQ), &iso);
    locked = 0;
    gain = 0;
    dop = false;
    native = false;
    status.sending = USB_DSD_DECODE;
    sink_stop();
    STEP("start stream", usb_drv_host_iso_start(&iso));
    usb_log(USB_LOG_HOST_STREAM, as.iface, as.alt, iso.nominal,
            iso.mps_out | iso.interval_out << 16 |
            (uint32_t)e->high_speed << 24);
    STEP("switch sink", mixer_switch_sink(PCM_SINK_USB_HOST));
#undef DEFAULT_FREQ
#undef STEP

    status.state = "on";
#ifdef HAVE_USB_HOST_HID
    usb_host_hid_start();
#endif
    if (e->hub_ports)
        usb_host_hub_watch(true);
    queue_broadcast(SYS_USB_DAC_ON, 0);
    return true;
}

/* Playback goes back to the headphone socket first, so the mixer never
 * feeds a stream that has stopped. The interface is only released while
 * the DAC is still there to answer. */
void usb_host_audio_stop(void)
{
    struct usb_drv_host_iso_stats st;
    bool was_on = !strcmp(status.state, "on");

#ifdef HAVE_USB_HOST_HID
    usb_host_hid_stop();
#endif
    usb_host_hub_watch(false);
    if (pcm_current_sink() == PCM_SINK_USB_HOST)
        mixer_switch_sink(PCM_SINK_BUILTIN);
    status.dac_volume = false;
    memset(&dac_vol, 0, sizeof dac_vol);
    mutex_lock(&rate_mutex);
    usb_drv_host_iso_get_stats(&st);
    if (st.running)
    {
        usb_drv_host_iso_stop();
        if (!st.lost)
            usb_drv_host_control(dev_addr, USB_DIR_OUT | USB_RECIP_INTERFACE,
                                 USB_REQ_SET_INTERFACE, 0, status.iface,
                                 NULL, 0);
    }
    native = false;
    mutex_unlock(&rate_mutex);
    status.sending = USB_DSD_DECODE;
    status.state = "off";
    if (was_on)
        queue_broadcast(SYS_USB_DAC_OFF, 0);
}

const struct usb_host_audio_status *usb_host_audio_get_status(void)
{
    return &status;
}

void usb_host_audio_set_dsd(bool on)
{
    dsd_wanted = on;
}

void usb_host_audio_set_dsd_choices(const struct usb_dsd_choice *choices,
                                    int count)
{
    dsd_choices = choices;
    dsd_choice_count = count;
}

bool usb_host_audio_is_dsd_rate(unsigned long rate)
{
    return rate == SAMPR_176 || rate == SAMPR_352;
}

bool usb_host_audio_dsd_rate(unsigned long rate)
{
    int bit = rate == SAMPR_176 ? RATE_176 : rate == SAMPR_352 ? RATE_352 : 0;

    return (dsd_rates & bit) && !strcmp(status.state, "on");
}
