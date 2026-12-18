/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 by Hemant Kumar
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

/* "Mikey" is the internal controller for the headphone jack microphone and
 * the inline earphone remote (I2C bus 0, address 0x72).
 *
 * Register protocol, as read on the device. There are eight registers;
 * 0x08-0x1f read as copies of them.
 *   reg0 = 0x2f     remote-reporting mode. The low 3 bits are the mic bias
 *                   level (7, same as the recording path uses); 0x28 arms
 *                   the button detection engine. The chip resets on jack
 *                   removal (all registers read zero afterwards), so the
 *                   mode is re-armed on insertion.
 *   reg1-3, reg7    0x17, 0x0f, 0xff, 0x13 throughout; meaning unknown.
 *   reg4 & 0xe0     what is plugged in: 0x80 with an Apple remote, 0x20
 *                   with a generic three-button headset -- which can drop
 *                   to 0x00 mid-session, so nothing is gated on it. 0x40
 *                   can latch; its meaning is unknown.
 *   reg4 & 0x01     centre button held; a level signal. Can flicker while
 *                   the mode is (re)armed, hence the "armed" guard below.
 *   reg4 & 0x04     some button loads the mic line: an Apple centre press,
 *                   or any button of a generic headset. Apple volume
 *                   buttons never set it.
 *   reg5            volume edge events, each readable for under 60ms:
 *                   0x04 vol+ press, 0x08 vol+ release,
 *                   0x01 vol- press, 0x02 vol- release.
 *                   0x10/0x20 follow an Apple centre release, 0x30 the
 *                   accessory-ID event; no button meaning.
 *   reg6            0x20 while reg5 holds an event; centre-button edges
 *                   0x01 press, 0x02 release. The driver reads the reg4
 *                   level instead, which carries the same edges.
 * The remote itself signals volume as static DC loads on the mic line and
 * identifies via a one-time ultrasonic chirp (the same scheme David Carne
 * documented for the shuffle 3G remote); Mikey does that level and chirp
 * detection in hardware and reports the results as above. */

#include <string.h>
#include "system.h"
#include "cpu.h"
#include "kernel.h"
#include "thread.h"
#include "button.h"
#include "i2c-s5l8702.h"
#include "mikey-target.h"

extern int rec_hw_ver;   /* capture hardware version, gpio-s5l8702.c */

#define MIKEY_ADDR      0x72
#define MIKEY_REG_MODE  0       /* mic bias + detection-engine mode */
#define MIKEY_REG_BTN   4       /* center-button level */
#define MIKEY_REG_EVT   5       /* volume press/release edge events */

#define MIKEY_MODE_OFF      0x05    /* reset default, mic line unpowered */
#define MIKEY_MODE_MIC      0x07    /* mic bias raised, for recording */
#define MIKEY_MODE_REMOTE   0x2f    /* mic bias + button detection */

#define MIKEY_BTN_CENTER    0x01
#define MIKEY_BTN_LINE      0x04    /* any button loading the mic line */
#define MIKEY_EVT_VOLUP_DN  0x04
#define MIKEY_EVT_VOLUP_UP  0x08
#define MIKEY_EVT_VOLDN_DN  0x01
#define MIKEY_EVT_VOLDN_UP  0x02
#define MIKEY_EVT_VOLUP     (MIKEY_EVT_VOLUP_DN | MIKEY_EVT_VOLUP_UP)
#define MIKEY_EVT_VOLDN     (MIKEY_EVT_VOLDN_DN | MIKEY_EVT_VOLDN_UP)

/* A press+release pair landing in a single poll is stretched over this
 * many polls, so the button driver's debounce (two identical consecutive
 * reads at the 10ms button tick) still accepts the click. */
#define MIKEY_CLICK_POLLS   2

/* Center-button handling: click-only. Every press is reported as a
 * fixed-length click at reg4's rise, so there is no hold or long-press and
 * the release time is never used: upstream reports releases arriving ~1.8s
 * late after ~5s idle, which a 7G does not show. A release must be seen
 * for several consecutive polls before a new rise counts, so bounce or an
 * I2C NAK can't double-fire a click. */
