/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A determinate progress bar: a fill over a track, with no outline.
 ****************************************************************************/

/* The track is the foreground mixed into the background, so it reads as the
 * bar's colour seen through glass whatever the pair is. Track first, fill
 * over it: the fill's right edge is square, a partial width rather than a
 * shape, and both share one radius so their left ends coincide.
 */

#include "draw/progress_bar.h"
#include "draw/round_rect.h"
#include "draw/color.h"

/* The track's share of the foreground, out of 256 */
#define TRACK_MIX 72

void progress_bar_draw(struct screen *s, int x, int y, int w, int h,
                       int current, int total, int radius)
{
    unsigned fg = s->get_foreground();
    int fill_w;

    if (w <= 0 || h <= 0)
        return;
    if (radius < 0)
        radius = 0;

    if (total <= 0)
        total = 1;
    if (current < 0)
        current = 0;
    if (current > total)
        current = total;

    s->set_foreground(color_blend(s->get_background(), fg, TRACK_MIX));
    fill_round_rect(s, x, y, w, h, radius);
    s->set_foreground(fg);

    fill_w = (w * current) / total;
    if (fill_w > 0)
        fill_round_rect(s, x, y, fill_w, h, radius);
}
