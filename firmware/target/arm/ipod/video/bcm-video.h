/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The BCM2722 for a video: ProkBox5g's VideoCore image in place of Apple's
 * vmcs for as long as one video plays, and a host port that never waits
 * without a deadline. The UI never runs on the image.
 ****************************************************************************/

#ifndef _BCM_VIDEO_H_
#define _BCM_VIDEO_H_

#include <stdbool.h>
#include <stdint.h>

/* TV Out is on or has been since the player started: the BCM stays in TV
 * mode until a restart, and bcm_video_take() refuses */
bool bcm_video_after_tv(void);

/* The panel taken from the LCD driver: no update, tick, sleep or wake
 * touches the BCM until bcm_video_release(). 0, or -1 when the display is
 * off, after TV Out or with no vmcs to come back to. */
int bcm_video_take(void);

/* Whatever runs stops in the stock order, then the image is uploaded and
 * started, and shows the current framebuffer. bytes is a multiple of 4.
 * 0, or < 0 with the BCM powered off. */
int bcm_video_boot(const void *img, uint32_t bytes);

/* One word, or n halfwords from a halfword-aligned source, at a word
 * address. 0, or < 0 when the port gave up. */
int bcm_video_rd(uint32_t addr, uint32_t *val);
int bcm_video_wr(uint32_t addr, uint32_t val);
int bcm_video_wr_block(uint32_t addr, const uint16_t *src, uint32_t n);

/* The image stops (in the stock order if it still answers), and Apple's
 * vmcs is booted again with the panel handed back to the LCD driver. */
void bcm_video_release(void);

#endif /* _BCM_VIDEO_H_ */