#define MIKEY_CENTER_PULSE_POLLS  3     /* reported click length */
/* Release debounce. The two clicks of a double land about 90ms apart, so
 * this has to stay well under that or the second rise is swallowed. */
#define MIKEY_CENTER_OFF_POLLS    2

/* Multi-click, as Apple's remote does it: two clicks are next track,
 * three previous. Telling those apart from a single click means holding
 * the report back until the window closes with no further click, so
 * play/pause costs that much latency. The "Remote Track Skip" setting
 * chooses between that and reporting every click at once.
 *
 * In ticks rather than polls: a poll is a sleep plus three or four I2C
 * transfers, so its length varies, and the window is a human interval
 * either way. */
#define MIKEY_MULTI_WINDOW  (HZ*36/100)  /* 360ms to the next click */
#define MIKEY_MULTI_MAX     3            /* clicks past this are ignored */

/* sleep_thread() rounds up by one tick, so sleep(1) gives a 20ms poll
 * period (two 10ms ticks) -- safely inside Mikey's <60ms reg5 window. */
#define MIKEY_POLL_TICKS    (HZ/100)

/* reg5 edges stay readable for under 60ms, and Apple volume holds emit only
 * press and release edges with no held-level register bit. Drop held volume
 * state if a poll arrives past the edge window (a release edge may have
 * expired unseen) or if a hold exceeds MIKEY_VOL_HOLD_MAX (6s covers the
 * full 72 dB CS42L55 volume range, ~4.5s at Rockbox's repeat rate). */
#define MIKEY_EVT_WINDOW    (HZ*5/100)   /* >=60ms poll gap drops held vol */
#define MIKEY_VOL_HOLD_MAX  (HZ*6)       /* cap a lost release at 6s */

static volatile bool track_skip = false;

void mikey_set_track_skip(bool enable)
{
    track_skip = enable;
}

bool mikey_supported(void)
{
    return rec_hw_ver != 0;
}

unsigned char mikey_read(int address)
{
    /* default to "no press, no events" if the transfer fails: the chip
     * NAKs while it resets itself around jack removal/insertion */
    unsigned char val = 0;
    i2c_read(0, MIKEY_ADDR, address, 1, &val);
    return val;
}

int mikey_write(int address, unsigned char val)
{
    return i2c_write(0, MIKEY_ADDR, address, 1, &val);
}

void mikey_reset(void)
{
    mikey_write(MIKEY_REG_MODE, MIKEY_MODE_OFF);
    mikey_write(1, 0x80);
}

/* One raw read of the mode register, return code and all. Separates the two
 * things an absent remote looks like from the debug screen: a NAK (non-zero
 * rc) means the jack is empty or this unit has no Mikey, while rc 0 means
 * the chip is here and answering. */
int mikey_probe(unsigned char *reg0)
{
    return i2c_read(0, MIKEY_ADDR, MIKEY_REG_MODE, 1, reg0);
}

/* The three the polling thread shares with its callers. mikey_btn is written
 * there and read from the button driver's tick; mic_active goes the other way.
 * Single words either way, so a torn read is not the hazard -- a cached one
 * is, which is what the volatile forbids. */
static volatile int mikey_btn = BUTTON_NONE;
static volatile bool mic_active = false;
static volatile bool mikey_detected = false;
static long mikey_stack[DEFAULT_STACK_SIZE/sizeof(long)];

bool mikey_present(void)
{
    return mikey_detected;
}

/* The recording path owns the chip while the jack mic is enabled; the
 * polling thread backs off and re-arms the remote mode afterwards. */
void mikey_set_mic_capture(bool enable)
{
    mic_active = enable;
    if (enable)
        mikey_write(MIKEY_REG_MODE, MIKEY_MODE_MIC);
    else
        mikey_reset();
}

/* Decode one volume button's press/release edge events into a held state.
 * A real hold only produces the two edges, so between them *held carries
 * the state; *click stretches a same-poll press+release (see above), and
 * *since caps a hold whose release edge was lost. */
