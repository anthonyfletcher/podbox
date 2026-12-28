/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The BCM carousel bench (iPod Video): the carousel's 3D view drawn by the
 * BCM2722 instead of the ARM, to measure what it would cost there.
 * /.rockbox/bcmcfb.bin replaces Apple's vmcs for the run, as a video's image
 * does, at 150 MHz, and each case below scrolls a click every CLICK_MS for
 * RUN_MS with the frames on the panel as it goes. The last case draws the
 * player's own covers from the art cache, uploaded first, while the ARM
 * keeps uploading more and sends a caption for the middle album and a clock
 * for the status bar, drawn with its own fonts, as a shipping carousel
 * would. Apple's vmcs comes back at the end, and the numbers are shown and
 * appended to /.rockbox/logs/bcm_carousel.log, with how long the swap took
 * each way.
 *
 * Select runs instead the warm takeover sweep: five takeovers of Apple's
 * screen by the image with the panel kept awake, each shorter than the
 * last, the last with the backlight off through the switch, for the owner
 * to say which blink is least visible. Long Select runs the cases.
 *
 * Turning the wheel switches the chip-drawn carousel (carousel_bcm.c) off
 * and on again, until the next start, and the page shows how its takeovers
 * have gone.
 *
 * The cases with the numbered covers also checksum two frames, the covers
 * at rest and partway into a scroll, against the frames the renderer draws
 * on a PC: "checks ok" says the chip drew the carousel's pixels.
 *
 * Parts, in order:
 *   - the image's interface (cfb/ in the bcmfw directory)
 *   - the player's covers, and the ARM's work during the last case
 *   - a run of every case, and the warm takeover sweep
 *   - the page and the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"   /* strcasecmp */
#include "config.h"
#include "lcd.h"
#include "font.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "timefuncs.h"
#include "core_alloc.h"
#include "backlight.h"
#include "backlight-target.h"  /* _backlight_led_off/on */
#include "powermgmt.h"
#include "rbpaths.h"
#include "bcm-video.h"
#include "input/action.h"
#include "system/shutdown.h"   /* default_event_handler */
#include "system/library_files.h"
#include "metadata/art_cache.h"
#include "metadata/art_sizes.h"
#include "screens/system/bcm_carousel_bench.h"
#include "screens/covers/carousel_bcm.h"

#define CFB_IMAGE       ROCKBOX_DIR "/bcmcfb.bin"
#define CFB_IMAGE_MAX   0x10000
#define CFB_LOG         ROCKBOX_DIR "/logs/bcm_carousel.log"
#define COVER_DIR       LIB_ART_DIR "/coverflow"

#define BCM_CMD(x)      ((~(uint32_t)(x) << 16) | (uint32_t)(x))
#define CMD_CLOCK       0x41
#define CMD_CFB         0x45
#define CMD_LCD_UPDATE  BCM_CMD(0)
#define CFB_FRAME_AT    0x0E0000    /* the frame LCD_UPDATE shows */
#define MB_CLOCK_STATE  0x140
#define MB_CLOCK_REQ    0x168
#define CLOCK_REQ_MAGIC 0x434C4B00
#define CLOCK_FAST      0x1

/* The image's memory and parameter block (config.h BCMFW_CFB_*) */
#define CFB_COVERS_AT   0x010000
#define CFB_OVL_AT      0x0B4000
#define CFB_PARAM       0x106000
enum
{
    P_OP, P_MS, P_CHECK_MS, P_CLICK_MS, P_FLAGS, P_SYNC, P_GEOM,
    P_STATE, P_FRAMES, P_US, P_RENDER, P_MAX, P_MIN, P_WAIT, P_IDLE,
    P_LATE, P_PIXELS, P_SLIDES, P_CRC0, P_CRC1, P_INIT, P_TE_PERIOD,
    P_CLICKS, P_BAND, P_MIDDLE, P_OVL, P_OVL_DONE, P_OVLS, P_N
};
#define CFB_MAGIC       0x43460000
#define CFB_RUN         1
#define CFB_ST_DONE     0x43460002
#define CFB_AA          0x1
#define CFB_KEEP        0x4
#define CFB_SLOTS       20
#define CFB_SIDE        128
#define CFB_SLOT_BYTES  (4 + CFB_SIDE * CFB_SIDE * 2)
#define CFB_BG          0x18e4      /* the image's background */

