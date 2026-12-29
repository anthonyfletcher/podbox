/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The carousel's covers drawn by the iPod Video's BCM2722. Opening the
 * carousel starts our image (/.rockbox/bcmcfb.bin) under Apple's screen,
 * warm and unseen, as does a video's end under the video's, and it stays
 * until the panel next sleeps. While it is
 * resident, each 3D frame goes to it as a struct pf_scene (carousel_core.c),
 * and it draws the frame's cover rows into the frame the LCD driver
 * updates, so the ARM sends no cover pixels; the rest of the screen is the
 * ARM's as ever. The stock motion goes up whole instead, as it starts and
 * whenever a cover it shows changes, and the chip draws its frames itself
 * at each panel refresh, whatever the ARM is busy with. Covers go up to the
 * image's slots before a frame shows them, the least recently shown giving
 * way. The image's side is bcmfw/cfb/ (CMD_CFB's LIVE ops).
 *
 * Without the file, or after a takeover fails, the ARM draws as it does on
 * every other player, until the next start.
 *
 * Parts: the image's interface; the takeover; the session; the slots and
 * the frame.
 ****************************************************************************/

#include "config.h"
#include "kernel.h"
#include "lcd.h"
#include "lcd-colour.h"
#include "file.h"
#include "rbpaths.h"
#include "bcm-video.h"
#include "draw/bmp.h"
#include "screens/covers/carousel_bcm.h"

/* ---- The image's interface (bcmfw/cfb, config.h BCMFW_CFB_*) ----------- */

#define BCM_CMD(x)      ((~(uint32_t)(x) << 16) | (uint32_t)(x))
#define CMD_CLOCK       0x41
#define CMD_CFB         0x45
#define MB_CLOCK_REQ    0x168
#define CLOCK_REQ_MAGIC 0x434C4B00
#define CLOCK_FAST      0x1

#define CFB_COVERS_AT   0x010000
#define CFB_SLOTS       20
#define CFB_SIDE        128
#define CFB_SLOT_BYTES  (4 + CFB_SIDE * CFB_SIDE * 2)
#define CFB_PARAM       0x106000
#define CFB_SCENE_AT    0x106100
#define P_OP            0
#define P_GEOM          6
#define P_STATE         7
#define P_COLOUR        28
#define CFB_MAGIC       0x43460000
#define CFB_LIVE_BEGIN  2
#define CFB_LIVE_FRAME  3
#define CFB_LIVE_MOTION 4
#define CFB_ST_DONE     0x43460002
#define CFB_CMD_MS      200

static int wr32(uint32_t addr, uint32_t v)
{
    return bcm_video_resident_wr(addr, (const uint16_t *)&v, 2);
}

/* An op of CMD_CFB, and the state word it leaves */
static int cfb_op(uint32_t op, uint32_t *state)
{
    if (wr32(CFB_PARAM + 4 * P_OP, CFB_MAGIC | op) < 0 ||
        bcm_video_resident_command(BCM_CMD(CMD_CFB), CFB_CMD_MS) < 0)
        return -1;
    return bcm_video_resident_rd(CFB_PARAM + 4 * P_STATE, state);
}

static int set_clock(bool fast)
{
    if (wr32(MB_CLOCK_REQ, CLOCK_REQ_MAGIC | (fast ? CLOCK_FAST : 0)) < 0)
        return -1;
    return bcm_video_resident_command(BCM_CMD(CMD_CLOCK), 1000);
}

/* ---- The takeover ------------------------------------------------------ */

#define CFB_IMAGE       ROCKBOX_DIR "/bcmcfb.bin"
#define CFB_IMAGE_MAX   0x8000

static uint32_t image[CFB_IMAGE_MAX / 4];
static off_t image_bytes;           /* 0 until read */
static bool enabled = true;
static struct carousel_bcm_stats stats;

/* The image, padded to whole words, read once */
static bool read_image(void)
{
    int fd;
    off_t n;

    if (image_bytes || stats.no_image)
        return image_bytes != 0;
    fd = open(CFB_IMAGE, O_RDONLY);
    n = fd < 0 ? 0 : ffilesize(fd);
    if (n < 0x200 || n > CFB_IMAGE_MAX - 3 || read(fd, image, n) != n)
        n = 0;
    if (fd >= 0)
        close(fd);
    while (n & 3)
        ((char *)image)[n++] = 0;
    image_bytes = n;
    stats.no_image = n == 0;
    return n != 0;
}

/* The image resident, taking the screen over unless it is already: false
 * if it is not. One failed takeover, whose way back is Apple's cold start
 * and a flash, is the last until the next start. */
static bool take_over(void)
{
    unsigned long t0;

    if (bcm_video_is_resident())
        return true;
    if (!enabled || stats.fails || !read_image())
        return false;
    t0 = USEC_TIMER;
    if (bcm_video_reside(image, image_bytes) == 0)
        stats.takes++;
    else
        stats.fails++;
    stats.last_us = USEC_TIMER - t0;
    return bcm_video_is_resident();
}

void carousel_bcm_set_enabled(bool on)
{
    enabled = on;
}

bool carousel_bcm_enabled(void)
{
    return enabled;
}

