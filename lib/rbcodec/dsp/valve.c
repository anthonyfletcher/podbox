/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Valve Amp: the sound of a valve power amplifier. Each channel gains
 *
 *   d = a2 h^2 - a3 h^3,   h = the channel low-passed at 6 kHz
 *
 * a triode curve's departure from a straight line: the square term the
 * second harmonic, the cube the third and a rounding of the peaks. Only
 * the low-passed copy is shaped, so the harmonics it makes stay under the
 * Nyquist frequency; the music passes at full band. d's DC is blocked, and
 * Sag dips the gain of both channels while the music is loud, as a
 * supply giving way.
 *
 * The parts of the file:
 *
 *   load()     the low-pass, the DC blocker and Sag's times at the rate
 *   glide()    the curve, its precut and Sag's depth move to a new preset
 *              or drive a 32nd of the way each run, about 23 ms, so
 *              nothing steps
 *   frames()   a run of at most RUN frames
 *   steer()    the 20 ms fades on and off
 *
 * The curve and Sag work in s3.28; each codec's own depth (the buffer's
 * frac_bits) is shifted to it on the way in and back on the way out. The
 * music path's gain never passes 0 dB: each preset carries the precut for
 * its curve's largest lift at any drive. h is held to full scale, so the
 * curve rises for any louder input. The settings write only the want_
 * values; everything else belongs to the codec thread.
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
#include "fracmul.h"
#include "dsp_misc.h"
#include "dsp_proc_entry.h"
#include "dsp_filter.h"
#include "valve.h"
#include <string.h>

#define ONE28       (1 << 28)
#define ONE31       0x7fffffff
#define FADE_MS     20
#define RUN         32              /* frames a run, and between glides */
#define LOWPASS_HZ  6000
#define SAG_FROM    67427938        /* -12 dBFS, s3.28 */
#define SAG_SPAN    358482084       /* 1 / (1 - -12 dBFS), s3.28 */
#define ATTACK_MS   5

/* Each preset's curve, for a 1 kHz tone at -6 dBFS: the second harmonic
 * a2 / 4 of the tone, the third a3 / 16. Precut 1 / (1 + the largest
 * a2 g - a3 g^2 for g in [1/8, 1]). All s0.31. Keep 2 a2 + 3 a3 under 1:
 * past it the curve's slope at h = -1 turns negative and a loud negative
 * peak folds back. */
static const struct preset
{
    int32_t a2, a3, precut;
} presets[] =
{
    [VALVE_SUBTLE] = { 343597384, 343597384, 2064888123 },  /* -28, -40 dB */
    [VALVE_WARM]   = { 558345748, 257698038, 1883757586 },  /* -24, -43 dB */
    [VALVE_HOT]    = { 816043786, 128849019, 1626881552 },  /* -20, -49 dB */
};

/* Sag: the deepest dip, at full scale, as 1 - its gain, s0.31; and the
 * envelope's release */
static const struct sag
{
    int32_t depth;
    int16_t release_ms;
} sags[] =
{
    [VALVE_SAG_OFF]   = { 0,         80 },
    [VALVE_SAG_LIGHT] = { 340601340, 80 },                  /* 1.5 dB */
    [VALVE_SAG_HEAVY] = { 627181652, 150 },                 /* 3 dB */
};

/** State **/

static volatile int want_preset = VALVE_OFF;
static volatile int want_sag = VALVE_SAG_LIGHT;
static volatile long want_drive = 65536;    /* s15.16 */
static bool on;                     /* processing, not resting */
static int on_preset;               /* the preset last steered to */
static bool reload = true;          /* the output rate changed */
static unsigned int fout = 44100;

static struct dsp_filter lp_f;
static int32_t h[2][RUN];           /* the low-passed copy */
static int32_t dry[2][RUN];         /* the run's input, while fading */
static int32_t a_dc, a_attack, a_release;               /* s0.31 */
static int release_sag = -1;        /* the Sag a_release is for, -1 none */
static int32_t dc[2];

/* where the curve is, and where it is going: s0.31 */
static int32_t a2, a3, precut, depth;
static int32_t a2_to, a3_to, precut_to, depth_to;
static int32_t env;                 /* Sag's envelope, s3.28 */

/* the fade: the share of the valve sound, s0.31 */
static int32_t cur, from, to;
static int fade_pos, fade_len;

/* the buffer's frac_bits less 28, for the run being processed */
static int fshift;

/* x, in the buffer's frac_bits, in s3.28: saturated, as a deeper format
 * holds more headroom than s3.28 does */
static inline int32_t to_s328(int32_t x)
{
    if (fshift >= 0)
        return x >> fshift;
    int up = -fshift;
    if (x > (INT32_MAX >> up))
        return INT32_MAX;
    if (x < (INT32_MIN >> up))
        return INT32_MIN;
    return x << up;
}

/** Loading **/

/* A one-pole's coefficient, 1 - e^(-x), for x = 1 / (fs t) under about
 * 0.01, s0.31: x - x^2 / 2 is within a part in 10^6 there */
