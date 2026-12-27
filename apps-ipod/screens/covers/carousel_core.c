/***************************************************************************
 * Original code from RockBox
 * was: apps/plugins/pictureflow/pictureflow.c
 * Copyright (C) 2007 Jonas Hurrelmann (j@outpo.st)
 * Copyright (C) 2007 Nicolas Pennequin
 * Copyright (C) 2007 Ariya Hidayat (ariya@kde.org) (original Qt Version)
 * GNU General Public License (version 2+)
 *
 * The carousel's 3D view: projection, cull, slide render and both motions,
 * in plain C with no Rockbox header. Three builds take this one copy, by
 * #include rather than by linking, so its pixel loops inline as they would
 * written in place:
 *   - carousel.c, the carousel on every player;
 *   - the 5G's VideoCore image (firmware/target/arm/ipod/video/bcmfw/cfb/),
 *     which draws the same frames on the BCM2722;
 *   - tools/pfgeom, which proves the cull and the cover band exact.
 * A change here changes all three: run pfgeom, and the cfb host test, whose
 * checksums Debug > BCM carousel bench compares on the 5G.
 *
 * Before the #include the includer defines pix_t, LCD_WIDTH, LCD_HEIGHT,
 * DISPLAY_WIDTH (a cover's edge) and struct dim (width, height, a cover's
 * pixels following it column-major); after it, the two functions declared
 * below: surface() and colour_column(). Optional: PFreal, PF_STOCK_MOTION,
 * PF_OPAQUE(v), PF_SLIDE_EXTRA (more fields in struct slide_data),
 * PF_TILE_LOOPS_EXTERN (pf_tile_half() and pf_tile_reflect() are the
 * includer's: carousel_run.S on the ARM players), and the measuring hooks
 * PF_STAT_PIXELS(n), PF_STAT_BLANK(), PF_STAT_SLIDE(), PF_COLUMN(x, depth)
 * and PF_COVERS_EXHAUSTIVE.
 *
 * The VideoCore's compiler sets three rules for every build:
 *   - Trap: vc4-elf-gcc 6.2.1 emits min.l/max.l against a 32-bit constant
 *     in a form that loses its source register, and the image's translator
 *     refuses to build. A clamp with a constant on either side is written
 *     pf_min()/pf_max(), whose PF_OPAQUE hides the constant there.
 *   - No 64-bit division; 64-bit multiplication is fine.
 *   - PFreal is 32 bits, so the host computes what the players do.
 *
 * Parts, in order: settings and helpers; fixed point and trig; the scene;
 * fading; rows and columns; tiles and pixel loops; the slide render;
 * occlusion and the cull; the carousel's own motion and frame; the stock
 * motion and its frame; a frame for another renderer.
 ****************************************************************************/

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifndef PFreal
#define PFreal int32_t
#endif
#ifndef PF_STOCK_MOTION
#define PF_STOCK_MOTION 1
#endif
#ifndef PF_OPAQUE
#define PF_OPAQUE(v) (v)
#endif
#ifndef PF_SLIDE_EXTRA
#define PF_SLIDE_EXTRA
#endif
#ifndef PF_STAT_PIXELS
#define PF_STAT_PIXELS(n) ((void)(n))
#endif
#ifndef PF_STAT_BLANK
#define PF_STAT_BLANK() ((void)0)
#endif
#ifndef PF_STAT_SLIDE
#define PF_STAT_SLIDE() ((void)0)
#endif
#ifndef PF_COLUMN
#define PF_COLUMN(x, depth) ((void)0)
#endif
#ifndef FORCE_INLINE
#define FORCE_INLINE inline __attribute__((always_inline))
#endif
#ifndef NO_INLINE
#define NO_INLINE __attribute__((noinline))
#endif
#ifndef BUFFER_WIDTH
#define BUFFER_WIDTH LCD_WIDTH
#endif
/* Not every build calls everything here */
#define PF_UNUSED __attribute__((unused))

#define PF_ABS(a) ((a) < 0 ? -(a) : (a))

static inline int32_t pf_min(int32_t a, int32_t b)
{
    a = PF_OPAQUE(a);
    b = PF_OPAQUE(b);
    return a < b ? a : b;
}

static inline int32_t pf_max(int32_t a, int32_t b)
{
    a = PF_OPAQUE(a);
    b = PF_OPAQUE(b);
    return a > b ? a : b;
}

/* ---- Fixed point and trig ---------------------------------------------- */

#define PFREAL_SHIFT 10
#define PFREAL_ONE (1 << PFREAL_SHIFT)
#define PFREAL_HALF (PFREAL_ONE >> 1)

#define IANGLE_MAX 1024
#define IANGLE_MASK 1023

/* A stock iPod's: five-thirds of the screen's height, 400 on a 240-row
 * screen. The middle cover is drawn a pixel each whatever this is; nearer,
 * the side covers shrink more toward their far edges. */
#define CAM_DIST (LCD_HEIGHT * 5 / 3)
#define CAM_DIST_R (CAM_DIST << PFREAL_SHIFT)
#define DISPLAY_LEFT_R (PFREAL_HALF - LCD_WIDTH * PFREAL_HALF)
#define MAXSLIDE_LEFT_R (PFREAL_HALF - DISPLAY_WIDTH * PFREAL_HALF)

static inline PFreal fmul(PFreal a, PFreal b)
{
    return (a*b) >> PFREAL_SHIFT;
}

/**
 * This version preshifts each operand, which is useful when we know how many
 * of the least significant bits will be empty, or are worried about overflow
 * in a particular calculation
 */
static inline PFreal fmuln(PFreal a, PFreal b, int ps1, int ps2)
{
    return ((a >> ps1) * (b >> ps2)) >> (PFREAL_SHIFT - ps1 - ps2);
}

/* ARMv5+ has a clz instruction equivalent to our function.
 */
#if (defined(CPU_ARM) && (ARM_ARCH > 4))
static inline int clz(uint32_t v)
{
    return __builtin_clz(v);
}

/* Otherwise, use our clz, which can be inlined */
#else
static const char clz_lut[16] = { 4, 3, 2, 2, 1, 1, 1, 1,
                                  0, 0, 0, 0, 0, 0, 0, 0 };
/* This clz is based on the log2(n) implementation at
 * http://graphics.stanford.edu/~seander/bithacks.html#IntegerLogLookup
 * It is not any faster than the one above, but trades 16B in the lookup table
 * for a savings of 12B per each inlined call.
 */
static inline int clz(uint32_t v)
{
    int r = 28;
    if (v >= 0x10000)
    {
        v >>= 16;
        r -= 16;
    }
    if (v & 0xff00)
    {
        v >>= 8;
        r -= 8;
    }
    if (v & 0xf0)
    {
        v >>= 4;
        r -= 4;
    }
    return r + clz_lut[v];
}
#endif

/* Return the maximum possible left shift for a signed int32, without
 * overflow
 */
static inline int allowed_shift(int32_t val)
{
    uint32_t uval = val ^ (val >> 31);
    return clz(uval) - 1;
}

/* Calculate num/den, with the result shifted left by PFREAL_SHIFT, by shifting
 * num and den before dividing.
 */
static inline PFreal fdiv(PFreal num, PFreal den)
{
    int shift = allowed_shift(num);
    shift = pf_min(PFREAL_SHIFT, shift);
    num <<= shift;
    den >>= PFREAL_SHIFT - shift;
    return num / den;
}

/* The render's per-column divisions, done by multiplying. Neither target's ARM
 * has a divide instruction, and -Os calls the library even for a constant
 * divisor, so each of these was a call of several dozen cycles. Both are exact:
 * tools/pfgeom checks them against plain division over every value the render
 * can reach. */

/* n / CAM_DIST, for n >= 0, once a column. CAM_DIST is 400 on the 320x240
 * players, and 400 is 16 * 25; 0x51EB851F >> 35 is the exact reciprocal of
 * 25 for any 32-bit numerator. */
static inline int div_cam_dist(int n)
{
    if (CAM_DIST != 400 || n < 0)
        return n / CAM_DIST;
    return (int)(((uint64_t)((unsigned)n >> 4) * 0x51EB851Fu) >> 35);
}

/* num / den for 0 <= num < 2^31 and den > 0, given recip = 0xffffffff / den.
 * The product is never more than one short of the quotient, which the test
 * after it puts right -- so one division buys any number of quotients by the
 * same divisor. */
static inline int div_by_recip(unsigned int num, unsigned int den,
                               unsigned int recip)
{
    unsigned int q = ((uint64_t)num * recip) >> 32;

    if ((q + 1) * den <= num)
        q++;
    return q;
}

/* warning: regenerate the table if IANGLE_MAX and PFREAL_SHIFT are changed! */
static const short sin_tab[] = {
        0,   100,   200,   297,   392,   483,   569,   650,
      724,   792,   851,   903,   946,   980,  1004,  1019,
     1024,  1019,  1004,   980,   946,   903,   851,   792,
      724,   650,   569,   483,   392,   297,   200,   100,
        0,  -100,  -200,  -297,  -392,  -483,  -569,  -650,
     -724,  -792,  -851,  -903,  -946,  -980, -1004, -1019,
    -1024, -1019, -1004,  -980,  -946,  -903,  -851,  -792,
     -724,  -650,  -569,  -483,  -392,  -297,  -200,  -100,
        0
};

static inline PFreal fsin(int iangle)
{
    iangle &= IANGLE_MASK;

    int i = (iangle >> 4);
    PFreal p = sin_tab[i];
    PFreal q = sin_tab[(i+1)];
    PFreal g = (q - p);
    return p + g * (iangle-i*16)/16;
}

static inline PFreal fcos(int iangle)
{
    return fsin(iangle + (IANGLE_MAX >> 2));
}

/* ---- The scene --------------------------------------------------------- */

/* The reflection: the bottom PF_REFLECT_SHORT or _TALL rows of each cover,
 * mirrored below it and faded toward the background a step per row,
 * starting at PF_REFLECT_ALPHA out of 256. */
#define PF_REFLECT_SHORT 12
#define PF_REFLECT_TALL  24
#define PF_REFLECT_ALPHA 96

#define MAX_SLIDES_COUNT 10
/* Number of side slides rendered per side (3 visible + 1 animation buffer) */
#define ALBUM_COVERS_NUM_SLIDES 4

