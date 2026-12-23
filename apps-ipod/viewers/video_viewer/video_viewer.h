/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video viewer's entry point, and what the player borrows from it.
 ****************************************************************************/

#ifndef _VIDEO_VIEWER_H_
#define _VIDEO_VIEWER_H_

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

/* Play `file` full screen. Returns a GO_TO_* code. */
int video_viewer(const char *file);

/* True once a USB cable has gone in: the player must leave and give its
 * buffer back before the USB connect needs the memory. */
bool video_viewer_usb_pending(void);
/* A SYS_USB_CONNECTED the player took, with its button_get_data(), for
 * video_viewer() to pass on once the buffer is free */
void video_viewer_usb_connected(intptr_t seq);
/* A SYS_POWEROFF or SYS_REBOOT the player took: it leaves, writing its
 * resume point, and video_viewer() passes the event on */
void video_viewer_owe_event(long event);
#ifdef HAVE_HW_VIDEO_DISPLAY
/* A USB session a menu of the player's already ran */
void video_viewer_usb_done(void);
#endif
/* Drops the queued presses, keeping the events above among them and
 * handing the other system events to default_event_handler() */
void video_viewer_clear_buttons(void);

/* The backlight stays on while a video plays */
void backlight_ignore_timeout(void);
void backlight_use_settings(void);

#endif /* _VIDEO_VIEWER_H_ */
