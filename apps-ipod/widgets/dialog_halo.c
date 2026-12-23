/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The pixels under a dialog's soft shadow and rounded corners, copied once
 * and put back before each draw, so blending over them never compounds.
 * See dialog_halo.h for why.
 *
 * Parts, in order:
 *   - the arena and the halo's eight parts
 *   - copying, sizing and checking a halo
 *   - a dialog's session: open and close
 *   - prepare, shadow, finish
 ****************************************************************************/

#include <string.h>
#include "config.h"
#include "lcd.h"
#include "draw/screen_access.h"
#include "skin/skin_engine.h"   /* skin_mark_dirty_rect */
#include "dialog_halo.h"

/* Only a colour panel blends. The 4G draws hard edges, which need nothing
 * put back, and a buffer laid out by columns is not walked here. */
#if defined(HAVE_LCD_COLOR) && !defined(HAVE_LCD_SHADOW_GREY) && \
    !(defined(LCD_STRIDEFORMAT) && LCD_STRIDEFORMAT == VERTICAL_STRIDE)
/* Room for three sheet-sized dialogs open at once, each with a shadow band
 * about 16 pixels deep in all: a list's dialog, a confirmation over it and a
 * popup over that. */
#define HALO_SOFT
#define HALO_ARENA_PX ((LCD_WIDTH + LCD_HEIGHT) * 48)
static fb_data arena[HALO_ARENA_PX];
#else
#define HALO_ARENA_PX 0
static fb_data arena[1];
#endif

#define HALO_PARTS 8        /* four bands outside the box, four corners in it */
#define HALO_BANDS 4        /* the first four */
#define HALO_MAX_BLUR 32

static int arena_top;
static struct dialog_halo transient;

extern struct frame_buffer_t lcd_framebuffer_default;

/* Part i of the halo, clipped to the buffer: the bands above, below, left and
 * right of the box, then its corner squares. False when it is empty. */
static bool halo_part(const struct dialog_halo *h, int i,
                      int *px, int *py, int *pw, int *ph)
{
    int x, y, w, hh;

    switch (i)
    {
        case 0:
            x = h->x - h->el;  y = h->y - h->et;
            w = h->w + h->el + h->er;  hh = h->et;
            break;
        case 1:
            x = h->x - h->el;  y = h->y + h->h;
            w = h->w + h->el + h->er;  hh = h->eb;
            break;
        case 2:
            x = h->x - h->el;  y = h->y;  w = h->el;  hh = h->h;
            break;
        case 3:
            x = h->x + h->w;  y = h->y;  w = h->er;  hh = h->h;
            break;
        default:
            x = h->x + ((i - 4) & 1 ? h->w - h->r : 0);
            y = h->y + ((i - 4) & 2 ? h->h - h->r : 0);
            w = hh = h->r;
            break;
    }

    if (x < 0)
    {
        w += x;
        x = 0;
    }
    if (y < 0)
    {
        hh += y;
        y = 0;
    }
    if (x + w > h->fb_w)
        w = h->fb_w - x;
    if (y + hh > h->fb_h)
        hh = h->fb_h - y;
    if (w <= 0 || hh <= 0)
        return false;

    *px = x;
    *py = y;
    *pw = w;
    *ph = hh;
    return true;
}

static fb_data *halo_pixel(const struct dialog_halo *h, int x, int y)
{
    return h->fb->fb_ptr + y * h->fb->stride + x;
}

/* ---------------------------------------------------------------------- *
 * Copying, sizing and checking                                           *
 * ---------------------------------------------------------------------- */

static void halo_copy(const struct dialog_halo *h, bool to_fb)
{
    fb_data *a = &arena[h->base];
    int x, y, w, hh;

    for (int i = 0; i < HALO_PARTS; i++)
    {
        if (!halo_part(h, i, &x, &y, &w, &hh))
            continue;
        for (int row = 0; row < hh; row++, a += w)
        {
            fb_data *p = halo_pixel(h, x, y + row);
            if (to_fb)
                memcpy(p, a, w * sizeof (fb_data));
            else
                memcpy(a, p, w * sizeof (fb_data));
        }
    }
}

static int halo_size(const struct dialog_halo *h)
{
    int x, y, w, hh, n = 0;

    for (int i = 0; i < HALO_PARTS; i++)
        if (halo_part(h, i, &x, &y, &w, &hh))
            n += w * hh;
    return n;
}

/* Of the bands only: text may be drawn into a corner square after the frame,
 * and what the bands hold says whether anything was drawn over the box */
static unsigned halo_sum(const struct dialog_halo *h)
{
    unsigned sum = 0;
    int x, y, w, hh;

    for (int i = 0; i < HALO_BANDS; i++)
    {
        if (!halo_part(h, i, &x, &y, &w, &hh))
            continue;
        for (int row = 0; row < hh; row++)
        {
            const fb_data *p = halo_pixel(h, x, y + row);
            for (int col = 0; col < w; col++)
                sum = ((sum << 1) | (sum >> 31))
                      ^ FB_UNPACK_SCALAR_LCD(p[col]);
        }
    }
    return sum;
}

/* Whether the copy still matches the screen: always for an open dialog,
 * which nothing else draws over; for the transient copy, only if the bands
 * hold what it left there */
bool dialog_halo_current(const struct dialog_halo *h)
{
    return h->valid && (h->session || halo_sum(h) == h->sum);
}

/* ---------------------------------------------------------------------- *
 * A dialog's session                                                     *
 * ---------------------------------------------------------------------- */

