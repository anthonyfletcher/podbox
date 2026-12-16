/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to palette_extract.c: an album's palette from its picture.
 ****************************************************************************/
#ifndef _PALETTE_EXTRACT_H_
#define _PALETTE_EXTRACT_H_

#include <stdbool.h>
#include "draw/bmp.h"                /* struct bitmap */

/* Contrast text in the accent keeps against the dominant, in hundredths:
 * 6:1 */
#define PALETTE_TEXT_RATIO   600

/* Contrast a carried-over accent aims for against the new background, in
 * hundredths: WCAG's 3:1 for interface components rather than the 4.5:1 it
 * asks of body text.
 *
 * An accent has to be told apart from its background, which is what 3:1 is the
 * threshold for. Demanding 4.5:1 is what a mid-luminance album cannot give: no
 * vivid colour reaches it there, only something near black or near white, so
 * the stricter bar reliably destroys the colour it was meant to protect. */
#define PALETTE_ACCENT_RATIO 300

/* A palette as extracted, before anything is applied. */
struct found_palette {
    unsigned int accent;
    unsigned int dominant;
    unsigned int vivid;
    bool has_vivid;
};

/* The palette of a native bitmap, in any pixel order. False for an empty
 * one. Any thread. */
bool palette_extract(const struct bitmap *bmp, struct found_palette *out);

#endif /* _PALETTE_EXTRACT_H_ */