struct slide_data {
    int slide_index;
    int angle;
    PFreal cx;
    PFreal cy;      /* downward shift; the flat view's pile offset, 0 in 3D */
    PFreal distance;
    int alpha;      /* flat view only -- the 3D view derives its own per frame */
    int cached_slot; /* last cache slot this slide resolved to (see surface()) */
    PF_SLIDE_EXTRA
};

/* The includer's: the bitmap a slide shows, NULL for none, setting pf_missed
 * when it stands in for a cover not loaded yet; and a column of such a
 * cover's own colour, sh rows, or NULL when that is not known. */
static inline struct dim *surface(struct slide_data *slide);
static const pix_t *colour_column(int slide_index, int sh);

static pix_t *buffer;           /* row 0 of the covers' rows */
static int pf_height;    /* viewport height (LCD_HEIGHT minus status bar) */
static int pf_half_height;      /* rows of drawable (post text-margin) height above center */
static int pf_lower_half;       /* rows of drawable (post text-margin) height below center */
static int pf_draw_y_shift;     /* rows skipped below pf_vp_y for a TOP text caption's margin */
static int pf_reflect;          /* cover rows mirrored under each cover; 0 for none */
static bool pf_parallel;        /* Spacing: side slides parallel, from recalc_offsets() */
/* The background's RGB565 channels, for fade_color() */
static unsigned int pf_bg_rb;   /* & 0xf81f */
static unsigned int pf_bg_g;    /* & 0x7e0 */
static bool pf_missed;          /* surface() stood in for a cover not loaded */

static struct slide_data center_slide;
static struct slide_data left_slides[MAX_SLIDES_COUNT];
static struct slide_data right_slides[MAX_SLIDES_COUNT];
static int itilt;
static PFreal offsetX;
static PFreal auto_slide_spacing;
#if PF_STOCK_MOTION
static bool pf_aa_now;              /* this frame's edges are smoothed */
static bool pf_half_now;            /* this frame is drawn at half width */
#endif

/**
 Updates look-up table and other stuff necessary for the rendering.
 Call this when the viewport size, the slide dimension or one of the three
 settings it takes (Spacing, Centre Margin, Slide Tuck) is changed.
 *
 * To calculate the offset that will provide the proper margin, we use the same
 * projection used to render the slides. The solution for xc, the slide center,
 * is:
 *                         xp * (zo + xs * sin(r))
 * xc = xp - xs * cos(r) + ───────────────────────
 *                                    z
 * TODO: support moving the side slides toward or away from the camera
 */
static void recalc_offsets(bool parallel, int center_margin, int tuck)
{
    PFreal xs = PFREAL_HALF - DISPLAY_WIDTH * PFREAL_HALF;
    PFreal zo;
    /* The tuck is in pixels of the 320x240 players' 128-wide cover, so it
     * shrinks with a smaller one rather than burying the nearest side slide */
    PFreal xp = (DISPLAY_WIDTH * PFREAL_HALF - PFREAL_HALF +
                center_margin * PFREAL_ONE)
                - tuck * PFREAL_ONE * DISPLAY_WIDTH / 128;
    PFreal cosr, sinr;

    pf_parallel = parallel;
    itilt = (pf_parallel ? 55 : 70) * IANGLE_MAX / 360;
    cosr = fcos(-itilt);
    sinr = fsin(-itilt);
    zo = fmuln(MAXSLIDE_LEFT_R, sinr, PFREAL_SHIFT - 2, 0);
    offsetX = xp - fmul(xs, cosr) + fmuln(xp,
        zo + fmuln(xs, sinr, PFREAL_SHIFT - 2, 0), PFREAL_SHIFT - 2, 0)
        / CAM_DIST;

    /* auto-compute side slide spacing for 3 visible slides per side.
     * We distribute 3 visible slides across 2 intervals from offsetX
     * to cx_last (the world-space cx where the last slide's far edge
     * reaches the screen border).
     */
    {
        PFreal cx_last;
        if (pf_parallel) {
            /* In parallel mode, each slide is rendered at cx=0 then
             * shifted by screen_cx = CAM_DIST*cx/(CAM_DIST_R+zo).
             * Find the canonical far-edge position (right bitmap edge
             * of a right slide rendered at cx=0), then invert the
             * shift to find the cx that reaches the screen border. */
            PFreal edge_r = fdiv(CAM_DIST * fmul(-xs, cosr),
                CAM_DIST_R + zo + fmul(-xs, sinr));
            PFreal target = -DISPLAY_LEFT_R - edge_r;
            /* Invert: cx = target * (CAM_DIST_R+zo) / CAM_DIST_R
             *            = target + target * zo / CAM_DIST_R */
            cx_last = target
                + fmuln(target, zo, PFREAL_SHIFT - 2, 0) / CAM_DIST;
        } else {
            cx_last = (-DISPLAY_LEFT_R) + fmul(xs, cosr);
        }
        PFreal span = cx_last - offsetX;
        auto_slide_spacing = pf_max(span, PFREAL_ONE) / 2;
    }
}

/* ---- Fading ------------------------------------------------------------ */

/**
   Fade the given color toward the theme background color.
   a = 256 means fully opaque (original color), a = 0 means fully bg.
 */
/* The part of a fade that depends only on the slide's alpha and the background,
 * lifted out of the pixel loop. Both background terms are whole multiplies, and
 * leaving them where they were -- inside a function called per pixel -- had the
 * loop doing four multiplies and two global loads for every pixel where two
 * multiplies do. The compiler does not lift them itself at -Os. */
struct pf_fade
{
    unsigned int a;     /* alpha, rounded to the step the blend works in */
    unsigned int rb;    /* background red/blue contribution, pre-multiplied */
    unsigned int g;     /* background green contribution */
    unsigned int pad;   /* 16 bytes, so carousel_run.S indexes with a shift */
};

static inline void fade_prepare(struct pf_fade *f, unsigned int a)
{
    a = (a + 2) & 0x1fc;
    f->a  = a;
    f->rb = pf_bg_rb * (0x100 - a);
    f->g  = pf_bg_g  * (0x100 - a);
}

/* Forced, as -Os otherwise calls it out of line from every pixel loop */
static FORCE_INLINE pix_t fade_color(pix_t c, unsigned int fa, unsigned int frb,
                                     unsigned int fg)
{
    unsigned int result;

    result  = ((c & 0xf81f) * fa + frb) & 0xf81f00;
    result |= ((c & 0x7e0)  * fa + fg)  & 0x7e000;
    return result >> 8;
}

/* ---- Rows and columns -------------------------------------------------- */

/* Where a bitmap `sh` rows tall sits in the drawable area. Shared, because two
 * separate things need the same answer and must not drift: the render, to know
 * where to start, and the frame logic, to know which rows a cover can reach.
 *
 * Clamped, because the lower loop reads its source row unsigned: a start below
 * row 0 would wrap to a huge index and read far outside the bitmap rather than
 * clipping. The upper loop needs no clamp; a negative start simply fails its
 * first test. */
static int slide_voff(int sh, PFreal cy)
{
    int voff = ((pf_half_height + pf_lower_half) - pf_reflect - sh) / 2;

    if (cy > 0)             /* the flat view's pile offset; zero in 3D */
        voff += cy >> PFREAL_SHIFT;
    if (voff > pf_half_height)
        voff = pf_half_height;
    return voff;
}

/* The rows a slide can write to, measured from the top of the viewport. Empty
 * if the slide has no bitmap.
 *
 * Both of render_slide_clipped()'s loops start at the middle row and step by
 * dy, so a slide is at its tallest where dy is at its least -- face-on, at
 * dy == PFREAL_ONE, occupying exactly its own sh rows from slide_voff(). That
 * bound holds whatever the tilt, which is why this can be had up front rather
 * than counted as the columns are walked.
 *
 * Except that dy dips a whisker below PFREAL_ONE at the outer edge of a slide
 * as wide as DISPLAY_WIDTH: zo is worked out from DISPLAY_WIDTH - 1 while the
 * xs term reaches DISPLAY_WIDTH, so the two cancel one PFREAL_HALF short and
 * dy bottoms out at 1021/1024. The lower loop takes a ceiling, so any shortfall
 * at all buys a whole extra row -- one, since 160 rows of cover at 3/1024 over
 * is half a row. PF_ROW_MARGIN covers it with a row to spare; tools/pfgeom
 * checks the bound against the rows a render really wrote. */
#define PF_ROW_MARGIN 2

/* The rows a cover sh rows tall can write to at pile offset cy. In 3D (cy
 * 0) a shorter cover's rows lie inside a taller one's. */
static void cover_rows_for(int sh, PFreal cy, int *y0, int *y1)
{
    int voff = slide_voff(sh, cy);

    *y0 = pf_max(0, voff - PF_ROW_MARGIN) + pf_draw_y_shift;
    *y1 = pf_min(pf_half_height + pf_lower_half,
              voff + sh + pf_min(pf_reflect, sh) + PF_ROW_MARGIN)
        + pf_draw_y_shift;
}

static void slide_rows(struct slide_data *slide, int *y0, int *y1)
{
    struct dim *bmp = surface(slide);

    if (!bmp)
    {
        *y0 = pf_height;
        *y1 = 0;
        return;
    }
    cover_rows_for(bmp->height, slide->cy, y0, y1);
}

/* The screen columns a slide would occupy, [*x0, *x1), clipped to the display.
 * False if it lands entirely off-screen.
 *
 * Same projection as render_slide()'s, run on the slide's two vertical edges
 * instead of every column -- a handful of divisions rather than a walk. Used to
 * work out what hides what before anything is drawn. */
