/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Vinyl: the sound as though it plays from a record. In the order a frame
 * meets them:
 *
 *   groove     the side signal high-passed at 150 Hz, so the bass is
 *              centred, and 26 dB of crosstalk
 *   cartridge  its resonance and roll-off as one resonant low-pass at
 *              16.6 kHz, and a second harmonic from a low-passed copy of
 *              the signal squared
 *   surface    hiss, crackle, pops and a tick once a turn
 *   platter    wow and flutter: a short line read at a moving position
 *
 * The parts of the file:
 *
 *   filters    the cookbook's low- and high-pass for filter_process(),
 *              one-poles, a resonator
 *   load()     every coefficient and noise gain at the output rate
 *   frames()   a run in passes: the two biquads in filter_process(), the
 *              rest a frame at a time
 *   steer()    the 20 ms fades: on, off, and out and back in for a new
 *              noise level
 *
 * Samples are in the buffer's own frac_bits. The noise levels and the
 * second harmonic are worked out in s3.28 and shifted by fshift. The music
 * path's gain never passes 0 dB at any frequency; the noise rides on top
 * and can clip on a full-scale master.
 * The settings write only the want_ values; everything else belongs to the
 * codec thread.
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
#include "vinyl.h"
#include <string.h>

#define ONE28       (1 << 28)
#define ONE31       0x7fffffff
#define FADE_MS     20
#define FADE_STEP   32              /* frames between a fade's steps */
#define LINE        64              /* the platter's line, a power of two */
#define CENTRE      16              /* its mean delay with wow on, frames */
#define BASE        2               /* its delay with wow off */
#define WOW_BLOCK   16              /* frames between the wow's sines */
#define TURN_MS     1800            /* one turn at 33 1/3 rpm */
#define DIST_A      85899346        /* 0.04 in s0.31: 1 % at -6 dBFS */
#define SIDE_KEEP   2040109466      /* 0.95 in s0.31: 26 dB crosstalk */
#define MUSIC_CUT   -7              /* dB x 10: the low-pass's lift */

/* Noise for each level: rms and peaks in dBFS x 10, rates a second */
static const struct noise_level
{
    int16_t hiss;           /* rms */
    int16_t crackle;        /* the largest crackle's peak */
    int16_t tick;           /* the tick's peak */
    int16_t pop;            /* a pop's peak */
    uint8_t crackles;       /* a second */
    uint8_t ticks;          /* one turn's defects */
    uint8_t pop_secs;       /* seconds between pops, on average; 0 none */
} levels[] =
{
    [VINYL_NOISE_LIGHT]  = { -660, -240, 0,    0,    2,  0, 0 },
    [VINYL_NOISE_MEDIUM] = { -580, -180, -220, -160, 8,  1, 20 },
    [VINYL_NOISE_HEAVY]  = { -500, -120, -180, -120, 25, 2, 6 },
};

/** Filters **/

static unsigned int fout = 44100;

/* the buffer's frac_bits less 28, for the run being processed */
static int fshift;

/* The cookbook's low- or high-pass at fout, q x 10, as filter_process()
   takes it: s2.29, a1 and a2 negated, shift 3. The design runs in s3.28. */
static void design(struct dsp_filter *f, bool highpass, int hz, int q)
{
    long cs, sn = fp_sincos((unsigned long)(((uint64_t)hz << 32) / fout),
                            &cs);
    int64_t one = ONE28, s = sn >> 3, co = cs >> 3;
    int64_t alpha = s * 10 / (2 * q);
    int64_t b0 = (highpass ? one + co : one - co) / 2;
    int64_t b1 = highpass ? -(one + co) : one - co;
    int64_t a0 = one + alpha, a1 = -2 * co, a2 = one - alpha;

    f->coefs[0] = (int32_t)((b0 << 29) / a0);
    f->coefs[1] = (int32_t)((b1 << 29) / a0);
    f->coefs[2] = f->coefs[0];
    f->coefs[3] = (int32_t)(-(a1 << 29) / a0);
    f->coefs[4] = (int32_t)(-(a2 << 29) / a0);
    f->shift = 3;
}