static void mikey_decode_vol(unsigned char evt, unsigned char dn,
                             unsigned char up, bool *held, int *click,
                             long *since)
{
    if (*click > 0 && --*click == 0)
        *held = false;

    if (evt & dn)
    {
        *held = true;
        *click = (evt & up) ? MIKEY_CLICK_POLLS : 0;
        *since = current_tick;
    }
    else if ((evt & up) && *click == 0)
        *held = false;
    else if (*held && *click == 0 &&
             TIME_AFTER(current_tick, *since + MIKEY_VOL_HOLD_MAX))
        *held = false;
}

/* Phantom-load failsafe: some passive cables present a DC load on the
 * mic line that Mikey decodes as a volume button, producing a press
 * edge the moment the detection engine arms and never a release (seen
 * in the wild as volume ramping to zero on its own). A press edge this
 * early cannot be a human, so it suppresses that button until a
 * release edge proves a real remote is attached. This is the
 * edge-event analog of the center button's "armed" guard, which
 * already keeps mic-less TRS plugs (a permanent mic-line short) from
 * reading as a stuck center button. */
#define MIKEY_ARM_WINDOW_POLLS  50      /* 1s after (re)arming */

/* The centre button's counterpart: while the plug is pushed in and the
 * detection engine arms, reg4 can read released, pressed and released
 * again, which the "armed" guard alone takes for a click -- play/pause,
 * resuming playback as the headphones go in. So no centre press counts
 * this long after arming, and one still held when it ends must be released
 * first. Set at the re-arm only: a stray NAK mid-use must not swallow the
 * second click of a double. */
#define MIKEY_CENTER_ARM_POLLS  50      /* 1s after arming */

/* A generic headset names its button 30-60ms after release; see
 * mikey_line_gate(). */
#define MIKEY_LINE_WINDOW   (HZ*15/100)
#define MIKEY_LINE_OWED     4       /* released holds still to be named */

/* Per-poll decode state, kept apart from the thread's power/mode
 * bookkeeping so the register-to-button logic is a pure function of
 * (state, reg4, reg5). */
struct mikey_decode {
    bool armed;          /* need a released reading before first press */
    bool vol_up, vol_dn;
    int up_click, dn_click;
    long up_since, dn_since; /* tick when current volume hold started */
    long last_poll;      /* tick of the previous decode poll */
    bool poll_seen;      /* last_poll is valid */
    int arm_window;      /* polls left of phantom-press suppression window */
    bool up_suppressed, dn_suppressed;
    int center_window;   /* polls left in which no centre press counts */
    bool center_down;    /* debounced "press already reported" */
    int center_off;      /* consecutive released polls */
    int center_pulse;    /* click pulse countdown */
    int pulse_btn;       /* what that pulse reports */
    int clicks;          /* clicks counted so far in the open window */
    long click_tick;     /* when the last of them was seen */
    bool line_held;      /* reg4 MIKEY_BTN_LINE as of the last poll */
    bool line_window;    /* a hold, or MIKEY_LINE_WINDOW after one */
    long line_until;     /* when that window closes */
    bool line_center;    /* the hold was the centre button */
    bool line_named;     /* this hold's name has already arrived */
    bool line_tail;      /* the next lone release edge ends a pair */
    int owed;            /* released holds whose name is still to come */
    unsigned owed_center; /* bit i: owed hold i, oldest first, was centre */
};

/* The edge state only. A re-arm or a stray NAK drops this, because both
 * can flicker reg4 -- but neither means the finger left the button, so
 * the click state below survives them. Wiping it there loses the second
 * half of a double click, which reports as a plain play/pause. */
static void mikey_decode_reset(struct mikey_decode *d)
{
    d->armed = false;
    d->vol_up = d->vol_dn = false;
    d->up_click = d->dn_click = 0;
    d->up_since = d->dn_since = 0;
    d->last_poll = 0;
    d->poll_seen = false;
    d->arm_window = MIKEY_ARM_WINDOW_POLLS;
    d->up_suppressed = d->dn_suppressed = false;
    d->center_down = false;
    d->center_off = MIKEY_CENTER_OFF_POLLS;
    d->line_held = d->line_window = d->line_tail = false;
    d->owed = 0;
    d->owed_center = 0;
}

