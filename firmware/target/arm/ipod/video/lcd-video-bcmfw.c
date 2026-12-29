/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Copyright (C) 2026 prokopto-dev (the bounded port I/O, bootstrap, start
 * and ready sequence: ProkBox5g's bcm-devtest-hal.c, bcm-devtest-core.c
 * and bcm-port-block.h)
 *
 * The BCM2722 for a video (bcm-video.h). #included at the end of
 * lcd-video.c, whose LCD state, tick and port helpers it uses.
 *
 * The cold swap: the panel is taken from the LCD driver (display off to
 * it, tick removed), Apple's vmcs stops in the stock order and the power
 * stays off 100 ms, the image is bootstrapped and uploaded as bcm_init()
 * does but with every wait bounded, and its first LCD_UPDATE powers the
 * panel. At the end the stock wake boots the vmcs from NOR again. About
 * 0.6 s dark each way. The warm swap (bcm_video_boot_warm(),
 * bcm_video_reside(), bcm_video_hand_over()) cuts the power 2 ms with the
 * panel awake, and the screen stays as it was; it falls back to the cold.
 *
 * The port's rules on silicon: the write address ignores bits 1:0, so a
 * write is refused unless word-aligned; a lone trailing halfword is lost,
 * so an odd last halfword is merged into its word; and nothing touches the
 * port while the chip is unpowered.
 *
 * Parts: the port, boot and stop, the public calls.
 ****************************************************************************/

#include "bcm-video.h"

#define BV_PORT_US      20000   /* a handshake takes microseconds */
#define BV_READY_MS     1000
#define BV_POWERON_MS   3000
#define BV_CMD_MS       200
#define BV_OFF_MS       100     /* off this long before the next power-up */
#define BV_SETTLE_POLL_US 100000 /* a short settle: the boot ROM polled for */
/* A takeover's cut and settle: the shortest that start warm on a 5G */
#define BV_RESIDE_OFF_MS  2
#define BV_RESIDE_SETTLE_US 1000

#define BVA_INFO        0x1E8
#define BVA_FRAMES      0x1EC
#define BVA_REGULATOR   0x10001400
#define BV_ST_DONE      0x50420001
#define BV_ST_FAULT     0xFA170000
#define BV_ST_BUSY      0xFFFF
#define BV_INFO_MAGIC   0x5042
#define BV_INFO_WARM    0x0800
#define BVA_WARM        0x13C
#define BV_WARM_GO      0x57474F00      /* "WGO" << 8 */
#define BV_WARM_PANEL   0x01            /* the panel is on: no power-on */

/* bcm_video_owned, declared in lcd-video.c: lcd_awake()/lcd_sleep() step
 * aside while it is set */
static bool bcm_video_alive;    /* an image answers: stop in stock order */
static unsigned bv_off_ms = BV_OFF_MS;
static unsigned bv_settle_us;       /* after power-up; 0: the stock 50 ms */
static bool bv_warm;                /* keep the panel awake through the cut */
static uint32_t bv_info;            /* the last image's info word */
static unsigned long bv_t[BCM_VIDEO_T_N];  /* the last swap's phases, us */
static unsigned long bv_t0;

/* The phase since the last mark, into bv_t[k] */
static void bv_mark(int k)
{
    unsigned long now = USEC_TIMER;

    bv_t[k] = now - bv_t0;
    bv_t0 = now;
}

/* ---- The port ---------------------------------------------------------- */

static bool bv_powered(void)
{
    return (GPO32_VAL & 0x4000) != 0;
}

static bool bv_until_us(volatile unsigned short *reg, unsigned mask, bool set,
                        unsigned long us)
{
    unsigned long t0 = USEC_TIMER;

    if (!bv_powered())
        return false;
    while (((*reg & mask) != 0) != set)
        if (USEC_TIMER - t0 > us)
            return false;
    return true;
}

static bool bv_until(volatile unsigned short *reg, unsigned mask, bool set)
{
    return bv_until_us(reg, mask, set, BV_PORT_US);
}

/* A wait too short for the tick, spun */
static void bv_spin_us(unsigned long us)
{
    unsigned long t0 = USEC_TIMER;

    while (USEC_TIMER - t0 < us)
        ;
}

static int bv_rd(uint32_t addr, uint32_t *val)
{
    if (!bv_until(&BCM_RD_ADDR, 1, true))
        return -1;
    BCM_RD_ADDR32 = addr;
    if (!bv_until(&BCM_CONTROL, 0x10, true))
        return -1;
    *val = BCM_DATA32;
    return 0;
}

static int bv_addr(uint32_t addr)
{
    if (addr & 3 || !bv_powered())
        return -1;
    BCM_WR_ADDR32 = addr;
    return bv_until(&BCM_CONTROL, 0x2, true) ? 0 : -1;
}

