/***************************************************************************
 * The stock iPod's Cover Flow motion, on the carousel's own layout.
 * GNU General Public License (version 2+)
 *
 * Every cover eases on one shared timer from wherever it is to its slot, by
 * 1 - (1 - t)^5 over STOCK_EASE_US, and every step restarts that timer from
 * the poses then on screen. Stock's ease is a second; this one is 0.7 s,
 * which lands a click when the carousel's own motion does. The slots are the
 * carousel's resting layout, so a cover at rest is where it is without this.
 ****************************************************************************/
#ifndef CAROUSEL_STOCK_H
#define CAROUSEL_STOCK_H

#include <stdbool.h>

#define STOCK_EASE_US 700000ul

/* The resting layout, from recalc_offsets(): the side covers' tilt in
 * IANGLE units, and the nearest one's offset and the spacing beyond it as
 * PFreal (10 fractional bits). */
struct stock_layout
{
    int tilt;
    long offset;
    long spacing;
};

struct stock_cover
{
    int album;
    int angle;
    long cx;
    int alpha;          /* 0..256, by where the cover is: see fade_at() */
};

void stock_rest(int selected);
int stock_selected(void);
void stock_retarget(int selected, const struct stock_layout *l,
                    unsigned long now_us);
bool stock_moving(const struct stock_layout *l, unsigned long now_us);
/* The covers with anything to draw, the nearest first: the least turned,
 * then the nearest the middle. Returns how many went into `out`. */
int stock_covers(const struct stock_layout *l, unsigned long now_us,
                 int albums, struct stock_cover *out, int max);

#endif