/* The click state, dropped only when the jack empties. */
static void mikey_clicks_reset(struct mikey_decode *d)
{
    d->center_window = 0;
    d->center_pulse = 0;
    d->pulse_btn = BUTTON_NONE;
    d->clicks = 0;
    d->click_tick = 0;
}

/* Apply the phantom-load failsafe to one volume button's edge bits:
 * a press edge (without a same-poll release) inside the arm window
 * marks the button suppressed; suppressed press edges are stripped
 * until a release edge lifts the suppression. */
static unsigned char mikey_vol_gate(struct mikey_decode *d, unsigned char evt,
                                    unsigned char dn, unsigned char up,
                                    bool *suppressed)
{
    if (evt & up)
        *suppressed = false;
    else if ((evt & dn) && d->arm_window > 0)
        *suppressed = true;

    if (*suppressed)
        evt &= ~dn;
    return evt;
}

/* A generic headset holds MIKEY_BTN_LINE while any button is down and
 * names the button only after release, as a volume press+release pair in
 * reg5 -- and its centre button gets a false pair, in either direction. So
 * from the start of such a hold until MIKEY_LINE_WINDOW after it, reg5's
 * volume bits are replaced: each pair names the oldest released hold still
 * unnamed and becomes one press+release of that button, or nothing for the
 * centre. A name can arrive after the next tap has begun, so names are
 * matched to holds in order rather than to the hold in progress. Apple
 * volume buttons never set MIKEY_BTN_LINE, so their events pass through
 * and a held button still ramps. On a generic headset every press is one
 * step: the chip says which button only once it has been let go. */
static unsigned char mikey_line_gate(struct mikey_decode *d,
                                     unsigned char btn, unsigned char evt)
{
    if (btn & MIKEY_BTN_LINE)
    {
        if (!d->line_held)
        {
            d->line_center = false;
            d->line_named = false;
        }
        if (btn & MIKEY_BTN_CENTER)
            d->line_center = true;
        d->line_held = true;
        d->line_window = true;
        d->line_until = current_tick + MIKEY_LINE_WINDOW;
    }
    else
    {
        if (d->line_held && !d->line_named && d->owed < MIKEY_LINE_OWED)
        {
            d->owed_center &= ~(1u << d->owed);
            d->owed_center |= (unsigned)d->line_center << d->owed;
            d->owed++;
        }
        d->line_held = false;
        if (d->line_window && TIME_AFTER(current_tick, d->line_until))
        {
            d->line_window = d->line_tail = false;
            d->owed = 0;
        }
    }

    if (!d->line_window)
        return evt;

    /* Preserve a release edge for an Apple volume hold already in progress
     * so a concurrent centre click cannot swallow it. */
    unsigned char rel_pass = 0;
    if (d->vol_up && d->up_click == 0)
        rel_pass |= evt & MIKEY_EVT_VOLUP_UP;
    if (d->vol_dn && d->dn_click == 0)
        rel_pass |= evt & MIKEY_EVT_VOLDN_UP;

    unsigned char vol = (evt & (MIKEY_EVT_VOLUP | MIKEY_EVT_VOLDN)) & ~rel_pass;
    bool center;

    evt = (evt & ~(MIKEY_EVT_VOLUP | MIKEY_EVT_VOLDN)) | rel_pass;
    if (!vol)
        return evt;
    if (d->line_tail &&
        !(vol & (MIKEY_EVT_VOLUP_DN | MIKEY_EVT_VOLDN_DN)))
    {
        d->line_tail = false;           /* the second half of a named pair */
        return evt;
    }
    d->line_tail = !(vol & (MIKEY_EVT_VOLUP_UP | MIKEY_EVT_VOLDN_UP));

    if (d->owed > 0)
    {
        center = d->owed_center & 1;
        d->owed_center >>= 1;
        d->owed--;
    }
    else if (d->line_held && !d->line_named)
    {
        center = d->line_center;
        d->line_named = true;
    }
    else
        return evt;

    if (!center)
        evt |= (vol & MIKEY_EVT_VOLUP) ? MIKEY_EVT_VOLUP : MIKEY_EVT_VOLDN;
    return evt;
}