static int bv_wr(uint32_t addr, uint32_t val)
{
    if (bv_addr(addr) < 0)
        return -1;
    BCM_DATA32 = val;
    return 0;
}

/* n halfwords to a word address: the even part as words, an odd last
 * halfword by a read-modify-write of its word */
static int bv_wr_block(uint32_t addr, const uint16_t *src, uint32_t n)
{
    uint32_t even = n & ~1u, k, v;

    if (even)
    {
        if (bv_addr(addr) < 0)
            return -1;
        if (!((uintptr_t)src & 3))
            lcd_write_data((const fb_data *)src, even);
        else
            for (k = 0; k < even; k += 2)
                BCM_DATA32 = src[k] | (uint32_t)src[k + 1] << 16;
    }
    if (n & 1)
    {
        addr += 2 * even;
        if (bv_rd(addr, &v) < 0 ||
            bv_wr(addr, (v & 0xFFFF0000u) | src[even]) < 0)
            return -1;
    }
    return 0;
}

/* A command, and its answer: anything but itself or busy */
static int bv_command(uint32_t cmd, unsigned ms)
{
    unsigned long t0 = USEC_TIMER;
    uint32_t st;

    if (bv_wr(BCMA_COMMAND, cmd) < 0)
        return -1;
    BCM_CONTROL = 0x31;
    for (;;)
    {
        if (bv_rd(BCMA_COMMAND, &st) < 0 || st == BV_ST_FAULT)
            return -1;
        if (st != cmd && st != BV_ST_BUSY)
            return 0;
        if (USEC_TIMER - t0 > ms * 1000ul)
            return -1;
        yield();
    }
}

/* ---- Boot and stop ----------------------------------------------------- */

/* Whatever runs stops: in the stock order when it answers */
static void bv_off(bool alive)
{
    uint32_t v;

    bv_t0 = USEC_TIMER;
    if (!bv_warm)
        _backlight_hw_enable(false);
    if (alive && !bv_warm)
    {
        if (bv_rd(BVA_REGULATOR, &v) == 0)
            bv_wr(BVA_REGULATOR, v & ~0xF0);
        bv_command(BCMCMD_LCD_SLEEP, BV_CMD_MS);
        bv_command(BCM_CMD(0xC), BV_CMD_MS);
    }
    bv_mark(BCM_VIDEO_T_STOP);
    GPO32_VAL &= ~0x4000;
    if (bv_off_ms < 10)
        bv_spin_us(bv_off_ms * 1000ul);
    else
        sleep(HZ * bv_off_ms / 1000);
    bv_mark(BCM_VIDEO_T_OFF);
}

/* bcm_init()'s bootstrap, bounded */
static int bv_bootstrap(void)
{
    unsigned long poll = BV_PORT_US;
    int i;

    GPO32_VAL |= 0x4000;
    if (bv_settle_us)
    {
        bv_spin_us(bv_settle_us);
        poll = BV_SETTLE_POLL_US;
    }
    else
        sleep(HZ/20);
    STRAP_OPT_A &= ~0xF00;
    outl(0x1313, 0x70000040);

    if (!bv_until_us(&BCM_ALT_CONTROL, 0x80, false, poll) ||
        !bv_until_us(&BCM_ALT_CONTROL, 0x40, true, poll))
        return -1;
    for (i = 0; i < 8; i++)
        BCM_CONTROL = bcm_bootstrapdata[i];
    for (i = 3; i < 8; i++)
        BCM_ALT_CONTROL = bcm_bootstrapdata[i];
    if (!bv_until(&BCM_RD_ADDR, 1, true) ||
        !bv_until(&BCM_ALT_RD_ADDR, 1, true))
        return -1;
    (void)BCM_WR_ADDR;
    (void)BCM_ALT_WR_ADDR;
    if (!bv_until(&BCM_ALT_CONTROL, 0x80, false) ||
        !bv_until(&BCM_ALT_CONTROL, 0x40, true))
        return -1;
    return 0;
}

/* After the upload: the command word cleared, the cache flushed, the start */
static int bv_start(void)
{
    unsigned long t0;
    uint32_t v;

    if (bv_wr(BCMA_COMMAND, 0) < 0 || bv_wr(0x10000C00, 0xC0000000) < 0)
        return -1;
    t0 = USEC_TIMER;
    do
    {
        if (bv_rd(0x10000C00, &v) < 0 || USEC_TIMER - t0 > 100000)
            return -1;
        yield();
    }
    while (!(v & 1));
    if (bv_wr(0x10000C00, 0) < 0 || bv_wr(0x10000400, 0xA5A50002) < 0)
        return -1;
    return 0;
}

