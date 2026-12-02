/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Pictures on the iPod 4G greyscale. The screen's own conversion thresholds
 * every pixel against a Bayer matrix, which suits flat fills and anything
 * that moves; a still photograph keeps far more of itself diffused. So a
 * cover is turned into the panel's four exact greys here, as it is drawn,
 * and the conversion then passes those through untouched.
 *
 * Parts, in file order:
 * - auto contrast: a picture whose tones span less than the range, its
 *   darkest and lightest 2% aside, is stretched toward filling it, at most
 *   twice over;
 * - luma rows: three at a time, each edge pixel repeated, on the screen's
 *   0..765 scale from the same tables the conversion uses, stretched as
 *   measured;
 * - sharpening: an unsharp mask against the 3x3 box, which puts back the
 *   edges that the downscale and the diffusion both soften, then linear
 *   light;
 * - diffusion: against the four levels as the panel shows them, the scan
 *   turning at each row. Smooth spreads all of each pixel's error the
 *   Sierra Lite way, or for a thumbnail the Floyd-Steinberg way with its
 *   thresholds nudged by blue noise; Classic spreads three quarters of it
 *   the Atkinson way, for more contrast and less shadow detail. The error
 *   passed along the row rides in a register; what goes to the rows below
 *   is kept in arrays, one per row it reaches;
 * - exact greys: a colour snapped to one of the four, for screens that draw
 *   flat colour and should not be dithered at all.
 *
 * One static buffer the size of the screen holds the result: art is drawn
 * from the UI thread only, and each caller draws before the next call. */

#include <string.h>
#include "config.h"
#include "system.h"
#include "lcd.h"
#include "lcd-shadow-grey.h"
#include "settings.h"
#include "grey_art.h"

/* 0.6 of the detail a 3x3 box takes away, divided by the 9 it sums, Q8 */
#define SHARPEN     17

/* The largest picture Smooth treats as a thumbnail: the 36px cover in an
 * album's header, and the 24px ones in rows */
#define SMALL_ART   36

/* Auto contrast: the percent of pixels at either end not counted in a
 * picture's spread, the most it is stretched (Q8), and the least stretch
 * worth making */
#define CONTRAST_TAIL   2
#define CONTRAST_MAX    512
#define CONTRAST_MIN    269

/* Errors are kept within half a range of either end, so a long run at one
 * extreme cannot wind them up. */
#define ERR_FLOOR   (-4095 / 2)
#define ERR_CEIL    (4095 * 3 / 2)

#define LUMA(px)    ((lcd_shadow_luma_hi[(px) >> 8] + \
                      lcd_shadow_luma_lo[(px) & 0xff]) >> 8)

static fb_data out[LCD_WIDTH * LCD_HEIGHT];
static short luma[3][LCD_WIDTH + 2];
static int lin[LCD_WIDTH];
/* Index x + 2: the scan reaches two either side of the row */
static int below[3][LCD_WIDTH + 4];

/* The four levels in linear light and the points halfway between them */
struct levels
{
    int lv[4];
    int mid1, mid2, mid3;
};

/* The row loops are the whole cost, and at -Os their state spills to the
 * stack: about half the speed. */
#define HOT __attribute__((noinline, optimize("O2")))

/* Auto contrast: luma v becomes ((v - c_lo) * c_gain >> 8) + c_to; a gain
 * of 256 leaves it alone */
static int c_lo, c_gain = 256, c_to;

static void contrast_measure(const fb_data *src, int s, int w, int h)
{
    static unsigned short hist[256];
    int n = w * h, lo = 0, hi = 255, cum = 0;

    memset(hist, 0, sizeof(hist));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            hist[LUMA(src[y * s + x]) / 3]++;
    while (lo < 255 && (cum += hist[lo]) <= n * CONTRAST_TAIL / 100)
        lo++;
    for (cum = 0; hi > 0 && (cum += hist[hi]) <= n * CONTRAST_TAIL / 100; )
        hi--;
    lo *= 3;
    hi *= 3;

    int spread = MAX(hi - lo, 1);
    c_gain = MIN(CONTRAST_MAX, 765 * 256 / spread);
    if (c_gain < CONTRAST_MIN)
    {
        c_gain = 256;
        return;
    }
    /* What the stretch leaves of the range is split above and below it in
     * the proportion the picture's own margins were, so a dark picture stays
     * dark */
    int left = 765 - (spread * c_gain >> 8), margins = lo + (765 - hi);
    c_lo = lo;
    c_to = margins > 0 ? left * lo / margins : left / 2;
}

