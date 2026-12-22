/***************************************************************************
 * The stock iPod's Cover Flow motion, on the carousel's own layout.
 * GNU General Public License (version 2+)
 *
 * The algorithm is the stock firmware's, as AstraPod read it from Apple's
 * code and checked it against the stock firmware in an emulator: one timer
 * for every cover, an ease-out to the slots, and a step that restarts it
 * from the current poses. A cover beyond the kept window starts one spacing
 * outside its neighbour, which is stock's rule for the covers it adds at the
 * edges.
 *
 * Parts: the slots and the ease, the window of start poses, then the four
 * calls carousel.c makes.
 ****************************************************************************/
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "carousel_stock.h"

/* Start poses kept each side of the selection. A cover further out than
 * this is off the screen at both ends of any step the wheel makes. */
#define STOCK_W 12
#define STOCK_KEPT (2 * STOCK_W + 1)
#define STOCK_ONE 65536

static struct stock_cover start[STOCK_KEPT];   /* .album unused */
static int sel;
static unsigned long t0;
static bool settled = true;

/* The carousel's resting pose for the cover k places from the middle: the
 * nearest two each side at full strength, the third half faded, the rest
 * not drawn. */
static struct stock_cover slot(const struct stock_layout *l, int k)
{
    struct stock_cover c = { 0, 0, 0, 256 };
    int m = abs(k);

    if (k == 0)
        return c;
    c.angle = k > 0 ? -l->tilt : l->tilt;
    c.cx = l->offset + l->spacing * (m - 1);
    if (k < 0)
        c.cx = -c.cx;
    c.alpha = m <= 2 ? 256 : m == 3 ? 128 : 0;
    return c;
}

/* 1 - (1 - t)^5 in 16.16, t being the share of the ease gone */
static int ease(unsigned long now_us)
{
    unsigned long gone = now_us - t0;
    uint32_t u;
    uint64_t q;

    if (settled || gone >= STOCK_EASE_US)
        return STOCK_ONE;
    u = STOCK_ONE - (uint32_t)((uint64_t)gone * STOCK_ONE / STOCK_EASE_US);
    q = ((uint64_t)u * u) >> 16;
    q = (q * q) >> 16;
    q = (q * u) >> 16;
    return STOCK_ONE - (int)q;
}

static struct stock_cover start_of(const struct stock_layout *l, int album)
{
    int i = album - sel, edge;
    struct stock_cover c;

    if (settled)
        return slot(l, i);
    if (i >= -STOCK_W && i <= STOCK_W)
        return start[i + STOCK_W];
    edge = i < 0 ? -STOCK_W : STOCK_W;
    c = start[edge + STOCK_W];
    c.cx += (i - edge) * l->spacing;
    c.alpha = 0;
    return c;
}

/* The carousel's resting alphas as a function of position: whole to the
 * second slot, half at the third and none at the fourth, in straight lines
 * between. A cover's fade follows where it is, so covers inside the second
 * slot draw opaque through a run of clicks, as they do at rest. */
static int fade_at(const struct stock_layout *l, long cx)
{
    long d = labs(cx) - (l->offset + l->spacing);

    if (d <= 0)
        return 256;
    if (d >= 2 * l->spacing)
        return 0;
    if (d <= l->spacing)
        return 256 - (int)(d * 128 / l->spacing);
    return 128 - (int)((d - l->spacing) * 128 / l->spacing);
}

static struct stock_cover pose(const struct stock_layout *l, int album, int e)
{
    struct stock_cover s = start_of(l, album), g = slot(l, album - sel), c;

    c.album = album;
    c.angle = s.angle + (int)(((int64_t)(g.angle - s.angle) * e) >> 16);
    c.cx = s.cx + (long)(((int64_t)(g.cx - s.cx) * e) >> 16);
    c.alpha = fade_at(l, c.cx);
    return c;
}

void stock_rest(int selected)
{
    sel = selected;
    settled = true;
}

int stock_selected(void)
{
    return sel;
}

void stock_retarget(int selected, const struct stock_layout *l,
                    unsigned long now_us)
{
    static struct stock_cover next[STOCK_KEPT];   /* off the main stack */
    int e = ease(now_us);

    if (selected == sel)
        return;
    for (int i = -STOCK_W; i <= STOCK_W; i++)
        next[i + STOCK_W] = pose(l, selected + i, e);
    memcpy(start, next, sizeof next);
    sel = selected;
    t0 = now_us;
    settled = false;
}

/* Whether any cover with something to draw still has a pixel to go. A cx
 * is a pixel at the cover's own depth, and a turn moves a 128-wide cover's
 * edge by 64 x the angle in radians, 0.39 px an IANGLE unit. The ease spends
 * its last third creeping less than that, so ending here saves those frames. */
bool stock_moving(const struct stock_layout *l, unsigned long now_us)
{
    int e = ease(now_us);
    long most = 0;      /* tenths of a pixel */

    if (e < STOCK_ONE)
        for (int i = -STOCK_W; i <= STOCK_W; i++)
        {
            struct stock_cover s = start[i + STOCK_W], g = slot(l, i);
            long dc = (labs(g.cx - s.cx) * 10) >> 10;
            long da = labs((long)(g.angle - s.angle)) * 39 / 10;

            if (s.alpha == 0 && g.alpha == 0)
                continue;
            if (dc > most)
                most = dc;
            if (da > most)
                most = da;
        }
    if (((int64_t)most * (STOCK_ONE - e)) >> 16 >= 10)
        return true;
    settled = true;
    return false;
}

/* Drawn later: less turned, or as turned and nearer the middle */
static bool nearer(const struct stock_cover *a, const struct stock_cover *b)
{
    int ta = abs(a->angle), tb = abs(b->angle);

    return ta < tb || (ta == tb && labs(a->cx) < labs(b->cx));
}

int stock_covers(const struct stock_layout *l, unsigned long now_us,
                 int albums, struct stock_cover *out, int max)
{
    int e = ease(now_us), n = 0;

    for (int i = -STOCK_W; i <= STOCK_W; i++)
    {
        int a = sel + i;
        struct stock_cover c;
        int j;

        if (a < 0 || a >= albums)
            continue;
        c = pose(l, a, e);
        if (c.alpha <= 0)
            continue;
        /* insertion, nearest first; full, the farthest is dropped */
        if (n == max)
        {
            if (!nearer(&c, &out[max - 1]))
                continue;
            n--;
        }
        for (j = n; j > 0 && nearer(&c, &out[j - 1]); j--)
            out[j] = out[j - 1];
        out[j] = c;
        n++;
    }
    return n;
}
