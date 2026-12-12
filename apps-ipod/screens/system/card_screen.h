/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to card_screen.c.
 ****************************************************************************/
#ifndef _CARD_SCREEN_H_
#define _CARD_SCREEN_H_

#include <stdbool.h>

/* The card the player runs from is out: holds the UI until it is back */
void card_screen_run(void);

/* True while card_screen_run() holds the UI */
bool card_screen_showing(void);

#endif
