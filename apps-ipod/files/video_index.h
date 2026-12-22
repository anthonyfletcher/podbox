/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to video_index.c: what each video on the player is (a movie,
 * a TV episode, a music video or a podcast episode), its title, show,
 * season and episode, and where its poster is, for the Videos shelf.
 ****************************************************************************/
#ifndef _VIDEO_INDEX_H
#define _VIDEO_INDEX_H

#include <stdbool.h>
#include <stdint.h>
#include "file.h"                               /* MAX_PATH */
#include "files/video_class.h"                  /* enum video_kind */

/* One video. title is empty where neither the tags nor the name give one;
 * show is a TV episode's show or a podcast episode's; artist a music
 * video's. season and episode are a TV episode's, episode 0 where nothing
 * numbers it. */
struct video_entry
{
    const char *path;
    const char *title;
    const char *show;
    const char *artist;
    enum video_kind kind;
    int season;
    int episode;
    int year;                   /* 0 for none */
    uint32_t length_ms;         /* 0 where unknown */
    long cover_at;              /* the poster's offset in the file, or -1 */
    uint32_t cover_size;
    int cover_type;             /* enum mp3_aa_type */
};

/* The documents walk's side, on the background thread: begin, then each
 * video file it passes with its directory entry's size and time, then end.
 * A video is opened only when it is new or its size or time moved. An
 * interrupted walk keeps the old entries of the videos it did not reach. */
void video_index_begin(void);
void video_index_found(const char *path, unsigned long size,
                       unsigned long mtime);
/* True when anything was added, changed or removed */
bool video_index_end(bool completed);

/* Memory the documents walk takes for it while it runs */
#define VIDEO_INDEX_WORK_BYTES (48 * 1024)

/* Whether the index is there but written by an older version, so cannot be
 * read until the documents walk writes it again */
bool video_index_stale(void);

/* Whether the index holds any video, and how many: read once, and again
 * after each walk */
bool video_index_has_videos(void);
int video_index_count(void);

/* Whether `path` may be a video the index takes: an .mp4 is opened to see */
bool video_index_may_be_video(const char *path);

/* Where video_index_each() puts each video's strings. Each caller has its
 * own: the art cache's thread may walk the index while a screen does. */
struct video_index_text
{
    char path[MAX_PATH];
    char title[VIDEO_CLASS_TITLE];
    char show[VIDEO_CLASS_SHOW];
    char artist[VIDEO_CLASS_ARTIST];
};

/* Every indexed video, until `fn` returns false. The strings are in
 * `text`, and last only for the call. */
typedef bool (*video_index_fn)(const struct video_entry *e, void *data);
void video_index_each(video_index_fn fn, void *data,
                      struct video_index_text *text);

#endif /* _VIDEO_INDEX_H */
