/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Vertical gradient fills, dithered. Each row's colour is interpolated in
 * the panel's own 5/6/5 fields with 16 bits of fraction, and a 4x4 Bayer
 * threshold decides per pixel whether that fraction rounds up, so a gentle
 * gradient comes out smooth rather than in bands a field level tall.
 *
 * The pattern is keyed to the frame buffer's coordinates, not the
 * rectangle's, so a partial redraw and a run of list selection bars
 * (gradient_fillrect_part()) meet without a seam.
 *
 * Callers: every skin %dr with two colours and the gradient line style,
 * through screens[] (draw/screen_access.c).
 ****************************************************************************/

#include "config.h"
#include <lcd.h>
#include "draw/gradient.h"

/* 4x4 Bayer thresholds, 0..15. */
static const unsigned char bayer4[4][4] = {
    {  0,  8,  2, 10 },
    { 12,  4, 14,  6 },
    {  3, 11,  1,  9 },
    { 15,  7, 13,  5 },
};

/* Threshold t as a 16.16 fraction of one field level, (t + 0.5) / 16: the
 * thresholds average one half, so the floor below is unbiased and a flat
 * field value (fraction 0) never rounds up. */
#define BAYER_FRAC(t) (((t) * 2 + 1) << 11)

void gradient_fillrect_part(int x, int y, int width, int height,
                            unsigned start_rgb, unsigned end_rgb,
                            int src_height, int row_skip)
{
    struct viewport *vp = lcd_current_viewport;

    /* Only lcd_hline()'s plain foreground fill is dithered; anything else
     * keeps the driver's meaning for the drawmode. */
    if ((vp->drawmode & (DRMODE_INVERSEVID | DRMODE_FG)) != DRMODE_FG)
    {
        lcd_gradient_fillrect_part(x, y, width, height, start_rgb, end_rgb,
                                   src_height, row_skip);
        return;
    }
    if (height <= 0 || width <= 0 || src_height <= 0)
        return;

    int step_mul = (1 << 16) / src_height;
    int r = RGB_UNPACK_RED_LCD(start_rgb);
    int g = RGB_UNPACK_GREEN_LCD(start_rgb);
    int b = RGB_UNPACK_BLUE_LCD(start_rgb);
    int rstep = (r - (int)RGB_UNPACK_RED_LCD(end_rgb)) * step_mul;
    int gstep = (g - (int)RGB_UNPACK_GREEN_LCD(end_rgb)) * step_mul;
    int bstep = (b - (int)RGB_UNPACK_BLUE_LCD(end_rgb)) * step_mul;
    r = (r << 16) - rstep * row_skip;
    g = (g << 16) - gstep * row_skip;
    b = (b << 16) - bstep * row_skip;

    /* Clip to the viewport. Rows cut off above it still advance the
     * colour, so the visible part matches the unclipped gradient. */
    int x1 = x < 0 ? 0 : x;
    int x2 = x + width - 1;
    if (x2 >= vp->width)
        x2 = vp->width - 1;
    if (x1 > x2)
        return;
    if (y < 0)
    {
        r -= rstep * -y;
        g -= gstep * -y;
        b -= bstep * -y;
        height += y;
        y = 0;
    }
    if (y + height > vp->height)
        height = vp->height - y;

    x1 += vp->x;
    x2 += vp->x;
    y += vp->y;
    int w = x2 - x1 + 1;

    for (int row = y; row < y + height; row++)
    {
        const unsigned char *t = bayer4[row & 3];
        fb_data c[4];
        for (int i = 0; i < 4; i++)
        {
            int f = BAYER_FRAC(t[(x1 + i) & 3]);
            c[i] = LCD_RGBPACK_LCD((r + f) >> 16, (g + f) >> 16,
                                   (b + f) >> 16);
        }

        fb_data *dst = FBADDR(x1, row);
        for (int i = 0; i < w; i++)
            dst[i] = c[i & 3];

        r -= rstep;
        g -= gstep;
        b -= bstep;
    }
}

void gradient_fillrect(int x, int y, int width, int height,
                       unsigned start_rgb, unsigned end_rgb)
{
    gradient_fillrect_part(x, y, width, height, start_rgb, end_rgb,
                           height, 0);
}
