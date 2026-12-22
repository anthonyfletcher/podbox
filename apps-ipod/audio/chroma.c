/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Folds the spectrum onto twelve pitch classes, and names the key.
 *
 * Four octaves of Goertzels, twelve notes each, summed by pitch class. The
 * result is correlated against a major and a minor key profile in all twelve
 * rotations, and the best fit wins.
 *
 * Two things keep the cost down. The signal is decimated to about 11kHz
 * first, which is four times fewer samples for the same frequency resolution
 * -- nothing above the top octave is wanted, so the bandwidth is not
 * missed. And a frame runs five times a second rather than every hop:
 * harmony moves at the speed of chords, where onsets move at the speed of
 * drums, and it is that difference that makes this affordable beside the
 * onset bank rather than several times its cost.
 *
 * Parts, in order:
 *   - the note table
 *   - decimation and the frame loop
 *   - the profiles, and correlating against them
 *   - read-out
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "audio/spectrum_meter.h"
#include "audio/chroma.h"

/* Frames a second. Chords do not change faster than this, and the whole
 * economy of the module rests on it. */
#define CH_RATE_HZ     5

/* What the signal is decimated towards. The top note analysed is under 2kHz,
 * so this leaves better than two octaves of headroom above it. */
#define CH_TARGET_HZ   12000

/* C3 to B6. The octave below middle C is where the bass line's roots sit,
 * and it is what names the key: against Essentia's reading of 746 tracks,
 * starting at C4 agreed on the key for 52% and on the mode for 73%, adding
 * C3 for 63% and 80%. Trap: going lower again, weighting the bass up, or
 * subtracting overtones all agree less. */
#define CH_OCTAVES     4
#define CH_BUF         2048   /* Decimated samples: the longest window */

/* Per octave. Halving with each octave up keeps a Goertzel's main lobe the
 * same fraction of the semitone it has to resolve; a fixed window would be
 * needlessly sharp at the top and too blunt at the bottom. */
static const int ch_window[CH_OCTAVES] = {
    CH_BUF, CH_BUF / 2, CH_BUF / 4, CH_BUF / 8
};

/* Equal temperament from A4 = 440, starting at C3. Whole hertz: the error is
 * at most three tenths of a percent against a semitone spacing of six, and
 * spectrum_goertzel_coeff() takes an integer frequency anyway. */
static const int ch_note_hz[12] = {
    131, 139, 147, 156, 165, 175, 185, 196, 208, 220, 233, 247
};

/* Albrecht and Shanahan's profiles, x1000: how often each scale degree
 * sounds in major and in minor music. Correlating the measured pitch classes
 * against all twelve rotations of each is what names a key.
 *
 * Trap: Krumhansl-Schmuckler's probe-tone profiles are the textbook choice
 * and fit worse. Against Essentia's key reading of 734 tracks they rank minor
 * above major with an AUC of 0.75 where these reach 0.82, and they call a
 * quarter of a library minor where Essentia calls a third. */
static const int16_t prof_major[12] = {
    238, 6, 111, 6, 137, 94, 16, 214, 9, 80, 8, 81
};
static const int16_t prof_minor[12] = {
    220, 6, 104, 123, 19, 103, 12, 214, 62, 22, 61, 52
};

/* One Goertzel coefficient per note per octave, rebuilt when the rate
 * changes. A note above the Nyquist limit has no entry and chroma_frame()
 * skips it there; the coefficient costs about as much as the 256-sample
 * window it would be used on, so building the forty-eight once a track
 * rather than once a frame is most of what a frame costs. */
static long          note_coeff[CH_OCTAVES][12];

static unsigned int  rate;          /* Decimated */
static int           decim;         /* Source samples per decimated one */
static int32_t       decim_acc;
static int           decim_n;

static int16_t       buf[CH_BUF];
static int           fill;
static int           hop;           /* Decimated samples between frames */
static int           since;

/* Summed over the track: all four octaves for the key, and the top three on
 * their own for clarity and change: those are mood axes, and must keep the
 * scale the index's existing records were measured on. And the previous
 * frame of the top three, for the change measure. */
