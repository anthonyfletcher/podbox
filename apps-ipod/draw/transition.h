/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Screen Transitions: the next screen slides in over the one it replaces.
 ****************************************************************************/
#ifndef TRANSITION_H
#define TRANSITION_H

#include <stdbool.h>

enum transition_dir
{
    TRANSITION_FORWARD,     /* into a menu or a deeper list: from the right */
    TRANSITION_BACK,        /* back out of one: from the left */
};

/* Called just before the code that draws the next screen: keeps what the
 * screen shows and holds the panel while the next one draws. Does nothing
 * with the setting off, or with a slide already begun and held, whose
 * picture is the one the panel shows. */
void transition_begin(enum transition_dir dir);
/* Slides the whole screen, not the list area, for the slide begun: for a
 * change to or from a screen with no list, such as Now Playing. */
void transition_whole_screen(void);
/* Runs the slide begun, once the next screen has drawn; get_action() calls
 * it as the screen waits for a button. */
void transition_run(void);
/* For a screen that waits for a button before it first draws: the slide
 * begun, whole-screen, waits for transition_run_deferred() instead, and the
 * panel is held afresh from now. Does nothing without a slide held. True
 * when it deferred one. */
bool transition_defer(void);
/* Runs a deferred slide; nothing otherwise. Cheap enough for every frame. */
void transition_run_deferred(void);
/* Drops a slide begun and shows the screen as it is: for anything that
 * must show at once, such as a splash. */
void transition_cancel(void);

/* The copy a slide keeps is lent, while no slide is begun, to a box that
 * comes and goes over a screen that will not draw again under it. Keeps the
 * framebuffer; false when a slide or another box has the copy. */
bool transition_keep_screen(void);
/* Puts the kept framebuffer back within (x, y, w, h) and ends the loan.
 * Sends nothing to the panel. */
void transition_put_back(int x, int y, int w, int h);

#endif /* TRANSITION_H */
