/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Which players have videos: HAVE_VIDEO_PLAYER where one plays, and
 * HAVE_VIDEO_SHELF where the Videos shelf lists them, which their
 * simulators do too though they play none.
 ****************************************************************************/
#ifndef _VIDEOS_H
#define _VIDEOS_H

#include "config.h"

#if defined(HAVE_HW_VIDEO_DECODER) || defined(HAVE_BCMFW_VIDEO)
#define HAVE_VIDEO_PLAYER
#endif

#if defined(HAVE_VIDEO_PLAYER) \
    || (defined(SIMULATOR) && (defined(IPOD_VIDEO) || defined(IPOD_6G)))
#define HAVE_VIDEO_SHELF
#endif

#endif /* _VIDEOS_H */
