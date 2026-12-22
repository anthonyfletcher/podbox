/***************************************************************************
 * Original code from RockPod
 * was: apps/gui/skin_engine/skin_albumart_color.c (extraction)
 * Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * An album's palette from its picture: the art is sampled into coarse colour
 * buckets, the most populous are picked, then adjusted for contrast so text
 * drawn in them stays readable against the background. Reads no setting and
 * no theme, so a palette serves every theme; the art cache stores one beside
 * each coverflow thumbnail and dynamic colours apply it.
 *
 * Parts, in order:
 *   - luminance and contrast
 *   - the buckets: averaging one, its hue, its score
 *   - pick_accent() and pick_vivid()
 *   - compute_palette(): the dominant, and the dark-accent rescue
 ****************************************************************************/

#include <string.h>
#include <stdlib.h>                  /* abs */
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "draw/color.h"              /* HSV, chroma and the contrast fit */
#include "draw/palette_extract.h"

/* The header's two contrast targets: text in the accent on the dominant, and
 * a carried-over or rescued accent on its background */
#define MIN_RATIO        PALETTE_TEXT_RATIO
#define ACCENT_MIN_RATIO PALETTE_ACCENT_RATIO

#ifndef MIN
#define MIN(a,b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a,b) ((a) > (b) ? (a) : (b))
#endif

#define HISTOGRAM_BUCKETS 4096

/* How many pixels the histogram wants to see. The art cache's coverflow
 * thumbnail is exactly this many, so it is counted whole; a skin's slot
 * bitmap, which can be full-screen, is strided down to about this.
 *
 * Not fewer, because the bucket count is the floor: at one sample per bucket
 * the winning bucket is decided by counts in single figures, and the
 * saturation weight below multiplies that noise rather than damping it. Three
 * passes over 16384 pixels is a couple of milliseconds, once per track. */
#define SAMPLE_TARGET     16384      /* one whole 128px thumbnail */
#define SATURATION_BASE   8          /* base score for unsaturated colors */

/* Contrast the accent aims for against the artwork itself, in hundredths. The
 * same 3:1, and for the same reason: this is text laid over a picture rather
 * than body text on a flat fill. */
#define ART_MIN_RATIO     300

static uint16_t histogram[HISTOGRAM_BUCKETS];

static int compute_luminance(int r8, int g8, int b8)
{
    return (r8 * 77 + g8 * 150 + b8 * 29) >> 8;
}

/* WCAG relative luminance, 0..LUM_MAX.
 *
 * sRGB is linearised with a gamma of 2.0 rather than the exact piecewise 2.4
 * curve: a multiply instead of a lookup table, and well inside the tolerance of
 * a pass/fail threshold. Measured on the colour packed as the screen shows
 * it: one that clears a ratio at 8 bits a channel can fall short at 16. */
#define LUM_MAX  65025          /* 255 * 255 */
#define LUM_5PCT  3251          /* the 0.05 term in the WCAG ratio */

static int32_t rel_luminance(int r8, int g8, int b8)
{
    unsigned c = LCD_RGBPACK(r8, g8, b8);
    int32_t r = (int32_t)RGB_UNPACK_RED(c) * RGB_UNPACK_RED(c);
    int32_t g = (int32_t)RGB_UNPACK_GREEN(c) * RGB_UNPACK_GREEN(c);
    int32_t b = (int32_t)RGB_UNPACK_BLUE(c) * RGB_UNPACK_BLUE(c);

    return (r * 2126 + g * 7152 + b * 722) / 10000;
}

/* Contrast between two relative luminances, in hundredths -- 450 is WCAG's
 * 4.5:1 for body text. A ratio, not a difference: the same gap between two dark
 * colours reads far weaker than between two light ones, which is exactly where
 * album art tends to sit. */
static int contrast_ratio(int32_t lum_a, int32_t lum_b)
{
    int32_t hi = MAX(lum_a, lum_b) + LUM_5PCT;
    int32_t lo = MIN(lum_a, lum_b) + LUM_5PCT;

    return (int)((hi * 100) / lo);
}

/* Mean full-precision colour of the sampled pixels a quantised bucket caught.
 * The histogram is 4 bits a channel, so the bucket index alone is not a colour
 * worth putting on screen. */