/* A one-pole low-pass's coefficient, 1 - e^(-2 pi fc / fs), in s0.31 */
static int32_t one_pole_at(int fc, unsigned int fs)
{
    long w = (long)(411775LL * fc / fs);                /* 2 pi in s15.16 */
    long a = 65536 - fp16_exp(-w);
    return a >= 65536 ? ONE31 : (int32_t)(a << 15);
}

static int32_t one_pole(int fc)
{
    return one_pole_at(fc, fout);
}

/* Two one-poles of coefficient a in a row pass white noise at
   sqrt(a (1 + (1 - a)^2) / (2 - a)^3) of its rms: s0.31 */
static int32_t two_poles_rms(int32_t a)
{
    int64_t x = a >> 1, one = 1 << 30;                  /* s1.30 */
    int64_t p = one - x, d = 2 * one - x;
    int64_t num = x * (one + (p * p >> 30)) >> 30;
    int64_t den = (d * d >> 30) * d >> 30;
    return (int32_t)fp_sqrt((long)((num << 16) / den), 16) << 15;
}

/* A resonator, its input differenced so it passes no DC: rings for
   ring_len frames after the last impulse */
struct res
{
    int32_t c1, c2;         /* 2 r cos w and r^2, s2.29 */
    int32_t norm;           /* the input scale for a peak of 1, s3.28 */
    int ring_len;
    int ring;
    int32_t y1[2], y2[2];
    int32_t in[2], next[2];     /* this frame's input, and the next's */
};

static void res_design(struct res *rs, int hz, int bw)
{
    long cs;
    fp_sincos((unsigned long)(((uint64_t)hz << 32) / fout), &cs);
    long r = fp16_exp(-(long)(205887LL * bw / fout));   /* pi in s15.16 */
    rs->c1 = (int32_t)(((int64_t)r * cs) >> 17);
    rs->c2 = (int32_t)(((int64_t)r * r) >> 3);
    /* -80 dB after ln(10^4) / (pi bw / fs) frames */
    rs->ring_len = (int)(29317LL * fout / (10000LL * bw)) + 1;

    /* The peak of its answer to +1, -1 */
    int64_t peak = 0, y1 = 0, y2 = 0;
    for (int n = 0; n < rs->ring_len; n++)
    {
        int64_t x = n == 0 ? ONE28 : n == 1 ? -ONE28 : 0;
        int64_t y = ((rs->c1 * y1 - rs->c2 * y2) >> 29) + x;
        y2 = y1;
        y1 = y;
        if (y > peak)
            peak = y;
        else if (-y > peak)
            peak = -y;
    }
    rs->norm = (int32_t)(((int64_t)ONE28 << 28) / peak);
}

/* Silent, its design kept */
static void res_flush(struct res *rs)
{
    memset(rs->y1, 0, sizeof rs->y1);
    memset(rs->y2, 0, sizeof rs->y2);
    memset(rs->in, 0, sizeof rs->in);
    memset(rs->next, 0, sizeof rs->next);
    rs->ring = 0;
}

static inline void res_kick(struct res *rs, int ch, int32_t amp)
{
    int32_t a = (int32_t)(((int64_t)amp * rs->norm) >> (28 - fshift));
    rs->in[ch] += a;
    rs->next[ch] -= a;
    rs->ring = rs->ring_len;
}

/* Both channels one frame on; x[] gains the ringing */
static inline void res_run(struct res *rs, int32_t x[2])
{
    for (int ch = 0; ch < 2; ch++)
    {
        int32_t y = (int32_t)(((int64_t)rs->c1 * rs->y1[ch] -
                               (int64_t)rs->c2 * rs->y2[ch]) >> 29) +
                    rs->in[ch];
        rs->in[ch] = rs->next[ch];
        rs->next[ch] = 0;
        rs->y2[ch] = rs->y1[ch];
        rs->y1[ch] = y;
        x[ch] += y;
    }
}

