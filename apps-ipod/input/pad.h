/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The roles of the buttons PodBox reads directly, for code that cannot go
 * through an action: held buttons and chords read from button_status(), and
 * the screens that read the button queue themselves (the Arcade, Cover Flow,
 * the viewers, list selection). Everything else goes through the keymap.
 *
 * Each role is one physical button:
 *   PAD_OK    selects; held, a context menu or a mode
 *   PAD_BACK  goes back; held, a screen's menu
 *   PAD_PLAY  plays and pauses
 * The wheel, BUTTON_LEFT and BUTTON_RIGHT keep their names on every player.
 ****************************************************************************/

#ifndef PAD_H
#define PAD_H

#include "config.h"
#include "button.h"

#if CONFIG_KEYPAD == IPOD_4G_PAD
#define PAD_OK      BUTTON_SELECT
#define PAD_BACK    BUTTON_MENU
#define PAD_PLAY    BUTTON_PLAY
#elif CONFIG_KEYPAD == EROSQ_PAD
/* The iPod's Menu is the H2's Back. The H2's own Menu button is the one
 * left for play and pause here; the keymap can give it more */
#define PAD_OK      BUTTON_PLAY     /* the wheel's centre */
#define PAD_BACK    BUTTON_BACK
#define PAD_PLAY    BUTTON_MENU
#else
#error "No button roles for this CONFIG_KEYPAD"
#endif

/* The Arcade's carts are played on the five buttons around the click
 * wheel, on a screen that holds their 160x120. A player without both has no
 * Arcade; SOURCES tests the same. */
#if CONFIG_KEYPAD == IPOD_4G_PAD && LCD_WIDTH >= 160 && LCD_HEIGHT >= 120
#define HAVE_ARCADE
#endif

#endif /* PAD_H */
