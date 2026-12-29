/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What a video must be to play: one check for every player, so a file
 * plays on all of them or on none.
 ****************************************************************************/

#ifndef _VIDEO_FORMAT_H_
#define _VIDEO_FORMAT_H_

#include <stdbool.h>
#include "mp4_demux.h"

/* Whether the video track plays on every player. When it does not, *why
 * names the first limit it breaks, for the splash. */
/* Whether an MPEG-4 Part 2 picture of this size is decoded at half size:
 * the same answer on both players */
bool video_mpeg4_half(int width, int height);

bool video_format_supported(const struct mp4v_demux_res *demux,
                            const char **why);

/* The video track's codec, one of the VIDEO_* bits */
int video_codec(const struct mp4v_demux_res *demux);

/* Whether an MPEG-4 Part 2 track may have B-VOPs, whose decoder holds
 * each reference until the next */
bool video_mpeg4_bvops(const struct mp4v_demux_res *demux);

#endif /* _VIDEO_FORMAT_H_ */