static uint32_t      acc[12];
static uint32_t      acc_top[12];
static uint16_t      prev[12];
static uint32_t      change_acc;
static unsigned int  frames;


/** Decimation and frames **/

void chroma_reset(unsigned int samplerate)
{
    int pc, oct;

    memset(buf, 0, sizeof (buf));
    memset(acc, 0, sizeof (acc));
    memset(acc_top, 0, sizeof (acc_top));
    memset(prev, 0, sizeof (prev));
    memset(note_coeff, 0, sizeof (note_coeff));

    decim = samplerate / CH_TARGET_HZ;
    if (decim < 1)
        decim = 1;

    rate = samplerate / decim;
    hop = rate / CH_RATE_HZ;
    if (hop < CH_BUF)
        hop = CH_BUF;

    for (oct = 0; oct < CH_OCTAVES; oct++)
    {
        for (pc = 0; pc < 12; pc++)
        {
            int f = ch_note_hz[pc] << oct;

            if (rate > 0 && f * 2 < (int)rate)
                note_coeff[oct][pc] = spectrum_goertzel_coeff(f, (int)rate);
        }
    }

    decim_acc = 0;
    decim_n = 0;
    fill = 0;
    since = 0;
    change_acc = 0;
    frames = 0;
}

/* One frame: 48 Goertzels onto twelve pitch classes, normalised so a loud
 * passage does not outvote a quiet one -- what is wanted is which notes are
 * present, not how loudly. */
static void chroma_frame(void)
{
    uint32_t v[12], bass[12];
    uint32_t sum = 0, sum_all = 0;
    int pc, oct;

    for (pc = 0; pc < 12; pc++)
        v[pc] = bass[pc] = 0;

    for (oct = 0; oct < CH_OCTAVES; oct++)
    {
        int n = ch_window[oct];
        const int16_t *src = buf + CH_BUF - n;

        for (pc = 0; pc < 12; pc++)
        {
            int f = ch_note_hz[pc] << oct;

            if (f * 2 >= (int)rate)
                continue;

            *(oct == 0 ? &bass[pc] : &v[pc]) += (uint32_t)
                spectrum_goertzel_at(src, n, 1, note_coeff[oct][pc]);
        }
    }

    for (pc = 0; pc < 12; pc++)
    {
        sum += v[pc];
        sum_all += v[pc] + bass[pc];
    }

    if (sum == 0)
        return;

    for (pc = 0; pc < 12; pc++)
    {
        /* Per mille of the frame's total, which keeps the running sums well
         * inside 32 bits over the thousands of frames a track can produce. */
        uint16_t n = (uint16_t)((uint64_t)v[pc] * 1000 / sum);

        acc[pc] += (uint32_t)((uint64_t)(v[pc] + bass[pc]) * 1000 / sum_all);
        acc_top[pc] += n;

        if (frames > 0)
            change_acc += n > prev[pc] ? n - prev[pc] : prev[pc] - n;

        prev[pc] = n;
    }

    frames++;
}

void chroma_feed(const int16_t *pcm, int n)
{
    int i;

    if (rate == 0)
        return;

    for (i = 0; i < n; i++)
    {
        decim_acc += (pcm[i * 2] + pcm[i * 2 + 1]) / 2;

        if (++decim_n < decim)
            continue;

        /* A box average over the decimation factor: crude as a filter, but
         * its first null sits at the decimated Nyquist, which is what a
         * decimator has to suppress. */
        if (fill < CH_BUF)
            buf[fill++] = (int16_t)(decim_acc / decim);

        decim_acc = 0;
        decim_n = 0;

        if (++since >= hop)
        {
            since = 0;

            if (fill >= CH_BUF)
                chroma_frame();

            fill = 0;
        }
    }
}


/** Naming the key **/

static uint32_t ch_root(uint32_t v)
{
    uint32_t r = 0;
    uint32_t bit = 1UL << 30;

    while (bit > v)
        bit >>= 2;

    while (bit != 0)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        }
        else
        {
            r >>= 1;
        }
        bit >>= 2;
    }

    return r;
}

/* Centre twelve values on their mean, scaled by twelve so the mean needs no
 * division, and return the root of their sum of squares. */
