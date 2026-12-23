/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Room: the early reflections of a small room around a pair of speakers at
 * +-30 degrees in front of the listener, and optionally the room's echo
 * after them (the tail), added to the sound after crossfeed. The parts:
 *
 *   room_presets   each room's taps: first-order image sources, written by
 *                  the room rig's gen_taps.py; and its tail
 *   load()         a preset into the run at the output rate: delays in
 *                  bytes, filter coefficients, the taps a width uses, the
 *                  tail's lines
 *   aim()          what the settings ask for, as a dry and a wet gain
 *   steer()        the fades: towards the aim, or out and back in when the
 *                  room itself changes
 *   room_process() the buffer in runs that stop where a fade steps or the
 *                  lines' history must slide back
 *
 * The settings write only the four want_ values; everything else belongs
 * to the codec thread. Off fades out and then passes the sound untouched:
 * the stage stays enabled, since it cannot disable itself.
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
#include "rbcodecconfig.h"
#include "fixedpoint.h"
#include "dsp_misc.h"
#include "dsp_proc_entry.h"
#include "room.h"
#include "room_frames.h"
#include <string.h>

#define HEAD_HZ     3000            /* the head's shadow on contra taps */
#define FADE_MS     20
#define FADE_STEP   32              /* frames between a fade's steps */
#define ONE31       0x7fffffff

/* The tail's line lengths at 44.1 kHz: primes, 25-42 ms, so their echoes
   never line up */
static const int16_t tail_len[TAIL_LINES] = { 1123, 1361, 1597, 1847 };

/* One preset: its walls' cutoff and 8 taps, strongest first within each
   class (3 own ipsi, 1 own contra, 1 other ipsi, 3 other contra), each a
   delay after the direct sound and a gain in s0.15. A width of 6 drops the
   last of the first and last class, 4 the last two.

   Its tail: the decay time, the damping lowpass, the gain out (s2.13), and
   the tail's energy at that gain against the sound fed to it (s0.30),
   which the room rig's stage harness measures on pink noise. */
static const struct room_preset
{
    int16_t wall_hz;
    struct { uint16_t delay_us; int16_t gain; } tap[ROOM_TAPS];
    int16_t rt60_ms, damp_hz, tail_gain;
    int32_t tail_energy;
} room_presets[3] =
{
    { /* Small: 3 x 4 x 2.5 m room, speakers 1.5 m away, absorption 0.35 */
        9000, {
            {  2982,  9318 }, /* same speaker, left */
            {  3814,  8371 }, /* same speaker, floor */
            {  4297,  7905 }, /* same speaker, front */
            {  7439,  5802 }, /* same speaker, right */
            {  6956,  6049 }, /* other speaker, left */
            {  3423,  8790 }, /* other speaker, right */
            {  3949,  8235 }, /* other speaker, floor */
            {  4424,  7790 }, /* other speaker, front */
        },
        250, 5000, 15800, 601524142
    },
    { /* Medium: 5 x 6 x 3 m room, speakers 2 m away, absorption 0.3 */
        8000, {
            {  3199,  9948 }, /* same speaker, floor */
            {  4241,  8919 }, /* same speaker, front */
            {  6116,  7519 }, /* same speaker, ceiling */
            { 12621,  4868 }, /* same speaker, right */
            { 12131,  5001 }, /* other speaker, left */
            {  3362,  9772 }, /* other speaker, floor */
            {  4388,  8791 }, /* other speaker, front */
            {  6240,  7442 }, /* other speaker, ceiling */
        },
        400, 4500, 16507, 813256446
    },
    { /* Large: 7 x 9 x 4 m room, speakers 2.8 m away, absorption 0.25 */
        6000, {
            {  2494, 10862 }, /* same speaker, floor */
            {  4179,  9379 }, /* same speaker, front */
            {  9394,  6593 }, /* same speaker, left */
            { 17572,  4498 }, /* same speaker, right */
            { 17082,  4585 }, /* other speaker, left */
            {  2688, 10668 }, /* other speaker, floor */
            {  4347,  9253 }, /* other speaker, front */
            {  9863,  6422 }, /* other speaker, right */
        },
        600, 4000, 16468, 1033082488
    },
};

