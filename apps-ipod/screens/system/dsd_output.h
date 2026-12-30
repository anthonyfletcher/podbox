/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to dsd_output.c.
 ****************************************************************************/

#ifndef DSD_OUTPUT_H
#define DSD_OUTPUT_H

#include <stdbool.h>

/* The DSD Output screen until the user leaves. True if they left for the
 * root menu, or USB took the screen, matching the rest of the debug
 * screens. */
bool dsd_output_screen(void);

#endif /* DSD_OUTPUT_H */