static int bv_boot(const void *img, uint32_t bytes)
{
    unsigned long t0;
    uint32_t st = 0, v;

    if (bv_bootstrap() < 0)
        return -1;
    bv_mark(BCM_VIDEO_T_BOOTSTRAP);
    if (bv_wr_block(BCMA_SRAM_BASE, img, bytes / 2) < 0)
        return -1;
    /* after the upload, which leaves the word 0: a warm start */
    if (bv_warm && bv_wr(BVA_WARM, BV_WARM_GO | BV_WARM_PANEL) < 0)
        return -1;
    bv_mark(BCM_VIDEO_T_UPLOAD);
    if (bv_start() < 0)
        return -1;
    t0 = USEC_TIMER;
    while (st == 0)
    {
        if (bv_rd(BCMA_COMMAND, &st) < 0 ||
            USEC_TIMER - t0 > BV_READY_MS * 1000ul)
            return -1;
        yield();
    }
    if (st != BV_ST_DONE || bv_rd(BVA_INFO, &v) < 0 ||
        (v >> 16) != BV_INFO_MAGIC)
        return -1;
    bv_info = v;
    bv_mark(BCM_VIDEO_T_START);
    /* the panel comes on with the first frame, a black one; started warm,
     * it is still showing the screen, which is sent again unchanged */
    if (bv_addr(BCMA_CMDPARAM) < 0)
        return -1;
    if (bv_warm)
        write_pixels(FBADDRBUF(lcd_current_viewport->buffer, 0, 0),
                     LCD_WIDTH * LCD_HEIGHT, lcd_colour);
    else
        for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT / 2; i++)
            BCM_DATA32 = 0;
    if (bv_command(BCMCMD_LCD_UPDATE, BV_POWERON_MS) < 0 ||
        bv_rd(BVA_FRAMES, &v) < 0 || v == 0)
        return -1;
    bv_mark(BCM_VIDEO_T_PANEL);
    _backlight_hw_enable(true);
    return 0;
}

/* ---- The public calls -------------------------------------------------- */

bool bcm_video_after_tv(void)
{
#ifdef HAVE_COMPOSITE_VIDEO_OUT
    return tv_on || tv_starting || tv_bcm_mode;
#else
    return false;
#endif
}

int bcm_video_take(void)
{
    bool locked = lcd_port_lock();
    long t0;

    if (!lcd_state.display_on || flash_vmcs_length == 0 || bcm_video_owned
        || bcm_video_after_tv())
    {
        lcd_port_unlock(locked);
        return -1;
    }
    bcm_video_owned = true;
    bcm_video_alive = true;     /* Apple's vmcs, or our image resident */
    bcm_video_resident = false;
    lcd_state.display_on = false;
    t0 = current_tick;
    while (lcd_state.state != LCD_INITIAL && lcd_state.state != LCD_IDLE &&
           TIME_BEFORE(current_tick, t0 + HZ))
        yield();
    tick_remove_task(&lcd_tick);
    lcd_port_unlock(locked);
    return 0;
}

int bcm_video_boot(const void *img, uint32_t bytes)
{
    bool locked;
    int rc;

    if (!bcm_video_owned || bytes < 0x200 || (bytes & 3) ||
        ((uintptr_t)img & 3))
        return -1;
    locked = lcd_port_lock();
    memset(bv_t, 0, sizeof(bv_t));
    bv_off(bcm_video_alive);
    rc = bv_boot(img, bytes);
    bcm_video_alive = rc == 0;
    if (rc < 0)
        GPO32_VAL &= ~0x4000;
    lcd_port_unlock(locked);
    return rc;
}

int bcm_video_rd(uint32_t addr, uint32_t *val)
{
    bool locked = lcd_port_lock();
    int rc = bcm_video_owned ? bv_rd(addr, val) : -1;

    lcd_port_unlock(locked);
    return rc;
}

int bcm_video_wr(uint32_t addr, uint32_t val)
{
    bool locked = lcd_port_lock();
    int rc = bcm_video_owned ? bv_wr(addr, val) : -1;

    lcd_port_unlock(locked);
    return rc;
}

int bcm_video_wr_block(uint32_t addr, const uint16_t *src, uint32_t n)
{
    bool locked = lcd_port_lock();
    int rc = bcm_video_owned ? bv_wr_block(addr, src, n) : -1;

    lcd_port_unlock(locked);
    return rc;
}

int bcm_video_command(uint32_t cmd, unsigned ms, void (*work)(void))
{
    long t0 = current_tick;
    bool locked = lcd_port_lock();
    uint32_t st;
    int rc = bcm_video_owned ? bv_wr(BCMA_COMMAND, cmd) : -1;

    if (rc == 0)
        BCM_CONTROL = 0x31;
    lcd_port_unlock(locked);
    while (rc == 0)
    {
        if (work)
            work();
        else
            sleep(HZ / 50);
        locked = lcd_port_lock();
        rc = bv_rd(BCMA_COMMAND, &st);
        lcd_port_unlock(locked);
        if (rc < 0 || st == BV_ST_FAULT)
            return -1;
        if (st != cmd && st != BV_ST_BUSY)
            return 0;
        if (TIME_AFTER(current_tick, t0 + (long)ms * HZ / 1000))
            return -1;
    }
    return rc;
}

