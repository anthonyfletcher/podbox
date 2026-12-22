/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video's bar (video_osd.c): one strip across the bottom of the
 * screen in the UI's colours and font, showing the position and the time
 * left, or the volume while it is being changed.
 ****************************************************************************/

#ifndef _VIDEO_OSD_H_
#define _VIDEO_OSD_H_

#include <stdbool.h>
#include <stdint.h>
#include "lcd.h"

/* The tallest strip; the one in use is video_osd_rows() high */
#define VIDEO_OSD_MAX_ROWS 48

/* Around a video: the speaker icons in, and out again */
void video_osd_open(void);
void video_osd_close(void);

/* The strip's height for the UI font: even, since the picture above it is
 * drawn in pairs of rows */
int video_osd_rows(void);

/* The strip, width 'width' and video_osd_rows() high, drawn into 'strip':
 * the volume bar if 'volume', else the position in the video */
void video_osd_draw(fb_data *strip, int width, bool volume,
                    uint32_t position_ms, uint32_t duration_ms);

#endif /* _VIDEO_OSD_H_ */
