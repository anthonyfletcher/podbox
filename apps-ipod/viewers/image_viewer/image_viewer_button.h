/***************************************************************************
 * Original code from RockBox
 * was: apps/plugins/imageviewer/imageviewer_button.h
 * Button definitions for the core image viewer.
 *
 * The iPods' pad, and the HiFi Walker H2's.
 * GNU General Public License (version 2+)
 *
 * Button mapping for the image viewer, kept separate so the keypad
 * bindings are all in one place.
 ****************************************************************************/

#ifndef _IMAGE_VIEWER_BUTTONS_H
#define _IMAGE_VIEWER_BUTTONS_H

#include "config.h"
#include "button.h"
#include "input/pad.h"

/* Controls. The viewer has two key maps: Pan swaps them, from the menu or a
 * hold of Select. Zoom is chosen from a list on the menu.
 *
 *                  normal                   pan
 *   wheel          -                        pan up / down
 *   Left / Right   previous / next picture  pan, repeating
 *   Menu (tap)     leave the viewer         leave pan
 *   Menu (hold)    menu                     menu
 *   Select (hold)  pan                      leave pan
 *
 * Menu leaves on the release, not the press: the press cannot yet be told
 * apart from the start of a hold. The H2 has the two on their own buttons:
 * Back leaves and Menu opens the menu, each on its release.
 */
#define IMGVIEW_PAN_UP      BUTTON_SCROLL_BACK
#define IMGVIEW_PAN_DOWN    BUTTON_SCROLL_FWD
#define IMGVIEW_LEFT        BUTTON_LEFT
#define IMGVIEW_RIGHT       BUTTON_RIGHT
#if CONFIG_KEYPAD == EROSQ_PAD
#define IMGVIEW_MENU        (BUTTON_MENU | BUTTON_REL)
#define IMGVIEW_EXIT        (BUTTON_BACK | BUTTON_REL)
#else
#define IMGVIEW_MENU        (PAD_BACK | BUTTON_REPEAT)
#define IMGVIEW_EXIT        (PAD_BACK | BUTTON_REL)
#endif
#define IMGVIEW_PAN         (PAD_OK | BUTTON_REPEAT)

#endif /* _IMAGE_VIEWER_BUTTONS_H */
