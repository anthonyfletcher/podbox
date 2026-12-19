/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A cover turned about its upright axis, as Cover Flow turns the covers
 * either side of the middle, drawn with its reflection into a box.
 ****************************************************************************/

/* The cover stands at a distance of TILT_DIST of its own widths from the eye,
 * turned about the upright line through its middle, and is seen in
 * perspective: the near edge taller than the cover, the far edge shorter,
 * both edges sloping about the middle row. The picture is worked out once
 * per cover into a buffer of its own, pixels and opacity together, and the
 * skin blends that over the screen on every draw -- so the slanted edges and
 * the reflection's fade land on whatever is beneath, as a flat cover's
 * reflection does.
 *
 * Each column of the box is walked back through the projection to the
 * source column it shows and the height it is drawn at, then filled
 * bilinearly, top to bottom, cover then reflection. The opacity is the
 * pixel's coverage of the cover's outline, so the sloping edges are smooth,
 * ordered-dithered down to the mask's 16 levels, or to two on the 4G.
 *
 * Everything is Q16 fixed point: pixel positions, the projection and the
 * source coordinates. */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "fixedpoint.h"
#include "draw/tilt.h"

#define ONE         (1 << 16)
#define HALF        (1 << 15)
#define TILT_DIST   (5 * HALF)          /* 2.5 cover widths */

#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

/* The turned picture's proportions to the cover's: its near edge's height,
 * and how far its edges reach left and right of the middle, all as fractions
 * of the cover's own height or width. */
struct shape
{
    int32_t c, s;               /* cos and sin of the angle */
    int32_t hfac;               /* near edge height / cover height */
    int32_t xl, xr;             /* reach / cover width */
};

static void shape_of(int angle, struct shape *t)
{
    t->c = fp14_cos(angle) << 2;
    t->s = fp14_sin(angle) << 2;

    const int32_t zn = TILT_DIST - t->s / 2;    /* near and far edges' */
    const int32_t zf = TILT_DIST + t->s / 2;    /* distance */

    t->hfac = ((int64_t)TILT_DIST << 16) / zn;
    t->xl = (int64_t)TILT_DIST * (t->c / 2) / zn;
    t->xr = (int64_t)TILT_DIST * (t->c / 2) / zf;
}

int tilt_fit(int angle, int w, int h)
{
    struct shape t;

    shape_of(abs(angle), &t);
    return MIN(((int64_t)w << 16) / (t.xl + t.xr),
               ((int64_t)h << 16) / t.hfac);
}

/* The source at (u, v), Q16 source pixels, between its four nearest. */
static fb_data sample(const fb_data *src, int stride, int sw, int sh,
                      int32_t u, int32_t v)
{
    int x0, y0, x1, y1, fx, fy;

    u = MAX(u - HALF, 0);
    v = MAX(v - HALF, 0);
    x0 = MIN(u >> 16, sw - 1);
    y0 = MIN(v >> 16, sh - 1);
    x1 = MIN(x0 + 1, sw - 1);
    y1 = MIN(y0 + 1, sh - 1);
    fx = (u >> 8) & 255;
    fy = (v >> 8) & 255;

    const fb_data p00 = src[y0 * stride + x0], p01 = src[y0 * stride + x1];
    const fb_data p10 = src[y1 * stride + x0], p11 = src[y1 * stride + x1];
    const int w00 = (256 - fx) * (256 - fy), w01 = fx * (256 - fy);
    const int w10 = (256 - fx) * fy, w11 = fx * fy;

#define MIX(f) ((f(p00) * w00 + f(p01) * w01 + f(p10) * w10 + f(p11) * w11 \
                 + (1 << 15)) >> 16)
    return LCD_RGBPACK_LCD(MIX(RGB_UNPACK_RED_LCD), MIX(RGB_UNPACK_GREEN_LCD),
                           MIX(RGB_UNPACK_BLUE_LCD));
#undef MIX
}

/* How much of [lo, hi) lies in [a, b), Q16. */
static int32_t overlap(int32_t lo, int32_t hi, int32_t a, int32_t b)
{
    return MAX(0, MIN(hi, b) - MAX(lo, a));
}

static int32_t place(int32_t room, int align)
{
    if (room <= 0 || align < 0)
        return 0;
    return align > 0 ? room : room / 2;
}