/** State **/

static volatile bool want_on;
static volatile int want_noise = VINYL_NOISE_LIGHT;
static volatile bool want_wow;
static bool on;                     /* processing, not resting */
static int on_noise;                /* the level loaded */
static bool swapping;               /* fading out to load another level */
static bool reload = true;          /* the output rate changed */

/* groove and cartridge */
static struct dsp_filter side_f, tone_f;
static int32_t dry[2][FADE_STEP];   /* the run's input, while fading */
static int32_t music_gain, side_gain;                   /* s0.31 */
static int32_t a_dist, a_dc;
static int32_t dist_lp[2], dist_dc[2];

/* surface */
static uint32_t rnd = 0x5eed1234;
static int32_t a_hiss_hp, a_hiss_lp, hiss_gain;
static int32_t hiss_hp[2], hiss_lp[2];
static struct res crackle, pop;
static int crackle_mean, pop_mean;  /* frames between them, 0 none */
static int crackle_in, pop_in;      /* frames to the next */
static int32_t crackle_max, tick_amp, pop_amp;          /* s3.28 */
static int turn_len, turn_pos, tick_at[2];
static uint8_t tick_ch[2];

/* platter */
static int32_t line[LINE][2];
static int line_w;
static uint32_t wow_phase, wow_inc;
static int32_t wow_d;               /* its swing, s15.16 frames */
static int32_t a_flut, flut_gain, flut[2];      /* at the block rate */
static int32_t depth, depth_step;   /* s0.31: wow off 0, on 1 */
static int32_t delay = BASE << 16, delay_step;  /* s15.16 frames */
static int block_left;              /* frames to the next block's delay */

/* the fade: the share of the vinyl sound, s0.31 */
static int32_t cur, from, to;
static int fade_pos, fade_len;

static inline uint32_t next_rnd(void)
{
    rnd = rnd * 1664525u + 1013904223u;
    return rnd;
}

static int32_t db_gain(int db10)                        /* s0.31 */
{
    long g = fp_factor(((long)db10 << 16) / 10, 16);
    return g >= 65536 ? ONE31 : (int32_t)(g << 15);
}

/* Frames to the next of a random series with this mean gap: exponential,
   so the series is a Poisson process. 0 for none. */
static int gap(int mean)
{
    if (mean == 0)
        return 0x7fffffff;
    long u = (long)(next_rnd() >> 16) + 1;              /* (0, 1], s15.16 */
    return 1 + (int)(((int64_t)-fp16_log(u) * mean) >> 16);
}

/** Loading **/

static void load_noise(void)
{
    if (on_noise == VINYL_NOISE_OFF)
        return;
    const struct noise_level *lv = &levels[on_noise];
    /* white noise through the hiss band, measured once at this rate */
    int32_t hp = 0, lp = 0;
    uint32_t seed = 1;
    int64_t sum = 0;
    for (int n = 0; n < 8192; n++)
    {
        seed = seed * 1664525u + 1013904223u;
        int32_t w = (int32_t)seed >> 3;
        hp += FRACMUL(a_hiss_hp, w - hp);
        lp += FRACMUL(a_hiss_lp, (w - hp) - lp);
        if (n >= 1024)
            sum += ((int64_t)lp * lp) >> 24;
    }
    long rms = fp_sqrt((long)(sum / 7168 >> 16), 16) << 12;     /* s3.28 */

    /* each gain s3.28: the level wanted over the rms it scales */
    hiss_gain = (int32_t)(((int64_t)(db_gain(lv->hiss) >> 3) << 28) / rms);
    crackle_mean = fout / lv->crackles;
    pop_mean = lv->pop_secs * fout;
    crackle_in = gap(crackle_mean);
    pop_in = gap(pop_mean);
    crackle_max = db_gain(lv->crackle) >> 3;
    tick_amp = lv->ticks ? db_gain(lv->tick) >> 3 : 0;
    pop_amp = lv->pop_secs ? db_gain(lv->pop) >> 3 : 0;
}

