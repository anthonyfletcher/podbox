/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to info_cards.c: a screen of cards along a line, one node and
 * one card per thing shown, the wheel moving between them.
 ****************************************************************************/
#ifndef INFO_CARDS_H
#define INFO_CARDS_H

#include <stdbool.h>
#include "config.h"

#define INFO_DETAIL_LEN     40
#define INFO_GAUGE_RUNS     (-2)    /* dashes run along the bar */

/* Where the overview and the nodes' line run, for the hooks */
#if LCD_HEIGHT >= 240
#define INFO_OV_Y           14
#define INFO_LINE_Y         92
#elif LCD_HEIGHT >= 176
#define INFO_OV_Y           10
#define INFO_LINE_Y         70
#else
#define INFO_OV_Y           6
#define INFO_LINE_Y         44
#endif

struct info_card
{
    unsigned char icon;         /* glyph from 0x21 */
    const char *name;
    char detail[2][INFO_DETAIL_LEN];
    int gauge;                  /* the bar filled 0..256; -1 for a plain one;
                                 * INFO_GAUGE_RUNS for work under way with
                                 * no measure of how far */
    int gauge_base;             /* 0..256 dim before the fill; 0 for none */
};

struct info_cards
{
    /* RB12 file of square 4bpp glyphs from 0x21, icon_count of them, at
     * most 13 KB; the 33 px set on the 320x240 screens, the 20 px on the
     * 4G's */
    const char *icon_file;
    int icon_count;
    struct info_card *card;
    int count;

    /* Fills card[] and count: on opening and every second. The cursor
     * stays on the card with the same icon and name. */
    void (*collect)(void);
    /* Each optional: */
    /* The line behind the nodes, first to last, at INFO_LINE_Y; else a thin
     * one in the faint colour */
    void (*line)(int first_x, int last_x);
    /* The overview's line, x0 to x1, at INFO_OV_Y; else a thin faint one */
    void (*overview)(int x0, int x1);
    /* Card i's node and dot; else the accent */
    unsigned (*colour)(int i);
    /* Each pass of the loop; the ticks it may wait (0: half a second) */
    int (*frame)(void);
    /* Select on card i: true when it did something, false moves on.
     * Right does neither. */
    bool (*select)(int i);
    /* Set by select when a dialog of its own met a USB connection: the
     * screen leaves for the root menu */
    bool to_root;
    /* Says card i; else its name and details are read out */
    void (*speak)(int i);
    /* On leaving */
    void (*leave)(void);
};

/* The colours, as the EQ editor takes them, for the hooks; `gauge` is a
 * gauge ring's fill */
struct info_cards_colours
{
    unsigned fg, bg, accent, gauge, dim, faint, surface;
};
extern struct info_cards_colours info_colours;

/* Runs the screen. True when the user left for the root menu. */
bool info_cards_screen(struct info_cards *s);

/* For the hooks: card i's node's centre, a dashed line, a square root */
int info_cards_x(int i);
void info_cards_dashed(int x1, int x2, int y, int dash);
unsigned info_cards_isqrt(unsigned v);

#endif /* INFO_CARDS_H */
