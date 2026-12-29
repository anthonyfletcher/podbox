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
/* The same warm, as bcm_video_reside() starts its image: the screen lit and
 * unchanged through the swap. Cold when that fails. */
int bcm_video_boot_warm(const void *img, uint32_t bytes);

/* One word, or n halfwords from a halfword-aligned source, at a word
 * address. 0, or < 0 when the port gave up. */
int bcm_video_rd(uint32_t addr, uint32_t *val);
int bcm_video_wr(uint32_t addr, uint32_t val);
int bcm_video_wr_block(uint32_t addr, const uint16_t *src, uint32_t n);

/* A BCM_CMD() word that may run for up to ms, its answer polled every
 * 20 ms so the port stays quiet while the image works, or after each call
 * of work() instead, which may use the port itself and must yield. 0, or
 * < 0 on a fault, a dead port or the time running out. */
int bcm_video_command(uint32_t cmd, unsigned ms, void (*work)(void));

/* The image stops (in the stock order if it still answers), and Apple's
 * vmcs is booted again with the panel handed back to the LCD driver. */
void bcm_video_release(void);

/* The image takes over from Apple's vmcs warm, the panel lit and unchanged
 * throughout, and stays: the LCD driver's updates go to it until the panel
 * next sleeps, whose wake boots the vmcs as ever. On a failure the vmcs is
 * booted again, cold. 0 if the image now draws the screen. */
int bcm_video_reside(const void *img, uint32_t bytes);
/* The same in place of bcm_video_release(), from a bcm_video_take() */
int bcm_video_hand_over(const void *img, uint32_t bytes);
bool bcm_video_is_resident(void);
/* Calls to the resident image, between the LCD driver's own updates. Each
 * goes in a window: bcm_video_resident_begin(), false (nothing held) once
 * the image is no longer resident or the panel sleeps, may wait for the
 * port; nothing inside the window yields but a command's wait for its
 * answer; bcm_video_resident_end() lets the LCD driver go on. Inside: a
 * word read, n halfwords written, a command and its answer. */
bool bcm_video_resident_begin(void);
void bcm_video_resident_end(void);
int bcm_video_resident_rd(uint32_t addr, uint32_t *val);
int bcm_video_resident_wr(uint32_t addr, const uint16_t *src, uint32_t n);
int bcm_video_resident_command(uint32_t cmd, unsigned ms);

/* The last bcm_video_boot()'s or bcm_video_release()'s phases, in us: what
 * ran stopping (its commands), the power held off, the bootstrap, the
 * upload, the start to ready, the panel's power-on with the first frame,
 * and (release) Apple's vmcs booted to its first frame. */
enum
{
    BCM_VIDEO_T_STOP, BCM_VIDEO_T_OFF, BCM_VIDEO_T_BOOTSTRAP,
    BCM_VIDEO_T_UPLOAD, BCM_VIDEO_T_START, BCM_VIDEO_T_PANEL,
    BCM_VIDEO_T_VMCS, BCM_VIDEO_T_N
};
void bcm_video_swap_times(unsigned long t[BCM_VIDEO_T_N]);
/* How long the power stays off before the next power-up; 0 for the
 * default, 100 ms. Apple's driver holds it 50 ms. */
void bcm_video_set_off_ms(unsigned ms);
/* How long after power-up the bootstrap starts, then polling the boot ROM
 * for up to 100 ms; 0 for the default, a fixed 50 ms */
void bcm_video_set_settle_us(unsigned us);
/* Trial: the next bcm_video_boot() keeps the backlight on and the panel
 * awake (no sleep command) through the power cut, and starts the image
 * warm: no reset pulse, no power-on script, the screen sent again as it
 * stands. Whether the panel survives the cut is what the trial shows. */
void bcm_video_set_warm(bool on);
/* The last image's info word (0x1E8): 0x0800 set if it started warm */
uint32_t bcm_video_info(void);

#endif /* _BCM_VIDEO_H_ */