/* The tick's places on the turn, new for each track */
static void place_ticks(void)
{
    for (int i = 0; i < 2; i++)
    {
        tick_at[i] = (int)((uint64_t)(next_rnd() >> 8) * turn_len >> 24);
        tick_ch[i] = next_rnd() >> 31;
    }
}

static void load(void)
{
    design(&side_f, true, 150, 7);
    design(&tone_f, false, MIN(16600, fout * 2 / 5), 9);
    /* the resonance's lift, measured by the rig */
    music_gain = db_gain(MUSIC_CUT);
    side_gain = FRACMUL(music_gain, SIDE_KEEP);
    a_dist = one_pole(8000);
    a_dc = one_pole(5);

    a_hiss_hp = one_pole(1000);
    a_hiss_lp = one_pole(10000);
    res_design(&crackle, 3000, 2000);
    res_design(&pop, 250, 250);

    turn_len = (int)((uint64_t)fout * TURN_MS / 1000);
    turn_pos = 0;
    place_ticks();

    /* wow: 0.08 % at 0.556 Hz is a swing of 0.08 % fs / (2 pi 0.556) */
    wow_inc = (uint32_t)(2388000ULL * 1000 / fout);     /* 0.556 Hz */
    wow_d = (int32_t)((int64_t)fout * 15016 / 1000);
    /* flutter: 0.03 % at 6 Hz, from noise through two one-poles at the
       block rate; uniform white is 1/sqrt(3) rms, s3.28 */
    a_flut = one_pole_at(6, fout / WOW_BLOCK);
    int64_t flut_rms = (int64_t)155000000 * two_poles_rms(a_flut) >> 31;
    int64_t want = (int64_t)fout * 520 / 1000;          /* s15.16 frames */
    flut_gain = (int32_t)((want << 28) / (flut_rms ? flut_rms : 1));
    depth_step = ONE31 / (int32_t)fout * WOW_BLOCK;

    load_noise();
    reload = false;
}

static void flush(void)
{
    filter_flush(&side_f);
    filter_flush(&tone_f);
    memset(dist_lp, 0, sizeof dist_lp);
    memset(dist_dc, 0, sizeof dist_dc);
    memset(hiss_hp, 0, sizeof hiss_hp);
    memset(hiss_lp, 0, sizeof hiss_lp);
    res_flush(&crackle);
    res_flush(&pop);
    memset(line, 0, sizeof line);
    memset(flut, 0, sizeof flut);
    block_left = 0;
}

/** Frames **/

/* The second harmonic, one channel. lp's square is held to 32 bits, as a
 * deeper format holds more headroom than s3.28 does. */
static void distort(int32_t *x, int n, int ch)
{
    const int32_t a = a_dist, b = a_dc;
    const int sq_shift = 28 + fshift;
    int32_t lp = dist_lp[ch], dc = dist_dc[ch];

    for (int i = 0; i < n; i++)
    {
        int32_t v = x[i];
        lp += FRACMUL(a, v - lp);
        int64_t sq = ((int64_t)lp * lp) >> sq_shift;
        int32_t d = FRACMUL(DIST_A, sq > INT32_MAX ? INT32_MAX : (int32_t)sq);
        dc += FRACMUL(b, d - dc);
        x[i] = v + d - dc;
    }
    dist_lp[ch] = lp;
    dist_dc[ch] = dc;
}

/* Hiss on one channel, its own noise */
static void hiss(int32_t *x, int n, int ch)
{
    const int32_t a = a_hiss_hp, b = a_hiss_lp, g = hiss_gain;
    const int out = 28 - fshift;
    uint32_t r = rnd;
    int32_t hp = hiss_hp[ch], lp = hiss_lp[ch];

    for (int i = 0; i < n; i++)
    {
        r = r * 1664525u + 1013904223u;
        int32_t w = (int32_t)r >> 3;
        hp += FRACMUL(a, w - hp);
        lp += FRACMUL(b, (w - hp) - lp);
        x[i] += (int32_t)(((int64_t)lp * g) >> out);
    }
    rnd = r;
    hiss_hp[ch] = hp;
    hiss_lp[ch] = lp;
}