static void average_bucket(const fb_data *pixels, int total_pixels, int stride,
                           int bucket, int *out_r, int *out_g, int *out_b)
{
    long sum_r = 0, sum_g = 0, sum_b = 0;
    int count = 0;
    int i;

    for (i = 0; i < total_pixels; i += stride)
    {
        unsigned short px = (unsigned short)pixels[i];
        int r4 = (px >> 12) & 0xF;
        int g4 = (px >> 7) & 0xF;
        int b4 = (px >> 1) & 0xF;

        if (((r4 << 8) | (g4 << 4) | b4) == bucket)
        {
            sum_r += RGB_UNPACK_RED(px);
            sum_g += RGB_UNPACK_GREEN(px);
            sum_b += RGB_UNPACK_BLUE(px);
            count++;
        }
    }

    *out_r = count ? (int)(sum_r / count) : 0;
    *out_g = count ? (int)(sum_g / count) : 0;
    *out_b = count ? (int)(sum_b / count) : 0;
}

/* Hues for the accent, pooled rather than taken a bucket at a time.
 *
 * A soft gradient -- an iridescent disc, a sky -- spreads one hue over dozens
 * of neighbouring buckets with a handful of pixels each, so no single bucket
 * outscores a flat patch a fraction of its size. Hues are pooled into 30-degree
 * sectors and each sector is judged with its two neighbours. */
#define HUE_SECTORS    12
#define HUE_MIN_SPREAD 2        /* 4-bit steps between channels to be a hue */
#define HUE_MIN_SHARE  32       /* a run needs 1/32 of the samples */
#ifndef HUE_ACCENT_SAT
#define HUE_ACCENT_SAT 160      /* 0..255: the least an accent taken this way has */
#endif

/* The bucket's hue sector, or -1 for a grey, dark or near-white one.
 *
 * Grey is judged by the channels' spread in 4-bit steps, not by saturation: a
 * single step is quantisation, and near black it reads as 20% saturation or
 * more, which would make the specks of print on a pale cover count as a
 * colour. Two steps keeps a pale pastel such as fdd. */
static int bucket_sector(int i)
{
    int r4 = (i >> 8) & 0xF;
    int g4 = (i >> 4) & 0xF;
    int b4 = i & 0xF;
    int h, s, v;

    if ((r4 < 4 && g4 < 4 && b4 < 4) || (r4 > 13 && g4 > 13 && b4 > 13))
        return -1;
    if (MAX(MAX(r4, g4), b4) - MIN(MIN(r4, g4), b4) < HUE_MIN_SPREAD)
        return -1;

    color_get_hsv(LCD_RGBPACK(r4 * 17, g4 * 17, b4 * 17), &h, &s, &v);
    return h * HUE_SECTORS / 360;
}

/* The bucket's sample count, weighted toward saturated colours. */
static unsigned int bucket_score(int i)
{
    int r4 = (i >> 8) & 0xF;
    int g4 = (i >> 4) & 0xF;
    int b4 = i & 0xF;
    int max_c = MAX(MAX(r4, g4), b4);
    int min_c = MIN(MIN(r4, g4), b4);
    int sat = max_c > 0 ? ((max_c - min_c) * 15) / max_c : 0;

    return (unsigned int)histogram[i]
           * (sat + SATURATION_BASE) / SATURATION_BASE;
}

/* The picture's strongest run of one hue other than the dominant's, as its
 * best-scored bucket, or -1 when no run covers HUE_MIN_SHARE of the picture.
 * A run centred within a sector of a coloured dominant does not count.
 * *run_count is the winning run's sample count. */
static int strongest_hue_bucket(int dom_bucket, unsigned int *run_count)
{
    static int8_t sector_of[HISTOGRAM_BUCKETS];   /* 4 KB; off the stack */
    unsigned int sector_count[HUE_SECTORS] = { 0 };
    unsigned int samples = 0;
    int dom_sector = -1;
    int best_run = -1;
    unsigned int best_run_count = 0;
    int i;

    for (i = 0; i < HISTOGRAM_BUCKETS; i++)
    {
        samples += histogram[i];
        sector_of[i] = histogram[i] ? bucket_sector(i) : -1;
        if (sector_of[i] >= 0)
            sector_count[sector_of[i]] += histogram[i];
    }

    if (dom_bucket >= 0)
        dom_sector = sector_of[dom_bucket];

    for (i = 0; i < HUE_SECTORS; i++)
    {
        unsigned int run = sector_count[(i + HUE_SECTORS - 1) % HUE_SECTORS]
                         + sector_count[i]
                         + sector_count[(i + 1) % HUE_SECTORS];
        int apart = abs(i - dom_sector);

        if (dom_sector >= 0 && MIN(apart, HUE_SECTORS - apart) <= 1)
            continue;
        if (run > best_run_count)
        {
            best_run_count = run;
            best_run = i;
        }
    }

    *run_count = best_run_count;
    if (best_run < 0 || best_run_count * HUE_MIN_SHARE < samples)
        return -1;

    int bucket = -1;
    unsigned int best_score = 0;

    for (i = 0; i < HISTOGRAM_BUCKETS; i++)
    {
        int d = abs(sector_of[i] - best_run);

        if (sector_of[i] < 0 || i == dom_bucket || MIN(d, HUE_SECTORS - d) > 1)
            continue;

        unsigned int score = bucket_score(i);

        if (score > best_score)
        {
            best_score = score;
            bucket = i;
        }
    }

    return bucket;
}

