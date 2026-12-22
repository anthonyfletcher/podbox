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
/* A SYS_USB_CONNECTED the player took, for video_viewer() to answer once
 * the buffer is free; a USB session a menu of the player's already ran */
void video_viewer_usb_connected(void);
void video_viewer_usb_done(void);
/* Drops the queued presses, keeping a SYS_USB_CONNECTED among them */
void video_viewer_clear_buttons(void);

/* The backlight stays on while a video plays */
void backlight_ignore_timeout(void);
void backlight_use_settings(void);

#endif /* _VIDEO_VIEWER_H_ */