#define RUN_MS          5000
#define CHECK_MS        400
#define CLICK_MS        120
/* Scrim's: covers from row 22, 176 rows of them, a short reflection; the
 * caption below them and the status bar above */
#define VP_Y            22
#define DRAW_H          176
#define GEOM            (VP_Y << 16 | DRAW_H << 8 | 12)
#define CAPTION_Y       (VP_Y + DRAW_H)
#define CAPTION_H       (LCD_HEIGHT - CAPTION_Y)

static const struct
{
    int sync;           /* tearing edges a frame; 0 flat out */
    bool player;        /* the player's covers, with the ARM working */
    const char *name;
} cases[] =
{
    { 0, false, "Flat out" },
    { 2, false, "Every 2nd refresh" },
    { 1, false, "Every refresh" },
    { 1, true,  "Every refresh, own covers, ARM busy" },
};
#define NCASES (int)(sizeof(cases) / sizeof(cases[0]))

/* host_test.c's checksums for the two check frames, edges smoothed */
#define WANT_CRC0       0x5b52aafb
#define WANT_CRC1       0x9bfad640

static struct
{
    bool ran;
    uint32_t p[P_N];
} res[NCASES];

/* Everything timed on the ARM, in us */
static struct
{
    uint32_t clock;
    unsigned long take, boot, release, image;
    int found;                      /* usable covers in the art cache */
    int bulk;                       /* covers uploaded before the last case */
    unsigned long bulk_us, bulk_read_us;
    int live;                       /* covers uploaded during it */
    unsigned long live_us;
    int captions, clocks;           /* overlays sent */
    unsigned long ovl_us;           /* drawing and uploading them */
    unsigned long lat_sum, lat_max; /* middle seen changing to caption shown */
    unsigned long ph[2][BCM_VIDEO_T_N];     /* swap phases, in and out */
} arm;

static const char *failed;

/* ---- The player's covers, and the ARM's work --------------------------- */

#define MAX_FILES 64
static char names[MAX_FILES][16];   /* "xxxxxxxx.aat" */
static int nnames;
static uint16_t *cover;             /* CFB_SIDE x CFB_SIDE, the image's buffer */

static void list_covers(void)
{
    DIR *dir = opendir(COVER_DIR);
    struct dirent *e;

    nnames = 0;
    if (!dir)
        return;
    while (nnames < MAX_FILES && (e = readdir(dir)) != NULL)
    {
        size_t n = strlen(e->d_name);

        if (n > 4 && n < sizeof(names[0]) &&
            !strcasecmp(e->d_name + n - 4, ".aat"))
            strcpy(names[nnames++], e->d_name);
    }
    closedir(dir);
}

/* One cover into `cover`: its width and height, 0 when it is not one the
 * image can take (column-major, no bigger than a slot) */
static int read_cover(int k, int *w, int *h)
{
    static char path[MAX_PATH]; /* off the UI thread's stack */
    struct art_cache_header hdr;
    int fd, ok = 0;

    snprintf(path, sizeof(path), COVER_DIR "/%s", names[k]);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    if (read(fd, &hdr, sizeof(hdr)) == (ssize_t)sizeof(hdr) &&
        hdr.magic == ART_CACHE_MAGIC &&
        hdr.version == ART_CACHE_FORMAT_VERSION &&
        hdr.layout == AA_COLUMNS && hdr.width && hdr.height &&
        hdr.width <= CFB_SIDE && hdr.height <= CFB_SIDE &&
        !((hdr.width * hdr.height) & 1))
    {
        ssize_t n = 2 * hdr.width * hdr.height;

        ok = read(fd, cover, n) == n;
        *w = hdr.width;
        *h = hdr.height;
    }
    close(fd);
    return ok;
}

/* `cover` into slot s, timed into *us */
static int upload_cover(int s, int w, int h, unsigned long *us)
{
    uint32_t at = CFB_COVERS_AT + s * CFB_SLOT_BYTES;
    unsigned long t0 = USEC_TIMER;
    int rc = bcm_video_wr(at, (uint32_t)w | (uint32_t)h << 16);

    if (rc == 0)
        rc = bcm_video_wr_block(at + 4, cover, w * h);
    *us += USEC_TIMER - t0;
    return rc;
}