/* The accent against a given dominant: the best-scored bucket clearing
 * MIN_RATIO against it, brought up to that ratio if nothing clears it.
 *
 * Unless that bucket is a grey, or there is none, and one hue covers more of
 * the picture than it does. On a light or pastel cover every colour is too
 * close to the dominant to be text on it, so the only buckets clearing the bar
 * are a few specks of black print; the hue the cover is actually made of is
 * then darkened or lightened until it reads instead. A white title on a dark
 * cover keeps its white unless one hue covers more of the cover than it does.
 *
 * A dark hue must also read against the picture as a whole ('art_rl'), which
 * black print does and a mid-dark hue may not; failing that sends
 * compute_palette() into its dark-accent rescue, which turns the palette
 * over. */
static void pick_accent(const fb_data *pixels, int total_pixels, int stride,
                        int dom_bucket, int32_t dom_rl, int dom_lum,
                        int32_t art_rl, int *out_r, int *out_g, int *out_b)
{
    int i;

    int accent_bucket = -1;
    int hue_bucket = -1;
    unsigned int accent_score = 0;

    for (i = 0; i < HISTOGRAM_BUCKETS; i++)
    {
        if (histogram[i] == 0 || i == dom_bucket)
            continue;

        int r4 = (i >> 8) & 0xF;
        int g4 = (i >> 4) & 0xF;
        int b4 = i & 0xF;

        /* Approximate 8-bit values from 4-bit */
        int r8 = (r4 << 4) | r4;
        int g8 = (g4 << 4) | g4;
        int b8 = (b4 << 4) | b4;
        if (contrast_ratio(dom_rl, rel_luminance(r8, g8, b8)) >= MIN_RATIO)
        {
            unsigned int score = bucket_score(i);

            if (score > accent_score)
            {
                accent_score = score;
                accent_bucket = i;
            }
        }
    }

    unsigned int run_count = 0;

    if (accent_bucket < 0 || bucket_sector(accent_bucket) < 0)
    {
        hue_bucket = strongest_hue_bucket(dom_bucket, &run_count);
        if (accent_bucket >= 0 && run_count <= histogram[accent_bucket])
            hue_bucket = -1;
    }

    int acc_r, acc_g, acc_b;
    if (hue_bucket >= 0)
    {
        int dom_r, dom_g, dom_b;
        unsigned int fitted;

        average_bucket(pixels, total_pixels, stride, dom_bucket,
                       &dom_r, &dom_g, &dom_b);
        average_bucket(pixels, total_pixels, stride, hue_bucket,
                       &acc_r, &acc_g, &acc_b);

        /* A pastel darkened to read comes out a dull brown-grey, where the
         * eye expects the colour the pastel is a pale version of. Only where
         * that still reads, though: a saturated colour cannot get as light
         * or as dark, and one the fit gives up on for black or white is
         * worse than the paler hue it replaced. */
        unsigned int dominant = LCD_RGBPACK(dom_r, dom_g, dom_b);
        unsigned int hued = LCD_RGBPACK(acc_r, acc_g, acc_b);
        unsigned int white = LCD_RGBPACK(255, 255, 255);
        unsigned int black = LCD_RGBPACK(0, 0, 0);
        int h, s, v;

        color_get_hsv(hued, &h, &s, &v);
        fitted = white;
        if (s < HUE_ACCENT_SAT)
            fitted = color_fit_contrast(color_from_hsv(h, HUE_ACCENT_SAT, v),
                                        dominant, MIN_RATIO);
        if (fitted == white || fitted == black)
            fitted = color_fit_contrast(hued, dominant, MIN_RATIO);

        /* A hue that cannot read at any brightness has lost to the accent
         * it was replacing, which is often an off-white or a near-black with
         * some warmth in it rather than the plain one the fit falls back to. */
        if ((fitted == white || fitted == black) && accent_bucket >= 0)
            hue_bucket = -1;
        acc_r = RGB_UNPACK_RED(fitted);
        acc_g = RGB_UNPACK_GREEN(fitted);
        acc_b = RGB_UNPACK_BLUE(fitted);

        if (compute_luminance(acc_r, acc_g, acc_b) < 128 &&
            contrast_ratio(art_rl, rel_luminance(acc_r, acc_g, acc_b))
                < ART_MIN_RATIO)
            hue_bucket = -1;
    }

    if (hue_bucket < 0 && accent_bucket >= 0)
    {
        average_bucket(pixels, total_pixels, stride, accent_bucket,
                       &acc_r, &acc_g, &acc_b);
    }
    else if (hue_bucket < 0)
    {
        /* Hard fallback: dark dominant -> white text, light -> black */
        acc_r = acc_g = acc_b = (dom_lum < 128) ? 255 : 0;
    }

    /* Readability enforcement. First try to keep the accent's hue by scaling
     * its channels toward a target luminance; then check the result, because
     * that scaling can fail silently -- each channel clamps at 255
     * independently, so a saturated one leaves the colour short of the target
     * and shifts its hue. If it is still short, legibility wins over hue. */
    if (contrast_ratio(dom_rl, rel_luminance(acc_r, acc_g, acc_b)) < MIN_RATIO)
    {
        int acc_lum = compute_luminance(acc_r, acc_g, acc_b);
        int target_lum = (dom_lum < 128) ? MIN(dom_lum + 128, 255)
                                         : MAX(dom_lum - 128, 0);

        if (acc_lum > 0)
        {
            int scale = (target_lum * 256) / acc_lum;
            acc_r = MIN((acc_r * scale) >> 8, 255);
            acc_g = MIN((acc_g * scale) >> 8, 255);
            acc_b = MIN((acc_b * scale) >> 8, 255);
        }
        else
        {
            acc_r = acc_g = acc_b = target_lum;
        }

        if (contrast_ratio(dom_rl, rel_luminance(acc_r, acc_g, acc_b)) < MIN_RATIO)
            acc_r = acc_g = acc_b = (dom_lum < 128) ? 255 : 0;
    }

    *out_r = acc_r;
    *out_g = acc_g;
    *out_b = acc_b;
}