void tilt_render(const fb_data *src, int stride, int sw, int sh, int size,
                 int angle, int refl, int strength, int xalign, int yalign,
                 fb_data *buf, int w, int h)
{
    static const unsigned char bayer[4][4] = {
        {  0,  8,  2, 10 }, { 12,  4, 14,  6 },
        {  3, 11,  1,  9 }, { 15,  7, 13,  5 },
    };
    const bool flip = angle < 0;
    const int mstride = (w + 1) / 2;
    unsigned char *mask = (unsigned char *)(buf + w * h);
    struct shape t;

    /* The pixels the mask leaves clear are black, not stale: the 4G's
     * grey_art() diffuses across the whole box */
    memset(buf, 0, (size_t)w * h * sizeof(fb_data));
    memset(mask, 0xff, (size_t)mstride * h);
    if (sw <= 0 || sh <= 0)
        return;
    shape_of(abs(angle), &t);
    if (flip)
        xalign = -xalign;

    /* The picture's size, its extent in the box, and where its middle
     * falls. The source may be larger or smaller than the picture: a column
     * maps to the source by sw / pw, a row by the column's height. */
    const int pw = MAX(1, sw * size / MAX(sw, sh));
    const int ph = MAX(1, sh * size / MAX(sw, sh));
    const int32_t dist = TILT_DIST * pw;
    const int32_t reach_l = t.xl * pw, reach_r = t.xr * pw;
    const int32_t near_h = t.hfac * ph;
    const int32_t near_r = (int64_t)near_h * refl / 100;
    const int32_t ox = place((w << 16) - reach_l - reach_r, xalign) + reach_l;
    const int32_t cy = place((h << 16) - near_h - near_r, yalign) + near_h / 2;
    const int32_t dc = (int64_t)dist * t.c >> 16;

    for (int x = 0; x < w; x++)
    {
        const int xd = flip ? w - 1 - x : x;
        const int32_t lo = MAX(x << 16, ox - reach_l);
        const int32_t hi = MIN((x + 1) << 16, ox + reach_r);

        if (hi <= lo)
            continue;

        /* Back through the projection: the source column this one shows,
         * how far away it is, and so how tall it is drawn */
        const int32_t ccov = (hi - lo) >> 8;
        const int32_t xc = MIN(MAX((x << 16) + HALF - ox, -reach_l), reach_r);
        const int32_t u = ((int64_t)xc * dist)
                          / (dc - ((int64_t)xc * t.s >> 16));
        const int32_t z = dist + ((int64_t)u * t.s >> 16);
        const int32_t colh = ((int64_t)ph << 16) * dist / z;
        const int32_t dv = ((int64_t)sh << 32) / colh;
        const int32_t top = cy - colh / 2, bot = cy + colh / 2;
        const int32_t rh = (int64_t)colh * refl / 100;
        int32_t us = (int64_t)(u + pw * HALF) * sw / pw;

        if (flip)
            us = (sw << 16) - us;

        const int y0 = MAX(0, top >> 16);
        const int y1 = MIN(h, (bot + rh + ONE - 1) >> 16);

        for (int y = y0; y < y1; y++)
        {
            const int32_t yl = y << 16, yh = yl + ONE, yc = yl + HALF;
            const int32_t cv = overlap(yl, yh, top, bot);
            const int32_t rv = rh ? overlap(yl, yh, bot, bot + rh) : 0;
            int32_t a = 0;
            fb_data px = 0;

            if (cv > 0)
            {
                int32_t v = (int64_t)MAX(yc - top, 0) * dv >> 16;

                px = sample(src, stride, sw, sh, us, MIN(v, (sh << 16) - 1));
                a = cv;
            }
            if (rv > 0)
            {
                const int32_t d = MIN(MAX(yc - bot, 0), rh);
                const int32_t v = (sh << 16) - ((int64_t)d * dv >> 16);
                const int32_t fade = (int64_t)strength * (rh - d) / rh;

                if (cv == 0)
                    px = sample(src, stride, sw, sh, us, MAX(v, 0));
                a += (int64_t)rv * fade / 100;
            }

            /* Opacity in sixteenths of a mask level, 240 being opaque */
            const int o = (int)(((int64_t)MIN(a, ONE) * ccov * 240) >> 24);
#ifdef HAVE_LCD_SHADOW_GREY
            /* A grey panel snaps a blend to the nearer of its two colours,
             * so a translucent edge or fade would vanish: each pixel is
             * opaque or clear, as draw_reflection() makes them, and the
             * ordered dither decides how many are opaque */
            const int level = o * 16 / 15 > bayer[y & 3][xd & 3] * 16 + 8
                              ? 15 : 0;
#else
            const int level = MIN(15, (o >> 4)
                                      + ((o & 15) > bayer[y & 3][xd & 3]));
#endif
            unsigned char *m = &mask[y * mstride + (xd >> 1)];

            buf[y * w + xd] = px;
            if (xd & 1)
                *m = (*m & 0x0f) | ((15 - level) << 4);
            else
                *m = (*m & 0xf0) | (15 - level);
        }
    }
}