/* Decode one poll's register pair into a button mask. Volume is not gated
 * on reg4's what-is-plugged-in bits: they differ between units and can
 * drop mid-session, and gating on them silences volume wherever they read
 * zero. The hardware debug screen shows them. */
static int mikey_decode_poll(struct mikey_decode *d,
                             unsigned char btn, unsigned char evt)
{
    if (d->poll_seen &&
        TIME_AFTER(current_tick, d->last_poll + MIKEY_EVT_WINDOW))
    {
        d->vol_up = d->vol_dn = false;
        d->up_click = d->dn_click = 0;
    }
    d->last_poll = current_tick;
    d->poll_seen = true;

    evt = mikey_line_gate(d, btn, evt);
    evt = mikey_vol_gate(d, evt, MIKEY_EVT_VOLUP_DN, MIKEY_EVT_VOLUP_UP,
                         &d->up_suppressed);
    evt = mikey_vol_gate(d, evt, MIKEY_EVT_VOLDN_DN, MIKEY_EVT_VOLDN_UP,
                         &d->dn_suppressed);
    if (d->arm_window > 0)
        d->arm_window--;

    /* Volume buttons share one mic-line resistor ladder, so a fresh press
     * on one button ends any latched hold on the opposite button. */
    if ((evt & MIKEY_EVT_VOLUP_DN) && !(evt & MIKEY_EVT_VOLDN_DN))
    {
        d->vol_dn = false;
        d->dn_click = 0;
    }
    if ((evt & MIKEY_EVT_VOLDN_DN) && !(evt & MIKEY_EVT_VOLUP_DN))
    {
        d->vol_up = false;
        d->up_click = 0;
    }

    mikey_decode_vol(evt, MIKEY_EVT_VOLUP_DN, MIKEY_EVT_VOLUP_UP,
                     &d->vol_up, &d->up_click, &d->up_since);
    mikey_decode_vol(evt, MIKEY_EVT_VOLDN_DN, MIKEY_EVT_VOLDN_UP,
                     &d->vol_dn, &d->dn_click, &d->dn_since);

    /* reg4 can read pressed while the mode settles; don't report the
     * center button until it has been seen released once, and not at all
     * within MIKEY_CENTER_ARM_POLLS of arming */
    bool raw = (btn & MIKEY_BTN_CENTER) != 0;
    if (d->center_window > 0)
    {
        d->center_window--;
        d->armed = false;
    }
    else if (!raw)
        d->armed = true;

    /* click-only: a fixed pulse at each debounced rise, either at once or
     * once the window has closed on the number of clicks it collected */
    if (raw && d->armed)
    {
        if (!d->center_down && d->center_off >= MIKEY_CENTER_OFF_POLLS)
        {
            if (track_skip)
            {
                /* The deadline moves only on a click that counts. A fourth
                 * cannot change the verdict, so refreshing the window for it
                 * would let sustained clicking hold the window open for as
                 * long as it went on and report nothing at all. */
                if (d->clicks < MIKEY_MULTI_MAX)
                {
                    d->clicks++;
                    d->click_tick = current_tick;
                }
            }
            else
            {
                d->pulse_btn = BUTTON_MULTIMEDIA_PLAYPAUSE;
                d->center_pulse = MIKEY_CENTER_PULSE_POLLS;
            }
        }
        d->center_down = true;
        d->center_off = 0;
    }
    else
    {
        if (d->center_off < MIKEY_CENTER_OFF_POLLS)
            d->center_off++;
        if (d->center_off >= MIKEY_CENTER_OFF_POLLS)
            d->center_down = false;
    }

    /* Window closed. A count of one is a plain play/pause, which is also
     * where a stray count lands if the setting is turned off mid-sequence. */
    if (d->clicks > 0
        && TIME_AFTER(current_tick, d->click_tick + MIKEY_MULTI_WINDOW))
    {
        d->pulse_btn = d->clicks >= 3 ? BUTTON_MULTIMEDIA_PREV
                     : d->clicks == 2 ? BUTTON_MULTIMEDIA_NEXT
                                      : BUTTON_MULTIMEDIA_PLAYPAUSE;
        d->center_pulse = MIKEY_CENTER_PULSE_POLLS;
        d->clicks = 0;
    }

    int center = BUTTON_NONE;
    if (d->center_pulse > 0)
    {
        center = d->pulse_btn;
        d->center_pulse--;
    }

    /* All buttons report as multimedia keys: handled globally by
     * default_event_handler on every screen, so volume, play/pause and
     * the track skips work in menus, WPS and games alike, matching the
     * OF. Report at most one code per poll: ORing two produces a code no
     * handler matches and lets button_tick() emit a bare wheel release
     * when the shorter pulse ends. A centre click is a brief pulse, so
     * it takes precedence over a held volume button. */
    if (center != BUTTON_NONE)
        return center;
    if (d->vol_up)
        return BUTTON_MULTIMEDIA_VOLUME_UP;
    if (d->vol_dn)
        return BUTTON_MULTIMEDIA_VOLUME_DOWN;
    return BUTTON_NONE;
}

