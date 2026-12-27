/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The live motion handed over: a motion taken mid-scroll, put on another
 * clock and drawn by cfb_motion_frame(), must give the frames the original
 * draws, frame for frame, and land on the same one. Built with cfb.c:
 *   cc -O2 -I. -I../../../../../../../apps-ipod/screens/covers \
 *       -o host_motion host_motion.c && ./host_motion
 ****************************************************************************/
#include <stdio.h>
#include "cfb.c"

static uint16_t a[CFB_W * CFB_H], b[CFB_W * CFB_H];
static uint8_t cov[CFB_COVERS * CFB_SLOT_BYTES];
static uint32_t ref[200];

static int run(uint32_t take_ms, uint32_t shift)
{
    struct cfb_stats st;
    struct pf_motion m;
    uint32_t now, t;
    int y, h, i, bad = 0, n = 0, k = 0, more = 1;

    cfb_init(cov, 22, 176, 12, 0);
    cfb_rest(CFB_START);
    for (t = 0; t <= 400; t += 120)
        cfb_click(1 + t * 1000);
    now = 1 + take_ms * 1000;
    pf_aa_now = 1;
    pf_half_now = 0;
    stock_moving(now);
    pf_motion_take(&m, now, CFB_ALBUMS, band_y0, band_y1 - band_y0,
                   BG_COLOUR);
    for (i = 0; i < STOCK_KEPT; i++)
        m.slot[i] = m.slot[i] < 0 ? -1 : m.slot[i] % CFB_COVERS;

    /* the original, to its landing */
    cfb_paint_static(a);
    for (t = now; k < 200; t += 14500)
    {
        cfb_frame(t, a, CFB_AA, &st);
        ref[k++] = cfb_crc(a);
        if (!stock_moving(t))
            break;
    }
    /* handed over: on a clock `shift` ahead, received 3 ms later */
    m.age_us += 3000;
    if (cfb_motion_start(&m, now + 3000 + shift) < 0)
    {
        puts("refused");
        return 1;
    }
    cfb_paint_static(b);
    for (t = now; more > 0; t += 14500, n++)
    {
        more = cfb_motion_frame(t + shift, cov, b, 22, &y, &h);
        if (n >= k || cfb_crc(b) != ref[n])
            bad++;
    }
    printf("taken at %u ms: original %d frames, handed over %d, "
           "differing %d\n", (unsigned)take_ms, k, n, bad);
    return bad || n != k;
}

int main(void)
{
    int fail = 0;

    fail |= run(420, 777777);
    fail |= run(600, 0xFFFFF000u);      /* the chip's clock about to wrap */
    fail |= run(900, 5);
    return fail;
}