static int bulk_upload(void)
{
    int k, w, h;
    unsigned long t0;

    arm.found = arm.bulk = 0;
    for (k = 0; k < nnames && arm.bulk < CFB_SLOTS; k++)
    {
        t0 = USEC_TIMER;
        if (!read_cover(k, &w, &h))
            continue;
        arm.bulk_read_us += USEC_TIMER - t0;
        if (upload_cover(arm.bulk, w, h, &arm.bulk_us) < 0)
            return -1;
        arm.bulk++;
    }
    arm.found = arm.bulk;
    return 0;
}

/* Rows of the ARM's framebuffer into the image's overlay strip, then shown
 * at the same rows */
static uint32_t ovl_seq;

static int send_overlay(int row, int rows)
{
    int y, rc = 0;

    for (y = 0; y < rows && rc == 0; y++)
        rc = bcm_video_wr_block(CFB_OVL_AT + y * LCD_WIDTH * 2,
                                FBADDR(0, row + y), LCD_WIDTH);
    if (rc == 0)
        rc = bcm_video_wr(CFB_PARAM + 4 * P_OVL,
                          ++ovl_seq << 16 | row << 8 | rows);
    return rc;
}

static void text_band(int row, int rows, const char *a, const char *b)
{
    int w, h, y = row + 4;

    lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(CFB_BG);
    lcd_fillrect(0, row, LCD_WIDTH, rows);
    lcd_set_foreground(LCD_WHITE);
    lcd_set_background(CFB_BG);
    lcd_setfont(FONT_UI);
    lcd_getstringsize(a, &w, &h);
    lcd_putsxy((LCD_WIDTH - w) / 2, y, a);
    if (b)
    {
        y += h;
        lcd_getstringsize(b, &w, &h);
        if (y + h <= row + rows)
            lcd_putsxy((LCD_WIDTH - w) / 2, y, b);
    }
}

/* Between the image's polls in the last case: a caption whenever the
 * middle album changes, the clock once a second, and otherwise the next
 * cover, each only once the image has shown the overlay before it */
static int work_next, work_middle;
static unsigned long work_seen;     /* when the middle was seen changing */
static long work_second;

static void work(void)
{
    uint32_t frames, done, middle;
    unsigned long t0;
    char buf[32];
    int w, h;

    if (bcm_video_rd(CFB_PARAM + 4 * P_FRAMES, &frames) < 0 || !frames ||
        bcm_video_rd(CFB_PARAM + 4 * P_OVL_DONE, &done) < 0)
        goto out;
    if (done != ovl_seq)
        goto out;
    if (work_seen)
    {
        unsigned long lat = USEC_TIMER - work_seen;

        arm.lat_sum += lat;
        if (lat > arm.lat_max)
            arm.lat_max = lat;
        work_seen = 0;
    }
    if (bcm_video_rd(CFB_PARAM + 4 * P_MIDDLE, &middle) < 0)
        goto out;
    if ((int)middle != work_middle)
    {
        work_seen = t0 = USEC_TIMER;
        work_middle = middle;
        snprintf(buf, sizeof(buf), "Album %d", (int)middle);
        text_band(CAPTION_Y, CAPTION_H, buf, "drawn by the ARM");
        send_overlay(CAPTION_Y, CAPTION_H);
        arm.ovl_us += USEC_TIMER - t0;
        arm.captions++;
        goto out;
    }
    if (current_tick / HZ != work_second)
    {
        struct tm *tm = get_time();

        t0 = USEC_TIMER;
        work_second = current_tick / HZ;
        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", tm->tm_hour,
                 tm->tm_min, tm->tm_sec);
        text_band(0, VP_Y, buf, NULL);
        send_overlay(0, VP_Y);
        arm.ovl_us += USEC_TIMER - t0;
        arm.clocks++;
        goto out;
    }
    if (nnames && read_cover(work_next % nnames, &w, &h) &&
        upload_cover(work_next % CFB_SLOTS, w, h, &arm.live_us) == 0)
        arm.live++;
    work_next++;
out:
    yield();
}

/* ---- A run ------------------------------------------------------------- */