/* ---- the register scope (button.h) ----------------------------------- */

static struct mikey_scope scope;

static void mikey_scope_log(unsigned char reg, unsigned char from,
                            unsigned char to)
{
    struct mikey_scope_change *c = &scope.log[scope.head % MIKEY_SCOPE_LOG];
    c->tick = current_tick;
    c->reg = reg;
    c->from = from;
    c->to = to;
    scope.head++;
}

/* Every register, in order. A NAK keeps the previous value and marks it. */
static void mikey_scope_sweep(void)
{
    long start = current_tick;
    for (int r = 0; r < MIKEY_SCOPE_REGS; r++)
    {
        unsigned char v;
        if (i2c_read(0, MIKEY_ADDR, r, 1, &v) != 0)
        {
            scope.nak |= 1ul << r;
            continue;
        }
        scope.nak &= ~(1ul << r);
        if (v != scope.regs[r])
            mikey_scope_log(r, scope.regs[r], v);
        scope.regs[r] = v;
        scope.seen[r] |= v;
    }
    scope.sweeps++;
    scope.sweep_ticks = current_tick - start;
}

/* Every multimedia code carries the BUTTON_MULTIMEDIA bit, so each is
 * tested whole. */
#define MIKEY_HAS(btn, code) (((btn) & (code)) == (code))

static unsigned char mikey_out_bits(int btn)
{
    return (MIKEY_HAS(btn, BUTTON_MULTIMEDIA_PLAYPAUSE) ? MIKEY_OUT_PLAY : 0)
         | (MIKEY_HAS(btn, BUTTON_MULTIMEDIA_NEXT) ? MIKEY_OUT_NEXT : 0)
         | (MIKEY_HAS(btn, BUTTON_MULTIMEDIA_PREV) ? MIKEY_OUT_PREV : 0)
         | (MIKEY_HAS(btn, BUTTON_MULTIMEDIA_VOLUME_UP)
            ? MIKEY_OUT_VOLUP : 0)
         | (MIKEY_HAS(btn, BUTTON_MULTIMEDIA_VOLUME_DOWN)
            ? MIKEY_OUT_VOLDN : 0);
}

/* What the button driver reads next, logged when the scope is on. */
static void mikey_report(int btn)
{
    unsigned char out = mikey_out_bits(btn);
    if (scope.on && out != scope.out)
        mikey_scope_log(MIKEY_SCOPE_OUT, scope.out, out);
    scope.out = out;
    mikey_btn = btn;
}

void mikey_scope_enable(bool on)
{
    scope.on = on;
}

void mikey_scope_clear(void)
{
    memset(scope.seen, 0, sizeof(scope.seen));
}

const struct mikey_scope *mikey_scope_get(void)
{
    return &scope;
}

/* The chip only ACKs the bus while something occupies the jack, so
 * presence can't be probed at boot; it is probed here whenever the
 * jack is occupied. A few insertion transients may NAK before the
 * first ACK; a model without the chip (2007) NAKs forever, so after
 * the retry budget the poll backs way off to stay out of the way. */