static bool slide_x_range(struct slide_data *slide, int *x0, int *x1)
{
    struct dim *bmp = surface(slide);
    PFreal cosr, sinr, zo, screen_cx, render_cx, xs, xp;
    int sw, lo, hi;

    if (!bmp || slide->angle > 255 || slide->angle < -255)
        return false;

    sw = bmp->width;
    cosr = fcos(slide->angle);
    sinr = fsin(slide->angle);
    zo = PFREAL_ONE * slide->distance
       - fmuln(MAXSLIDE_LEFT_R, PF_ABS(sinr), PFREAL_SHIFT - 2, 0);
    screen_cx = (pf_parallel && slide->angle != 0)
        ? fdiv(CAM_DIST * slide->cx, CAM_DIST_R + zo) : 0;
    render_cx = (screen_cx != 0) ? 0 : slide->cx;

    xs = -sw * PFREAL_HALF + PFREAL_HALF;        /* left edge */
    xp = fdiv(CAM_DIST * (render_cx + fmul(xs, cosr)),
              CAM_DIST_R + zo + fmul(xs, sinr)) + screen_cx;
    lo = (pf_max(DISPLAY_LEFT_R, xp) - DISPLAY_LEFT_R + PFREAL_ONE - 1)
         >> PFREAL_SHIFT;

    xs = sw * PFREAL_HALF;                       /* right edge */
    xp = fdiv(CAM_DIST * (render_cx + fmul(xs, cosr)),
              CAM_DIST_R + zo + fmul(xs, sinr)) + screen_cx;
    hi = (xp - DISPLAY_LEFT_R + PFREAL_ONE - 1) >> PFREAL_SHIFT;

    lo = pf_max(lo, 0);
    hi = pf_min(hi, LCD_WIDTH);
    *x0 = lo;
    *x1 = hi;
    return lo < hi;
}

/* The rows the centre slide and `nside` slides each side can write to */
static void PF_UNUSED slides_rows(int nside, int *y0, int *y1)
{
    int lo, hi, a, b, i;

    slide_rows(&center_slide, &lo, &hi);
    for (i = 0; i < nside; i++)
    {
        slide_rows(&left_slides[i], &a, &b);
        lo = pf_min(lo, a);
        hi = pf_max(hi, b);
        slide_rows(&right_slides[i], &a, &b);
        lo = pf_min(lo, a);
        hi = pf_max(hi, b);
    }
    *y0 = lo;
    *y1 = hi;
}

/* ---- Tiles and pixel loops --------------------------------------------- */

/* Slides are drawn in tiles: PF_TILE_W columns -- one 16-byte cache line of a
 * row -- a band of PF_TILE_ROWS rows at a time. The PP502x cache is 4-way with
 * 128 sets of 16-byte lines, so rows 16 apart share a set and only 64 rows of
 * one column can be cached at once. Drawn a whole column at a time, a cover
 * column (up to 160 rows) evicts its own lines before the next column, which
 * shares every one of them, comes to write to them; tiled, each line is fetched
 * once for all eight, and a pixel costs ~20% less on the 5G. */
#define PF_TILE_W    8
#define PF_TILE_ROWS 32

/* One column of a tile, from the middle row outward: upward or downward. */
struct pf_col
{
    const pix_t *src;   /* the source column */
    pix_t *px;          /* next pixel to write */
    int p;              /* source row, fixed point */
    int dp;             /* step in p per row: -dy upward, +dy downward */
    int n;              /* rows left to write */
    int wide;           /* 1: each pixel also goes to the column on its right */
};

#ifdef PF_TILE_LOOPS_EXTERN
/* The includer's (carousel_run.S on the ARM players): the C under #else,
 * pixel for pixel. Both return the pixels written. */
int pf_tile_half(struct pf_col *cols, int ncols, int step,
                 const struct pf_fade *f);
int pf_tile_reflect(struct pf_col *rf, int ncols, const struct pf_fade *t,
                    int base);
#else
/* `n` pixels of one column, from where it left off, `step` apart in the
 * framebuffer. The two runs are functions of their own, never inlined, so that
 * everything a pixel touches stays in a register: folded into the tile loop at
 * -Os the faded run reloaded its fade terms and its pointer from the stack on
 * every pixel, at nearly twice the cost of the arithmetic it does. Unrolled,
 * because -Os will not and the loop branch is a quarter of an opaque pixel. */
static void NO_INLINE draw_run(struct pf_col *k, int n, int step)
{
    const pix_t *src = k->src;
    pix_t *pixel = k->px;
    unsigned int p = k->p;
    const int dp = k->dp;

    if (k->wide)
    {
        for (; n > 0; n--)
        {
            pix_t c = src[p >> PFREAL_SHIFT];

            pixel[0] = pixel[1] = c;
            p += dp; pixel += step;
        }
    }
    for (; n >= 4; n -= 4)
    {
        *pixel = src[p >> PFREAL_SHIFT]; p += dp; pixel += step;
        *pixel = src[p >> PFREAL_SHIFT]; p += dp; pixel += step;
        *pixel = src[p >> PFREAL_SHIFT]; p += dp; pixel += step;
        *pixel = src[p >> PFREAL_SHIFT]; p += dp; pixel += step;
    }
    while (n-- > 0)
    {
        *pixel = src[p >> PFREAL_SHIFT]; p += dp; pixel += step;
    }
    k->p = p;
    k->px = pixel;
}

static void NO_INLINE draw_run_faded(struct pf_col *k, int n, int step,
                                     const struct pf_fade *f)
{
    const pix_t *src = k->src;
    pix_t *pixel = k->px;
    unsigned int p = k->p;
    const int dp = k->dp;
    const unsigned int fa = f->a, frb = f->rb, fg = f->g;

    if (k->wide)
    {
        for (; n > 0; n--)
        {
            pix_t c = fade_color(src[p >> PFREAL_SHIFT], fa, frb, fg);

            pixel[0] = pixel[1] = c;
            p += dp; pixel += step;
        }
    }
    for (; n >= 2; n -= 2)
    {
        *pixel = fade_color(src[p >> PFREAL_SHIFT], fa, frb, fg);
        p += dp; pixel += step;
        *pixel = fade_color(src[p >> PFREAL_SHIFT], fa, frb, fg);
        p += dp; pixel += step;
    }
    if (n > 0)
    {
        *pixel = fade_color(src[p >> PFREAL_SHIFT], fa, frb, fg);
        p += dp; pixel += step;
    }
    k->p = p;
    k->px = pixel;
}

/* Draw one half, upper or lower, of a tile's columns a band at a time. `step`
 * is the framebuffer stride in the half's direction; `f` is NULL for an opaque
 * slide. Returns the pixels written. */
static int pf_tile_half(struct pf_col *cols, int ncols, int step,
                        const struct pf_fade *f)
{
    int total = 0;
    bool more = true;

    while (more)
    {
        more = false;
        for (int c = 0; c < ncols; c++)
        {
            struct pf_col *k = &cols[c];
            int n = pf_min(k->n, PF_TILE_ROWS);

            if (n <= 0)
                continue;
            k->n -= n;
            more |= (k->n > 0);
            total += n << k->wide;
            if (f)
                draw_run_faded(k, n, step, f);
            else
                draw_run(k, n, step);
        }
    }
    return total;
}

/* A column's reflection, downward, each pixel faded by its source row's entry in
 * `t`: t[0] is source row `base`, the reflection's faintest. Trap: one faded run
 * per alpha instead costs ~100 cycles a column per step on the 5G, and a step
 * per row then adds ~40% to the whole render; this lookup costs nothing. */
static void NO_INLINE draw_run_reflect(struct pf_col *k, int step,
                                       const struct pf_fade *t, int base)
{
    const pix_t *src = k->src;
    pix_t *pixel = k->px;
    unsigned int p = k->p;
    const int dp = k->dp;

    for (int n = k->n; n > 0; n--)
    {
        unsigned int row = p >> PFREAL_SHIFT;
        const struct pf_fade *f = &t[row - base];

        pixel[0] = fade_color(src[row], f->a, f->rb, f->g);
        if (k->wide)
            pixel[1] = pixel[0];
        p += dp; pixel += step;
    }
}

static int pf_tile_reflect(struct pf_col *rf, int ncols,
                           const struct pf_fade *t, int base)
{
    int total = 0;

    for (int c = 0; c < ncols; c++)
        if (rf[c].n > 0)
        {
            total += rf[c].n << rf[c].wide;
            draw_run_reflect(&rf[c], BUFFER_WIDTH, t, base);
        }
    return total;
}
#endif /* PF_TILE_LOOPS_EXTERN */

static void draw_tile(struct pf_col *up, struct pf_col *lo,
                      struct pf_col *rf, int ncols, const struct pf_fade *f,
                      const struct pf_fade *t, int base)
{
    int px = pf_tile_half(up, ncols, -BUFFER_WIDTH, f)
           + pf_tile_half(lo, ncols, BUFFER_WIDTH, f);

    if (t)
        px += pf_tile_reflect(rf, ncols, t, base);
    PF_STAT_PIXELS(px);
}

#if PF_STOCK_MOTION
/* A cover's slanted top or bottom edge, a pixel per column, blended by how
 * much of it the cover takes: `c` in 256ths. At the top it is the pixel above
 * the column, which the cover does not draw; at the bottom it is the column's
 * last, whose `under` is read before the tile overwrites it. */
struct pf_edge
{
    pix_t *at;
    pix_t color;        /* top: the cover's, faded as the slide is */
    pix_t under;        /* bottom: what the cover drew over */
    unsigned int c;     /* 0 for no edge in this column */
};

static inline pix_t edge_mix(pix_t over, pix_t under, unsigned int c)
{
    unsigned int a = (c + 2) & 0x1fc;

    return fade_color(over, a, (under & 0xf81f) * (0x100 - a),
                      (under & 0x7e0) * (0x100 - a));
}

static void NO_INLINE draw_edges(const struct pf_edge *top,
                                 const struct pf_edge *bot, int ncols)
{
    for (int c = 0; c < ncols; c++)
    {
        if (top[c].c)
            *top[c].at = edge_mix(top[c].color, *top[c].at, top[c].c);
        if (bot[c].c)
            *bot[c].at = edge_mix(*bot[c].at, bot[c].under, bot[c].c);
    }
}
#endif

/* ---- The slide render -------------------------------------------------- */

/**
 * Render a single slide
 * Where xc is the slide's horizontal offset from center, xs is the horizontal
 * on the slide from its center, zo is the slide's depth offset from the plane
 * of the display, r is the angle at which the slide is tilted, and xp is the
 * point on the display corresponding to xs on the slide, the projection
 * formulas are:
 *
 *      z * (xc + xs * cos(r))
 * xp = ──────────────────────
 *       z + zo + xs * sin(r)
 *
 *      z * (xc - xp) - xp * zo
 * xs = ────────────────────────
 *      xp * sin(r) - z * cos(r)
 *
 * We use the xp projection once, to find the left edge of the slide on the
 * display. From there, we use the xs reverse projection to find the horizontal
 * offset from the slide center of each column on the screen, until we reach
 * the right edge of the slide, or the screen. The reverse projection can be
 * optimized by saving the numerator and denominator of the fraction, which can
 * then be incremented by (z + zo) and sin(r) respectively.
 */