static int run_case(int i)
{
    uint32_t words[P_STATE] = { CFB_MAGIC | CFB_RUN, RUN_MS, CHECK_MS,
                                CLICK_MS, CFB_AA, 0, GEOM };
    uint32_t k;

    backlight_on();
    reset_poweroff_timer();
    words[P_SYNC] = cases[i].sync;
    if (cases[i].player)
    {
        if (bulk_upload() < 0)
            return -1;
        if (arm.found)
            words[P_FLAGS] |= CFB_KEEP;
        work_next = arm.found;
        work_middle = -1;
        work_seen = 0;
        work_second = -1;
        ovl_seq = 0;
    }
    for (k = 0; k < P_STATE; k++)
        if (bcm_video_wr(CFB_PARAM + 4 * k, words[k]) < 0)
            return -1;
    if (bcm_video_command(BCM_CMD(CMD_CFB), RUN_MS + 10000,
                          cases[i].player ? work : NULL) < 0)
        return -1;
    for (k = P_STATE; k < P_N; k++)
        if (bcm_video_rd(CFB_PARAM + 4 * k, &res[i].p[k]) < 0)
            return -1;
    res[i].ran = res[i].p[P_STATE] == CFB_ST_DONE;
    return res[i].ran ? 0 : -1;
}

/* The image into its buffer, padded to whole words: its length, or 0 */
static off_t load_image(void *img)
{
    int fd = open(CFB_IMAGE, O_RDONLY);
    off_t n;

    if (fd < 0)
        return 0;
    n = ffilesize(fd);
    if (n < 0x200 || n > CFB_IMAGE_MAX - 3 || read(fd, img, n) != n)
        n = 0;
    close(fd);
    while (n & 3)
        ((char *)img)[n++] = 0;
    return n;
}

/* The warm takeover sweep: each round a screen drawn through Apple's vmcs,
 * then our image started under it with the panel kept awake through the
 * power cut and the screen sent again unchanged, then a screen of the
 * image's saying so, and the cold release. The first three rounds shorten
 * the cut; the fourth the wait after power-up, with the shortest cut that
 * started warm; the fifth keeps the backlight off through the switch. */
#define NROUNDS 5

static struct
{
    unsigned off_ms, settle_us;     /* settle 0: the stock 50 ms */
    bool dark;
    bool warm;                      /* started, and warm */
    uint32_t info;
    unsigned long ph[BCM_VIDEO_T_N];
} wr[NROUNDS];

/* The framebuffer through the image */
static int show_frame(void)
{
    if (bcm_video_wr_block(CFB_FRAME_AT, (const uint16_t *)FBADDR(0, 0),
                           LCD_WIDTH * LCD_HEIGHT) < 0)
        return -1;
    return bcm_video_command(CMD_LCD_UPDATE, 1000, NULL);
}

static void warm_round(void *img, int k)
{
    off_t n = load_image(img);
    char a[32], b[48];
    int rc;

    if (n == 0)
        return;
    snprintf(a, sizeof(a), "Round %d of %d: watch", k + 1, NROUNDS);
    snprintf(b, sizeof(b), "cut %u ms, wait %u ms%s", wr[k].off_ms,
             wr[k].settle_us ? wr[k].settle_us / 1000 : 50,
             wr[k].dark ? ", backlight off" : "");
    text_band(0, LCD_HEIGHT, a, b);
    lcd_update();
    sleep(3 * HZ / 2);
    if (bcm_video_take() < 0)
        return;
    bcm_video_set_off_ms(wr[k].off_ms);
    bcm_video_set_settle_us(wr[k].settle_us);
    bcm_video_set_warm(true);
    if (wr[k].dark)
        _backlight_led_off();
    rc = bcm_video_boot(img, n);
    if (wr[k].dark)
        _backlight_led_on();
    bcm_video_swap_times(wr[k].ph);
    if (rc == 0)
    {
        wr[k].info = bcm_video_info();
        wr[k].warm = (wr[k].info & 0x0800) != 0;
        sleep(3 * HZ / 2);      /* the same screen, now the image's */
        snprintf(a, sizeof(a), "Round %d done", k + 1);
        text_band(0, LCD_HEIGHT, a, "the usual flicker next");
        show_frame();
        sleep(HZ);
    }
    bcm_video_set_warm(false);
    bcm_video_set_settle_us(0);
    bcm_video_release();
    bcm_video_set_off_ms(0);
}

