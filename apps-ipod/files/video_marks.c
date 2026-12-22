/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video marks (video_marks.h): one fixed record a video, written when
 * a player leaves it, in a libfile rewritten whole each time. The resume
 * point itself stays the player's (its resume file); this is what a shelf
 * reads for every row at once. Past VIDEO_MARKS_MAX the least recent mark
 * gives way.
 *
 * Parts: reading, the players' side.
 ****************************************************************************/

#include <string.h>
#include "config.h"
#include "system.h"
#include "file.h"
#include "core_alloc.h"
#include "database/libfile.h"
#include "database/path_key.h"
#include "system/library_files.h"
#include "video_marks.h"

#define VIDEO_MARKS_MAX 1024

/* ---- Reading ----------------------------------------------------------- */

int video_marks_read(struct video_mark *marks, int most)
{
    struct libfile_header h;
    int count = 0;
    int fd = libfile_open(LIB_VIDEO_MARKS_FILE, LIB_VIDEO_MARKS_MAGIC,
                          LIB_VIDEO_MARKS_VERSION, sizeof(struct video_mark),
                          &h, NULL);

    if (fd < 0)
        return 0;
    while (count < most && read(fd, &marks[count], sizeof(*marks))
                           == (ssize_t)sizeof(*marks))
        count++;
    close(fd);
    return count;
}

const struct video_mark *video_marks_find(const struct video_mark *marks,
                                          int count, uint64_t key)
{
    for (int i = 0; i < count; i++)
        if (marks[i].key == key)
            return &marks[i];
    return NULL;
}

/* ---- The players' side ------------------------------------------------- */

void video_marks_left(const char *path, unsigned permille, bool finished)
{
    struct libfile_writer w;
    struct video_mark *marks, *m;
    uint64_t key = path_key(path);
    uint32_t seq = 0;
    int handle, count, oldest = 0;
    bool ok;

    handle = core_alloc((VIDEO_MARKS_MAX + 1) * sizeof(struct video_mark));
    if (handle <= 0)
        return;
    marks = core_get_data_pinned(handle);
    count = video_marks_read(marks, VIDEO_MARKS_MAX);
    for (int i = 0; i < count; i++)
    {
        seq = MAX(seq, marks[i].seq);
        if (marks[i].seq < marks[oldest].seq)
            oldest = i;
    }
    m = (struct video_mark *)video_marks_find(marks, count, key);
    if (!m)
        m = count < VIDEO_MARKS_MAX ? &marks[count++] : &marks[oldest];
    memset(m, 0, sizeof(*m));
    m->key = key;
    m->seq = seq + 1;
    if (finished || permille >= 950)
        m->state = VIDEO_MARK_WATCHED;
    else if (permille > 0)
    {
        m->state = VIDEO_MARK_STARTED;
        m->permille = permille;
    }
    else
        m->state = VIDEO_MARK_NEW;

    ok = libfile_begin(&w, LIB_VIDEO_MARKS_FILE, LIB_VIDEO_MARKS_MAGIC,
                       LIB_VIDEO_MARKS_VERSION, sizeof(struct video_mark),
                       NULL);
    for (int i = 0; i < count && ok; i++)
        if (marks[i].state != VIDEO_MARK_NEW)
            ok = libfile_write(&w, &marks[i], sizeof(marks[i]), 1);
    libfile_finish(&w, ok);
    core_put_data_pinned(marks);
    core_free(handle);
}