/* The album's most colourful colour, for the `vivid` palette word: the bucket
 * scoring highest on count times OKLab chroma squared, among those at least
 * VIVID_CHROMA_MIN colourful whose hue -- the bucket's sector and both
 * neighbours, pooled as strongest_hue_bucket() pools them -- covers
 * 1/VIVID_SHARE of the picture. False when no bucket qualifies, as on a
 * black-and-white or sepia sleeve.
 *
 * Chroma, not HSV saturation: a dark brown is highly saturated in HSV, and
 * scored that way the wood and skin in a photograph win over the one red
 * jacket the eye goes to. */
#define VIVID_CHROMA_MIN 4588           /* 0.07 in color_chroma()'s units */
#define VIVID_SHARE      64

static bool pick_vivid(const fb_data *pixels, int total_pixels, int stride,
                       unsigned int *out)
{
    unsigned int sector_count[HUE_SECTORS] = { 0 };
    unsigned int samples = 0, best_score = 0;
    int best = -1, i, r, g, b;

    for (i = 0; i < HISTOGRAM_BUCKETS; i++)
    {
        int sector = histogram[i] ? bucket_sector(i) : -1;

        samples += histogram[i];
        if (sector >= 0)
            sector_count[sector] += histogram[i];
    }

    for (i = 0; i < HISTOGRAM_BUCKETS; i++)
    {
        int sector = histogram[i] ? bucket_sector(i) : -1;
        unsigned int run, score;
        int chroma;

        if (sector < 0)
            continue;
        run = sector_count[(sector + HUE_SECTORS - 1) % HUE_SECTORS]
            + sector_count[sector]
            + sector_count[(sector + 1) % HUE_SECTORS];
        if (run * VIVID_SHARE < samples)
            continue;
        chroma = color_chroma(LCD_RGBPACK(((i >> 8) & 0xF) * 17,
                                          ((i >> 4) & 0xF) * 17,
                                          (i & 0xF) * 17));
        if (chroma < VIVID_CHROMA_MIN)
            continue;
        chroma >>= 6;     /* the square times a count of 16384 fits 32 bits */
        score = histogram[i] * (unsigned int)(chroma * chroma);
        if (score > best_score)
        {
            best_score = score;
            best = i;
        }
    }

    if (best < 0)
        return false;
    average_bucket(pixels, total_pixels, stride, best, &r, &g, &b);
    *out = LCD_RGBPACK(r, g, b);
    return true;
}