static void run_sweep(void)
{
    static const unsigned cuts[3] = { 50, 10, 2 };
    int handle, k, best = -1;
    void *img;

    memset(res, 0, sizeof(res));
    memset(&arm, 0, sizeof(arm));
    memset(wr, 0, sizeof(wr));
    failed = "No " CFB_IMAGE;
    handle = core_alloc_ex(CFB_IMAGE_MAX, &buflib_ops_locked);
    if (handle < 0)
        return;
    img = core_get_data(handle);
    failed = load_image(img) == 0 ? "No " CFB_IMAGE
             : bcm_video_after_tv() ? "Restart after TV Out" : NULL;
    for (k = 0; k < NROUNDS && !failed; k++)
    {
        wr[k].off_ms = k < 3 ? cuts[k] : best >= 0 ? cuts[best] : 50;
        wr[k].settle_us = k == 3 || (k == 4 && wr[3].warm) ? 1000 : 0;
        wr[k].dark = k == 4;
        backlight_on();
        reset_poweroff_timer();
        warm_round(img, k);
        if (k < 3 && wr[k].warm)
            best = k;
    }
    core_free(handle);
}

static void run_all(void)
{
    int handle, i;
    off_t n;
    void *img;
    unsigned long t0;

    memset(res, 0, sizeof(res));
    memset(&arm, 0, sizeof(arm));
    failed = "No " CFB_IMAGE;
    handle = core_alloc_ex(CFB_IMAGE_MAX, &buflib_ops_locked);
    if (handle < 0)
        return;
    img = core_get_data(handle);
    n = load_image(img);
    if (n == 0)
    {
        core_free(handle);
        return;
    }
    arm.image = n;
    list_covers();

    failed = bcm_video_after_tv() ? "Restart after TV Out" : "Display busy";
    t0 = USEC_TIMER;
    if (bcm_video_take() == 0)
    {
        arm.take = USEC_TIMER - t0;
        failed = "Image did not start";
        t0 = USEC_TIMER;
        if (bcm_video_boot(img, n) == 0)
        {
            arm.boot = USEC_TIMER - t0;
            bcm_video_swap_times(arm.ph[0]);
            /* the image is running: its buffer holds a cover from here */
            cover = img;
            failed = "Clock not set";
            if (bcm_video_wr(MB_CLOCK_REQ, CLOCK_REQ_MAGIC | CLOCK_FAST) == 0
                && bcm_video_command(BCM_CMD(CMD_CLOCK), 1000, NULL) == 0
                && bcm_video_rd(MB_CLOCK_STATE, &arm.clock) == 0)
            {
                failed = NULL;
                for (i = 0; i < NCASES && !failed; i++)
                    if (run_case(i) < 0)
                        failed = "A case did not finish";
            }
        }
        t0 = USEC_TIMER;
        bcm_video_release();
        arm.release = USEC_TIMER - t0;
        bcm_video_swap_times(arm.ph[1]);
    }
    core_free(handle);
}

/* ---- The page and the screen ------------------------------------------- */

/* tenths of a unit: q / d to one decimal */
static unsigned tenths(uint32_t q, uint32_t d)
{
    return d ? (unsigned)(((uint64_t)q * 10 + d / 2) / d) : 0;
}

#define T(q, d) tenths(q, d) / 10, tenths(q, d) % 10

static const char *checks(int i)
{
    if (cases[i].player && arm.found)
        return "n/a";
    return res[i].p[P_CRC0] == WANT_CRC0 && res[i].p[P_CRC1] == WANT_CRC1
           ? "ok" : "FAIL";
}

/* KB a second, for bytes in us */
static unsigned long kbps(unsigned long bytes, unsigned long us)
{
    return us ? (unsigned long)((uint64_t)bytes * 1000000 / 1024 / us) : 0;
}