/* A crackle, mostly on one wall */
static void crackle_kick(void)
{
    uint32_t u = next_rnd();
    int32_t u1 = (int32_t)(u >> 1), u2 = FRACMUL(u1, u1);
    int32_t amp = FRACMUL(FRACMUL(u2, u2), crackle_max) + (crackle_max >> 5);
    int ch = u & 1;

    if (u & 2)
        amp = -amp;
    res_kick(&crackle, ch, amp);
    res_kick(&crackle, ch ^ 1, FRACMUL(amp, (int32_t)(next_rnd() >> 1) / 3));
}

/* A pop: rarer, and low, so it thumps */
static void pop_kick(void)
{
    uint32_t u = next_rnd();
    int32_t amp = (u & 1) ? pop_amp : -pop_amp;
    int ch = (u >> 1) & 1;

    res_kick(&pop, ch, amp);
    res_kick(&pop, ch ^ 1, FRACMUL(amp, (int32_t)(u >> 2)));
}

static void res_ring(struct res *rs, int32_t *l, int32_t *r)
{
    int32_t x[2] = { *l, *r };

    res_run(rs, x);
    *l = x[0];
    *r = x[1];
    if (--rs->ring == 0)
    {
        memset(rs->y1, 0, sizeof rs->y1);
        memset(rs->y2, 0, sizeof rs->y2);
    }
}

/* Frames from turn_pos to the next tick after it, 0x7fffffff for none */
static int tick_in(void)
{
    int best = 0x7fffffff;

    for (int t = 0; t < levels[on_noise].ticks; t++)
    {
        int d = tick_at[t] - turn_pos;
        if (d <= 0)
            d += turn_len;
        if (d < best)
            best = d;
    }
    return best;
}

/* Crackle, pops and the tick. What is due at a frame is kicked there; then
   while nothing rings the run jumps to the next thing due, and while
   something rings it goes a frame at a time. */
static void events(int32_t *l, int32_t *r, int n)
{
    int i = 0;

    while (i < n)
    {
        if (crackle_in == 0)
        {
            crackle_kick();
            crackle_in = gap(crackle_mean);
        }
        if (pop_in == 0)
        {
            pop_kick();
            pop_in = gap(pop_mean);
        }
        for (int t = 0; t < levels[on_noise].ticks; t++)
            if (turn_pos == tick_at[t])
                res_kick(&crackle, tick_ch[t], tick_amp);

        int span;
        if (crackle.ring || pop.ring)
        {
            if (crackle.ring)
                res_ring(&crackle, &l[i], &r[i]);
            if (pop.ring)
                res_ring(&pop, &l[i], &r[i]);
            span = 1;
        }
        else
            span = MIN(n - i, MIN(MIN(crackle_in, pop_in), tick_in()));

        i += span;
        crackle_in -= span;
        if (pop_mean)
            pop_in -= span;
        turn_pos += span;
        if (turn_pos >= turn_len)
            turn_pos -= turn_len;
    }
}

/* 4-point Hermite between y0 and y1, t of the way, s0.31; the samples
   halved so the terms stay inside 32 bits */
static inline int32_t hermite(int32_t ym1, int32_t y0, int32_t y1,
                              int32_t y2, int32_t t)
{
    ym1 >>= 1; y0 >>= 1; y1 >>= 1; y2 >>= 1;
    int32_t c1 = (y1 - ym1) >> 1;
    int32_t c2 = ym1 - 2 * y0 - (y0 >> 1) + 2 * y1 - (y2 >> 1);
    int32_t c3 = ((y2 - ym1) >> 1) + y0 - y1 + ((y0 - y1) >> 1);
    int32_t v = FRACMUL(FRACMUL(FRACMUL(c3, t) + c2, t) + c1, t) + y0;
    return v << 1;
}