/* Draw only columns in [x_from, x_to). The projection's state is carried
 * forward a column at a time, so the walk starts at the slide's left edge and
 * jumps the hidden columns before x_from rather than stepping through them. */
static void render_slide_clipped(struct slide_data *slide, const int alpha,
                                 int x_from, int x_to)
{
    const pix_t *solid = NULL;

    pf_missed = false;
    struct dim *bmp = surface(slide);
    if (!bmp) {
        return;
    }
    if (pf_missed && x_from < x_to)
    {
        solid = colour_column(slide->slide_index, bmp->height);
        PF_STAT_BLANK();
    }
    if (slide->angle > 255 || slide->angle < -255)
        return;
    /* Wholly hidden, which the cull makes common: skip the projection set-up,
     * which is several divisions before the walk even starts. */
    if (x_from >= x_to)
        return;
    PF_STAT_SLIDE();
    pix_t *src = (pix_t*)(sizeof(struct dim) + (char *)bmp);

    const int sw = bmp->width;
    const int sh = bmp->height;
    const PFreal slide_left = PF_OPAQUE(-sw * PFREAL_HALF + PFREAL_HALF);
    const int w = LCD_WIDTH;

    PFreal cosr = fcos(slide->angle);
    PFreal sinr = fsin(slide->angle);
    PFreal zo = PFREAL_ONE * slide->distance
        - fmuln(MAXSLIDE_LEFT_R, PF_ABS(sinr), PFREAL_SHIFT - 2, 0);

    /* For parallel rendering, project the slide as if cx=0 (canonical tilt),
     * then shift horizontally to the true screen position. */
    PFreal screen_cx = (pf_parallel && slide->angle != 0)
        ? fdiv(CAM_DIST * slide->cx, CAM_DIST_R + zo) : 0;
    PFreal render_cx = (screen_cx != 0) ? 0 : slide->cx;

    PFreal xs = slide_left, xsnum, xsnumi, xsden, xsdeni;
    PFreal xp = fdiv(CAM_DIST * (render_cx + fmul(xs, cosr)),
        (CAM_DIST_R + zo + fmul(xs,sinr)));

    xp += screen_cx;
    int xi = (pf_max(DISPLAY_LEFT_R, xp) - DISPLAY_LEFT_R + PFREAL_ONE - 1)
        >> PFREAL_SHIFT;
    xp = DISPLAY_LEFT_R + xi * PFREAL_ONE;
    if (xi >= w) {
        return;
    }
    PFreal xp_local = xp - screen_cx;
    xsnum = CAM_DIST * (render_cx - xp_local)
        - fmuln(xp_local, zo, PFREAL_SHIFT - 2, 0);
    xsden = fmuln(xp_local, sinr, PFREAL_SHIFT - 2, 0) - CAM_DIST * cosr;
    xs = fdiv(xsnum, xsden);

    xsnumi = -CAM_DIST_R - zo;
    xsdeni = sinr;
    int x;
    int dy = PFREAL_ONE;
    const int half_height = pf_half_height;
    const int lower_half = pf_lower_half;
    const bool perspective = (zo != 0 || slide->angle != 0);
    /* sh (the decoded cover's own height, after FORMAT_KEEP_ASPECT scaling
     * into the DISPLAY_WIDTH x DISPLAY_HEIGHT box) is rarely equal to
     * pf_height -- e.g. square album art is width-limited by DISPLAY_WIDTH,
     * so sh ends up well short of DISPLAY_HEIGHT, let alone this theme's own
     * pf_height. vertical_offset centers whatever the real sh is within the
     * viewport: positive when the image is shorter than the viewport (equal
     * blank margin top and bottom), negative when it's taller (equal crop
     * top and bottom). Without this, the split was implicitly anchored to
     * the viewport's own half_height regardless of sh, which only matched
     * the original plugin's fixed full-screen numbers by coincidence (see
     * the removed pf_display_offs) -- any other sh left the image sitting
     * top-anchored, with a blank gap only at the bottom. */
    /* cy shifts the image down within that centred position -- the flat view's
     * pile offset, and zero in the 3D view. Clamped, because the lower loop
     * reads its source row unsigned: a start below row 0 would wrap to a huge
     * index and read far outside the bitmap rather than clipping. The upper
     * loop needs no clamp; a negative start simply fails its first test. */
    const int vertical_offset = slide_voff(sh, slide->cy);
    const int p_start_upper = (half_height - 1 - vertical_offset) * PFREAL_ONE;
    const int p_start_lower = (half_height - vertical_offset) * PFREAL_ONE;
    /* Once per slide, not once per pixel -- see struct pf_fade. */
    /* Not named `fade`: that is the module-level animation ramp this function
     * has no business shadowing. */
    struct pf_fade fd;
    fade_prepare(&fd, alpha);
    const struct pf_fade *f = (alpha == 256) ? NULL : &fd;

    /* The reflection's fade, one entry per source row from rbase, its faintest,
     * down to the cover's bottom edge: each row's alpha is the one at its
     * middle, scaled by the slide's own. */
    const int refl = pf_min(pf_reflect, sh);
    const int rbase = sh - refl;
    /* static: off the main stack, and never re-entered */
    static struct pf_fade rfd[PF_REFLECT_TALL];
    const struct pf_fade *t = NULL;

    if (refl > 0)
    {
        for (int i = 0; i < refl; i++)
        {
            int a = PF_REFLECT_ALPHA * (2 * i + 1) / (2 * refl);

            fade_prepare(&rfd[i], (unsigned)(a * alpha) >> 8);
        }
        t = rfd;
    }

    /* Walked a column at a time, which is the order the source is stored in
     * (art_sizes.h keeps the coverflow thumbnails column-major for exactly
     * this), and drawn a tile at a time -- see PF_TILE_W. Each column is
     * collected as its projection is worked out, and a tile is drawn once its
     * last column is in.
     *
     * Trap: writing along rows instead is ~20% slower than even the untiled
     * column walk: the column-major source is then read across its stride,
     * and the misses move from the stores onto the loads. */
    struct pf_col tile_up[PF_TILE_W], tile_lo[PF_TILE_W];
    struct pf_col tile_rf[PF_TILE_W];
    int ncols = 0;
#if PF_STOCK_MOTION
    /* static: off the main stack, and never re-entered */
    static struct pf_edge edge_top[PF_TILE_W], edge_bot[PF_TILE_W];
    /* At half width an even column also draws the odd one on its right, and
     * the edges go unsmoothed */
    const bool half = pf_half_now;
    const bool aa = pf_aa_now && !half;
#else
    const bool half = false;
#endif
    bool skip = false;      /* this column was drawn by the one on its left */

#define LCDADDR(x, y) (&buffer[(y)*BUFFER_WIDTH + (x)])

    /* Nothing at or past x_to is drawn, so the walk stops there. */
    for (x = xi; x < x_to; x++) {
        /* Rounding in the reverse projection above can leave xs a fraction
         * below the slide's left edge. The cast is unsigned, so that would
         * wrap to a huge column and break out of the loop, truncating the
         * slide mid-render rather than drawing its first column. */
        if (xs < slide_left)
            xs = slide_left;
        int column = (unsigned)(xs - slide_left) >> PFREAL_SHIFT;
        if (column >= sw)
            break;

        /* Hidden: jump the walk straight to x_from. Its numerator and
         * denominator step by fixed amounts, so k steps are one multiply. */
        if (x < x_from)
        {
            int k = x_from - x;

            if (perspective)
            {
                xsnum += k * xsnumi;
                xsden += k * xsdeni;
                xs = fdiv(xsnum, xsden);
            } else
                xs += k * PFREAL_ONE;
            x = x_from - 1;
            continue;
        }

        if (skip)
        {
            skip = false;
            if ((x & (PF_TILE_W - 1)) == PF_TILE_W - 1)
            {
                draw_tile(tile_up, tile_lo, tile_rf, ncols, f, t, rbase);
                ncols = 0;
            }
            goto next_column;
        }

        if (perspective)
            dy = div_cam_dist(CAM_DIST_R + zo + fmul(xs, sinr));
        PF_COLUMN(x, perspective ? CAM_DIST_R + zo + fmul(xs, sinr)
                                 : CAM_DIST_R);

        const pix_t *ptr = solid ? solid : &src[column * sh];
        /* The rows each half draws: upward from the middle row while p stays
         * at or above plim, downward while it stays below plo. */
        int plim = pf_max(0, p_start_upper - (half_height-1) * dy);
        int plo = pf_min(sh * PFREAL_ONE, p_start_lower + lower_half * dy);
        unsigned int recip = 0xffffffffu / dy;
        struct pf_col *u = &tile_up[ncols], *l = &tile_lo[ncols];

        u->src = l->src = ptr;
        u->wide = l->wide = 0;
        u->p = p_start_upper;
        u->dp = -dy;
        u->px = LCDADDR(x, half_height - 1);
        u->n = (p_start_upper >= plim)
             ? div_by_recip(p_start_upper - plim, dy, recip) + 1 : 0;
        l->p = p_start_lower;
        l->dp = dy;
        l->px = LCDADDR(x, half_height);
        l->n = (plo > p_start_lower)
             ? div_by_recip(plo - p_start_lower + dy - 1, dy, recip) : 0;

        /* The reflection takes the rows the lower half left, if the cover's
         * bottom edge came before the screen's. Its source row is the lower
         * half's, mirrored about that edge: p past the edge reads 2 sh - p. */
        if (t)
        {
            struct pf_col *r = &tile_rf[ncols];
            int rem = (plo == sh * PFREAL_ONE) ? lower_half - l->n : 0;
            int q = 2 * sh * PFREAL_ONE - 1 - (p_start_lower + l->n * dy);
            int n = (rem > 0 && q >= rbase * PFREAL_ONE)
                  ? div_by_recip(q - rbase * PFREAL_ONE, dy, recip) + 1 : 0;

            r->src = ptr;
            r->wide = 0;
            r->px = LCDADDR(x, half_height + l->n);
            r->p = q;
            r->dp = -dy;
            r->n = pf_min(n, rem);
        }

#if PF_STOCK_MOTION
        if (aa)
        {
            struct pf_edge *et = &edge_top[ncols], *eb = &edge_bot[ncols];

            /* The top: the upper run ran out of cover, not of screen, with a
             * row left above it. p_last is under one row of source short of
             * the edge, so the share is p_last / dy. */
            et->c = 0;
            if (u->n > 0 && u->n < half_height)
            {
                unsigned int p_last = p_start_upper - (u->n - 1) * dy;

                et->c = (p_last * recip) >> 24;
                et->at = LCDADDR(x, half_height - 1 - u->n);
                et->color = f ? fade_color(ptr[0], f->a, f->rb, f->g)
                              : ptr[0];
            }
            /* The bottom: the lower run ran out of cover, and no reflection
             * carries on from it. Its last pixel spans more than the source
             * has left by however much the share is short of a whole one. */
            eb->c = 0;
            if (l->n > 0 && plo == sh * PFREAL_ONE
                && !(t && tile_rf[ncols].n > 0))
            {
                unsigned int left = sh * PFREAL_ONE
                                  - (p_start_lower + (l->n - 1) * dy);
                unsigned int c = (left >= (unsigned)dy)
                               ? 256 : (left * recip) >> 24;

                if (c < 256)
                {
                    eb->c = c;
                    eb->at = LCDADDR(x, half_height + l->n - 1);
                    eb->under = *eb->at;
                }
            }
        }
#endif

        /* A tile ends where a cache line does, not after PF_TILE_W columns
         * counted from wherever the slide happens to start. */
        if (++ncols == PF_TILE_W || (x & (PF_TILE_W - 1)) == PF_TILE_W - 1)
        {
            draw_tile(tile_up, tile_lo, tile_rf, ncols, f, t, rbase);
#if PF_STOCK_MOTION
            if (aa)
                draw_edges(edge_top, edge_bot, ncols);
#endif
            ncols = 0;
        }

next_column:
        if (perspective)
        {
            xsnum += xsnumi;
            xsden += xsdeni;
            xs = fdiv(xsnum, xsden);
        } else
            xs += PFREAL_ONE;

        /* The odd column on an even one's right is the slide's and is drawn:
         * the even one draws it too. A slide's odd first column and even last
         * one draw only themselves, so its edges stay where they are. An even
         * column never ends a tile, so it is still in this one. */
        if (half && !(x & 1) && ncols > 0 && x + 1 < x_to
            && ((unsigned)(pf_max(xs, slide_left) - slide_left) >> PFREAL_SHIFT)
               < (unsigned)sw)
        {
            tile_up[ncols - 1].wide = tile_lo[ncols - 1].wide = 1;
            tile_rf[ncols - 1].wide = 1;
            skip = true;
        }
    }
    if (ncols > 0)
    {
        draw_tile(tile_up, tile_lo, tile_rf, ncols, f, t, rbase);
#if PF_STOCK_MOTION
        if (aa)
            draw_edges(edge_top, edge_bot, ncols);
#endif
    }
}

