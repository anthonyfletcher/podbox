/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Copyright (C) 2026 prokopto-dev (the tearing-edge probe and wait, from
 * ProkBox5g's bcmfw/r3d/r3d_cmd.c)
 *
 * CMD_CFB: one run of the carousel bench. Two check frames are rendered
 * off screen and checksummed: the covers at rest, and the covers CHECK_MS
 * into a scroll of a click every CLICK_MS, on a clock of its own so the
 * host test can draw the same frame. Then the scroll runs live for MS
 * milliseconds on the chip's clock: each frame renders into one buffer
 * while the other goes to the panel by DMA, only the covers' rows. With
 * SYNC n, each frame waits for the panel's n-th tearing edge after the
 * last, as a shipping carousel would; with 0 it runs flat out. Each frame
 * publishes the album nearest the middle, and an overlay strip the host
 * writes (a caption or a status bar, drawn on the ARM) goes to the panel
 * between two frames' blits.
 *
 * The live carousel's ops: LIVE_BEGIN answers with the scene's magic, and
 * LIVE_FRAME draws the scene the player wrote to BCMFW_CFB_SCENE into
 * Rockbox's frame, its band only, puts the band in the screen's colour mode
 * (P_COLOUR, which the player writes with each frame, as the player puts its
 * own pixels), and sends the band to the panel. The
 * rest of the frame is the player's, written as for any update.
 * LIVE_MOTION takes up the stock motion written there instead, and
 * cfb_live_tick(), from the main loop between commands, draws its frames:
 * each into the band as soon as the last is out, each sent just after the
 * panel's next tearing edge, timed for that edge, until the covers land. A
 * frame
 * waiting for its edge is in Rockbox's frame already, so an update the
 * player sends meanwhile shows it a refresh early, never a torn one.
 ****************************************************************************/

#include <stdint.h>
#include "config.h"
#include "bcmfw.h"
#include "hw.h"
#include "cfb.h"

#if BCMFW_CFB

#define PARAM(k)  MB(BCMFW_CFB_PARAM + 4 * (k))

static uint32_t clock_us(void)
{
    return REG(TIMER_CLO);
}

/* ---- the panel's tearing-effect line (GPIO 49), polled ---- */

#define TE_BIT  (1u << (49 - 32))

static uint32_t te_level(void)
{
    return REG(GPIO_LEV1) & TE_BIT;
}

static uint32_t te_period;          /* us between rising edges; 0 none */

static void te_probe(uint32_t ms)
{
    uint32_t t0 = clock_us(), now = t0, prev = te_level(), lev;
    uint32_t first = 0, last = 0, n = 0;

    while (now - t0 < ms * 1000)
    {
        lev = te_level();
        now = clock_us();
        if (lev == prev)
            continue;
        prev = lev;
        if (lev)
        {
            if (!n)
                first = now;
            last = now;
            n++;
        }
    }
    te_period = n > 2 ? (last - first) / (n - 1) : 0;
}

/* The next rising edge, or 0 after 2 periods without one */
static uint32_t te_edge(void)
{
    uint32_t t0 = clock_us(), limit = te_period ? 2 * te_period : 50000;
    uint32_t prev = te_level(), lev;

    for (;;)
    {
        uint32_t now = clock_us();

        lev = te_level();
        if (lev && !prev)
            return now ? now : 1;
        prev = lev;
        if (now - t0 > limit)
            return 0;
    }
}

/* ---- the live carousel ---- */

/* A frame goes LIVE_SEND_US after a tearing edge, not at it: the panel
 * reads its rows out faster than the bus writes the band (10 ms for 156
 * rows, at either clock), so a write begun at the edge is overtaken partway
 * down and tears there. Begun once the scan is past the band's top, every
 * row is written before the next refresh reads it. Past LIVE_SEND_LAST_US
 * the write would run into the next scan, so the frame waits for the next
 * edge. */
#define LIVE_SEND_US        3000
#define LIVE_SEND_LAST_US   10000

static int live_ready;              /* a motion frame waits for its edge */
static int live_last;               /* it is the last */
static int live_y, live_h;
static uint32_t live_drawn;         /* when it was drawn */
static uint32_t live_te_prev, live_te_last, live_te_period;

/* The edge after the next frame's render, by the edges seen so far */
static uint32_t live_due(uint32_t now)
{
    uint32_t due;

    if (!live_te_period || !live_te_last)
        return now + 14000;
    due = live_te_last + live_te_period;
    while ((int32_t)(due - now) < 8000)
        due += live_te_period;
    return due;
}

void cfb_live_tick(void)
{
    uint32_t lev = te_level(), now = clock_us();
    int rising = lev && !live_te_prev, more;

    live_te_prev = lev;
    if (rising)
    {
        uint32_t d = now - live_te_last;

        if (live_te_last && d > 8000 && d < 30000)
            live_te_period = d;
        live_te_last = now;
    }
    if (!live_ready)
    {
        lcd_blit_wait();        /* the last band out of the frame first */
        more = cfb_motion_frame(live_due(clock_us()),
                                (void *)BCMFW_CFB_COVERS,
                                (uint16_t *)BCMFW_FB,
                                (int)PARAM(BCMFW_CFB_P_GEOM),
                                &live_y, &live_h);
        if (more < 0)
            return;
        cfb_colour_rows((uint16_t *)BCMFW_FB, live_y, live_h,
                        PARAM(BCMFW_CFB_P_COLOUR));
        live_ready = 1;
        live_last = !more;
        live_drawn = clock_us();
        return;
    }
    /* sent in its edge's window; without edges, or past two refreshes, at
     * once */
    if ((live_te_last && now - live_te_last >= LIVE_SEND_US &&
         now - live_te_last <= LIVE_SEND_LAST_US) ||
        !live_te_period || now - live_drawn > 30000)
    {
        lcd_update_rect((uint32_t)live_y << 16,
                        CFB_W | (uint32_t)live_h << 16);
        live_ready = 0;
        PARAM(BCMFW_CFB_P_FRAMES) += 1;
    }
}

static void live_stop(void)
{
    cfb_motion_stop();
    live_ready = 0;
}

static void live_motion(void)
{
    live_stop();
    PARAM(BCMFW_CFB_P_STATE) =
        cfb_motion_start((const void *)BCMFW_CFB_SCENE, clock_us()) == 0
        ? BCMFW_CFB_ST_DONE : BCMFW_CFB_ST_BAD;
}

static void live_frame(void)
{
    int y, h;

    live_stop();
    lcd_blit_wait();            /* the last band out of the frame first */
    if (cfb_live_frame((const void *)BCMFW_CFB_SCENE,
                       (void *)BCMFW_CFB_COVERS, (uint16_t *)BCMFW_FB,
                       (int)PARAM(BCMFW_CFB_P_GEOM), &y, &h) < 0)
    {
        PARAM(BCMFW_CFB_P_STATE) = BCMFW_CFB_ST_BAD;
        return;
    }
    cfb_colour_rows((uint16_t *)BCMFW_FB, y, h, PARAM(BCMFW_CFB_P_COLOUR));
    lcd_update_rect((uint32_t)y << 16, CFB_W | (uint32_t)h << 16);
    PARAM(BCMFW_CFB_P_STATE) = BCMFW_CFB_ST_DONE;
}

/* ---- the run ---- */

/* The scroll replayed on a clock that starts at 1 us, to check_ms */
static void check_frame(uint32_t check_ms, uint32_t click_ms, int flags,
                        uint16_t *fb)
{
    struct cfb_stats st;
    uint32_t t;

    cfb_rest(CFB_START);
    for (t = 0; click_ms && t <= check_ms; t += click_ms)
        cfb_click(1 + t * 1000);
    cfb_frame(1 + check_ms * 1000, fb, flags, &st);
}

void cfb_command(void)
{
    uint16_t *fb[2] = { (uint16_t *)BCMFW_FB, (uint16_t *)BCMFW_CFB_FB2 };
    uint32_t op = PARAM(BCMFW_CFB_P_OP), ms = PARAM(BCMFW_CFB_P_MS);
    uint32_t check = PARAM(BCMFW_CFB_P_CHECK_MS);
    uint32_t click = PARAM(BCMFW_CFB_P_CLICK_MS);
    uint32_t flags = PARAM(BCMFW_CFB_P_FLAGS), sync = PARAM(BCMFW_CFB_P_SYNC);
    uint32_t geom = PARAM(BCMFW_CFB_P_GEOM);
    uint32_t t0, start, next_click = 0, frames = 0, back = 1, shown = 0;
    uint32_t sum = 0, wait = 0, idle = 0, mx = 0, mn = ~0u;
    uint32_t late = 0, pixels = 0, slides = 0, clicks = 0, k;
    uint32_t ovl_done = 0, ovls = 0;
    int band_y, band_h;
    struct cfb_stats st;

    if (op == (BCMFW_CFB_MAGIC | BCMFW_CFB_LIVE_BEGIN))
    {
        live_stop();
        PARAM(BCMFW_CFB_P_STATE) = cfb_scene_magic();
        return;
    }
    if (op == (BCMFW_CFB_MAGIC | BCMFW_CFB_LIVE_MOTION))
    {
        live_motion();
        return;
    }
    if (op == (BCMFW_CFB_MAGIC | BCMFW_CFB_LIVE_FRAME))
    {
        live_frame();
        return;
    }
    live_stop();
    for (k = BCMFW_CFB_P_STATE; k < BCMFW_CFB_P_N; k++)
        PARAM(k) = 0;
    if (op != (BCMFW_CFB_MAGIC | BCMFW_CFB_RUN) || ms == 0 || ms > 60000)
    {
        PARAM(BCMFW_CFB_P_STATE) = BCMFW_CFB_ST_BAD;
        return;
    }
    t0 = clock_us();
    /* geometry: the band's first row << 16 | rows << 8 | reflection; the
     * numbered covers again unless the host's are to stay */
    cfb_init((void *)BCMFW_CFB_COVERS, geom >> 16, (geom >> 8) & 0xFF,
             geom & 0xFF, (flags & CFB_KEEP) != 0);
    cfb_paint_static(fb[0]);
    cfb_paint_static(fb[1]);
    cfb_band(&band_y, &band_h);
    PARAM(BCMFW_CFB_P_BAND) = band_y << 16 | band_h;

    check_frame(0, 0, flags, fb[back]);
    PARAM(BCMFW_CFB_P_CRC0) = cfb_crc(fb[back]);
    check_frame(check, click, flags, fb[back]);
    PARAM(BCMFW_CFB_P_CRC1) = cfb_crc(fb[back]);
    if (sync)
    {
        te_probe(200);
        if (!te_period)
            sync = 0;           /* no edges: flat out */
    }
    PARAM(BCMFW_CFB_P_TE_PERIOD) = te_period;
    PARAM(BCMFW_CFB_P_INIT) = clock_us() - t0;

    /* the full frame once, so the static parts are on the panel */
    cfb_rest(CFB_START);
    lcd_blit_wait();
    lcd_blit(fb[0], CFB_W, 0, 0, CFB_W, CFB_H);
    start = clock_us();
    for (;;)
    {
        uint32_t now = clock_us() - start + 1, f0, f1, w0;

        if (frames && now >= ms * 1000)
            break;
        while (click && now >= next_click)
        {
            clicks += cfb_click(next_click + 1);
            next_click += click * 1000;
        }
        f0 = clock_us();
        PARAM(BCMFW_CFB_P_MIDDLE) = cfb_frame(now, fb[back], flags, &st);
        f1 = clock_us();
        if (sync)
        {
            uint32_t e = te_edge(), want = sync * te_period - te_period / 2;

            while (e && frames && e - shown < want)
                e = te_edge();
            if (!e)
                late++;
            else
            {
                if (frames && e - shown > want + te_period)
                    late++;
                shown = e;
            }
            idle += clock_us() - f1;
        }
        w0 = clock_us();
        lcd_blit_wait();
        wait += clock_us() - w0;
        lcd_blit(fb[back] + band_y * CFB_W, CFB_W, 0, band_y, CFB_W, band_h);
        back ^= 1;
        k = PARAM(BCMFW_CFB_P_OVL);
        if (k >> 16 != ovl_done)
        {
            uint32_t row = (k >> 8) & 0xFF, rows = k & 0xFF;

            if (rows <= 48 && row + rows <= CFB_H)
            {
                lcd_blit_wait();
                lcd_blit((uint16_t *)BCMFW_CFB_OVL, CFB_W, 0, row, CFB_W,
                         rows);
                ovls++;
            }
            ovl_done = k >> 16;
            PARAM(BCMFW_CFB_P_OVL_DONE) = ovl_done;
        }
        frames++;
        sum += f1 - f0;
        if (f1 - f0 > mx)
            mx = f1 - f0;
        if (f1 - f0 < mn)
            mn = f1 - f0;
        pixels += st.pixels;
        slides += st.slides;
        PARAM(BCMFW_CFB_P_FRAMES) = frames;
    }
    lcd_blit_wait();
    PARAM(BCMFW_CFB_P_US) = clock_us() - start;
    PARAM(BCMFW_CFB_P_RENDER) = sum;
    PARAM(BCMFW_CFB_P_MAX) = mx;
    PARAM(BCMFW_CFB_P_MIN) = mn;
    PARAM(BCMFW_CFB_P_WAIT) = wait;
    PARAM(BCMFW_CFB_P_IDLE) = idle;
    PARAM(BCMFW_CFB_P_LATE) = late;
    PARAM(BCMFW_CFB_P_PIXELS) = pixels;
    PARAM(BCMFW_CFB_P_SLIDES) = slides;
    PARAM(BCMFW_CFB_P_CLICKS) = clicks;
    PARAM(BCMFW_CFB_P_OVLS) = ovls;
    PARAM(BCMFW_CFB_P_STATE) = BCMFW_CFB_ST_DONE;
}

#endif /* BCMFW_CFB */
