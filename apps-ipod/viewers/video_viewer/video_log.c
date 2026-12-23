/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The Video debug log (video_log.h). The lines of one video are held at
 * the end of the video's own buffer and written when it ends, so the log
 * costs the player no disk access while it plays, and no memory while it
 * is off.
 *
 * Parts: the held lines, the public calls.
 ****************************************************************************/
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "file.h"
#include "system/debug_log.h"
#include "video_log.h"

/* ---- The held lines ---------------------------------------------------- */

#define VIDEO_LOG_SECONDS 1200  /* twenty minutes; then the summary only */

struct video_log_line
{
    int32_t sec;
    int32_t max[VIDEO_LOG_FIELDS];
    int16_t shown, dropped;
};

static struct video_log_line *lines;
static struct video_log_line cur;
static int nlines, maxlines;
static bool on;
static char path[MAX_PATH];
static int width, height;
static uint32_t t_begin, t_first, t_audio;

static void line_close(void)
{
    if (nlines < maxlines)
        lines[nlines++] = cur;
}

/* ---- The public calls -------------------------------------------------- */

size_t video_log_begin(const char *file, void *buf, size_t size)
{
    size_t want = VIDEO_LOG_SECONDS * sizeof(*lines);
    uintptr_t start;

    on = debug_log_enabled(DEBUG_LOG_VIDEO);
    if (!on)
        return 0;
    strlcpy(path, file, sizeof(path));
    width = height = 0;
    nlines = 0;
    /* a buffer too small for the lines leaves the summary only */
    maxlines = 0;
    if (buf != NULL && size >= 2 * want)
    {
        start = ALIGN_DOWN((uintptr_t)buf + size - want, 4);
        lines = (struct video_log_line *)start;
        maxlines = VIDEO_LOG_SECONDS;
        size = (uintptr_t)buf + size - start;
    }
    else
        size = 0;
    memset(&cur, 0, sizeof(cur));
    cur.sec = -1;
    t_begin = USEC_TIMER;
    t_first = t_audio = 0;
    return size;
}

void video_log_size(int w, int h)
{
    width = w;
    height = h;
}

void video_log_first_picture(void)
{
    if (on && !t_first)
        t_first = USEC_TIMER;
}

void video_log_audio_ready(void)
{
    if (on && !t_audio)
        t_audio = USEC_TIMER;
}

void video_log_second(uint32_t clock_ms)
{
    int32_t sec = clock_ms / 1000;

    if (!on || sec == cur.sec)
        return;
    if (cur.sec >= 0)
        line_close();
    memset(&cur, 0, sizeof(cur));
    cur.sec = sec;
}

void video_log_max(enum video_log_field field, int32_t ms)
{
    if (on && ms > cur.max[field])
        cur.max[field] = ms;
}

void video_log_shown(int pictures)
{
    if (on)
        cur.shown += pictures;
}

void video_log_dropped(int pictures)
{
    if (on)
        cur.dropped += pictures;
}

void video_log_end(const char *summary)
{
    int fd;

    if (!on)
        return;
    on = false;
    if (cur.sec >= 0)
        line_close();
    fd = debug_log_open(DEBUG_LOG_VIDEO);
    if (fd < 0)
        return;
    fdprintf(fd, "== %s %dx%d\n", path, width, height);
    fdprintf(fd, "first picture %ld ms, audio ready %ld ms\n",
             t_first ? (long)((t_first - t_begin) / 1000) : -1L,
             t_audio ? (long)((t_audio - t_begin) / 1000) : -1L);
    fdprintf(fd, "sec decode draw io wait late lead audio shown dropped\n");
    for (int i = 0; i < nlines; i++)
    {
        const struct video_log_line *l = &lines[i];

        fdprintf(fd, "%ld %ld %ld %ld %ld %ld %ld %ld %d %d\n",
                 (long)l->sec, (long)l->max[VIDEO_LOG_DECODE],
                 (long)l->max[VIDEO_LOG_DRAW], (long)l->max[VIDEO_LOG_IO],
                 (long)l->max[VIDEO_LOG_WAIT], (long)l->max[VIDEO_LOG_LATE],
                 (long)l->max[VIDEO_LOG_LEAD], (long)l->max[VIDEO_LOG_AUDIO],
                 l->shown, l->dropped);
    }
    if (summary)
        fdprintf(fd, "%s\n", summary);
    debug_log_close(DEBUG_LOG_VIDEO, fd);
}