#define MIKEY_PROBE_TRIES   25          /* ~2.5s of HZ/10 retries */

static void mikey_thread(void)
{
    bool powered = false;
    int naks = 0;
    struct mikey_decode decode;

    mikey_decode_reset(&decode);
    mikey_clicks_reset(&decode);

    while (1)
    {
        if (!headphones_inserted() || mic_active)
        {
            if (powered && !mic_active)
                mikey_reset();
            powered = false;
            naks = 0;
            mikey_decode_reset(&decode);
            mikey_clicks_reset(&decode);
            mikey_report(BUTTON_NONE);
            sleep(HZ/2);   /* nothing to poll, check back at leisure */
            continue;
        }

        /* Re-arm when the mode readback disagrees (first pass, chip reset
         * on jack removal, or the recording path rewrote it). Arming can
         * flicker reg4 and emits a spurious accessory-ID event, so drop
         * the edge state and settle for one poll. */
        unsigned char mode;
        if (i2c_read(0, MIKEY_ADDR, MIKEY_REG_MODE, 1, &mode) != 0)
        {
            /* no ACK: chip resetting around insertion, or not present */
            mikey_decode_reset(&decode);
            mikey_report(BUTTON_NONE);
            if (naks < MIKEY_PROBE_TRIES)
            {
                naks++;
                sleep(HZ/10);
            }
            else
                sleep(HZ*2);
            continue;
        }
        naks = 0;
        powered = true;
        mikey_detected = true;   /* latched for the hw debug screen */

        if (mode != MIKEY_MODE_REMOTE)
        {
            mikey_write(MIKEY_REG_MODE, MIKEY_MODE_REMOTE);
            mikey_decode_reset(&decode);
            decode.center_window = MIKEY_CENTER_ARM_POLLS;
            mikey_report(BUTTON_NONE);
            sleep(HZ/50);
            continue;
        }

        unsigned char evt, btn;
        if (scope.on)
        {
            /* a NAKed register decodes as zero, as mikey_read() gives */
            mikey_scope_sweep();
            evt = (scope.nak & (1ul << MIKEY_REG_EVT))
                ? 0 : scope.regs[MIKEY_REG_EVT];
            btn = (scope.nak & (1ul << MIKEY_REG_BTN))
                ? 0 : scope.regs[MIKEY_REG_BTN];
        }
        else
        {
            evt = mikey_read(MIKEY_REG_EVT);
            btn = mikey_read(MIKEY_REG_BTN);
            scope.nak = 0;
            scope.regs[MIKEY_REG_MODE] = mode;
            scope.regs[MIKEY_REG_EVT] = evt;
            scope.regs[MIKEY_REG_BTN] = btn;
        }
        mikey_report(mikey_decode_poll(&decode, btn, evt));

        /* volume edge events stay readable for under 60ms, so the poll
         * has to come round inside that */
        sleep(MIKEY_POLL_TICKS);
    }
}

int mikey_button_read(void)
{
    return mikey_btn;
}

void mikey_init(void)
{
    /* Version 0 capture hardware -- the 80GB and fat 160GB models -- has no
     * jack microphone and no Mikey on the bus, so there is nothing to poll.
     * The version table is in gpio-s5l8702.c. Without this the thread runs
     * anyway and probes until its retry budget is spent. */
    if (rec_hw_ver == 0)
        return;

    /* Presence can't be probed here: the chip only ACKs while the
     * jack is occupied (booting without headphones must not disable
     * the remote). The thread probes on insertion instead and backs
     * off on models without the chip (2007).
     *
     * Run at PRIORITY_REALTIME so UI motion, buffering and playback cannot
     * delay a poll past Mikey's <60ms reg5 edge window. Each active poll is
     * three 1-byte I2C reads followed by sleep(), and idle states back off
     * to HZ/2..HZ*2. */
    mikey_reset();
    create_thread(mikey_thread, mikey_stack, sizeof(mikey_stack), 0,
                  "mikey" IF_PRIO(, PRIORITY_REALTIME) IF_COP(, CPU));
}
