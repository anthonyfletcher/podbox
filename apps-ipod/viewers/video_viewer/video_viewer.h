/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video viewer's entry point, and what the player borrows from it.
 ****************************************************************************/

#ifndef _VIDEO_VIEWER_H_
#define _VIDEO_VIEWER_H_

#include <stdbool.h>

/* Play `file` full screen. Returns a GO_TO_* code. */
int video_viewer(const char *file);

/* True once a USB cable has gone in: the player must leave and give its
 * buffer back before the USB connect needs the memory. */
bool video_viewer_usb_pending(void);

/* The backlight stays on while a video plays */
void backlight_ignore_timeout(void);
void backlight_use_settings(void);

#endif /* _VIDEO_VIEWER_H_ */