static int32_t pole(uint64_t num, uint64_t den)
{
    int64_t x = (int64_t)((num << 31) / den);
    return (int32_t)(x - ((x * x) >> 32));
}

/* The time constant ms, at fout */
static int32_t pole_ms(int ms)
{
    return pole(1000, (uint64_t)ms * fout);
}

/* The cookbook's low-pass at fout, Butterworth, as filter_process() takes
 * it: s2.29, a1 and a2 negated, shift 3. The design runs in s3.28. */
static void design_lowpass(struct dsp_filter *f, int hz)
{
    long cs, sn = fp_sincos((unsigned long)(((uint64_t)hz << 32) / fout),
                            &cs);
    int64_t one = ONE28, s = sn >> 3, co = cs >> 3;
    int64_t alpha = s * 10 / 14;                    /* Q 0.7 */
    int64_t b0 = (one - co) / 2;
    int64_t a0 = one + alpha, a1 = -2 * co, a2 = one - alpha;

    f->coefs[0] = (int32_t)((b0 << 29) / a0);
    f->coefs[1] = (int32_t)(((one - co) << 29) / a0);
    f->coefs[2] = f->coefs[0];
    f->coefs[3] = (int32_t)(-(a1 << 29) / a0);
    f->coefs[4] = (int32_t)(-(a2 << 29) / a0);
    f->shift = 3;
}

static void load(void)
{
    design_lowpass(&lp_f, MIN(LOWPASS_HZ, (int)fout * 2 / 5));
    a_dc = pole(2 * 314159ULL * 5, 100000ULL * fout);        /* 5 Hz */
    a_attack = pole_ms(ATTACK_MS);
    release_sag = -1;
    reload = false;
}

static void flush(void)
{
    filter_flush(&lp_f);
    memset(dc, 0, sizeof dc);
    env = 0;
}

/** The curve **/

/* The preset and Sag wanted, at the drive wanted */
static void aim(int preset)
{
    const struct preset *p = &presets[preset];
    int32_t g = (int32_t)want_drive << 15;                  /* s0.31 */
    int sag = want_sag;

    if (g <= 0 || want_drive >= 65536)
        g = ONE31;
    a2_to = FRACMUL(p->a2, g);
    a3_to = FRACMUL(FRACMUL(p->a3, g), g);
    precut_to = p->precut;
    depth_to = sags[sag].depth;
    if (sag != release_sag)
    {
        a_release = pole_ms(sags[sag].release_ms);  /* a 64-bit divide */
        release_sag = sag;
    }
}

static inline int32_t step_to(int32_t x, int32_t target)
{
    return x + ((target - x) >> 5);
}

static void glide(void)
{
    a2 = step_to(a2, a2_to);
    a3 = step_to(a3, a3_to);
    precut = step_to(precut, precut_to);
    depth = step_to(depth, depth_to);
}

/* Straight to where they are going, as the sound comes on */
static void arrive(void)
{
    a2 = a2_to;
    a3 = a3_to;
    precut = precut_to;
    depth = depth_to;
}

/** Frames **/

/* One channel through the curve, its DC blocked, precut. The curve runs in
 * 32-bit multiplies: h in s0.15, the coefficients, precut folded in, in
 * s0.16, so d's rounding is near -90 dBFS, under the 16-bit output. d
 * comes out in the buffer's own frac_bits. */
static void shape(int32_t *x, const int32_t *hc, int n, int ch)
{
    const int32_t cut = precut, b = a_dc;
    const int32_t k2 = FRACMUL(a2, cut) >> 15, k3 = FRACMUL(a3, cut) >> 15;
    const int vin = 13 + fshift, dout = 3 - fshift;
    int32_t z = dc[ch];

    for (int i = 0; i < n; i++)
    {
        int32_t v = hc[i] >> vin;
        if (v > 32768)
            v = 32768;
        else if (v < -32768)
            v = -32768;
        int32_t v2 = (v * v) >> 15;
        int32_t v3 = (v2 * v) >> 15;
        int32_t d = (k2 * v2 - k3 * v3) >> dout;
        z += FRACMUL(b, d - z);
        x[i] = FRACMUL(cut, x[i]) + d - z;
    }
    dc[ch] = z;
}

/* Both channels' gain dipped by how far the envelope is over -12 dBFS.
 * The envelope follows the low-passed input, hl and hr, so a preset's
 * precut does not change how deep Sag goes. */
static void sag(int32_t *l, int32_t *r, const int32_t *hl,
                const int32_t *hr, int n)
{
    const int32_t att = a_attack, rel = a_release, deep = depth;
    int32_t e = env;

    for (int i = 0; i < n; i++)
    {
        int32_t m = to_s328(hl[i] < 0 ? -hl[i] : hl[i]) >> 1;
        m += to_s328(hr[i] < 0 ? -hr[i] : hr[i]) >> 1;
        e += FRACMUL(m > e ? att : rel, m - e);
        if (e <= SAG_FROM)
            continue;
        int32_t over = (int32_t)(((int64_t)(e - SAG_FROM) * SAG_SPAN) >> 28);
        if (over > ONE28)
            over = ONE28;
        /* deep times over, s0.31 by s3.28: over at full scale is 2^28, and
         * shifted into s0.31 it would not fit */
        int32_t g = ONE31 - (int32_t)(((int64_t)deep * over) >> 28);
        l[i] = FRACMUL(g, l[i]);
        if (r != l)
            r[i] = FRACMUL(g, r[i]);
    }
    env = e;
}