static void render_slide(struct slide_data *slide, const int alpha)
{
    render_slide_clipped(slide, alpha, 0, LCD_WIDTH);
}

/* How many source rows one screen row covers at screen column x -- the render
 * loop's `dy`, worked out for a single column instead of walked to.
 *
 * This is the whole of the "does this slide hide that one" question: both loops
 * in render_slide_clipped() start at the middle row and step by dy, so the
 * number of rows a column draws falls as dy rises, and two slides sharing a
 * vertical offset are ordered by dy alone. */
static int slide_dy_at(struct slide_data *slide, int x)
{
    struct dim *bmp = surface(slide);
    PFreal cosr, sinr, zo, screen_cx, render_cx, xp_local, xsnum, xsden, xs;
    PFreal slide_left;

    if (!bmp)
        return 0;

    cosr = fcos(slide->angle);
    sinr = fsin(slide->angle);
    zo = PFREAL_ONE * slide->distance
       - fmuln(MAXSLIDE_LEFT_R, PF_ABS(sinr), PFREAL_SHIFT - 2, 0);
    screen_cx = (pf_parallel && slide->angle != 0)
        ? fdiv(CAM_DIST * slide->cx, CAM_DIST_R + zo) : 0;
    render_cx = (screen_cx != 0) ? 0 : slide->cx;

    xp_local = (DISPLAY_LEFT_R + x * PFREAL_ONE) - screen_cx;
    xsnum = CAM_DIST * (render_cx - xp_local)
          - fmuln(xp_local, zo, PFREAL_SHIFT - 2, 0);
    xsden = fmuln(xp_local, sinr, PFREAL_SHIFT - 2, 0) - CAM_DIST * cosr;
    xs = fdiv(xsnum, xsden);

    slide_left = PF_OPAQUE(-bmp->width * PFREAL_HALF + PFREAL_HALF);
    if (xs < slide_left)        /* the render clamps before it takes dy */
        xs = slide_left;

    return (CAM_DIST_R + zo + fmul(xs, sinr)) / CAM_DIST;
}

/* Whether `near`, drawn over `far`, really hides it across screen columns
 * [a, b]. Every drawn pixel is opaque -- fade_color() blends toward
 * pf_bg_color and never reads the framebuffer -- so what it hides is wasted
 * work rather than part of a blend.
 *
 * Both slides must share a vertical offset, which is what the height and cy
 * tests are: voff is worked out from those two alone, and without a shared one
 * the two are not even anchored to the same row.
 *
 * Given that, `near` is the taller of the two wherever its dy is the lower.
 * An untilted slide in the plane of the display -- the centre slide at rest --
 * takes that outright: its dy is exactly PFREAL_ONE and no slide's dy is ever
 * less, because zo grows with the tilt at the same rate the xs term can
 * subtract. Everything else is sampled: dy is a smooth function of the screen
 * column for both slides, so the two ends and the middle of the overlap settle
 * it. Getting this wrong leaves a stripe of whatever was in the framebuffer
 * before, which no later pass repairs, so tools/pfgeom checks the sampling
 * against a full every-column comparison rather than it being argued about. */
static bool slide_covers(struct slide_data *near, struct slide_data *far,
                         int a, int b)
{
    struct dim *n = surface(near), *f = surface(far);
    int mid = a + (b - a) / 2;

    if (b < a || !n || !f)
        return false;
    if (n->height != f->height || near->cy != far->cy)
        return false;
    if (near->angle == 0 && near->distance == 0)
        return true;
#ifdef PF_COVERS_EXHAUSTIVE
    if (PF_COVERS_EXHAUSTIVE)       /* pfgeom -x: every column, not three */
    {
        for (int x = a; x <= b; x++)
            if (slide_dy_at(near, x) > slide_dy_at(far, x))
                return false;
        return true;
    }
#endif
    return slide_dy_at(near, a)   <= slide_dy_at(far, a)
        && slide_dy_at(near, mid) <= slide_dy_at(far, mid)
        && slide_dy_at(near, b)   <= slide_dy_at(far, b);
}

/* ---- Occlusion and the cull -------------------------------------------- */

/* Columns a side slide need not draw because slides already drawn over it cover
 * them -- its neighbours nearer the centre, and the centre slide itself.
 *
 * One side at a time, working outwards, which is the reverse of the order they
 * are drawn in: index 0 is painted last and so sits on top of index 1, and the
 * centre slide is painted after all of them. `cover` collects the slides above
 * this one, in the order they cover the screen, and the run they make between
 * them is [span, edge).
 *
 * For each slide, the walk starts at its own inner edge and asks each member of
 * that run in turn whether it hides this slide. It stops at the first gap or
 * the first member that cannot be shown to -- and culls up to whatever it
 * reached, so one member that does not carry costs only its own stretch rather
 * than the whole claim. That matters because the runs are genuinely mixed:
 * coverflow_animate() gives index 0 an angle of its own on whichever side the
 * scroll is coming from, and the centre slide tilts throughout.
 *
 * Everything is trimmed by PF_CULL_MARGIN before being relied on, because
 * slide_x_range() solves for the slide's edges directly while the render walks
 * columns one step at a time, and the two can land a column apart.
 *
 * Left and right are the same walk with the columns mirrored, so the code below
 * reads as the right-hand side throughout and the caller unmirrors the answer. */
#define PF_CULL_MARGIN 1
#define PF_CULL_MIRROR(v) (LCD_WIDTH - 1 - (v))

static void cull_side(struct slide_data *side, int nside, const int *alpha,
                      int center_alpha, int *edge_out, bool right)
{
    struct slide_data *cover[MAX_SLIDES_COUNT + 1];
    int cover_lo[MAX_SLIDES_COUNT + 1];
    int cover_hi[MAX_SLIDES_COUNT + 1];
    int n_cover = 0;
    int i, k, x0, x1, lo, hi;
    int edge = 0, span = LCD_WIDTH;

    if (center_alpha > 0 && slide_x_range(&center_slide, &x0, &x1))
    {
        lo = (right ? x0 : LCD_WIDTH - x1) + PF_CULL_MARGIN;
        hi = (right ? x1 : LCD_WIDTH - x0) - PF_CULL_MARGIN;
        if (hi > lo)
        {
            cover[0] = &center_slide;
            cover_lo[0] = lo;
            cover_hi[0] = hi;
            n_cover = 1;
            span = lo;
            edge = hi;
        }
    }

    for (i = 0; i < nside; i++)
    {
        edge_out[i] = right ? 0 : LCD_WIDTH;

        if (alpha[i] <= 0)              /* not drawn: nothing to cull, and it
                                         * covers nothing either */
            continue;
        if (!slide_x_range(&side[i], &x0, &x1))
            continue;
        lo = right ? x0 : LCD_WIDTH - x1;
        hi = right ? x1 : LCD_WIDTH - x0;

        if (n_cover && lo - PF_CULL_MARGIN >= span)
        {
            int reached = lo - PF_CULL_MARGIN;

            for (k = 0; k < n_cover; k++)
            {
                int last;

                if (cover_hi[k] <= reached)     /* behind the walk already */
                    continue;
                if (cover_lo[k] > reached)      /* a gap: nothing beyond it */
                    break;

                last = pf_min(cover_hi[k], pf_min(hi, edge)) - 1;
                if (last < reached)
                    break;
                if (!slide_covers(cover[k], &side[i],
                                  right ? reached : PF_CULL_MIRROR(last),
                                  right ? last : PF_CULL_MIRROR(reached)))
                    break;
                reached = last + 1;
            }
            if (reached > lo)
                edge_out[i] = right ? reached : LCD_WIDTH - reached;
        }

        lo += PF_CULL_MARGIN;
        hi -= PF_CULL_MARGIN;
        if (hi <= lo)
            continue;

        if (lo > edge)                  /* a gap: this starts a fresh run */
        {
            n_cover = 0;
            span = lo;
            edge = hi;
        }
        else if (hi > edge)             /* carries the run further out */
        {
            edge = hi;
            span = pf_min(span, lo);
        }
        else
            continue;                   /* wholly inside the run already there */

        cover[n_cover] = &side[i];
        cover_lo[n_cover] = lo;
        cover_hi[n_cover] = hi;
        n_cover++;
    }
}