void bcm_video_release(void)
{
    bool locked;

    if (!bcm_video_owned)
        return;
    locked = lcd_port_lock();
    memset(bv_t, 0, sizeof(bv_t));
    bv_off(bcm_video_alive);
    bcm_video_alive = false;
    /* off long enough already: the stock wake boots the vmcs at once */
    lcd_state.update_timeout = current_tick - HZ;
    bcm_video_owned = false;
    lcd_port_unlock(locked);
    lcd_awake();
    bv_mark(BCM_VIDEO_T_VMCS);
    _backlight_hw_enable(true);
}

/* bcm_video_boot() warm, with a takeover's cut and settle */
static int bv_boot_warm(const void *img, uint32_t bytes)
{
    int rc;

    bv_off_ms = BV_RESIDE_OFF_MS;
    bv_settle_us = BV_RESIDE_SETTLE_US;
    bv_warm = true;
    rc = bcm_video_boot(img, bytes);
    bv_off_ms = BV_OFF_MS;
    bv_settle_us = 0;
    bv_warm = false;
    return rc;
}

int bcm_video_boot_warm(const void *img, uint32_t bytes)
{
    return bv_boot_warm(img, bytes) == 0 ? 0 : bcm_video_boot(img, bytes);
}

int bcm_video_hand_over(const void *img, uint32_t bytes)
{
    bool locked;

    if (!bcm_video_owned)
        return -1;
    if (bv_boot_warm(img, bytes) < 0)
    {
        bcm_video_release();
        return -1;
    }
    /* the panel back to the LCD driver, our image answering its updates */
    locked = lcd_port_lock();
    bcm_video_owned = false;
    bcm_video_resident = true;
    lcd_state.state = LCD_IDLE;
    lcd_state.display_on = true;
    tick_add_task(&lcd_tick);
    lcd_port_unlock(locked);
    return 0;
}

int bcm_video_reside(const void *img, uint32_t bytes)
{
    if (bcm_video_resident)
        return 0;
    if (bcm_video_take() < 0)
        return -1;
    return bcm_video_hand_over(img, bytes);
}

bool bcm_video_is_resident(void)
{
    return bcm_video_resident;
}

/* Apple's vmcs booted again in our image's place, cold */
static void bcm_video_unreside(void)
{
    if (bcm_video_resident && bcm_video_take() == 0)
        bcm_video_release();
}

/* Calls to the resident image go in a window that holds the port between
 * the LCD driver's own updates */
static bool bv_window;
static bool bv_window_locked;

bool bcm_video_resident_begin(void)
{
    long t0 = current_tick;

#ifdef HAVE_LCD_UPDATE_ASYNC
    lcd_update_finish();
#endif
    bv_window_locked = lcd_port_lock();
    if (!bcm_video_resident || !lcd_state.display_on)
    {
        port_unlock(bv_window_locked);
        return false;
    }
    /* the LCD update in flight ends first, and none starts meanwhile */
    while (lcd_state.state != LCD_INITIAL && lcd_state.state != LCD_IDLE &&
           TIME_BEFORE(current_tick, t0 + HZ / 5))
        yield();
    lcd_block_tick();
    bv_window = true;
    return true;
}

void bcm_video_resident_end(void)
{
    if (!bv_window)
        return;
    bv_window = false;
    lcd_unblock_tick();
    port_unlock(bv_window_locked);
}

int bcm_video_resident_rd(uint32_t addr, uint32_t *val)
{
    return bv_window ? bv_rd(addr, val) : -1;
}

int bcm_video_resident_wr(uint32_t addr, const uint16_t *src, uint32_t n)
{
    return bv_window ? bv_wr_block(addr, src, n) : -1;
}

int bcm_video_resident_command(uint32_t cmd, unsigned ms)
{
    return bv_window ? bv_command(cmd, ms) : -1;
}

void bcm_video_swap_times(unsigned long t[BCM_VIDEO_T_N])
{
    memcpy(t, bv_t, sizeof(bv_t));
}

void bcm_video_set_off_ms(unsigned ms)
{
    bv_off_ms = ms ? ms : BV_OFF_MS;
}

void bcm_video_set_settle_us(unsigned us)
{
    bv_settle_us = us;
}

void bcm_video_set_warm(bool on)
{
    bv_warm = on;
}

uint32_t bcm_video_info(void)
{
    return bv_info;
}