/* The delay at the end of the next WOW_BLOCK frames: the wow's sine and
   the flutter's noise, scaled by depth, which moves a block at a time */
static void next_block(void)
{
    long cs;
    int32_t goal = want_wow ? ONE31 : 0;

    if (depth < goal)
        depth = goal - depth > depth_step ? depth + depth_step : goal;
    else if (depth > goal)
        depth = depth - goal > depth_step ? depth - depth_step : goal;

    wow_phase += wow_inc * WOW_BLOCK;
    int32_t wob = FRACMUL((int32_t)fp_sincos(wow_phase, &cs), wow_d);
    int32_t w = (int32_t)next_rnd() >> 3;
    flut[0] += FRACMUL(a_flut, w - flut[0]);
    flut[1] += FRACMUL(a_flut, flut[0] - flut[1]);
    int32_t fl = (int32_t)(((int64_t)flut[1] * flut_gain) >> 28);

    int32_t target = (BASE << 16) +
                     FRACMUL(depth, ((CENTRE - BASE) << 16) + wob + fl);
    delay_step = (target - delay) / WOW_BLOCK;
    block_left = WOW_BLOCK;
}

/* Wow and flutter: the line read at a moving delay. Off, a plain BASE
   frames behind, the delay wow starts from. */
static void platter(int32_t *l, int32_t *r, int n)
{
    int w = line_w;

    if (depth == 0 && !want_wow)
    {
        for (int i = 0; i < n; i++)
        {
            int k = (w - BASE) & (LINE - 1);
            line[w][0] = l[i];
            line[w][1] = r[i];
            l[i] = line[k][0];
            r[i] = line[k][1];
            w = (w + 1) & (LINE - 1);
        }
        line_w = w;
        delay = BASE << 16;
        block_left = 0;
        return;
    }

    for (int i = 0; i < n; i++)
    {
        line[w][0] = l[i];
        line[w][1] = r[i];
        if (block_left == 0)
            next_block();
        delay += delay_step;
        block_left--;

        int newer = (w - (delay >> 16)) & (LINE - 1);
        int32_t t = (65536 - (delay & 0xffff)) << 15;
        const int32_t *ym1 = line[(newer - 2) & (LINE - 1)];
        const int32_t *y0 = line[(newer - 1) & (LINE - 1)];
        const int32_t *y1 = line[newer];
        const int32_t *y2 = line[(newer + 1) & (LINE - 1)];
        if ((delay & 0xffff) == 0)
        {
            l[i] = y1[0];
            r[i] = y1[1];
        }
        else
        {
            l[i] = hermite(ym1[0], y0[0], y1[0], y2[0], t);
            r[i] = hermite(ym1[1], y0[1], y1[1], y2[1], t);
        }
        w = (w + 1) & (LINE - 1);
    }
    line_w = w;
}

