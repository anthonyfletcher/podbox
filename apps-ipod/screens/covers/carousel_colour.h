/***************************************************************************
 * Each cover's own colour, drawn while the cover itself is not loaded.
 * GNU General Public License (version 2+)
 ****************************************************************************/
#ifndef CAROUSEL_COLOUR_H
#define CAROUSEL_COLOUR_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* Bytes the table takes out of the app buffer */
size_t cover_colours_size(void);
/* Take `store`, cover_colours_size() bytes, for the table, and read the
 * saved colours into it */
void cover_colours_open(void *store);
/* A loaded cover's colour, from its pixels, under its art key */
void cover_colours_learn(unsigned int key, const uint16_t *px, int count);
/* The colour learned for a key; false when there is none */
bool cover_colour(unsigned int key, uint16_t *colour);
/* Write the table back, if it learned anything, and let go of its store */
void cover_colours_close(void);

#endif
