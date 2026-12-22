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
 * 0.6 s dark each way.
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

#define BVA_INFO        0x1E8
#define BVA_FRAMES      0x1EC
#define BVA_REGULATOR   0x10001400
#define BV_ST_DONE      0x50420001
#define BV_ST_FAULT     0xFA170000
#define BV_ST_BUSY      0xFFFF
#define BV_INFO_MAGIC   0x5042

/* bcm_video_owned, declared in lcd-video.c: lcd_awake()/lcd_sleep() step
 * aside while it is set */
static bool bcm_video_alive;    /* an image answers: stop in stock order */
static bool bcm_video_ours;     /* that image is the video one, not the vmcs */

/* ---- The port ---------------------------------------------------------- */

static bool bv_powered(void)
{
    return (GPO32_VAL & 0x4000) != 0;
}

static bool bv_until(volatile unsigned short *reg, unsigned mask, bool set)
{
    unsigned long t0 = USEC_TIMER;

    if (!bv_powered())
        return false;
    while (((*reg & mask) != 0) != set)
        if (USEC_TIMER - t0 > BV_PORT_US)
            return false;
    return true;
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

    _backlight_hw_enable(false);
    if (alive)
    {
        if (bv_rd(BVA_REGULATOR, &v) == 0)
            bv_wr(BVA_REGULATOR, v & ~0xF0);
        bv_command(BCMCMD_LCD_SLEEP, BV_CMD_MS);
        bv_command(BCM_CMD(0xC), BV_CMD_MS);
    }
    GPO32_VAL &= ~0x4000;
    sleep(HZ * BV_OFF_MS / 1000);
}

/* bcm_init()'s bootstrap, bounded */
static int bv_bootstrap(void)
{
    int i;

    GPO32_VAL |= 0x4000;
    sleep(HZ/20);
    STRAP_OPT_A &= ~0xF00;
    outl(0x1313, 0x70000040);

    if (!bv_until(&BCM_ALT_CONTROL, 0x80, false) ||
        !bv_until(&BCM_ALT_CONTROL, 0x40, true))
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

    if (bv_bootstrap() < 0 ||
        bv_wr_block(BCMA_SRAM_BASE, img, bytes / 2) < 0 || bv_start() < 0)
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
    /* the panel comes on with the first frame, a black one */
    if (bv_addr(BCMA_CMDPARAM) < 0)
        return -1;
    for (int i = 0; i < LCD_WIDTH * LCD_HEIGHT / 2; i++)
        BCM_DATA32 = 0;
    if (bv_command(BCMCMD_LCD_UPDATE, BV_POWERON_MS) < 0 ||
        bv_rd(BVA_FRAMES, &v) < 0 || v == 0)
        return -1;
    _backlight_hw_enable(true);
    return 0;
}

/* ---- The public calls -------------------------------------------------- */

int bcm_video_take(void)
{
    bool locked = lcd_port_lock();
    long t0;

    if (!lcd_state.display_on || flash_vmcs_length == 0 || bcm_video_owned
#ifdef HAVE_COMPOSITE_VIDEO_OUT
        || tv_on || tv_starting
#endif
       )
    {
        lcd_port_unlock(locked);
        return -1;
    }
    bcm_video_owned = true;
    bcm_video_alive = true;     /* Apple's vmcs, or ours if lent */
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
    bv_off(bcm_video_alive);
    rc = bv_boot(img, bytes);
    bcm_video_alive = bcm_video_ours = rc == 0;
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

void bcm_video_lend(void)
{
    bool locked;

    if (!bcm_video_owned)
        return;
    locked = lcd_port_lock();
    lcd_state.state = LCD_IDLE;
    lcd_state.display_on = true;
    bcm_video_owned = false;
    tick_add_task(&lcd_tick);
    lcd_port_unlock(locked);
}

bool bcm_video_running(void)
{
    bool locked = lcd_port_lock();
    uint32_t v;
    bool ours = bcm_video_owned && bcm_video_ours &&
                bv_rd(BVA_INFO, &v) == 0 && (v >> 16) == BV_INFO_MAGIC;

    lcd_port_unlock(locked);
    return ours;
}

void bcm_video_release(void)
{
    bool locked;

    if (!bcm_video_owned)
        return;
    locked = lcd_port_lock();
    bv_off(bcm_video_alive);
    bcm_video_alive = bcm_video_ours = false;
    /* off long enough already: the stock wake boots the vmcs at once */
    lcd_state.update_timeout = current_tick - HZ;
    bcm_video_owned = false;
    lcd_port_unlock(locked);
    lcd_awake();
    _backlight_hw_enable(true);
}