/* ---- The carousel's own motion and frame ------------------------------- */

/* Every slide at rest, `center` in the middle */
static void PF_UNUSED coverflow_idle(int center)
{
    center_slide.angle = 0;
    center_slide.cx = 0;
    center_slide.cy = 0;
    center_slide.distance = 0;
    center_slide.slide_index = center;

    int i;
    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        struct slide_data *si = &left_slides[i];
        si->angle = itilt;
        si->cx = -(offsetX + auto_slide_spacing * i);
        si->cy = 0;
        si->slide_index = center - 1 - i;
        si->distance = 0;
    }

    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        struct slide_data *si = &right_slides[i];
        si->angle = -itilt;
        si->cx = offsetX + auto_slide_spacing * i;
        si->cy = 0;
        si->slide_index = center + 1 + i;
        si->distance = 0;
    }
}

/* The two layouts, mid-flip. `s` is the direction (the scroll's step), and
 * ftick how far through the gap between two covers this frame has got: 0 at the
 * start, PFREAL_ONE at the end. Everything above the call -- the timing, the
 * boundary snap that reassigns slide_index, the loader wake-ups -- is layout
 * independent, and stays in one copy in update_scroll_animation(). */
static void PF_UNUSED coverflow_animate(int s, int tick, int neg, PFreal ftick)
{
    int i;

    center_slide.angle = (s * tick * itilt) >> 16;
    center_slide.cx = -s * fmul(offsetX, ftick);
    center_slide.cy = 0;

    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        struct slide_data *si = &left_slides[i];
        si->angle = itilt;
        si->cx =
            -(offsetX + auto_slide_spacing * i + s
                        * fmul(auto_slide_spacing, ftick));
        si->cy = 0;
    }

    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        struct slide_data *si = &right_slides[i];
        si->angle = -itilt;
        si->cx =
            offsetX + auto_slide_spacing * i - s
                      * fmul(auto_slide_spacing, ftick);
        si->cy = 0;
    }

    PFreal fneg = (neg * PFREAL_ONE) >> 16;
    if (s > 0) {
        right_slides[0].angle = -(neg * itilt) >> 16;
        right_slides[0].cx = fmul(offsetX, fneg);
    } else {
        left_slides[0].angle = (neg * itilt) >> 16;
        left_slides[0].cx = -fmul(offsetX, fneg);
    }
}

/* A frame of the carousel's own motion, `step` its direction (0 at rest)
 * and `fade` how far into the cover it has got (256 at its start): which
 * slides are drawn and how faded, then what each side need not draw. */
struct pf_frame
{
    int left_alpha[MAX_SLIDES_COUNT], right_alpha[MAX_SLIDES_COUNT];
    int left_to[MAX_SLIDES_COUNT], right_from[MAX_SLIDES_COUNT];
    int center_alpha;
    /* The transitioning slide is drawn again on top once it is closer to
     * screen centre than the outgoing centre slide, which gives a smooth
     * z-order handover instead of a sudden flip. Its first render is then
     * skipped rather than drawing a whole slide that is immediately
     * overwritten. */
    bool redraw_left_0, redraw_right_0;
};

static void PF_UNUSED coverflow_plan(struct pf_frame *fr, int step, int fade)
{
    const int nleft = ALBUM_COVERS_NUM_SLIDES;
    const int nright = ALBUM_COVERS_NUM_SLIDES;
    int *left_alpha = fr->left_alpha, *right_alpha = fr->right_alpha;
    int alpha, index;

    fr->center_alpha = 256;
    fr->redraw_left_0 = fr->redraw_right_0 = false;
    for (index = 0; index < ALBUM_COVERS_NUM_SLIDES; index++)
    {
        left_alpha[index] = right_alpha[index] = 0;
        fr->left_to[index] = LCD_WIDTH;
        fr->right_from[index] = 0;
    }

    if (step == 0) {
        /* no animation, boring plain rendering */
        for (index = nleft - 2; index >= 0; index--) {
            alpha = (index < nleft - 2) ? 256 : 128;
            if (alpha > 0)
                left_alpha[index] = right_alpha[index] = alpha;
        }
    } else {
        /* the first and last slide must fade in/fade out */
        PFreal cd = (center_slide.cx >= 0) ? center_slide.cx : -center_slide.cx;
        PFreal td;

        if (step > 0) {
            td = (right_slides[0].cx >= 0) ? right_slides[0].cx
                                           : -right_slides[0].cx;
            fr->redraw_right_0 = (td < cd);
        } else {
            td = (left_slides[0].cx >= 0) ? left_slides[0].cx
                                          : -left_slides[0].cx;
            fr->redraw_left_0 = (td < cd);
        }

        /* if step<0 and nleft==1, left_slides[0] is fading in  */
        alpha = ((step > 0) ? 0 : ((nleft == 1) ? 256 : 128)) - fade / 2;
        for (index = nleft - 1; index >= 0; index--) {
            if (alpha > 0 && !(index == 0 && fr->redraw_left_0))
                left_alpha[index] = alpha;
            alpha += 128;
            if (alpha > 256) alpha = 256;
        }
        /* if step>0 and nright==1, right_slides[0] is fading in  */
        /* -128, not -64. Both keep the ramp continuous across a crossing --
         * that only constrains the difference between one index and the next --
         * but only -128 also meets the resting state this side starts and ends
         * a backwards scroll in. A scroll opens with fade at 256, so the ramp
         * has to reproduce the step==0 alphas above at that value: index 2 at
         * 128 needs X + 256 == 128. At -64 it came out 192 instead, and index 3
         * came out at 64 where at rest it is not drawn at all -- so a cover
         * appeared at the right edge, brightened its neighbour, and faded away
         * again, once per scroll. The other three side/direction combinations
         * were already exact; this was the only one adrift. */
        alpha = ((step > 0) ? ((nright == 1) ? 128 : 0) : -128) + fade / 2;
        for (index = nright - 1; index >= 0; index--) {
            if (alpha > 0 && !(index == 0 && fr->redraw_right_0))
                right_alpha[index] = alpha;
            alpha += 128;
            if (alpha > 256) alpha = 256;
        }

        if (ALBUM_COVERS_NUM_SLIDES <= 2)   /* fading out center slide */
            fr->center_alpha = (step > 0) ? 256 - fade / 2 : 128 + fade / 2;
    }

#ifdef HAVE_LCD_SHADOW_GREY
    /* The side covers stand back, faded toward the ground, so the centre one
     * is the only full-contrast picture on a screen of four greys. The cover
     * arriving in the middle brightens as it comes and the one leaving dims,
     * each by how far the flip has got. */
#define PF_GREY_SIDE 160
    {
        int p = (step > 0) ? fade : (step < 0) ? 256 - fade : 0;
        int rise = PF_GREY_SIDE + ((256 - PF_GREY_SIDE) * p >> 8);

        for (index = 0; index < ALBUM_COVERS_NUM_SLIDES; index++)
        {
            left_alpha[index] = left_alpha[index] * PF_GREY_SIDE >> 8;
            right_alpha[index] = right_alpha[index] * PF_GREY_SIDE >> 8;
        }
        if (step > 0 && right_alpha[0] > 0)
            right_alpha[0] = rise;
        else if (step < 0 && left_alpha[0] > 0)
            left_alpha[0] = rise;
        fr->center_alpha = fr->center_alpha * (256 + PF_GREY_SIDE - rise) >> 8;
    }
#endif
}

/* Worked out before anything is drawn, because the cull needs to know which
 * slides are on screen at all: one that is faded out covers nothing, and one
 * drawn last covers everything under it. */
static void PF_UNUSED coverflow_cull(struct pf_frame *fr)
{
    cull_side(left_slides, ALBUM_COVERS_NUM_SLIDES, fr->left_alpha,
              fr->center_alpha, fr->left_to, false);
    cull_side(right_slides, ALBUM_COVERS_NUM_SLIDES, fr->right_alpha,
              fr->center_alpha, fr->right_from, true);
}

static void PF_UNUSED coverflow_draw(const struct pf_frame *fr, int step,
                                     int fade)
{
    int index;

    for (index = ALBUM_COVERS_NUM_SLIDES - 1; index >= 0; index--)
        if (fr->left_alpha[index] > 0)
            render_slide_clipped(&left_slides[index], fr->left_alpha[index],
                                 0, fr->left_to[index]);
    for (index = ALBUM_COVERS_NUM_SLIDES - 1; index >= 0; index--)
        if (fr->right_alpha[index] > 0)
            render_slide_clipped(&right_slides[index], fr->right_alpha[index],
                                 fr->right_from[index], LCD_WIDTH);

    render_slide(&center_slide, fr->center_alpha);

#ifdef HAVE_LCD_SHADOW_GREY
    {
        int p = (step > 0) ? fade : 256 - fade;
        int rise = PF_GREY_SIDE + ((256 - PF_GREY_SIDE) * p >> 8);

        if (fr->redraw_right_0)
            render_slide(&right_slides[0], rise);
        else if (fr->redraw_left_0)
            render_slide(&left_slides[0], rise);
    }
#else
    (void)step;
    (void)fade;
    if (fr->redraw_right_0)
        render_slide(&right_slides[0], 256);
    else if (fr->redraw_left_0)
        render_slide(&left_slides[0], 256);
#endif
}

static void PF_UNUSED coverflow_frame(int step, int fade)
{
    struct pf_frame fr;

    coverflow_plan(&fr, step, fade);
    coverflow_cull(&fr);
    coverflow_draw(&fr, step, fade);
}

/* ---- The stock motion and its frame ------------------------------------ */

