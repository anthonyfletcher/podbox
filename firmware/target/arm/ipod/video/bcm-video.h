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

/* The panel taken from the LCD driver: no update, tick, sleep or wake
 * touches the BCM until bcm_video_release(). 0, or -1 when the display is
 * off, the TV is on or there is no vmcs to come back to. */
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

/* The panel lent back to the LCD driver with the image still running, for
 * a menu over a video: the image draws the driver's updates as the vmcs
 * would. bcm_video_take() takes it back; bcm_video_running() then says
 * whether the image survived (a backlight sleep meanwhile boots the vmcs
 * again) or must be booted again. */
void bcm_video_lend(void);
bool bcm_video_running(void);

/* The image stops (in the stock order if it still answers), and Apple's
 * vmcs is booted again with the panel handed back to the LCD driver. */
void bcm_video_release(void);

#endif /* _BCM_VIDEO_H_ */