static void write_log(void)
{
    int fd = open(CFB_LOG, O_WRONLY | O_CREAT | O_APPEND, 0666);
    int i, k;

    if (fd < 0)
        return;
    if (wr[0].off_ms)
    {
        fdprintf(fd, "BCM carousel bench 5: warm takeover sweep%s%s\n",
                 failed ? "; " : "", failed ? failed : "");
        for (i = 0; i < NROUNDS; i++)
        {
            fdprintf(fd, "round %d: cut %u ms, settle %u us%s, info %08lx "
                     "(%s); stop off bootstrap upload start panel us:",
                     i + 1, wr[i].off_ms, wr[i].settle_us,
                     wr[i].dark ? ", backlight off" : "",
                     (unsigned long)wr[i].info,
                     wr[i].warm ? "started warm" : "NOT warm");
            for (k = 0; k < BCM_VIDEO_T_VMCS; k++)
                fdprintf(fd, " %lu", wr[i].ph[k]);
            fdprintf(fd, "\n");
        }
        close(fd);
        return;
    }
    fdprintf(fd, "BCM carousel bench 5: %d ms a case, a click every %d ms, "
             "clock %08lx%s%s\n", RUN_MS, CLICK_MS, (unsigned long)arm.clock,
             failed ? "; " : "", failed ? failed : "");
    fdprintf(fd, "swap: image %lu B, take %lu us, boot %lu us, release %lu us\n",
             arm.image, arm.take, arm.boot, arm.release);
    for (i = 0; i < 2; i++)
    {
        fdprintf(fd, "swap %s (stop off bootstrap upload start "
                 "panel vmcs, us):", i & 1 ? "out" : "in");
        for (k = 0; k < BCM_VIDEO_T_N; k++)
            fdprintf(fd, " %lu", arm.ph[i][k]);
        fdprintf(fd, "\n");
    }
    fdprintf(fd, "covers: %d files, %d uploaded in %lu us (read %lu us); "
             "live %d in %lu us; captions %d, clocks %d, overlays %lu us, "
             "latency sum %lu max %lu us\n", nnames, arm.bulk, arm.bulk_us,
             arm.bulk_read_us, arm.live, arm.live_us, arm.captions,
             arm.clocks, arm.ovl_us, arm.lat_sum, arm.lat_max);
    for (i = 0; i < NCASES; i++)
    {
        if (!res[i].ran)
            continue;
        fdprintf(fd, "%s: checks %s\n", cases[i].name, checks(i));
        for (k = P_STATE; k < P_N; k++)
            fdprintf(fd, " %lu", (unsigned long)res[i].p[k]);
        fdprintf(fd, "\n");
    }
    close(fd);
}