static uint32_t ch_centre(const int32_t *v, int32_t *out)
{
    int32_t sum = 0;
    uint32_t sq = 0;
    int i;

    for (i = 0; i < 12; i++)
        sum += v[i];

    for (i = 0; i < 12; i++)
    {
        out[i] = v[i] * 12 - sum;
        sq += (uint32_t)(out[i] * out[i]);
    }

    return ch_root(sq);
}

/* The profiles centred, and their roots: the same for every call. */
static int32_t  prof_c[2][12];
static uint32_t prof_n[2];

/* The best Pearson correlation of the pitch classes against one profile over
 * all twelve rotations, x1000, and the rotation that gave it. 'c2' is the
 * centred classes twice over, so a rotation is an offset rather than a
 * modulo, and 'nc' their root: both are the same for every rotation, so only
 * the dot product is taken twelve times. Each dot product is bounded by
 * nc * prof_n, which stays inside 32 bits. */
static int ch_best(const int32_t *c2, uint32_t nc, int prof, int *key)
{
    const int32_t *pc = prof_c[prof];
    uint32_t d = nc * prof_n[prof];
    int32_t best = INT32_MIN;
    int i, k;

    *key = 0;

    if (d == 0)
        return 0;

    for (k = 0; k < 12; k++)
    {
        int32_t dot = 0;

        for (i = 0; i < 12; i++)
            dot += c2[k + i] * pc[i];

        if (dot > best)
        {
            best = dot;
            *key = k;
        }
    }

    return (int)((int64_t)best * 1000 / (int32_t)d);
}

int chroma_lean(const int32_t *pitch, uint8_t *key)
{
    int32_t c2[24];
    uint32_t nc;
    int km, kn, cm, cn, i;

    if (prof_n[0] == 0)
    {
        int32_t p[12];

        for (i = 0; i < 12; i++)
            p[i] = prof_major[i];
        prof_n[0] = ch_centre(p, prof_c[0]);

        for (i = 0; i < 12; i++)
            p[i] = prof_minor[i];
        prof_n[1] = ch_centre(p, prof_c[1]);
    }

    nc = ch_centre(pitch, c2);
    for (i = 0; i < 12; i++)
        c2[i + 12] = c2[i];

    cm = ch_best(c2, nc, 0, &km);
    cn = ch_best(c2, nc, 1, &kn);

    *key = (uint8_t)(cn > cm ? kn : km);

    return (cn - cm) / 10;
}

void chroma_get(struct chroma_result *out)
{
    int32_t c[12];
    int32_t peak = 0, peak_top = 0, sum_top = 0, mean_top;
    int lean;
    int pc;

    memset(out, 0, sizeof (*out));

    out->frames = (uint16_t)(frames > 65535 ? 65535 : frames);

    if (frames == 0)
        return;

    for (pc = 0; pc < 12; pc++)
    {
        int32_t t = (int32_t)(acc_top[pc] / frames);

        c[pc] = (int32_t)(acc[pc] / frames);
        if (c[pc] > peak)
            peak = c[pc];

        sum_top += t;
        if (t > peak_top)
            peak_top = t;
    }

    if (peak == 0)
        return;

    mean_top = sum_top / 12;

    for (pc = 0; pc < 12; pc++)
        out->pitch[pc] = (uint8_t)(c[pc] * 255 / peak);

    lean = chroma_lean(c, &out->key);
    out->minor = lean > 0;
    if (lean < 0)
        lean = -lean;
    out->margin = (uint8_t)(lean > 255 ? 255 : lean);

    {
        int32_t clarity = mean_top > 0 ? peak_top * 100 / mean_top : 0;

        out->clarity = (uint8_t)(clarity > 255 ? 255 : clarity);
    }

    if (frames > 1)
    {
        /* Per mille across twelve classes, so a frame that changed chord
         * entirely moves by up to 2000. The eighth puts the range real music
         * occupies -- measured at 350 to 680 -- across the middle of the byte
         * instead of pinning every track to the ceiling. */
        uint32_t ch = change_acc / (frames - 1) / 8;

        out->change = (uint8_t)(ch > 255 ? 255 : ch);
    }
}
