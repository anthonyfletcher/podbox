/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to video_class.c: what a video is, and its title, show, season
 * and episode, from its tags, its folders and its name. Plain C, with no
 * Rockbox headers, so it is tested on the host.
 ****************************************************************************/
#ifndef _VIDEO_CLASS_H
#define _VIDEO_CLASS_H

#include <stddef.h>

#define VIDEO_CLASS_TITLE  128
#define VIDEO_CLASS_SHOW   128
#define VIDEO_CLASS_ARTIST 96

enum video_kind
{
    VIDEO_KIND_NONE,            /* not a video: an .mp4 of audio alone */
    VIDEO_KIND_MOVIE,
    VIDEO_KIND_TV,
    VIDEO_KIND_MUSIC,
    VIDEO_KIND_PODCAST,
};

/* A video's path and tags; NULL or 0 where untagged. stik is the iTunes
 * media kind: 6 music video, 9 movie, 10 TV show, 21 podcast. */
struct video_class_in
{
    const char *path;
    const char *title, *album, *artist, *tv_show;
    int stik, tv_season, tv_episode, year;
};

/* What it is. A TV episode's season is 1 where nothing numbers it, its
 * episode 0; title is empty where neither the tags nor the name give one. */
struct video_class_out
{
    enum video_kind kind;
    char title[VIDEO_CLASS_TITLE];
    char show[VIDEO_CLASS_SHOW];        /* TV and podcast */
    char artist[VIDEO_CLASS_ARTIST];    /* music video */
    int season, episode, year;
};

/* First match wins: a media kind tag; a Podcasts or Music Videos folder; a
 * TV show tag, a TV Shows folder, a Season folder or an episode name
 * (S01E02, 1x02); else a movie. */
void video_class(const struct video_class_in *in, struct video_class_out *out);

#endif /* _VIDEO_CLASS_H */