static void draw(void)
{
    int n = 0, i;
    const unsigned long slot = 2 * CFB_SIDE * CFB_SIDE;

    lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(LCD_WHITE);
    lcd_set_background(LCD_BLACK);
    lcd_setfont(FONT_SYSFIXED);
    lcd_clear_display();
    lcd_putsf(0, n++, "BCM carousel bench: %d s a case", RUN_MS / 1000);
    if (!res[0].ran && !wr[0].off_ms && !failed)
    {
        lcd_putsf(0, n++, "Select: warm takeover sweep, ~30 s.");
        lcd_putsf(0, n++, "Long Select: the cases, ~30 s.");
        lcd_putsf(0, n++, "Needs %s", CFB_IMAGE);
    }
    {
        const struct carousel_bcm_stats *cs = carousel_bcm_stats();

        lcd_putsf(0, n++, "Chip carousel: %s (wheel)%s",
                  carousel_bcm_enabled() ? "ON" : "off",
                  cs->no_image ? ", no image" : "");
        lcd_putsf(0, n++, " %d taken, %d failed, last %lu ms; now %s",
                  cs->takes, cs->fails, (cs->last_us + 500) / 1000,
                  bcm_video_is_resident() ? "ours" : "Apple's");
    }
    for (i = 0; i < NROUNDS && wr[0].off_ms; i++)
    {
        unsigned long sum = 0;
        int k;

        for (k = 0; k < BCM_VIDEO_T_N; k++)
            sum += wr[i].ph[k];
        lcd_putsf(0, n++, "%d: cut %u, wait %u%s: %s, %lu ms", i + 1,
                  wr[i].off_ms, wr[i].settle_us ? wr[i].settle_us / 1000 : 50,
                  wr[i].dark ? ", dark" : "",
                  wr[i].warm ? "warm" : "NOT warm", sum / 1000);
    }
    if (arm.boot)
    {
        lcd_putsf(0, n++, "Swap in %lu ms (image %lu ms), out %lu ms",
                  (arm.take + arm.boot + 500) / 1000,
                  (arm.boot + 500) / 1000, (arm.release + 500) / 1000);
        for (i = 0; i < 2; i++)
        {
            const unsigned long *t = arm.ph[i];
            unsigned long sum = 0;
            int k;

            for (k = 0; k < BCM_VIDEO_T_N; k++)
                sum += t[k];
            if (i & 1)
                lcd_putsf(0, n++, " out %lu: stop %lu off %lu vmcs %lu",
                          sum / 1000,
                          t[BCM_VIDEO_T_STOP] / 1000, t[BCM_VIDEO_T_OFF] / 1000,
                          t[BCM_VIDEO_T_VMCS] / 1000);
            else
                lcd_putsf(0, n++, " in %lu: %lu+%lu+%lu+%lu+%lu+%lu",
                          sum / 1000,
                          t[BCM_VIDEO_T_STOP] / 1000, t[BCM_VIDEO_T_OFF] / 1000,
                          t[BCM_VIDEO_T_BOOTSTRAP] / 1000,
                          t[BCM_VIDEO_T_UPLOAD] / 1000,
                          t[BCM_VIDEO_T_START] / 1000,
                          t[BCM_VIDEO_T_PANEL] / 1000);
        }
        lcd_putsf(0, n++, "Covers: %d up in %lu ms, %lu KB/s idle",
                  arm.bulk, (arm.bulk_us + 500) / 1000,
                  kbps(arm.bulk * slot, arm.bulk_us));
    }
    for (i = 0; i < NCASES; i++)
    {
        const uint32_t *p = res[i].p;
        uint32_t f = p[P_FRAMES];

        if (!res[i].ran)
            continue;
        lcd_putsf(0, n++, "%s", cases[i].name);
        lcd_putsf(0, n++, " %u.%u fps, render %u.%u ms (max %u.%u)",
                  T(f * 1000u, p[P_US] / 1000), T(p[P_RENDER], f * 1000),
                  T(p[P_MAX], 1000));
        if (cases[i].sync)
            lcd_putsf(0, n++, " idle %u.%u ms, late %lu, checks %s",
                      T(p[P_IDLE], f * 1000), (unsigned long)p[P_LATE],
                      checks(i));
        else
            lcd_putsf(0, n++, " %luk px, DMA wait %u.%u ms, checks %s",
                      f ? (unsigned long)(p[P_PIXELS] / f / 1000) : 0ul,
                      T(p[P_WAIT], f * 1000), checks(i));
        if (cases[i].player)
        {
            lcd_putsf(0, n++, " covers %d sent, %lu KB/s while drawing",
                      arm.live, kbps(arm.live * slot, arm.live_us));
            lcd_putsf(0, n++, " captions %d, %lu ms to show (max %lu)",
                      arm.captions, arm.captions ?
                      arm.lat_sum / arm.captions / 1000 : 0ul,
                      arm.lat_max / 1000);
            lcd_putsf(0, n++, " clock %d, shown %lu, ARM %lu ms on them",
                      arm.clocks, (unsigned long)p[P_OVLS],
                      arm.ovl_us / 1000);
        }
    }
    if (failed)
        lcd_putsf(0, ++n, "%s", failed);
    lcd_update();
}

bool bcm_carousel_bench_screen(void)
{
    bool to_root = false;

    memset(res, 0, sizeof(res));
    memset(&arm, 0, sizeof(arm));
    memset(wr, 0, sizeof(wr));
    failed = NULL;
    draw();
    while (1)
    {
        int button = get_action(CONTEXT_STD, HZ);

        switch (button)
        {
            case ACTION_STD_OK:
                run_sweep();
                write_log();
                draw();
                break;
            case ACTION_STD_NEXT:
            case ACTION_STD_PREV:
                carousel_bcm_set_enabled(!carousel_bcm_enabled());
                draw();
                break;
            case ACTION_STD_CONTEXT:
                memset(wr, 0, sizeof(wr));
                run_all();
                write_log();
                draw();
                break;
            case ACTION_STD_MENU:
                to_root = true;
                goto out;
            case ACTION_STD_CANCEL:
                goto out;
            default:
                if (default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    to_root = true;
                    goto out;
                }
        }
    }

out:
    lcd_setfont(FONT_UI);
    return to_root;
}