void dialog_halo_open(struct dialog_halo *h)
{
    memset(h, 0, sizeof (*h));
    h->session = true;
    h->base = arena_top;
    /* The transient copy is not reserved: whatever opens next may take its
     * place in the arena */
    transient.valid = false;
}

void dialog_halo_close(struct dialog_halo *h, struct screen *s)
{
    int x, y, w, hh;

    if (h->valid)
    {
        halo_copy(h, true);
        if (s && h->fb == &lcd_framebuffer_default)
            for (int i = 0; i < HALO_BANDS; i++)
                if (halo_part(h, i, &x, &y, &w, &hh))
                    skin_mark_dirty_rect(s->screen_type, x, y, w, hh);
    }
    h->valid = false;
    arena_top = h->base;
}

void dialog_halo_forget(struct dialog_halo *h)
{
    h->valid = false;
    h->sent = false;
}

struct dialog_halo *dialog_halo_transient(void)
{
    return &transient;
}

/* ---------------------------------------------------------------------- *
 * Prepare, shadow, finish                                                *
 * ---------------------------------------------------------------------- */

bool dialog_halo_prepare(struct dialog_halo *h, struct frame_buffer_t *fb,
                         int x, int y, int w, int hh, int r,
                         int el, int et, int er, int eb)
{
    bool current;

    if (!fb || fb->elems == 0)
        fb = &lcd_framebuffer_default;

    current = dialog_halo_current(h);
    if (current && h->fb == fb && h->x == x && h->y == y && h->w == w &&
        h->h == hh && h->r == r && h->el == el && h->et == et &&
        h->er == er && h->eb == eb)
    {
        halo_copy(h, true);
        return true;
    }

    /* Moved or resized: what it drew last time comes off first */
    if (current)
        halo_copy(h, true);

    h->fb = fb;
    h->fb_w = fb->stride;
    h->fb_h = fb->elems / fb->stride;
    h->x = x;
    h->y = y;
    h->w = w;
    h->h = hh;
    h->r = r;
    h->el = el;
    h->et = et;
    h->er = er;
    h->eb = eb;
    if (h->session)
        transient.valid = false;    /* may be where this copy now goes */
    else
        h->base = arena_top;        /* above every open dialog's */
    h->n = halo_size(h);
    h->valid = h->base + h->n <= HALO_ARENA_PX;
    if (!h->valid)
        return false;

    if (h->session)
        arena_top = h->base + h->n;
    halo_copy(h, false);
    return true;
}

#ifdef HALO_SOFT
/* 0..256 across the blur: a smoothstep, so the shadow has no hard rim */
static int edge_cover(const int *ramp, int blur, int d)
{
    if (d <= -blur)
        return 0;
    if (d >= blur)
        return 256;
    return ramp[d + blur];
}
#endif

void dialog_halo_shadow(const struct dialog_halo *h, unsigned color,
                        int alpha, int blur, int dy)
{
#ifdef HALO_SOFT
    static int ramp[2 * HALO_MAX_BLUR + 1];
    fb_data c = FB_SCALARPACK_LCD(color);
    int cr = FB_UNPACK_RED(c), cg = FB_UNPACK_GREEN(c), cb = FB_UNPACK_BLUE(c);
    int sx0 = h->x, sx1 = h->x + h->w - 1;
    int sy0 = h->y + dy, sy1 = h->y + h->h - 1 + dy;
    int x, y, w, hh;

    if (!h->valid || alpha <= 0 || blur <= 0)
        return;
    if (blur > HALO_MAX_BLUR)
        blur = HALO_MAX_BLUR;

    for (int i = 0; i <= 2 * blur; i++)
    {
        int t = i * 256 / (2 * blur);
        ramp[i] = t * t * (768 - 2 * t) >> 16;
    }

    for (int i = 0; i < HALO_PARTS; i++)
    {
        if (!halo_part(h, i, &x, &y, &w, &hh))
            continue;
        for (int row = y; row < y + hh; row++)
        {
            int ay = edge_cover(ramp, blur, row - sy0) *
                     edge_cover(ramp, blur, sy1 - row) >> 8;
            fb_data *p = halo_pixel(h, x, row);

            ay = ay * alpha >> 8;
            if (ay == 0)
                continue;
            for (int col = x; col < x + w; col++, p++)
            {
                int a = (edge_cover(ramp, blur, col - sx0) *
                         edge_cover(ramp, blur, sx1 - col) >> 8) * ay >> 8;
                int pr, pg, pb;

                if (a == 0)
                    continue;
                pr = FB_UNPACK_RED(*p);
                pg = FB_UNPACK_GREEN(*p);
                pb = FB_UNPACK_BLUE(*p);
                *p = FB_RGBPACK(pr + ((cr - pr) * a >> 8),
                                pg + ((cg - pg) * a >> 8),
                                pb + ((cb - pb) * a >> 8));
            }
        }
    }
#else
    (void)h; (void)color; (void)alpha; (void)blur; (void)dy;
#endif
}

void dialog_halo_finish(struct dialog_halo *h, struct screen *s)
{
    int x, y, w, hh;

    if (!h->valid)
        return;
    h->sum = halo_sum(h);
    if (s && h->fb == &lcd_framebuffer_default)
        for (int i = 0; i < HALO_BANDS; i++)
            if (halo_part(h, i, &x, &y, &w, &hh))
                s->update_rect(x, y, w, hh);
}