/* Both lines, the right after the left (room_frames.h) */
static int16_t room_lines[2 * ROOM_LINE];
static struct room_run run;
static int16_t shape[ROOM_TAPS];    /* the taps' gains before the level */
static int16_t tail_lines[TAIL_LINES * TAIL_STRIDE];
static struct room_tail tail = { .lines = tail_lines };
static int32_t tail_gain;           /* the preset's, s2.13, before the level */

static volatile int want_preset, want_level = 50, want_reflect;
static volatile bool want_tail;
static int on_preset, on_reflect;   /* what run holds */
static bool on_tail;
static bool swapping;               /* fading out to load another */
static bool reload;                 /* the output rate changed */
static int aimed_level = -1;        /* aim()'s, for the taps run holds */
static int32_t aimed_dry, aimed_wet;
static unsigned int fout = 44100;

/* The fade: from and to as dry s0.31 and wet s0.15, pos of len frames */
static int32_t cur_dry = ONE31, cur_wet;
static int32_t from_dry, from_wet, to_dry = ONE31, to_wet;
static int fade_pos, fade_len;

/* A one-pole lowpass's coefficient, 1 - e^(-2 pi fc / fs), in s0.31 */
static int32_t one_pole(int fc, unsigned int fs)
{
    long w = (long)(411775LL * fc / fs);             /* 2 pi in s15.16 */
    long a = 65536 - fp16_exp(-w);
    return a >= 65536 ? ONE31 : (int32_t)(a << 15);
}

static void tail_clear(void)
{
    memset(tail_lines, 0, sizeof tail_lines);
    memset(tail.d, 0, sizeof tail.d);
}

static void flush(void)
{
    memset(room_lines, 0, sizeof room_lines);
    memset(run.y, 0, sizeof run.y);
    memset(run.prev, 0, sizeof run.prev);
    run.phase = 0;
    run.p = room_lines + ROOM_HIST;
    tail_clear();
}

static void apply_gains(void)
{
    run.dry = cur_dry;
    for (int k = 0; k < run.width; k++)
        run.tap[k].gain = (shape[k] * cur_wet) >> 15;
    int64_t out = ((int64_t)tail_gain * cur_wet) << 1;
    tail.out = out > ONE31 ? ONE31 : (int32_t)out;
}

/* The tail at the output rate: each line's feedback set so it falls 60 dB
   in the preset's decay time */
static void load_tail(const struct room_preset *rp)
{
    for (int i = 0; i < TAIL_LINES; i++)
    {
        int len = (int)((int64_t)tail_len[i] * fout / 44100);
        if (len > TAIL_MASK)
            len = TAIL_MASK;
        tail.len[i] = len;
        /* 3 ln 10 = 6.9078, in s15.16 */
        long x = (long)(452717LL * len * 1000 / ((int64_t)fout * rp->rt60_ms));
        tail.fb[i] = (int32_t)fp16_exp(-x) << 14;  /* g / 2, in s0.31 */
    }
    tail.a_damp = one_pole(rp->damp_hz, fout);
    tail_gain = rp->tail_gain;
    /* It starts from silence, not from the last room's echo */
    tail_clear();
}

static void load(int preset, int reflect, bool with_tail)
{
    static const uint8_t pick[3][ROOM_TAPS] = {
        { 0, 1, 2, 3, 4, 5, 6, 7 },             /* 8 */
        { 0, 1, 3, 4, 5, 6 },                   /* 6 */
        { 0, 3, 4, 5 },                         /* 4 */
    };
    const struct room_preset *rp = &room_presets[preset - 1];
    int w = reflect == ROOM_REFLECT_6 ? 1 : reflect == ROOM_REFLECT_4 ? 2 : 0;
    unsigned int rate = reflect == ROOM_REFLECT_8_HALF ? fout / 2 : fout;

    run.width = 8 - 2 * w;
    run.half = reflect == ROOM_REFLECT_8_HALF;
    run.phase = 0;
    for (int k = 0; k < run.width; k++)
    {
        int t = pick[w][k];
        int d = (rp->tap[t].delay_us * (int)(fout / 100) + 5000) / 10000;
        if (d < 1)
            d = 1;
        else if (d > ROOM_HIST)
            d = ROOM_HIST;
        run.tap[k].dl = d * 2;
        run.tap[k].dr = d * 2 - ROOM_GAP;
        shape[k] = rp->tap[t].gain;
    }
    run.a_head = one_pole(HEAD_HZ, rate);
    run.a_wall = one_pole(rp->wall_hz, rate);
    load_tail(rp);
    on_preset = preset;
    on_reflect = reflect;
    on_tail = with_tail;
    reload = false;
    aimed_level = -1;
    apply_gains();
}