#if PF_STOCK_MOTION
/* The stock iPod's Cover Flow motion, on the carousel's own layout. The
 * algorithm is the stock firmware's, as AstraPod read it from Apple's code
 * and checked it against the stock firmware in an emulator: every cover
 * eases on one shared timer from wherever it is to its slot, by
 * 1 - (1 - t)^5 over STOCK_EASE_US, and every step restarts that timer from
 * the poses then on screen. Stock's ease is a second; this one is 0.7 s,
 * which lands a click when the carousel's own motion does. The slots are
 * the resting layout from recalc_offsets(), so a cover at rest is where it
 * is without this. A cover beyond the kept window starts one spacing outside
 * its neighbour, which is stock's rule for the covers it adds at the edges. */
#define STOCK_EASE_US 700000u
#define STOCK_ONE 65536
/* STOCK_ONE / STOCK_EASE_US in lowest terms, so the share of the ease gone
 * needs no 64-bit division: re-derive both with STOCK_EASE_US */
#define STOCK_EASE_NUM 2048u
#define STOCK_EASE_DEN 21875u
_Static_assert(STOCK_EASE_NUM * STOCK_EASE_US == STOCK_ONE * STOCK_EASE_DEN,
               "STOCK_EASE_NUM / STOCK_EASE_DEN is not 65536 / STOCK_EASE_US");

/* Start poses kept each side of the selection. A cover further out than
 * this is off the screen at both ends of any step the wheel makes. */
#define STOCK_W 12
#define STOCK_KEPT (2 * STOCK_W + 1)

/* How far the target may run ahead of the middle: always STOCK_LEAD_MIN, as
 * the carousel's own motion does, and up to STOCK_LEAD_MAX over covers the
 * loader already has. The motion's speed follows the gap, so this is what
 * keeps the covers no faster than the disk can read them. */
#define STOCK_LEAD_MIN 2
#define STOCK_LEAD_MAX 8

struct stock_cover
{
    int album;
    int angle;
    PFreal cx;
    int alpha;          /* 0..256, by where the cover is: see stock_fade_at() */
};

static struct stock_cover stock_start[STOCK_KEPT];   /* .album unused */
static int stock_sel;
static uint32_t stock_t0;
static bool stock_settled = true;

/* The carousel's resting pose for the cover k places from the middle: the
 * nearest two each side at full strength, the third half faded, the rest
 * not drawn. */
static struct stock_cover stock_slot(int k)
{
    struct stock_cover c = { 0, 0, 0, 256 };
    int m = PF_ABS(k);

    if (k == 0)
        return c;
    c.angle = k > 0 ? -itilt : itilt;
    c.cx = offsetX + auto_slide_spacing * (m - 1);
    if (k < 0)
        c.cx = -c.cx;
    c.alpha = m <= 2 ? 256 : m == 3 ? 128 : 0;
    return c;
}

/* 1 - (1 - t)^5 in 16.16, t being the share of the ease gone */
static int stock_ease(uint32_t now_us)
{
    uint32_t gone = now_us - stock_t0, u;
    uint64_t q;

    if (stock_settled || gone >= STOCK_EASE_US)
        return STOCK_ONE;
    u = STOCK_ONE - gone * STOCK_EASE_NUM / STOCK_EASE_DEN;
    q = ((uint64_t)u * u) >> 16;
    q = (q * q) >> 16;
    q = (q * u) >> 16;
    return STOCK_ONE - (int)q;
}

static struct stock_cover stock_start_of(int album)
{
    int i = album - stock_sel, edge;
    struct stock_cover c;

    if (stock_settled)
        return stock_slot(i);
    if (i >= -STOCK_W && i <= STOCK_W)
        return stock_start[i + STOCK_W];
    edge = i < 0 ? -STOCK_W : STOCK_W;
    c = stock_start[edge + STOCK_W];
    c.cx += (i - edge) * auto_slide_spacing;
    c.alpha = 0;
    return c;
}

/* The carousel's resting alphas as a function of position: whole to the
 * second slot, half at the third and none at the fourth, in straight lines
 * between. A cover's fade follows where it is, so covers inside the second
 * slot draw opaque through a run of clicks, as they do at rest. */
static int stock_fade_at(PFreal cx)
{
    PFreal d = PF_ABS(cx) - (offsetX + auto_slide_spacing);

    if (d <= 0)
        return 256;
    if (d >= 2 * auto_slide_spacing)
        return 0;
    if (d <= auto_slide_spacing)
        return 256 - (int)(d * 128 / auto_slide_spacing);
    return 128 - (int)((d - auto_slide_spacing) * 128 / auto_slide_spacing);
}

static struct stock_cover stock_pose(int album, int e)
{
    struct stock_cover s = stock_start_of(album);
    struct stock_cover g = stock_slot(album - stock_sel), c;

    c.album = album;
    c.angle = s.angle + (int)(((int64_t)(g.angle - s.angle) * e) >> 16);
    c.cx = s.cx + (PFreal)(((int64_t)(g.cx - s.cx) * e) >> 16);
    c.alpha = stock_fade_at(c.cx);
    return c;
}

/* Every cover at its slot around `selected` */
static void stock_rest(int selected)
{
    stock_sel = selected;
    stock_settled = true;
}

static int PF_UNUSED stock_selected(void)
{
    return stock_sel;
}

/* The covers set off from where they are toward their slots around
 * `selected` */
static void stock_retarget(int selected, uint32_t now_us)
{
    static struct stock_cover next[STOCK_KEPT];   /* off the main stack */
    int e = stock_ease(now_us), i;

    if (selected == stock_sel)
        return;
    for (i = -STOCK_W; i <= STOCK_W; i++)
        next[i + STOCK_W] = stock_pose(selected + i, e);
    for (i = 0; i < STOCK_KEPT; i++)
        stock_start[i] = next[i];
    stock_sel = selected;
    stock_t0 = now_us;
    stock_settled = false;
}

/* Whether any cover with something to draw still has a pixel to go. A cx
 * is a pixel at the cover's own depth, and a turn moves a 128-wide cover's
 * edge by 64 x the angle in radians, 0.39 px an IANGLE unit. The ease spends
 * its last third creeping less than that, so ending here saves those frames. */
static bool stock_moving(uint32_t now_us)
{
    int e = stock_ease(now_us), i;
    int32_t most = 0;      /* tenths of a pixel */

    if (e < STOCK_ONE)
        for (i = -STOCK_W; i <= STOCK_W; i++)
        {
            struct stock_cover s = stock_start[i + STOCK_W];
            struct stock_cover g = stock_slot(i);
            int32_t dc = (PF_ABS(g.cx - s.cx) * 10) >> 10;
            int32_t da = PF_ABS(g.angle - s.angle) * 39 / 10;

            if (s.alpha == 0 && g.alpha == 0)
                continue;
            if (dc > most)
                most = dc;
            if (da > most)
                most = da;
        }
    if ((((int64_t)most * (STOCK_ONE - e)) >> 16) >= 10)
        return true;
    stock_settled = true;
    return false;
}

/* Drawn later: less turned, or as turned and nearer the middle */
static bool stock_nearer(const struct stock_cover *a,
                         const struct stock_cover *b)
{
    int ta = PF_ABS(a->angle), tb = PF_ABS(b->angle);

    return ta < tb || (ta == tb && PF_ABS(a->cx) < PF_ABS(b->cx));
}

/* The covers of `albums` with anything to draw, the nearest first: the
 * least turned, then the nearest the middle. Returns how many went into
 * `out`. */
static int stock_covers(uint32_t now_us, int albums, struct stock_cover *out,
                        int max)
{
    int e = stock_ease(now_us), n = 0, i, j;

    for (i = -STOCK_W; i <= STOCK_W; i++)
    {
        int a = stock_sel + i;
        struct stock_cover c;

        if (a < 0 || a >= albums)
            continue;
        c = stock_pose(a, e);
        if (c.alpha <= 0)
            continue;
        /* insertion, nearest first; full, the farthest is dropped */
        if (n == max)
        {
            if (!stock_nearer(&c, &out[max - 1]))
                continue;
            n--;
        }
        for (j = n; j > 0 && stock_nearer(&c, &out[j - 1]); j--)
            out[j] = out[j - 1];
        out[j] = c;
        n++;
    }
    return n;
}

/* The frame stock_arrange() sets out: slides each side, their alphas, and
 * the album nearest the middle by position, not always the least turned */
static int pf_stock_nl, pf_stock_nr;
static int pf_stock_lalpha[MAX_SLIDES_COUNT], pf_stock_ralpha[MAX_SLIDES_COUNT];
static int pf_stock_calpha;
static int pf_stock_middle;

/* The covers where the stock motion has them now, into the slide arrays: the
 * least turned as the centre, the rest each side nearest first, which is the
 * order cull_side() walks. Returns how many covers there are to draw. */
static int stock_arrange(uint32_t now_us, int albums)
{
    static struct stock_cover c[2 * MAX_SLIDES_COUNT + 1];   /* off the stack */
    int n = stock_covers(now_us, albums, c, 2 * MAX_SLIDES_COUNT + 1);
    int i;
    PFreal best;

    pf_stock_nl = pf_stock_nr = 0;
    if (n == 0)
        return 0;
    best = PF_ABS(c[0].cx);
    pf_stock_middle = c[0].album;
    for (i = 0; i < n; i++)
    {
        struct slide_data *s;

        if (i == 0)
            s = &center_slide;
        else if (c[i].cx < 0 && pf_stock_nl < MAX_SLIDES_COUNT)
        {
            pf_stock_lalpha[pf_stock_nl] = c[i].alpha;
            s = &left_slides[pf_stock_nl++];
        }
        else if (c[i].cx >= 0 && pf_stock_nr < MAX_SLIDES_COUNT)
        {
            pf_stock_ralpha[pf_stock_nr] = c[i].alpha;
            s = &right_slides[pf_stock_nr++];
        }
        else
            continue;
        if (PF_ABS(c[i].cx) < best)
        {
            best = PF_ABS(c[i].cx);
            pf_stock_middle = c[i].album;
        }
        s->slide_index = c[i].album;
        s->angle = c[i].angle;
        s->cx = c[i].cx;
        s->cy = 0;
        s->distance = 0;
    }
    pf_stock_calpha = c[0].alpha;
    return n;
}

/* The arranged frame, the most turned first, the two sides interleaved,
 * and the centre last; each side drawn only up to its cull edge */