static void HOT luma_row(short *dst, const fb_data *src, int w)
{
    if (c_gain == 256)
        for (int x = 0; x < w; x++)
            dst[x + 1] = LUMA(src[x]);
    else
        for (int x = 0; x < w; x++)
        {
            int v = ((LUMA(src[x]) - c_lo) * c_gain >> 8) + c_to;
            dst[x + 1] = v < 0 ? 0 : v > 765 ? 765 : v;
        }
    dst[0] = dst[1];
    dst[w + 1] = dst[w];
}

static void HOT sharpen_row(const short *up, const short *mid,
                            const short *down, int w)
{
    int left = up[0] + mid[0] + down[0];
    int here = up[1] + mid[1] + down[1];

    for (int x = 0; x < w; x++)
    {
        int right = up[x + 2] + mid[x + 2] + down[x + 2];
        int c = mid[x + 1];
        int v = c + (((9 * c - left - here - right) * SHARPEN) >> 8);

        lin[x] = lcd_shadow_linear[v < 0 ? 0 : v > 765 ? 765 : v];
        left = here;
        here = right;
    }
}

/* The grey nearest v, and v's error from it. Branches rather than an index:
 * indexing the levels puts them in memory, and the loop then copies them on
 * every pixel. */
#define QUANTISE(v, e, grey)                                            \
    do {                                                                \
        if (v < ERR_FLOOR)                                              \
            v = ERR_FLOOR;                                              \
        else if (v > ERR_CEIL)                                          \
            v = ERR_CEIL;                                               \
        if (v < mid2) {                                                 \
            if (v < mid1) { e = v - lv0; grey = 0x0000; }               \
            else          { e = v - lv1; grey = 0x52aa; }               \
        } else {                                                        \
            if (v < mid3) { e = v - lv2; grey = 0xad55; }               \
            else          { e = v - lv3; grey = 0xffff; }               \
        }                                                               \
    } while (0)

#define LEVELS(lp)                                                      \
    const int lv0 = (lp)->lv[0], lv1 = (lp)->lv[1],                    \
              lv2 = (lp)->lv[2], lv3 = (lp)->lv[3],                    \
              mid1 = (lp)->mid1, mid2 = (lp)->mid2, mid3 = (lp)->mid3

/* Sierra Lite: half on along the row, a quarter each to the pixels below
 * and behind and below. Nothing else writes the row below, so each of its
 * entries is summed in a register and stored once: `under` holds what the
 * pixel below has so far. */
static void HOT smooth_row(fb_data *o, const int *cur, int *nxt, int w,
                           int d, const struct levels *lp)
{
    LEVELS(lp);
    int carry = 0, under = 0;
    int x = d > 0 ? 0 : w - 1;

    for (int n = w; n > 0; n--, x += d)
    {
        int v = lin[x] + cur[x] + carry, e;
        fb_data grey;

        QUANTISE(v, e, grey);
        int a = e >> 1, b = e >> 2;

        o[x] = grey;
        carry = a;
        nxt[x - d] = under + b;
        under = e - a - b;
    }
    nxt[x - d] = under;
}

/* Floyd-Steinberg with each threshold nudged up to a quarter of the way
 * toward either level by blue noise, for Smooth at thumbnail sizes: there
 * Sierra Lite's trails are as big as the picture's own detail, and the noise
 * breaks them into grain. Seven sixteenths along the row, then three, five
 * and one under the pixels behind, beneath and ahead. */
static void HOT noise_row(fb_data *o, const int *cur, int *nxt, int w,
                          int d, int y, const struct levels *lp)
{
    LEVELS(lp);
    const uint8_t *bn = lcd_shadow_noise + (y & 31) * 32;
    int carry = 0;
    int x = d > 0 ? 0 : w - 1;

    for (int n = w; n > 0; n--, x += d)
    {
        int v = lin[x] + cur[x] + carry, lo, hi, e;
        fb_data glo, ghi;

        if (v < ERR_FLOOR)
            v = ERR_FLOOR;
        else if (v > ERR_CEIL)
            v = ERR_CEIL;
        if (v < lv1)      { lo = lv0; hi = lv1; glo = 0x0000; ghi = 0x52aa; }
        else if (v < lv2) { lo = lv1; hi = lv2; glo = 0x52aa; ghi = 0xad55; }
        else              { lo = lv2; hi = lv3; glo = 0xad55; ghi = 0xffff; }

        if (2 * v >= lo + hi + (((bn[x & 31] - 128) * (hi - lo)) >> 8))
        {
            o[x] = ghi;
            e = v - hi;
        }
        else
        {
            o[x] = glo;
            e = v - lo;
        }
        carry = e * 7 >> 4;
        nxt[x - d] += e * 3 >> 4;
        nxt[x] += e * 5 >> 4;
        nxt[x + d] += e >> 4;
    }
    (void)mid1;
    (void)mid2;
    (void)mid3;
}

