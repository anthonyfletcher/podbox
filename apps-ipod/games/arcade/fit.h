/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to fit.c: the game's 160x120 on a screen between one and two
 * times its width, the iPod photo's 220x176, filling the width or at 1x.
 ****************************************************************************/
#ifndef ARCADE_FIT_H
#define ARCADE_FIT_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "lcd.h"

#define ARCADE_FIT (LCD_WIDTH > 160 && LCD_WIDTH < 2 * 160)

#if ARCADE_FIT
/* Filled, the picture is LCD_WIDTH wide and FIT_H high, FIT_TOP down */
#define FIT_H   (LCD_WIDTH * 3 / 4)
#define FIT_TOP ((LCD_HEIGHT - FIT_H) / 2)

/* Whether the game fills the width; the shell sets it from the game's own
 * choice before each frame */
extern bool fit_on;

/* The first panel row game row y reaches, filled, and one past its last */
static inline int fit_top(int y)
{
    return FIT_TOP + y * LCD_WIDTH / 160;
}

static inline int fit_end(int y)
{
    return FIT_TOP + ((y + 1) * LCD_WIDTH + 159) / 160;
}

/* The game's palette, as present() packs it, for fit_rows() */
void fit_palette(const uint32_t lut2[256]);
/* Before a frame's fit_rows(): no game row is held stretched */
void fit_begin(void);
/* Game rows first to last of px, 160 to a row of width, stretched to the
 * panel rows they reach in fb */
void fit_rows(const uint8_t *px, int width, fb_data *fb, int stride,
              int first, int last);
/* A 160x120 page drawn at the framebuffer's top left moved to where the
 * game would be, stretched when fit_on, with bg around it */
void fit_page(unsigned bg);
#endif

#endif /* ARCADE_FIT_H */
