/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The Video debug log (System > Debug Logs > Video Log): for each video,
 * how long the first picture and the audio took, a line a second, and how
 * it went. Both players feed it; while the log is off each call is a test.
 ****************************************************************************/

#ifndef _VIDEO_LOG_H_
#define _VIDEO_LOG_H_

#include <stddef.h>
#include <stdint.h>

/* A second's longest, in milliseconds */
enum video_log_field
{
    VIDEO_LOG_DECODE,   /* a picture's decode */
    VIDEO_LOG_DRAW,     /* putting it, or the OSD, on screen */
    VIDEO_LOG_IO,       /* the loop's own reads (and, on the 5G, pushes) */
    VIDEO_LOG_WAIT,     /* a wait that other threads made longer */
    VIDEO_LOG_LATE,     /* a picture's lateness */
    VIDEO_LOG_LEAD,     /* the 5G's record-to-screen lead */
    VIDEO_LOG_AUDIO,    /* the audio thread's read of its file */
    VIDEO_LOG_FIELDS
};

/* With the log on, its lines take the end of the video's buffer, buf and
 * size, until video_log_end(): the bytes taken, which the caller leaves
 * alone, or 0 */
size_t video_log_begin(const char *path, void *buf, size_t size);
void video_log_size(int width, int height);
void video_log_first_picture(void);
void video_log_audio_ready(void);

/* At each pass with the media clock: a new second starts a new line */
void video_log_second(uint32_t clock_ms);
void video_log_max(enum video_log_field field, int32_t ms);
void video_log_shown(int pictures);
void video_log_dropped(int pictures);

/* The lines to the log, with a last one saying how it went (or NULL) */
void video_log_end(const char *summary);

#endif /* _VIDEO_LOG_H_ */