/* Atkinson: an eighth each to the next two along the row, the three
 * below, and the one two rows down; the last quarter is dropped. */
static void HOT classic_row(fb_data *o, const int *cur, int *nxt, int *nxt2,
                            int w, int d, const struct levels *lp)
{
    LEVELS(lp);
    int carry1 = 0, carry2 = 0;
    int x = d > 0 ? 0 : w - 1;

    for (int n = w; n > 0; n--, x += d)
    {
        int v = lin[x] + cur[x] + carry1, e;
        fb_data grey;

        QUANTISE(v, e, grey);
        e >>= 3;
        o[x] = grey;
        carry1 = carry2 + e;
        carry2 = e;
        nxt[x - d] += e;
        nxt[x] += e;
        nxt[x + d] += e;
        nxt2[x] += e;
    }
}

const fb_data *grey_art(const fb_data *src, int *stride, int w, int h)
{
    const int style = global_settings.art_dithering;
    const int s = *stride;
    short *up = luma[0], *mid = luma[1], *down = luma[2];
    int *cur = below[0] + 2, *nxt = below[1] + 2, *nxt2 = below[2] + 2;

    if (style == ART_DITHER_PATTERN || w <= 0 || h <= 0
        || w > LCD_WIDTH || h > LCD_HEIGHT)
        return src;

    struct levels l;

    for (int k = 0; k < 4; k++)
        l.lv[k] = lcd_shadow_linear[255 * k];
    l.mid1 = (l.lv[0] + l.lv[1]) / 2;
    l.mid2 = (l.lv[1] + l.lv[2]) / 2;
    l.mid3 = (l.lv[2] + l.lv[3]) / 2;

    contrast_measure(src, s, w, h);
    memset(below, 0, sizeof(below));
    luma_row(mid, src, w);
    memcpy(up, mid, sizeof(luma[0]));

    for (int y = 0; y < h; y++)
    {
        const int d = (y & 1) ? -1 : 1;

        if (y + 1 < h)
            luma_row(down, src + (y + 1) * s, w);
        else
            memcpy(down, mid, sizeof(luma[0]));
        sharpen_row(up, mid, down, w);

        if (style == ART_DITHER_CLASSIC)
            classic_row(out + y * w, cur, nxt, nxt2, w, d, &l);
        else if (w <= SMALL_ART && h <= SMALL_ART)
            noise_row(out + y * w, cur, nxt, w, d, y, &l);
        else
            smooth_row(out + y * w, cur, nxt, w, d, &l);

        /* Next row: the luma rows move up, and so do the error rows, the
         * one leaving at the top coming back cleared at the bottom. */
        short *t = up;
        up = mid;
        mid = down;
        down = t;
        int *u = cur - 2;
        cur = nxt;
        nxt = nxt2;
        memset(u, 0, sizeof(below[0]));
        nxt2 = u + 2;
    }

    *stride = w;
    return out;
}

/* The four greys the panel shows exactly, black to white */
static const unsigned grey4[4] =
{
    LCD_RGBPACK(0x00, 0x00, 0x00), LCD_RGBPACK(0x55, 0x55, 0x55),
    LCD_RGBPACK(0xaa, 0xaa, 0xaa), LCD_RGBPACK(0xff, 0xff, 0xff),
};

static int grey_luma(unsigned c)
{
    return (RGB_UNPACK_RED(c) * 77 + RGB_UNPACK_GREEN(c) * 150
            + RGB_UNPACK_BLUE(c) * 29) >> 8;
}

static int grey_level(unsigned c)
{
    return (grey_luma(c) * 3 + 127) / 255;
}

unsigned grey_exact(unsigned c)
{
    return grey4[grey_level(c)];
}

unsigned grey_exact_apart(unsigned c, unsigned ground)
{
    int g = grey_level(c), gg = grey_level(ground);

    if (g == gg)
    {
        g = grey_luma(c) >= grey_luma(grey4[gg]) ? gg + 1 : gg - 1;
        if (g < 0 || g > 3)
            g = 2 * gg - g;
    }
    return grey4[g];
}