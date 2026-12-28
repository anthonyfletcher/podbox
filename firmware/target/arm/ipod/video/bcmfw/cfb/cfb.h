/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The carousel bench's renderer: the carousel's 3D view, built from the
 * carousel's own core as the players build it, under the stock motion, over
 * CFB_COVERS covers; and the live carousel's, which draws the frames the
 * player sets out. No hardware here, so the host test compiles the same
 * file and its frames' checksums must match the chip's.
 ****************************************************************************/

#ifndef BCMFW_CFB_H
#define BCMFW_CFB_H

#include <stdint.h>

#define CFB_W           320
#define CFB_H           240
#define CFB_SIDE        128         /* a cover's largest edge */
#define CFB_COVERS      20          /* album n shows slot n % CFB_COVERS */
/* A slot: width and height as two int16, then up to CFB_SIDE x CFB_SIDE
 * RGB565 pixels column-major, as the art cache's coverflow thumbnails */
#define CFB_SLOT_BYTES  (4 + CFB_SIDE * CFB_SIDE * 2)
#define CFB_ALBUMS      1000
#define CFB_START       500         /* the album selected at rest */

/* cfb_frame() flags */
#define CFB_AA          0x1         /* smoothed top and bottom cover edges */
#define CFB_HALF        0x2         /* half-width columns, as the 5G scrolls */
#define CFB_KEEP        0x4         /* CMD_CFB: draw the covers already in
                                       the slots, as the host left them */

struct cfb_stats
{
    uint32_t pixels;                /* cover pixels written */
    uint32_t slides;                /* slides with a column drawn */
};

/* covers: CFB_COVERS slots of CFB_SLOT_BYTES, filled with numbered covers
 * unless keep. The covers' rows start vp_y rows down, draw_h rows of covers
 * and reflection (the reflection reflect rows of it). */
void cfb_init(void *covers, int vp_y, int draw_h, int reflect, int keep);
/* The status bar, background and caption bar a frame never redraws */
void cfb_paint_static(uint16_t *fb);
/* The rows each frame writes, for the panel */
void cfb_band(int *y, int *h);

/* Every cover at its slot around album, and the wheel's target with it */
void cfb_rest(int album);
/* A wheel click forward at now_us: the target moves a cover unless it is
 * already as far ahead of the middle as the carousel lets it run. 1 if it
 * moved. */
int cfb_click(uint32_t now_us);

/* One frame of the covers as they stand at now_us, into fb (320x240).
 * Returns the album nearest the middle, the one a caption names. */
int cfb_frame(uint32_t now_us, uint16_t *fb, int flags,
              struct cfb_stats *st);
uint32_t cfb_crc(const uint16_t *fb);

/* The live carousel: the scene's magic (PF_SCENE_MAGIC), which the player
 * checks before it sends a scene */
uint32_t cfb_scene_magic(void);
/* A frame of the player's carousel, a struct pf_scene (carousel_core.c),
 * into fb with the viewport from row vp_y: the scene's band cleared and its
 * covers drawn from the slots, as the player would draw them. 0 and the
 * band's rows on the screen, or -1 for a scene refused. */
int cfb_live_frame(const void *scene, void *covers, uint16_t *fb, int vp_y,
                   int *y, int *h);
/* The player's stock motion, a struct pf_motion (carousel_core.c), taken up
 * at now_us: its frames then come from cfb_motion_frame() until the covers
 * land. -1 for a motion refused. */
int cfb_motion_start(const void *motion, uint32_t now_us);
/* The motion's frame for t_us into fb with the viewport from row vp_y, as
 * cfb_live_frame() draws one: 1 if more follow, 0 if the covers have landed
 * in this one, -1 for no motion. */
int cfb_motion_frame(uint32_t t_us, void *covers, uint16_t *fb, int vp_y,
                     int *y, int *h);
void cfb_motion_stop(void);

/* The player's screen colour mode, lcd-colour.h's lcd_colour: 0, or
 * CFB_COLOUR_TINT | green gain << 8 | blue gain, each out of 256, or
 * CFB_COLOUR_MONO */
#define CFB_COLOUR_TINT 0x80000000u
#define CFB_COLOUR_MONO 0x40000000u
/* Rows y to y + h - 1 of fb put in that mode in place, each pixel as the
 * player's own loops send it (lcd_colour_pixel()), bit for bit */
void cfb_colour_rows(uint16_t *fb, int y, int h, uint32_t colour);

#endif /* BCMFW_CFB_H */
