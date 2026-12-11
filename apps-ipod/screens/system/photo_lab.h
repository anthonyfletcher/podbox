/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to photo_lab.c.
 ****************************************************************************/

#ifndef PHOTO_LAB_H
#define PHOTO_LAB_H

#include <stdbool.h>

/* Run the iPod photo's LCD lab until the user leaves. True if they left for
 * the root menu, or USB took the screen, matching the rest of the debug
 * screens. */
bool photo_lab_screen(void);

#endif /* PHOTO_LAB_H */
