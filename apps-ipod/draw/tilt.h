/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A cover turned about its upright axis, as Cover Flow turns the covers
 * either side of the middle, drawn with its reflection into a box.
 ****************************************************************************/

#ifndef DRAW_TILT_H
#define DRAW_TILT_H

#include <stddef.h>
#include "lcd.h"

#define TILT_MAX_ANGLE 60

/* The largest square cover whose picture turned by `angle` degrees fits a
 * w x h box: what to buffer the art at so the turned picture fills the box.
 * h excludes any reflection. */
int tilt_fit(int angle, int w, int h);

/* Bytes of the buffer tilt_render() draws a w x h box into: the pixels, then
 * their opacity. */
static inline size_t tilt_buffer_size(int w, int h)
{
    return (size_t)w * h * sizeof(fb_data) + (size_t)((w + 1) / 2) * h;
}

/* Draw src, sw x sh at `stride` pixels a row, scaled so its larger side is
 * `size` pixels and turned by `angle` degrees -- the right edge away from the
 * viewer when positive -- into `buf`, a w x h
 * box at w pixels a row, followed by its opacity at 4 bits a pixel, (w + 1)
 * / 2 bytes a row, 0 opaque and 15 clear, as alpha_bitmap_part_img() takes
 * it. `refl` and `strength` are the reflection's height and opacity in per
 * cent, 0 for none; `xalign` and `yalign` place the picture, -1 left or top,
 * 0 centred, 1 right or bottom. */
void tilt_render(const fb_data *src, int stride, int sw, int sh, int size,
                 int angle, int refl, int strength, int xalign, int yalign,
                 fb_data *buf, int w, int h);

#endif
