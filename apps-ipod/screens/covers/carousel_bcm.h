/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to carousel_bcm.c: the carousel's covers drawn by the iPod
 * Video's BCM2722 while our image is resident.
 ****************************************************************************/

#ifndef CAROUSEL_BCM_H
#define CAROUSEL_BCM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct dim;

/* The key of the cover a slide shows while its own is not loaded */
#define CAROUSEL_BCM_EMPTY  (-2)

/* The carousel opens and closes. Opening takes the screen over first,
 * warm, with /.rockbox/bcmcfb.bin, read the first time; `magic` is the
 * scene's (PF_SCENE_MAGIC), which the image must answer with. */
void carousel_bcm_open(uint32_t magic);
void carousel_bcm_close(void);
/* In place of bcm_video_release() when a video ends: the image resident,
 * taking over warm from the video's, or Apple's vmcs cold where it cannot */
void carousel_bcm_after_video(void);
/* Whether it will try to: on, the image readable, and no takeover failed */
bool carousel_bcm_can_take_over(void);
/* Every slot's cover dropped: the covers' pixels changed */
void carousel_bcm_forget(void);

/* What a frame sends: a struct pf_scene, which the chip draws; a struct
 * pf_motion, whose frames it draws on its own clock until the covers land;
 * or nothing, the motion it has still running */
enum carousel_bcm_send
{
    CAROUSEL_BCM_NOTHING,
    CAROUSEL_BCM_SCENE,
    CAROUSEL_BCM_MOTION,
};

/* A frame, in three calls: carousel_bcm_frame_begin(), false if the chip
 * cannot draw it; then nothing that yields, and carousel_bcm_slot() for each
 * cover the frame shows, which uploads it unless a slot has it already: the
 * slot, or -1; then carousel_bcm_frame_end() with what to send, its slots
 * filled, which ends the frame whether or not `ok`, and says whether the
 * chip has it. */
bool carousel_bcm_frame_begin(void);
int carousel_bcm_slot(int key, const struct dim *bmp);
bool carousel_bcm_frame_end(bool ok, enum carousel_bcm_send what,
                            const void *data, size_t bytes, int vp_y);
/* A motion the chip has running stopped, before the ARM draws the covers
 * itself */
void carousel_bcm_stop(void);

/* For Debug > BCM carousel bench: the takeover on or off (on from each
 * start), and how it has gone */
struct carousel_bcm_stats
{
    int takes, fails;
    unsigned long last_us;          /* the last takeover's time */
    bool no_image;                  /* bcmcfb.bin missing or unreadable */
};
void carousel_bcm_set_enabled(bool on);
bool carousel_bcm_enabled(void);
const struct carousel_bcm_stats *carousel_bcm_stats(void);

#endif /* CAROUSEL_BCM_H */