static bool compute_palette(const struct bitmap *bmp,
                            struct found_palette *out)
{
    if (!bmp->data || bmp->width <= 0 || bmp->height <= 0)
        return false;

    fb_data *pixels = (fb_data *)bmp->data;
    int width = bmp->width;
    int height = bmp->height;
    int total_pixels = width * height;
    int stride = MAX(total_pixels / SAMPLE_TARGET, 1);
    long sum_lum = 0;
    int nsamples = 0;
    int i;

    memset(histogram, 0, sizeof(histogram));

    /* Pass 1: build quantized histogram */
    for (i = 0; i < total_pixels; i += stride)
    {
        unsigned short px = (unsigned short)pixels[i];
        int r4 = (px >> 12) & 0xF;
        int g4 = (px >> 7) & 0xF;
        int b4 = (px >> 1) & 0xF;
        int bucket = (r4 << 8) | (g4 << 4) | b4;
        if (histogram[bucket] < UINT16_MAX)
            histogram[bucket]++;
        sum_lum += r4 * 77 + g4 * 150 + b4 * 29;
        nsamples++;
    }

    /* The picture's own mean luminance, on the 0..255 scale that
     * compute_luminance() uses. The running total weights 4-bit channels, and
     * 17 is what widens a 4-bit channel to 8. */
    int art_lum = nsamples ? (int)(((sum_lum / nsamples) * 17) >> 8) : 0;
    int32_t art_rl = rel_luminance(art_lum, art_lum, art_lum);

    /* Find dominant bucket (skip near-black/near-white, prefer saturated) */
    int best_bucket = -1;
    unsigned int best_score = 0;
    int fallback_bucket = -1;
    uint16_t fallback_count = 0;

    for (i = 0; i < HISTOGRAM_BUCKETS; i++)
    {
        if (histogram[i] == 0)
            continue;

        int r4 = (i >> 8) & 0xF;
        int g4 = (i >> 4) & 0xF;
        int b4 = i & 0xF;

        /* Track unfiltered best as fallback */
        if (histogram[i] > fallback_count)
        {
            fallback_count = histogram[i];
            fallback_bucket = i;
        }

        /* Skip near-black and near-white */
        if (r4 < 2 && g4 < 2 && b4 < 2)
            continue;
        if (r4 > 13 && g4 > 13 && b4 > 13)
            continue;
        /* Skip very dark colors regardless of hue */
        int lum4 = (r4 * 5 + g4 * 9 + b4 * 2) >> 4;
        if (lum4 < 2)
            continue;

        unsigned int score = bucket_score(i);

        if (score > best_score)
        {
            best_score = score;
            best_bucket = i;
        }
    }

    if (best_bucket < 0)
        best_bucket = fallback_bucket;
    if (best_bucket < 0)
        return false; /* empty image? */

    /* Pass 2: average full-precision RGB for dominant bucket */
    int dom_r, dom_g, dom_b;

    average_bucket(pixels, total_pixels, stride, best_bucket,
                   &dom_r, &dom_g, &dom_b);
    unsigned int dominant = LCD_RGBPACK(dom_r, dom_g, dom_b);
    int dom_lum = compute_luminance(dom_r, dom_g, dom_b);
    int32_t dom_rl = rel_luminance(dom_r, dom_g, dom_b);

    int acc_r, acc_g, acc_b;

    pick_accent(pixels, total_pixels, stride, best_bucket, dom_rl, dom_lum,
                art_rl, &acc_r, &acc_g, &acc_b);
    unsigned int accent = LCD_RGBPACK(acc_r, acc_g, acc_b);

