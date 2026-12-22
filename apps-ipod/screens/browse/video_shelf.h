/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to video_shelf.c: the Videos screen.
 ****************************************************************************/
#ifndef _VIDEO_SHELF_H
#define _VIDEO_SHELF_H

#include "settings/menu_layout.h"

/* The Videos screen until it is left: a GO_TO_* code, GO_TO_PREVIOUS
 * unless it went to the root, the files or Now Playing */
int video_shelf_run(void);

/* Edit Menus > Videos, and config.cfg's "videos layout" */
int video_shelf_layout_editor(void);
LAYOUT_CFG_DECLARE(videos_layout);

#endif /* _VIDEO_SHELF_H */