const struct carousel_bcm_stats *carousel_bcm_stats(void)
{
    return &stats;
}

/* ---- The session ------------------------------------------------------- */

static uint32_t scene_magic;
static bool live;           /* the image answered and runs at 150 MHz */
static bool given_up;       /* refused or failed: the ARM draws until closed */
static bool moving;         /* a motion was sent, and may still run */

static struct
{
    int key;                /* album, CAROUSEL_BCM_EMPTY, or SLOT_FREE */
    unsigned long shown;    /* the frame that last showed it */
} slot[CFB_SLOTS];
#define SLOT_FREE       (-3)
static unsigned long frame_no;

void carousel_bcm_forget(void)
{
    int i;

    for (i = 0; i < CFB_SLOTS; i++)
    {
        slot[i].key = SLOT_FREE;
        slot[i].shown = 0;
    }
}

/* The image asked for the scene's magic and set fast; false, and given up,
 * if it answers otherwise */
static bool start(void)
{
    uint32_t st = 0;

    carousel_bcm_forget();
    if (!bcm_video_resident_begin())
        return false;
    live = cfb_op(CFB_LIVE_BEGIN, &st) == 0 && st == scene_magic &&
           set_clock(true) == 0;
    moving = false;
    bcm_video_resident_end();
    given_up = !live;
    return live;
}

void carousel_bcm_open(uint32_t magic)
{
    scene_magic = magic;
    live = given_up = false;
    if (take_over())
        start();
}

void carousel_bcm_close(void)
{
    if (live && bcm_video_resident_begin())
    {
        set_clock(false);
        bcm_video_resident_end();
    }
    live = false;
}

bool carousel_bcm_can_take_over(void)
{
    return enabled && !stats.fails && read_image();
}

void carousel_bcm_after_video(void)
{
    unsigned long t0;

    live = false;
    if (!carousel_bcm_can_take_over())
    {
        bcm_video_release();
        return;
    }
    t0 = USEC_TIMER;
    if (bcm_video_hand_over(image, image_bytes) == 0)
        stats.takes++;
    else
        stats.fails++;
    stats.last_us = USEC_TIMER - t0;
}

/* ---- The slots and the frame ------------------------------------------- */

bool carousel_bcm_frame_begin(void)
{
    if (given_up || !enabled || !lcd_active())
        return false;
    /* the panel slept since, and woke on Apple's vmcs: taken over again */
    if (!bcm_video_is_resident())
    {
        live = false;
        if (!take_over())
            return false;
    }
    if (!live && !start())
        return false;
    if (!bcm_video_resident_begin())
        return false;
    frame_no++;
    return true;
}

int carousel_bcm_slot(int key, const struct dim *bmp)
{
    int i, best = -1;

    for (i = 0; i < CFB_SLOTS; i++)
        if (slot[i].key == key)
        {
            slot[i].shown = frame_no;
            return i;
        }
    if (bmp->width <= 0 || bmp->width > CFB_SIDE || bmp->height <= 0 ||
        bmp->height > CFB_SIDE)
        return -1;
    /* the least recently shown, never one this frame shows */
    for (i = 0; i < CFB_SLOTS; i++)
        if (slot[i].shown != frame_no &&
            (best < 0 || slot[i].shown < slot[best].shown))
            best = i;
    if (best < 0)
        return -1;
    slot[best].key = SLOT_FREE;
    if (bcm_video_resident_wr(CFB_COVERS_AT + best * CFB_SLOT_BYTES,
                              (const uint16_t *)bmp,
                              2 + bmp->width * bmp->height) < 0)
        return -1;
    slot[best].key = key;
    slot[best].shown = frame_no;
    return best;
}

bool carousel_bcm_frame_end(bool ok, enum carousel_bcm_send what,
                            const void *data, size_t bytes, int vp_y)
{
    uint32_t st = 0;
    bool tried = ok && what != CAROUSEL_BCM_NOTHING;

    if (tried)
    {
        /* the chip puts its band in the screen's colour mode, as the
         * drivers put the ARM's pixels */
        ok = bcm_video_resident_wr(CFB_SCENE_AT, data, bytes / 2) == 0 &&
             wr32(CFB_PARAM + 4 * P_GEOM, vp_y) == 0 &&
             wr32(CFB_PARAM + 4 * P_COLOUR, lcd_colour) == 0 &&
             cfb_op(what == CAROUSEL_BCM_MOTION ? CFB_LIVE_MOTION
                                                : CFB_LIVE_FRAME, &st) == 0 &&
             st == CFB_ST_DONE;
        moving = ok && what == CAROUSEL_BCM_MOTION;
    }
    bcm_video_resident_end();
    /* a frame refused is a fault: no more tries until the carousel reopens,
     * unless the image simply went (the panel asleep). Covers that would not
     * fit the slots are only this frame's. */
    if (tried && !ok && bcm_video_is_resident() && lcd_active())
        given_up = true;
    return ok;
}

void carousel_bcm_stop(void)
{
    uint32_t st;

    if (!moving || !bcm_video_resident_begin())
        return;
    cfb_op(CFB_LIVE_BEGIN, &st);    /* which stops a motion */
    bcm_video_resident_end();
    moving = false;
}
