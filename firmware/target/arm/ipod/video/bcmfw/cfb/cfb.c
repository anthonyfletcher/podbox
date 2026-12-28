/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The carousel bench's renderer (cfb.h): the carousel's 3D view, built from
 * apps-ipod/screens/covers/carousel_core.c as carousel.c builds it, with the
 * 320x240 players' default layout (Spacing on, centre margin 0, tuck 32) and
 * the stock motion. Covers sit in CFB_COVERS slots, each a struct dim and up
 * to 128x128 pixels column-major, as the art cache stores them: generated
 * here, or uploaded by the host. No hardware here, so the host test builds
 * the same file and its frames' checksums must match the chip's. The live
 * carousel draws the player's own frames, sent as scenes, over the covers
 * the player uploads; and the player's stock motion, sent once, frame after
 * frame on the chip's clock.
 *
 * Parts: the core and what it asks of an includer, the dummy covers and the
 * static frame, the frame, the live frame, the live motion, the colour
 * mode.
 ****************************************************************************/

#include <stdint.h>
#include "cfb.h"

/* ---- The core ---------------------------------------------------------- */

typedef uint16_t pix_t;
struct dim
{
    int16_t width;
    int16_t height;
};

#define LCD_WIDTH       CFB_W
#define LCD_HEIGHT      CFB_H
#define DISPLAY_WIDTH   CFB_SIDE

static inline int32_t cfb_opaque(int32_t v)
{
    __asm__("" : "+r"(v));
    return v;
}
#define PF_OPAQUE(v)    cfb_opaque(v)

static uint32_t frame_px, frame_slides;
#define PF_STAT_PIXELS(n)   (frame_px += (n))
#define PF_STAT_SLIDE()     (frame_slides++)

#include "carousel_core.c"

#define BG_COLOUR       0x18e4      /* a dark blue-grey */
#define BAR_COLOUR      0x0000
#define TEXT_COLOUR     0x8410

/* Two pixels at a time, through a type that may alias them */
typedef uint32_t __attribute__((may_alias)) pix2_t;

static uint8_t *slots;

/* Album n shows slot n % CFB_COVERS; a slot that holds no cover, none */
static inline struct dim *surface(struct slide_data *slide)
{
    int k = slide->slide_index;
    struct dim *d;

    if (k < 0 || k >= CFB_ALBUMS)
        return NULL;
    d = (struct dim *)(slots + (k % CFB_COVERS) * CFB_SLOT_BYTES);
    if (d->width <= 0 || d->width > CFB_SIDE || d->height <= 0 ||
        d->height > CFB_SIDE)
        return NULL;
    return d;
}

static const pix_t *colour_column(int slide_index, int sh)
{
    (void)slide_index;
    (void)sh;
    return NULL;
}

/* ---- The dummy covers and the static frame ----------------------------- */

static int vp_y;
static int band_y0, band_y1;        /* in the covers' rows */