/* Room Level is the room's energy against the direct sound's: 100 % as much
   as the music itself, 50 % 6 dB under it. So out = norm * (dry + level *
   wet / sqrt(s)), and norm = 1 / sqrt(1 + 0.44 level + level^2) keeps the
   whole as loud as Room off: the middle term is the room's correlation with
   the direct sound, about 0.22 on pink noise at every room and level.

   s is the room's energy against what feeds it: the taps', 85 % of it as
   if they were unrelated (the sum of their squares) and 15 % as if in
   phase (the square of their sum), plus the tail's. That blend holds pink
   noise within 0.5 dB of Room off; the room rig's loudness.py and stage
   harness measure it.

   The wet gain is capped so that no ear's sum of taps in room_frames()
   passes 1.9, which keeps its sums inside 32 bits. */
static void aim(int32_t *dry, int32_t *wet)
{
    int level = want_level;

    if (level != aimed_level)
    {
        const int side = (run.width - 2) / 2;
        int64_t sq = 0, sum = 0, ipsi = 0, contra = 0;
        for (int k = 0; k < run.width; k++)
        {
            sq += shape[k] * shape[k];                  /* s0.30 */
            sum += shape[k];                            /* s0.15 */
            if (k < side || k == side + 1)
                ipsi += shape[k];
            else
                contra += shape[k];
        }
        int64_t s = (85 * sq + 15 * sum * sum) / 100;
        if (on_tail)
            s += room_presets[on_preset - 1].tail_energy;
        int64_t lv = level * 65536 / 100;               /* s15.16 */
        long root = fp_sqrt(65536 + (long)((lv * lv >> 16)
                                           + (lv * 28836 >> 16)), 16);
        int64_t norm = ((int64_t)1 << 47) / root;       /* s0.31 */
        if (norm > ONE31)
            norm = ONE31;
        long rs = fp_sqrt((long)(s >> 14), 16);         /* sqrt(s), s15.16 */
        int64_t w = lv * norm / ((int64_t)rs << 16);    /* s0.15 */
        int64_t most = ipsi > contra ? ipsi : contra;
        if (w * most > (int64_t)62259 << 15)            /* 1.9 */
            w = ((int64_t)62259 << 15) / most;
        aimed_dry = (int32_t)norm;
        aimed_wet = (int32_t)w;
        aimed_level = level;
    }
    *dry = aimed_dry;
    *wet = aimed_wet;
}

static void fade_to(int32_t dry, int32_t wet)
{
    if (dry == to_dry && wet == to_wet)
        return;
    from_dry = cur_dry;
    from_wet = cur_wet;
    to_dry = dry;
    to_wet = wet;
    fade_pos = 0;
    fade_len = fout * FADE_MS / 1000;
}

static bool fading(void)
{
    return fade_pos < fade_len;
}

/* Aim the fade at what the settings ask for. A room or reflections change
   fades the wet sound out, swaps the taps and fades back in; Off fades to
   the dry sound alone and then rests. */
static void steer(void)
{
    int want = want_preset, reflect = want_reflect;
    bool with_tail = want_tail;
    int32_t dry, wet;

    if (reload && on_preset)
    {
        /* A new rate is a break in the sound already */
        reload = false;
        load(on_preset, on_reflect, on_tail);
        flush();
    }

    if (want == ROOM_OFF)
    {
        swapping = false;
        fade_to(ONE31, 0);
        if (!fading())
            on_preset = ROOM_OFF;
        return;
    }
    if (on_preset == ROOM_OFF)
    {
        flush();
        load(want, reflect, with_tail);
    }
    else if (want != on_preset || reflect != on_reflect
             || with_tail != on_tail)
    {
        if (!swapping)
        {
            swapping = true;
            fade_to(cur_dry, 0);
        }
        if (fading())
            return;
        swapping = false;
        load(want, reflect, with_tail);
    }
    else
        swapping = false;           /* a swap called off */
    aim(&dry, &wet);
    fade_to(dry, wet);
}

