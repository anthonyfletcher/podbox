/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to builder_screen.c: building a playlist from rules.
 ****************************************************************************/

#ifndef _BUILDER_SCREEN_H
#define _BUILDER_SCREEN_H

/* Build a Playlist, from the catalogue's row. Returns the GO_TO_* the
 * catalogue should take. */
int builder_screen_new(void);

/* Edit Rules: the built playlist at 'file', a full path. The same return. */
int builder_screen_edit(const char *file);

#endif /* _BUILDER_SCREEN_H */