static void stock_draw(const int *left_to, const int *right_from)
{
    int i = pf_stock_nl - 1, j = pf_stock_nr - 1;

    while (i >= 0 || j >= 0)
    {
        if (j < 0 || (i >= 0 && PF_ABS(left_slides[i].angle)
                                >= PF_ABS(right_slides[j].angle)))
        {
            render_slide_clipped(&left_slides[i], pf_stock_lalpha[i],
                                 0, left_to[i]);
            i--;
        }
        else
        {
            render_slide_clipped(&right_slides[j], pf_stock_ralpha[j],
                                 right_from[j], LCD_WIDTH);
            j--;
        }
    }
    render_slide(&center_slide, pf_stock_calpha);
}

/* The arranged frame, culled per side as the carousel's own is */
static void PF_UNUSED stock_render(void)
{
    int left_to[MAX_SLIDES_COUNT], right_from[MAX_SLIDES_COUNT];

    cull_side(left_slides, pf_stock_nl, pf_stock_lalpha, pf_stock_calpha,
              left_to, false);
    cull_side(right_slides, pf_stock_nr, pf_stock_ralpha, pf_stock_calpha,
              right_from, true);
    stock_draw(left_to, right_from);
}

/* ---- A frame for another renderer -------------------------------------- */

/* Everything a 3D frame's drawing reads, in 32-bit words so that two
 * compilers lay it out alike: the 5G draws its carousel on the BCM2722 from
 * this, and from struct pf_motion below. A slide's slot is the renderer's
 * store for its cover, -1 for none. Change a field of either and
 * PF_SCENE_MAGIC with it: the image reports the magic it was built with,
 * and the player draws for itself when they differ. */
#define PF_SCENE_MAGIC      0x50530002  /* "PS", version 2 */
#define PF_SCENE_STOCK      0x1         /* the stock motion's frame */
#define PF_SCENE_AA         0x2
#define PF_SCENE_HALF       0x4
#define PF_SCENE_PARALLEL   0x8

struct pf_scene_slide
{
    int32_t slot, angle, cx, cy, distance;
};

struct pf_scene
{
    int32_t magic, flags;
    int32_t band_y, band_h;         /* the viewport's rows to clear and draw */
    int32_t bg;                     /* RGB565 */
    int32_t height, half_height, lower_half, draw_y_shift, reflect;
    int32_t step, fade;             /* the carousel's own motion */
    int32_t nl, nr, calpha;         /* the stock motion's */
    int32_t lalpha[MAX_SLIDES_COUNT], ralpha[MAX_SLIDES_COUNT];
    struct pf_scene_slide center;
    struct pf_scene_slide left[MAX_SLIDES_COUNT], right[MAX_SLIDES_COUNT];
};
_Static_assert(sizeof(struct pf_scene) ==
               4 * (15 + 2 * MAX_SLIDES_COUNT + 5 * (2 * MAX_SLIDES_COUNT + 1)),
               "struct pf_scene is not packed words");

static void PF_UNUSED scene_slide_take(struct pf_scene_slide *o,
                                      const struct slide_data *s)
{
    o->slot = s->slide_index;
    o->angle = s->angle;
    o->cx = s->cx;
    o->cy = s->cy;
    o->distance = s->distance;
}

static void PF_UNUSED scene_slide_put(struct slide_data *s,
                                     const struct pf_scene_slide *o)
{
    s->slide_index = o->slot;
    s->angle = o->angle;
    s->cx = o->cx;
    s->cy = o->cy;
    s->distance = o->distance;
    s->alpha = 0;
    s->cached_slot = -1;
}

/* This frame as it stands, `stock` if stock_arrange() set it out: each
 * slide's slot holds its album, for the includer to map to the renderer's */
static void PF_UNUSED pf_scene_take(struct pf_scene *sc, bool stock, int step,
                                    int fade, int band_y, int band_h,
                                    pix_t bg)
{
    int i;

    sc->magic = PF_SCENE_MAGIC;
    sc->flags = (stock ? PF_SCENE_STOCK : 0) | (pf_aa_now ? PF_SCENE_AA : 0)
              | (pf_half_now ? PF_SCENE_HALF : 0)
              | (pf_parallel ? PF_SCENE_PARALLEL : 0);
    sc->band_y = band_y;
    sc->band_h = band_h;
    sc->bg = bg;
    sc->height = pf_height;
    sc->half_height = pf_half_height;
    sc->lower_half = pf_lower_half;
    sc->draw_y_shift = pf_draw_y_shift;
    sc->reflect = pf_reflect;
    sc->step = step;
    sc->fade = fade;
    sc->nl = stock ? pf_stock_nl : 0;
    sc->nr = stock ? pf_stock_nr : 0;
    sc->calpha = pf_stock_calpha;
    scene_slide_take(&sc->center, &center_slide);
    for (i = 0; i < MAX_SLIDES_COUNT; i++)
    {
        sc->lalpha[i] = pf_stock_lalpha[i];
        sc->ralpha[i] = pf_stock_ralpha[i];
        scene_slide_take(&sc->left[i], &left_slides[i]);
        scene_slide_take(&sc->right[i], &right_slides[i]);
    }
}

/* A frame set out by pf_scene_take(), drawn here into `buffer`, whose rows
 * the includer has cleared */
static void PF_UNUSED pf_scene_draw(const struct pf_scene *sc)
{
    int i;

    pf_height = sc->height;
    pf_half_height = sc->half_height;
    pf_lower_half = sc->lower_half;
    pf_draw_y_shift = sc->draw_y_shift;
    pf_reflect = sc->reflect;
    pf_parallel = (sc->flags & PF_SCENE_PARALLEL) != 0;
    pf_aa_now = (sc->flags & PF_SCENE_AA) != 0;
    pf_half_now = (sc->flags & PF_SCENE_HALF) != 0;
    pf_bg_rb = sc->bg & 0xf81f;
    pf_bg_g = sc->bg & 0x7e0;
    scene_slide_put(&center_slide, &sc->center);
    for (i = 0; i < MAX_SLIDES_COUNT; i++)
    {
        pf_stock_lalpha[i] = sc->lalpha[i];
        pf_stock_ralpha[i] = sc->ralpha[i];
        scene_slide_put(&left_slides[i], &sc->left[i]);
        scene_slide_put(&right_slides[i], &sc->right[i]);
    }
    if (sc->flags & PF_SCENE_STOCK)
    {
        pf_stock_nl = pf_max(0, pf_min(sc->nl, MAX_SLIDES_COUNT));
        pf_stock_nr = pf_max(0, pf_min(sc->nr, MAX_SLIDES_COUNT));
        pf_stock_calpha = sc->calpha;
        stock_render();
    }
    else
        coverflow_frame(sc->step, sc->fade);
}

/* The stock motion handed over whole, for a renderer that then draws its
 * frames on its own clock until the covers land: the motion's state, the
 * layout its slots come from, the rows to draw, and the renderer's slot for
 * each album the motion keeps, sel - STOCK_W + i at slot[i]. The ease's
 * start is sent as its age, so neither clock need know the other's. */
struct pf_motion
{
    int32_t magic, flags;           /* PF_SCENE_MAGIC, PF_SCENE_AA ... */
    int32_t albums, sel, settled, age_us;
    int32_t offset_x, spacing, itilt;
    int32_t band_y, band_h, bg;
    int32_t height, half_height, lower_half, draw_y_shift, reflect;
    int32_t start_angle[STOCK_KEPT], start_cx[STOCK_KEPT];
    int32_t start_alpha[STOCK_KEPT];
    int32_t slot[STOCK_KEPT];
};
_Static_assert(sizeof(struct pf_motion) == 4 * (17 + 4 * STOCK_KEPT),
               "struct pf_motion is not packed words");

/* The motion as it stands at now_us over `albums`, drawn into rows
 * band_y..band_y+band_h: each slot holds its album, for the includer to
 * map to the renderer's */
static void PF_UNUSED pf_motion_take(struct pf_motion *m, uint32_t now_us,
                                     int albums, int band_y, int band_h,
                                     pix_t bg)
{
    int i;

    m->magic = PF_SCENE_MAGIC;
    m->flags = (pf_aa_now ? PF_SCENE_AA : 0) | (pf_half_now ? PF_SCENE_HALF : 0)
             | (pf_parallel ? PF_SCENE_PARALLEL : 0);
    m->albums = albums;
    m->sel = stock_sel;
    m->settled = stock_settled;
    m->age_us = (int32_t)(now_us - stock_t0);
    m->offset_x = offsetX;
    m->spacing = auto_slide_spacing;
    m->itilt = itilt;
    m->band_y = band_y;
    m->band_h = band_h;
    m->bg = bg;
    m->height = pf_height;
    m->half_height = pf_half_height;
    m->lower_half = pf_lower_half;
    m->draw_y_shift = pf_draw_y_shift;
    m->reflect = pf_reflect;
    for (i = 0; i < STOCK_KEPT; i++)
    {
        m->start_angle[i] = stock_start[i].angle;
        m->start_cx[i] = stock_start[i].cx;
        m->start_alpha[i] = stock_start[i].alpha;
        m->slot[i] = stock_sel - STOCK_W + i;
    }
}

/* A motion set out by pf_motion_take(), taken up here at now_us */
static void PF_UNUSED pf_motion_put(const struct pf_motion *m, uint32_t now_us)
{
    int i;

    pf_height = m->height;
    pf_half_height = m->half_height;
    pf_lower_half = m->lower_half;
    pf_draw_y_shift = m->draw_y_shift;
    pf_reflect = m->reflect;
    pf_parallel = (m->flags & PF_SCENE_PARALLEL) != 0;
    pf_aa_now = (m->flags & PF_SCENE_AA) != 0;
    pf_half_now = (m->flags & PF_SCENE_HALF) != 0;
    pf_bg_rb = m->bg & 0xf81f;
    pf_bg_g = m->bg & 0x7e0;
    offsetX = m->offset_x;
    auto_slide_spacing = m->spacing;
    itilt = m->itilt;
    for (i = 0; i < STOCK_KEPT; i++)
    {
        stock_start[i].album = 0;
        stock_start[i].angle = m->start_angle[i];
        stock_start[i].cx = m->start_cx[i];
        stock_start[i].alpha = m->start_alpha[i];
    }
    stock_sel = m->sel;
    stock_settled = m->settled != 0;
    stock_t0 = now_us - (uint32_t)m->age_us;
}
#endif /* PF_STOCK_MOTION */
