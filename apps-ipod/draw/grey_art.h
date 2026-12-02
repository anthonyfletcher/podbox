/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A picture drawn on the iPod 4G greyscale: diffused to the panel's four
 * greys rather than left to the screen's ordered dither.
 ****************************************************************************/
#ifndef GREY_ART_H
#define GREY_ART_H

#include "lcd.h"

#ifdef HAVE_LCD_SHADOW_GREY
/* Art Dithering's values */
enum
{
    ART_DITHER_SMOOTH,      /* Sierra Lite, serpentine            */
    ART_DITHER_PATTERN,     /* none: the screen's Bayer           */
    ART_DITHER_CLASSIC,     /* Atkinson                           */
};

/* The w x h picture at src, rows *stride pixels apart, as it should be
 * drawn: its pixels in the four exact greys, which the screen's conversion
 * passes through untouched. Returns a buffer of its own and sets *stride to
 * w, valid until the next call; returns src unchanged where Art Dithering
 * is Pattern or the picture is larger than the screen. */
const fb_data *grey_art(const fb_data *src, int *stride, int w, int h);

/* `c` as the nearest of the four exact greys, so it is drawn undithered.
 * grey_exact_apart() keeps it off the grey `ground` snaps to, a step toward
 * the side `c` is on, for something that has to show against it. */
unsigned grey_exact(unsigned c);
unsigned grey_exact_apart(unsigned c, unsigned ground);

/* The four exact greys, black to white; a colour's luma, 0-255; and which
 * of the four it is nearest, 0-3 */
extern const unsigned grey4[4];
int grey_luma(unsigned c);
int grey_level(unsigned c);
#else
#define grey_exact(c) (c)
#define grey_exact_apart(c, ground) (c)
static inline const fb_data *grey_art(const fb_data *src, int *stride,
                                      int w, int h)
{
    (void)stride;
    (void)w;
    (void)h;
    return src;
}
#endif

#endif /* GREY_ART_H */