/* One step of the fade, n frames on */
static void fade_step(int n)
{
    fade_pos += n;
    if (fade_pos >= fade_len)
    {
        fade_pos = fade_len;
        cur_dry = to_dry;
        cur_wet = to_wet;
    }
    else
    {
        cur_dry = from_dry +
            (int32_t)((int64_t)(to_dry - from_dry) * fade_pos / fade_len);
        cur_wet = from_wet + (to_wet - from_wet) * fade_pos / fade_len;
    }
    apply_gains();
}

static void room_process(struct dsp_proc_entry *this,
                         struct dsp_buffer **buf_p)
{
    struct dsp_buffer *buf = *buf_p;
    int32_t *l = buf->p32[0], *r = buf->p32[1];
    int count = buf->remcount;
    int fs = dsp_frac_shift(&buf->format);

    run.shift = 13 + fs;
    run.wet_shift = MAX(2 - fs, 1);
    tail.shift = MAX(fs + 1 + TAIL_SEND, 0);
    while (count > 0)
    {
        steer();
        if (on_preset == ROOM_OFF)
            break;                  /* resting: the sound passes as it is */

        int n = count;
        int room = ROOM_LINE - (run.p - room_lines);
        if (n > room)
            n = room;
        bool step = fading();
        if (step && n > FADE_STEP)
            n = FADE_STEP;

        room_frames(&run, l, r, n);
        if (on_tail)
            room_tail(&tail, l, r, n);
        l += n;
        r += n;
        count -= n;
        if (step)
            fade_step(n);

        if (run.p == room_lines + ROOM_LINE)
        {
            /* Slide the history back to the start */
            memmove(room_lines, room_lines + ROOM_LINE - ROOM_HIST,
                    ROOM_HIST * sizeof (int16_t));
            memmove(room_lines + ROOM_LINE,
                    room_lines + 2 * ROOM_LINE - ROOM_HIST,
                    ROOM_HIST * sizeof (int16_t));
            run.p = room_lines + ROOM_HIST;
        }
    }

    (void)this;
}

/** Settings **/

void dsp_room_set_preset(int preset)
{
    want_preset = preset;
    if (preset != ROOM_OFF)
        dsp_proc_enable(dsp_get_config(CODEC_IDX_AUDIO), DSP_PROC_ROOM, true);
}

void dsp_room_set_level(int percent)
{
    want_level = percent;
}

void dsp_room_set_tail(bool on)
{
    want_tail = on;
}

void dsp_room_set_reflections(int choice)
{
    want_reflect = choice;
}

/** DSP interface **/

static intptr_t room_new_format(struct dsp_config *dsp,
                                struct sample_format *format)
{
    DSP_PRINT_FORMAT(DSP_PROC_ROOM, *format);

    bool was_active = dsp_proc_active(dsp, DSP_PROC_ROOM);
    bool now_active = format->num_channels > 1;
    dsp_proc_activate(dsp, DSP_PROC_ROOM, now_active);

    if (now_active)
    {
        if (!was_active)
            flush();
        return PROC_NEW_FORMAT_OK;
    }
    return PROC_NEW_FORMAT_DEACTIVATED;     /* stereo only */
}

static intptr_t room_configure(struct dsp_proc_entry *this,
                               struct dsp_config *dsp,
                               unsigned int setting,
                               intptr_t value)
{
    intptr_t retval = 0;

    switch (setting)
    {
    case DSP_PROC_INIT:
        if (value == 0)
        {
            /* Coming online, silent until steer() loads a room */
            this->process = room_process;
            fout = dsp_get_output_frequency(dsp);
            on_preset = ROOM_OFF;
            cur_dry = to_dry = ONE31;
            cur_wet = to_wet = 0;
            fade_pos = fade_len = 0;
        }
        break;

    case DSP_FLUSH:
        flush();
        break;

    case DSP_SET_OUT_FREQUENCY:
        fout = value;
        reload = true;
        break;

    case DSP_PROC_NEW_FORMAT:
        retval = room_new_format(dsp, (struct sample_format *)value);
        break;
    }

    return retval;
}

/* Database entry */
DSP_PROC_DB_ENTRY(
    ROOM,
    room_configure);