static void frames(int32_t *l, int32_t *r, int n)
{
    int32_t *side[1] = { r }, *both[2] = { l, r };
    bool mix = cur != ONE31;

    if (mix)
    {
        memcpy(dry[0], l, n * sizeof (int32_t));
        memcpy(dry[1], r, n * sizeof (int32_t));
    }

    /* groove: the middle in l, the side in r, high-passed */
    for (int i = 0; i < n; i++)
    {
        int32_t hl = l[i] >> 1, hr = r[i] >> 1;
        l[i] = FRACMUL(music_gain, hl + hr);
        r[i] = FRACMUL(side_gain, hl - hr);
    }
    filter_process(&side_f, side, n, 1);
    for (int i = 0; i < n; i++)
    {
        int32_t m = l[i], s = r[i];
        l[i] = m + s;
        r[i] = m - s;
    }

    /* cartridge, surface, platter */
    filter_process(&tone_f, both, n, 2);
    distort(l, n, 0);
    distort(r, n, 1);
    if (on_noise != VINYL_NOISE_OFF)
    {
        hiss(l, n, 0);
        hiss(r, n, 1);
        events(l, r, n);
    }
    platter(l, r, n);

    if (mix)
        for (int i = 0; i < n; i++)
        {
            l[i] = dry[0][i] + FRACMUL(cur, l[i] - dry[0][i]);
            r[i] = dry[1][i] + FRACMUL(cur, r[i] - dry[1][i]);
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

/* Off fades to the dry sound and rests; a new noise level fades out, loads
   and fades back in. Wow moves by itself, over a second. */
static void steer(void)
{
    int noise = want_noise;

    if (reload && on)
    {
        load();
        flush();
    }
    if (!want_on)
    {
        swapping = false;
        fade_to(0);
        if (!fading())
            on = false;
        return;
    }
    if (!on)
    {
        on = true;
        on_noise = noise;
        depth = want_wow ? ONE31 : 0;
        load();
        flush();
    }
    else if (noise != on_noise)
    {
        if (!swapping)
        {
            swapping = true;
            fade_to(0);
        }
        if (fading())
            return;
        swapping = false;
        on_noise = noise;
        load_noise();
    }
    else
        swapping = false;
    fade_to(ONE31);
}

static void vinyl_process(struct dsp_proc_entry *this,
                          struct dsp_buffer **buf_p)
{
    struct dsp_buffer *buf = *buf_p;
    int32_t *l = buf->p32[0], *r = buf->p32[1];
    int count = buf->remcount;

    fshift = dsp_frac_shift(&buf->format);
    while (count > 0)
    {
        steer();
        if (!on)
            break;                  /* resting: the sound passes as it is */

        /* a fade steps, and frames() keeps the dry sound, every FADE_STEP */
        int n = count;
        bool step = fading();
        if ((step || cur != ONE31) && n > FADE_STEP)
            n = FADE_STEP;
        frames(l, r, n);
        l += n;
        r += n;
        count -= n;
        if (step)
            fade_step(n);
    }

    (void)this;
}

/** Settings **/

void dsp_vinyl_enable(bool enable)
{
    want_on = enable;
    if (enable)
        dsp_proc_enable(dsp_get_config(CODEC_IDX_AUDIO), DSP_PROC_VINYL,
                        true);
}

void dsp_vinyl_set_noise(int level)
{
    want_noise = level;
}

void dsp_vinyl_set_wow(bool enable)
{
    want_wow = enable;
}

/** DSP interface **/

static intptr_t vinyl_new_format(struct dsp_config *dsp,
                                 struct sample_format *format)
{
    DSP_PRINT_FORMAT(DSP_PROC_VINYL, *format);

    bool was_active = dsp_proc_active(dsp, DSP_PROC_VINYL);
    bool now_active = format->num_channels > 1;
    dsp_proc_activate(dsp, DSP_PROC_VINYL, now_active);

    if (now_active)
    {
        if (!was_active)
            flush();
        return PROC_NEW_FORMAT_OK;
    }
    return PROC_NEW_FORMAT_DEACTIVATED;     /* stereo only */
}

static intptr_t vinyl_configure(struct dsp_proc_entry *this,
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
            this->process = vinyl_process;
            fout = dsp_get_output_frequency(dsp);
            on = false;
            cur = to = 0;
            fade_pos = fade_len = 0;
            reload = true;
        }
        break;

    case DSP_RESET:
        place_ticks();
        break;

    case DSP_FLUSH:
        flush();
        break;

    case DSP_SET_OUT_FREQUENCY:
        fout = value;
        reload = true;
        break;

    case DSP_PROC_NEW_FORMAT:
        retval = vinyl_new_format(dsp, (struct sample_format *)value);
        break;
    }

    return retval;
}

/* Database entry */
DSP_PROC_DB_ENTRY(
    VINYL,
    vinyl_configure);
