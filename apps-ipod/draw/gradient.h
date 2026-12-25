/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to gradient.c: vertical gradient fills with an ordered dither.
 ****************************************************************************/

#ifndef _GRADIENT_H_
#define _GRADIENT_H_

/* The same contract as lcd_gradient_fillrect() and
 * lcd_gradient_fillrect_part(), which screens[] used before: viewport
 * coordinates, clipped to the current viewport, drawn when the drawmode
 * draws the foreground. */
void gradient_fillrect(int x, int y, int width, int height,
                       unsigned start_rgb, unsigned end_rgb);
void gradient_fillrect_part(int x, int y, int width, int height,
                            unsigned start_rgb, unsigned end_rgb,
                            int src_height, int row_skip);

#endif /* _GRADIENT_H_ */