    /* The dominant is not the only thing the accent is read against: a theme
     * that paints over the artwork puts the accent straight on the picture,
     * and the pair chosen above says nothing about that. The accent is picked
     * by count, so a cover that is mostly one flat expanse hands its own
     * background back as the text colour.
     *
     * Only a dark accent needs catching. A light one over light art is the
     * `scrim` filter's job -- it darkens the picture to make room -- but it
     * stands down below half scale, reading a dark accent as evidence that
     * the artwork is already light, which is what a dark expanse disproves.
     * The replacement settles for ACCENT_MIN_RATIO against the dominant
     * rather than MIN_RATIO, because nothing clears 6:1 above a mid-luminance
     * dominant: the pair that produced a dark accent is the pair with no
     * light answer.
     *
     * A dominant too bright for even white to clear that bar -- a light logo
     * on a black sleeve, since the dominant search skips near-black -- is
     * replaced instead, by the picture's most populous bucket no brighter than
     * its mean. Trap: searching the old dominant for a rescue there finds only
     * a mid-grey between it and the art, and a panel blended from the two
     * lands on that grey. */
    bool dark_unread = compute_luminance(acc_r, acc_g, acc_b) < 128 &&
        contrast_ratio(art_rl, rel_luminance(acc_r, acc_g, acc_b))
            < ART_MIN_RATIO;

    if (dark_unread && contrast_ratio(dom_rl, rel_luminance(255, 255, 255))
                           < ACCENT_MIN_RATIO)
    {
        int dark_bucket = -1;
        uint16_t dark_count = 0;

        for (i = 0; i < HISTOGRAM_BUCKETS; i++)
        {
            int r4 = (i >> 8) & 0xF;
            int g4 = (i >> 4) & 0xF;
            int b4 = i & 0xF;

            if (histogram[i] > dark_count &&
                compute_luminance(r4 * 17, g4 * 17, b4 * 17) <= art_lum)
            {
                dark_count = histogram[i];
                dark_bucket = i;
            }
        }

        if (dark_bucket >= 0)
        {
            average_bucket(pixels, total_pixels, stride, dark_bucket,
                           &dom_r, &dom_g, &dom_b);
            dominant = LCD_RGBPACK(dom_r, dom_g, dom_b);
            dom_lum = compute_luminance(dom_r, dom_g, dom_b);
            dom_rl = rel_luminance(dom_r, dom_g, dom_b);
            pick_accent(pixels, total_pixels, stride, dark_bucket, dom_rl,
                        dom_lum, art_rl, &acc_r, &acc_g, &acc_b);
            accent = LCD_RGBPACK(acc_r, acc_g, acc_b);
        }
    }
    else if (dark_unread)
    {
        int rescue_bucket = -1;
        unsigned int rescue_score = 0;

        for (i = 0; i < HISTOGRAM_BUCKETS; i++)
        {
            if (histogram[i] == 0 || i == best_bucket)
                continue;

            int r4 = (i >> 8) & 0xF;
            int g4 = (i >> 4) & 0xF;
            int b4 = i & 0xF;
            int r8 = (r4 << 4) | r4;
            int g8 = (g4 << 4) | g4;
            int b8 = (b4 << 4) | b4;
            int32_t cand_rl = rel_luminance(r8, g8, b8);

            if (contrast_ratio(dom_rl, cand_rl) < ACCENT_MIN_RATIO)
                continue;
            if (contrast_ratio(art_rl, cand_rl) < ART_MIN_RATIO)
                continue;

            unsigned int score = bucket_score(i);

            if (score > rescue_score)
            {
                rescue_score = score;
                rescue_bucket = i;
            }
        }

        if (rescue_bucket >= 0)
        {
            average_bucket(pixels, total_pixels, stride, rescue_bucket,
                           &acc_r, &acc_g, &acc_b);
            accent = LCD_RGBPACK(acc_r, acc_g, acc_b);
        }
        else if (contrast_ratio(art_rl, rel_luminance(255, 255, 255))
                     >= ART_MIN_RATIO)
        {
            accent = LCD_RGBPACK(255, 255, 255);
        }
    }

    out->accent = accent;
    out->dominant = dominant;
    out->has_vivid = pick_vivid(pixels, total_pixels, stride, &out->vivid);
    return true;
}

/* The histogram and its sector table are shared: the art cache's task and
 * the screen both extract. Set up at the first, which nothing can interrupt
 * before the lock is taken. */
static struct mutex extract_lock;
static bool extract_lock_ready;

bool palette_extract(const struct bitmap *bmp, struct found_palette *out)
{
    bool got;

    if (!extract_lock_ready)
    {
        mutex_init(&extract_lock);
        extract_lock_ready = true;
    }
    mutex_lock(&extract_lock);
    got = compute_palette(bmp, out);
    mutex_unlock(&extract_lock);
    return got;
}