static pix_t rgb(int r, int g, int b)
{
    return (pix_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

/* A top and a bottom colour per cover */
static const uint8_t cover_rgb[CFB_COVERS][6] = {
    { 230,  80,  60,  90,  20,  40 }, {  60, 160, 230,  20,  40, 110 },
    { 240, 200,  60, 150,  70,  20 }, {  80, 200, 120,  10,  70,  60 },
    { 200,  90, 220,  60,  20,  90 }, { 250, 140,  50,  80,  30,  30 },
    {  50, 210, 210,  20,  60, 100 }, { 220, 220, 220,  70,  70,  90 },
    { 160, 220,  60,  40,  90,  30 }, { 240, 100, 150,  70,  20,  70 },
    { 100, 110, 240,  30,  20,  80 }, { 250, 230, 120, 160, 100,  40 },
    {  40, 150, 100,  10,  40,  40 }, { 230, 160, 200, 100,  50, 120 },
    { 180,  60,  40,  40,  10,  10 }, { 120, 200, 250,  40,  80, 150 },
    { 210, 180, 120,  90,  60,  40 }, {  90,  90,  90,  20,  20,  20 },
    { 250,  90,  90, 120,  40, 160 }, { 140, 250, 180,  30, 110, 140 },
};

/* 3x5 digits, a row a nibble's low three bits, the top row first */
static const uint8_t digit_rows[10][5] = {
    { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 },
    { 7, 1, 7, 1, 7 }, { 5, 5, 7, 1, 1 }, { 7, 4, 7, 1, 7 },
    { 7, 4, 7, 5, 7 }, { 7, 1, 1, 1, 1 }, { 7, 5, 7, 5, 7 },
    { 7, 5, 7, 1, 7 },
};

/* Whether (x, y) of a cover falls on its number: two digits of 3x5 cells,
 * 8 pixels a cell, a cell apart, centred */
static int on_number(int k, int x, int y)
{
    const int cell = 8, w = 7 * cell, h = 5 * cell;
    int x0 = (CFB_SIDE - w) / 2, y0 = (CFB_SIDE - h) / 2, cx, cy, d;

    if (x < x0 || x >= x0 + w || y < y0 || y >= y0 + h)
        return 0;
    cx = (x - x0) / cell;
    cy = (y - y0) / cell;
    if (cx == 3)
        return 0;
    d = cx < 3 ? k / 10 : k % 10;
    cx = cx < 3 ? cx : cx - 4;
    return (digit_rows[d][cy] >> (2 - cx)) & 1;
}

static void make_cover(int k)
{
    struct dim *d = (struct dim *)(slots + k * CFB_SLOT_BYTES);
    pix_t *dst = (pix_t *)(d + 1);
    const uint8_t *c = cover_rgb[k];
    int x, y;

    d->width = d->height = CFB_SIDE;
    for (x = 0; x < CFB_SIDE; x++)
        for (y = 0; y < CFB_SIDE; y++)
        {
            int r = c[0] + (c[3] - c[0]) * y / (CFB_SIDE - 1);
            int g = c[1] + (c[4] - c[1]) * y / (CFB_SIDE - 1);
            int b = c[2] + (c[5] - c[2]) * y / (CFB_SIDE - 1);
            pix_t p;

            if (((x >> 4) ^ (y >> 4)) & 1)
            {
                r = r * 7 / 8;
                g = g * 7 / 8;
                b = b * 7 / 8;
            }
            p = rgb(r, g, b);
            if (x < 3 || y < 3 || x >= CFB_SIDE - 3 || y >= CFB_SIDE - 3 ||
                on_number(k, x, y))
                p = rgb(240, 240, 240);
            dst[x * CFB_SIDE + y] = p;
        }
}

static void fill_rect(uint16_t *fb, int x, int y, int w, int h, pix_t c)
{
    int i, j;

    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            fb[j * CFB_W + i] = c;
}

void cfb_paint_static(uint16_t *fb)
{
    int cap = vp_y + pf_half_height + pf_lower_half + 6;

    fill_rect(fb, 0, 0, CFB_W, CFB_H, BG_COLOUR);
    fill_rect(fb, 0, 0, CFB_W, vp_y, BAR_COLOUR);
    fill_rect(fb, 8, vp_y / 2 - 3, 60, 6, TEXT_COLOUR);
    fill_rect(fb, CFB_W - 40, vp_y / 2 - 3, 32, 6, TEXT_COLOUR);
    if (cap + 26 <= CFB_H)
    {
        fill_rect(fb, (CFB_W - 150) / 2, cap, 150, 10, 0xffff);
        fill_rect(fb, (CFB_W - 100) / 2, cap + 16, 100, 8, TEXT_COLOUR);
    }
}

/* ---- The frame --------------------------------------------------------- */

void cfb_init(void *covers, int y, int draw_h, int refl, int keep)
{
    int k;

    slots = covers;
    if (!keep)
        for (k = 0; k < CFB_COVERS; k++)
            make_cover(k);
    vp_y = y;
    pf_reflect = pf_min(pf_min(refl, PF_REFLECT_TALL), draw_h / 4);
    pf_half_height = (draw_h - pf_reflect) / 2;
    pf_lower_half = draw_h - pf_half_height;
    pf_height = draw_h;
    pf_draw_y_shift = 0;
    pf_bg_rb = BG_COLOUR & 0xf81f;
    pf_bg_g = BG_COLOUR & 0x7e0;
    recalc_offsets(true, 0, 32);
    k = slide_voff(CFB_SIDE, 0);
    band_y0 = pf_max(0, k - PF_ROW_MARGIN);
    band_y1 = pf_min(pf_half_height + pf_lower_half,
                     k + CFB_SIDE + pf_reflect + PF_ROW_MARGIN);
    cfb_rest(CFB_START);
}

void cfb_band(int *y, int *h)
{
    *y = vp_y + band_y0;
    *h = band_y1 - band_y0;
}

static int target;

void cfb_rest(int album)
{
    target = album;
    stock_rest(album);
}

/* The album nearest the middle by position */
static int middle_album(uint32_t now_us)
{
    static struct stock_cover c[2 * MAX_SLIDES_COUNT + 1];
    int n = stock_covers(now_us, CFB_ALBUMS, c, 2 * MAX_SLIDES_COUNT + 1);
    int i, best;
    PFreal near;

    if (n == 0)
        return target;
    best = c[0].album;
    near = PF_ABS(c[0].cx);
    for (i = 1; i < n; i++)
        if (PF_ABS(c[i].cx) < near)
        {
            near = PF_ABS(c[i].cx);
            best = c[i].album;
        }
    return best;
}

int cfb_click(uint32_t now_us)
{
    int to = target + 1;

    if (to >= CFB_ALBUMS || to - middle_album(now_us) > STOCK_LEAD_MAX)
        return 0;
    target = to;
    stock_retarget(target, now_us);
    return 1;
}

int cfb_frame(uint32_t now_us, uint16_t *fb, int flags, struct cfb_stats *st)
{
    pix2_t *row;
    int y, middle = target;

    buffer = fb + vp_y * CFB_W;
    frame_px = frame_slides = 0;
    /* the band, two pixels a word */
    row = (pix2_t *)(buffer + band_y0 * CFB_W);
    for (y = 0; y < (band_y1 - band_y0) * CFB_W / 2; y++)
        row[y] = BG_COLOUR | (uint32_t)BG_COLOUR << 16;

    pf_aa_now = (flags & CFB_AA) != 0;
    pf_half_now = (flags & CFB_HALF) != 0;
    stock_moving(now_us);
    if (stock_arrange(now_us, CFB_ALBUMS))
    {
        stock_render();
        middle = pf_stock_middle;
    }
    st->pixels = frame_px;
    st->slides = frame_slides;
    return middle;
}

uint32_t cfb_crc(const uint16_t *fb)
{
    const pix2_t *w = (const pix2_t *)fb;
    uint32_t v = 2166136261u;
    int i;

    for (i = 0; i < CFB_W * CFB_H / 2; i++)
        v = (v ^ w[i]) * 16777619u;
    return v;
}

/* ---- The live frame ---------------------------------------------------- */

uint32_t cfb_scene_magic(void)
{
    return PF_SCENE_MAGIC;
}

int cfb_live_frame(const void *scene, void *covers, uint16_t *fb, int y0,
                   int *y, int *h)
{
    const struct pf_scene *sc = scene;
    pix2_t *row;
    uint32_t bg2;
    int i;

    /* every row the render can reach inside the viewport, and the viewport
     * on the screen */
    if (sc->magic != (int32_t)PF_SCENE_MAGIC || y0 < 0 || sc->height <= 0 ||
        y0 + sc->height > CFB_H || sc->draw_y_shift < 0 ||
        sc->half_height < 0 || sc->lower_half < 0 || sc->reflect < 0 ||
        sc->draw_y_shift + sc->half_height + sc->lower_half > sc->height ||
        sc->band_y < 0 || sc->band_h <= 0 ||
        sc->band_y + sc->band_h > sc->height)
        return -1;
    slots = covers;
    bg2 = (uint16_t)sc->bg | (uint32_t)(uint16_t)sc->bg << 16;
    row = (pix2_t *)(fb + (y0 + sc->band_y) * CFB_W);
    for (i = 0; i < sc->band_h * CFB_W / 2; i++)
        row[i] = bg2;
    buffer = fb + (y0 + sc->draw_y_shift) * CFB_W;
    frame_px = frame_slides = 0;
    pf_scene_draw(sc);
    *y = y0 + sc->band_y;
    *h = sc->band_h;
    return 0;
}

/* ---- The live motion --------------------------------------------------- */

static struct pf_motion motion;
static int motion_on;

static int band_ok(int y0, int height, int shift, int half, int lower,
                   int reflect, int band_y, int band_h)
{
    return y0 >= 0 && height > 0 && y0 + height <= CFB_H && shift >= 0 &&
           half >= 0 && lower >= 0 && reflect >= 0 &&
           shift + half + lower <= height && band_y >= 0 && band_h > 0 &&
           band_y + band_h <= height;
}

int cfb_motion_start(const void *m, uint32_t now_us)
{
    const struct pf_motion *in = m;
    const int32_t *src = m;
    int32_t *dst = (int32_t *)&motion;
    unsigned i;

    motion_on = 0;
    if (in->magic != (int32_t)PF_SCENE_MAGIC || in->albums <= 0 ||
        in->sel < 0 || in->sel >= in->albums ||
        !band_ok(0, in->height, in->draw_y_shift, in->half_height,
                 in->lower_half, in->reflect, in->band_y, in->band_h))
        return -1;
    for (i = 0; i < sizeof(motion) / 4; i++)     /* no memcpy here */
        dst[i] = src[i];
    pf_motion_put(&motion, now_us);
    motion_on = 1;
    return 0;
}

void cfb_motion_stop(void)
{
    motion_on = 0;
}

/* An album's slot, from the motion's table */
static int motion_slot(int album)
{
    int i = album - motion.sel + STOCK_W;

    return i >= 0 && i < STOCK_KEPT ? motion.slot[i] : -1;
}

int cfb_motion_frame(uint32_t t_us, void *covers, uint16_t *fb, int y0,
                     int *y, int *h)
{
    pix2_t *row;
    uint32_t bg2;
    int i, more;

    if (!motion_on || y0 + motion.height > CFB_H)
        return -1;
    slots = covers;
    bg2 = (uint16_t)motion.bg | (uint32_t)(uint16_t)motion.bg << 16;
    row = (pix2_t *)(fb + (y0 + motion.band_y) * CFB_W);
    for (i = 0; i < motion.band_h * CFB_W / 2; i++)
        row[i] = bg2;
    buffer = fb + (y0 + motion.draw_y_shift) * CFB_W;
    frame_px = frame_slides = 0;
    more = stock_moving(t_us);
    if (stock_arrange(t_us, motion.albums))
    {
        center_slide.slide_index = motion_slot(center_slide.slide_index);
        for (i = 0; i < pf_stock_nl; i++)
            left_slides[i].slide_index = motion_slot(left_slides[i].slide_index);
        for (i = 0; i < pf_stock_nr; i++)
            right_slides[i].slide_index =
                motion_slot(right_slides[i].slide_index);
        stock_render();
    }
    *y = y0 + motion.band_y;
    *h = motion.band_h;
    if (!more)
        motion_on = 0;
    return more;
}

/* ---- The colour mode --------------------------------------------------- */

/* Two pixels of a word at once: lcd-colour.h's lcd_colour_pair(), which
 * must stay its copy. Grey is (10 R + 9 G + 4 B + 8) >> 4 on the 5- and
 * 6-bit fields; Night scales green and blue. */
void cfb_colour_rows(uint16_t *fb, int y, int h, uint32_t colour)
{
    const uint32_t m5 = 0x001f001f, m6 = 0x003f003f;
    const uint32_t gg = (colour >> 8) & 0xff, bg = colour & 0xff;
    pix2_t *w = (pix2_t *)(fb + y * CFB_W);
    int i, n = h * CFB_W / 2;

    if (colour & CFB_COLOUR_MONO)
        for (i = 0; i < n; i++)
        {
            uint32_t v = w[i];
            uint32_t b = v & m5, g = (v >> 5) & m6, r = (v >> 11) & m5;
            uint32_t l = ((10 * r + 9 * g + 4 * b + 0x00080008) >> 4) & m6;
            uint32_t l5 = (l >> 1) & m5;

            w[i] = l5 | l5 << 11 | l << 5;
        }
    else if (colour & CFB_COLOUR_TINT)
        for (i = 0; i < n; i++)
        {
            uint32_t v = w[i];

            w[i] = (v & 0xf800f800) |
                   ((((v >> 5) & m6) * gg >> 8) & m6) << 5 |
                   (((v & m5) * bg >> 8) & m5);
        }
}
