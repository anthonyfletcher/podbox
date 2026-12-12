/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Screen Colour as the settings ask: Off, Night, Black and White, or Auto
 * Night, which is Night between Night From and Night Until by the clock,
 * faded in and out.
 ****************************************************************************/
#ifndef _SCREEN_COLOUR_H
#define _SCREEN_COLOUR_H

#include "config.h"

#ifdef HAVE_LCD_COLOUR_MODE
/* Screen Colour's value between lcd-colour.h's Night and Black and White */
#define SCREEN_COLOUR_AUTO 2

/* After the settings are loaded: the minute check */
void screen_colour_init(void);
/* UI thread: the settings as they are now, at once, without a fade */
void screen_colour_apply(void);
#endif

#endif
