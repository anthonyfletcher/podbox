/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to video_marks.c: which videos are part watched and which
 * watched, for the Videos shelf's marks and its Continue Watching.
 ****************************************************************************/
#ifndef _VIDEO_MARKS_H
#define _VIDEO_MARKS_H

#include <stdbool.h>
#include <stdint.h>

enum video_mark_state
{
    VIDEO_MARK_NEW,             /* no mark: never played */
    VIDEO_MARK_STARTED,
    VIDEO_MARK_WATCHED,
};

/* One video's mark. seq orders them: the higher, the more recent. */
struct video_mark
{
    uint64_t key;               /* path_key() of the path */
    uint32_t seq;
    uint16_t permille;          /* how far through, when started */
    uint8_t  state;             /* enum video_mark_state */
    uint8_t  pad;
};

/* The players' side: the video at `path` left `permille` of the way
 * through, or played to its end. */
void video_marks_left(const char *path, unsigned permille, bool finished);

/* The shelf's side: up to `most` marks into `marks`, in no order; how
 * many. */
int video_marks_read(struct video_mark *marks, int most);

/* The mark for `key` among `count` read, or NULL for a new video */
const struct video_mark *video_marks_find(const struct video_mark *marks,
                                          int count, uint64_t key);

#endif /* _VIDEO_MARKS_H */