/* A run, the valve sound's share moving from c0 to c1 across it */
static void frames(int32_t *x[2], int nch, int n, int32_t c0, int32_t c1)
{
    bool mix = c0 != ONE31 || c1 != ONE31;
    int32_t *hp[2] = { h[0], h[1] };

    for (int ch = 0; ch < nch; ch++)
    {
        if (mix)
            memcpy(dry[ch], x[ch], n * sizeof (int32_t));
        memcpy(h[ch], x[ch], n * sizeof (int32_t));
    }
    filter_process(&lp_f, hp, n, nch);
    for (int ch = 0; ch < nch; ch++)
        shape(x[ch], h[ch], n, ch);
    if (depth != 0 || depth_to != 0)
        sag(x[0], x[nch - 1], h[0], h[nch - 1], n);
    else
        env = 0;

    if (mix)
    {
        int32_t inc = (c1 - c0) / n;
        for (int ch = 0; ch < nch; ch++)
        {
            int32_t c = c0;
            for (int i = 0; i < n; i++)
            {
                c += inc;
                x[ch][i] = dry[ch][i] + FRACMUL(c, x[ch][i] - dry[ch][i]);
            }
        }
    }
}

/** Fades **/

static void fade_to(int32_t share)
{
    if (share == to)
        return;
    from = cur;
    to = share;
    fade_pos = 0;
    fade_len = fout * FADE_MS / 1000;
}

static bool fading(void)
{
    return fade_pos < fade_len;
}

static void fade_step(int n)
{
    fade_pos += n;
    if (fade_pos >= fade_len)
    {
        fade_pos = fade_len;
        cur = to;
    }
    else
        cur = from + (int32_t)((int64_t)(to - from) * fade_pos / fade_len);
}

/* Off fades to the dry sound and rests, the last preset's curve kept for
 * the fade; any other change glides */
static void steer(void)
{
    int preset = want_preset;

    if (reload && on)
    {
        load();
        flush();
    }
    if (preset == VALVE_OFF)
    {
        fade_to(0);
        if (!fading())
            on = false;
        else
            aim(on_preset);
        return;
    }
    if (!on)
    {
        on = true;
        on_preset = preset;
        load();
        flush();
        aim(preset);
        arrive();
    }
    else
    {
        on_preset = preset;
        aim(preset);
    }
    fade_to(ONE31);
}

static void valve_process(struct dsp_proc_entry *this,
                          struct dsp_buffer **buf_p)
{
    struct dsp_buffer *buf = *buf_p;
    int nch = buf->format.num_channels > 1 ? 2 : 1;
    int32_t *x[2] = { buf->p32[0], buf->p32[nch - 1] };
    int count = buf->remcount;

    fshift = dsp_frac_shift(&buf->format);
    while (count > 0)
    {
        steer();
        if (!on)
            break;                  /* resting: the sound passes as it is */

        int n = MIN(count, RUN);
        int32_t c0 = cur;
        if (fading())
            fade_step(n);
        glide();
        frames(x, nch, n, c0, cur);
        x[0] += n;
        x[1] += n;
        count -= n;
    }

    (void)this;
}

/** Settings **/

void dsp_valve_set_preset(int preset)
{
    if (preset < VALVE_OFF || preset > VALVE_HOT)
        preset = VALVE_OFF;
    want_preset = preset;
    if (preset != VALVE_OFF)
        dsp_proc_enable(dsp_get_config(CODEC_IDX_AUDIO), DSP_PROC_VALVE,
                        true);
}

void dsp_valve_set_sag(int level)
{
    if (level < VALVE_SAG_OFF || level > VALVE_SAG_HEAVY)
        level = VALVE_SAG_OFF;
    want_sag = level;
}

void dsp_valve_set_drive(long g)
{
    want_drive = MAX(MIN(g, 65536L), 65536L / 8);
}

/** DSP interface **/

static intptr_t valve_configure(struct dsp_proc_entry *this,
                                struct dsp_config *dsp,
                                unsigned int setting,
                                intptr_t value)
{
    switch (setting)
    {
    case DSP_PROC_INIT:
        if (value == 0)
        {
            this->process = valve_process;
            fout = dsp_get_output_frequency(dsp);
            on = false;
            cur = to = 0;
            fade_pos = fade_len = 0;
            reload = true;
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
        DSP_PRINT_FORMAT(DSP_PROC_VALVE, *(struct sample_format *)value);
        if (!dsp_proc_active(dsp, DSP_PROC_VALVE))
        {
            dsp_proc_activate(dsp, DSP_PROC_VALVE, true);
            flush();
        }
        return PROC_NEW_FORMAT_OK;
    }

    return 0;
}

/* Database entry */
DSP_PROC_DB_ENTRY(
    VALVE,
    valve_configure);
