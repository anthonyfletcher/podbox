/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The 5G's video back end: the picture decoded and shown by the BCM2722,
 * paced against the audio clock (video_bcm.c).
 ****************************************************************************/

#ifndef _VIDEO_BCM_H_
#define _VIDEO_BCM_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mp4_demux.h"

/* Where the samples come from: the player's tables and read cache */
struct video_bcm_source
{
    void *ctx;
    /* Sample i: 0, or < 0 past the end or on a table fault */
    int (*sample)(void *ctx, uint32_t i, uint32_t *offset, uint32_t *size,
                  int64_t *pts_us, bool *key);
    /* The bytes [offset, offset + size), or NULL when they cannot be read */
    const uint8_t *(*read)(void *ctx, uint32_t offset, uint32_t size);
};

/* The memory video_bcm_open() needs for a track of nkeys key samples */
size_t video_bcm_buf_size(uint32_t nkeys);

/* Loads the image, takes the BCM from the LCD driver and opens a session
 * for the track. 0, or < 0 with the display handed back; *why then says
 * what failed. */
int video_bcm_open(const struct video_bcm_source *src,
                   const struct mp4v_demux_res *demux, uint32_t nsamples,
                   void *buf, size_t size, const char **why);

/* Pictures from the one at audio_us on */
void video_bcm_start(int64_t audio_us);

/* Every tick, with the audio clock. false once the last picture is out,
 * or when the BCM failed: video_bcm_failed() tells which. */
bool video_bcm_tick(int64_t audio_us);
bool video_bcm_failed(void);
/* After a failure: the chip booted again and the session opened at
 * audio_us, the audio playing on meanwhile. 0, or -1 if it did not come
 * back. */
int video_bcm_recover(int64_t audio_us);
/* Whether the chip has put a picture of this session on screen */
bool video_bcm_shown(void);

void video_bcm_pause(bool paused);
void video_bcm_seek(int64_t target_us);

/* For a menu: the session closed and the panel lent to the LCD driver,
 * then taken back and a session opened again at audio_us. 0, or < 0 with
 * *why set: the caller then ends the video. */
void video_bcm_lend(void);
int video_bcm_take_back(int64_t audio_us, const char **why);

/* The OSD: rows rows of RGB565, the panel's width, shown over the picture
 * from row top until the next call; NULL takes it away. The strip must
 * stay as it is while shown: a new session puts it up again. */
void video_bcm_overlay(const uint16_t *strip, uint32_t top, uint32_t rows);


/* How the session went, one line for the Video log */
void video_bcm_summary(char *buf, size_t size);

/* Ends the session and gives the display back to the LCD driver */
void video_bcm_close(void);

#endif /* _VIDEO_BCM_H_ */
