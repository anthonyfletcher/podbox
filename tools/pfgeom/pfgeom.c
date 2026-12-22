/* pfgeom -- checks the carousel's occlusion cull, on the host.
 *
 * apps-ipod/screens/covers/carousel.c skips drawing the parts of a cover that
 * a nearer one already hides. That is a claim about projection geometry, and
 * the cost of getting it wrong is a stripe of stale framebuffer that no later
 * pass repairs -- on one album shape, at one point in one scroll, on hardware.
 *
 * So the claim is checked rather than argued about. This mirrors the carousel's
 * projection, its cull and its draw order, renders each frame twice -- once
 * with the cull and once without -- and compares which slide ended up on top of
 * every pixel. The two must agree exactly. It also counts the pixels saved,
 * which is the only reason the cull exists.
 *
 * See tools/pfgeom/README.md. Everything below the CAROUSEL MIRROR banner is a
 * copy of carousel.c and has to be updated with it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define MAX(a,b) ((a)>(b)?(a):(b))
#define MIN(a,b) ((a)<(b)?(a):(b))

/* ======================= CAROUSEL MIRROR ==============================
 * Kept identical to apps-ipod/screens/covers/carousel.c.
 * ====================================================================== */

typedef int32_t PFreal;

#define LCD_WIDTH  320
#define LCD_HEIGHT 240

#define PFREAL_SHIFT 10
#define PFREAL_ONE (1 << PFREAL_SHIFT)
#define PFREAL_HALF (PFREAL_ONE >> 1)
#define IANGLE_MAX 1024
#define IANGLE_MASK 1023

#define DISPLAY_HEIGHT (LCD_HEIGHT * 2 / 3)
#define DISPLAY_WIDTH MAX((LCD_HEIGHT / 2), (LCD_WIDTH * 2 / 5))
#define CAM_DIST MAX(MIN(LCD_HEIGHT,LCD_WIDTH),120)
#define CAM_DIST_R (CAM_DIST << PFREAL_SHIFT)
#define DISPLAY_LEFT_R (PFREAL_HALF - LCD_WIDTH * PFREAL_HALF)
#define MAXSLIDE_LEFT_R (PFREAL_HALF - DISPLAY_WIDTH * PFREAL_HALF)

#define ALBUM_COVERS_NUM_SLIDES 4
#define MAX_SLIDES_COUNT 10

#define PF_CULL_MARGIN 1
#define PF_CULL_MIRROR(v) (LCD_WIDTH - 1 - (v))
#define PF_ROW_MARGIN 2

/* the settings the geometry reads */
static int set_center_margin = 0;       /* album covers center margin, 0..80 */
static int set_slide_tuck    = 32;      /* album covers slide tuck,    0..64 */
static int set_parallel      = 1;       /* album covers parallel slides       */

/* the viewport split, from init() */
static int pf_half_height, pf_lower_half;

static int pf_reflect;                  /* rows of reflection, 0 for none */
static int reflect_rows = 24;           /* PF_REFLECT_TALL, or -r N */

/* A slide carries its own bitmap size here; on the device that comes from
 * surface(), and covers keep their aspect, so it genuinely varies. */
struct slide_data { int angle; PFreal cx, cy; PFreal distance; int sw, sh; };
struct dim { int width, height; };

static struct slide_data left_slides[MAX_SLIDES_COUNT];
static struct slide_data right_slides[MAX_SLIDES_COUNT];
static struct slide_data center_slide;
static PFreal offsetX, auto_slide_spacing;
static int itilt;
static int fade, step;

static inline PFreal fmul(PFreal a, PFreal b) { return (a*b) >> PFREAL_SHIFT; }
static inline PFreal fmuln(PFreal a, PFreal b, int ps1, int ps2)
{ return ((a >> ps1) * (b >> ps2)) >> (PFREAL_SHIFT - ps1 - ps2); }

static const char clz_lut[16] = { 4,3,2,2,1,1,1,1,0,0,0,0,0,0,0,0 };
static inline int clz(uint32_t v)
{
    int r = 28;
    if (v >= 0x10000) { v >>= 16; r -= 16; }
    if (v & 0xff00)   { v >>= 8;  r -= 8;  }
    if (v & 0xf0)     { v >>= 4;  r -= 4;  }
    return r + clz_lut[v];
}
static inline int allowed_shift(int32_t val)
{ uint32_t uval = val ^ (val >> 31); return clz(uval) - 1; }
static inline PFreal fdiv(PFreal num, PFreal den)
{
    int shift = allowed_shift(num);
    shift = MIN(PFREAL_SHIFT, shift);
    num <<= shift;
    den >>= PFREAL_SHIFT - shift;
    return num / den;
}
static inline int div_cam_dist(int n)
{
    if (CAM_DIST != 240 || n < 0)
        return n / CAM_DIST;
    return (int)(((uint64_t)((unsigned)n >> 4) * 0x88888889u) >> 35);
}
static inline int div_by_recip(unsigned int num, unsigned int den,
                               unsigned int recip)
{
    unsigned int q = ((uint64_t)num * recip) >> 32;

    if ((q + 1) * den <= num)
        q++;
    return q;
}
#define fmin(a,b) (((a) < (b)) ? (a) : (b))
#define fmax(a,b) (((a) > (b)) ? (a) : (b))
#define fabsr(a) ((a) < 0 ? -(a) : (a))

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
    PFreal p = sin_tab[i], q = sin_tab[i+1], g = (q - p);
    return p + g * (iangle - i*16)/16;
}
static inline PFreal fcos(int iangle) { return fsin(iangle + (IANGLE_MAX >> 2)); }

static struct dim slide_dim;
static struct dim *surface(struct slide_data *s)
{
    slide_dim.width = s->sw;
    slide_dim.height = s->sh;
    return &slide_dim;
}

static void recalc_offsets(void)
{
    PFreal xs = PFREAL_HALF - DISPLAY_WIDTH * PFREAL_HALF;
    PFreal zo;
    PFreal xp = (DISPLAY_WIDTH * PFREAL_HALF - PFREAL_HALF +
                set_center_margin * PFREAL_ONE) - set_slide_tuck * PFREAL_ONE;
    PFreal cosr, sinr;

    itilt = (set_parallel ? 55 : 70) * IANGLE_MAX / 360;
    cosr = fcos(-itilt);
    sinr = fsin(-itilt);
    zo = fmuln(MAXSLIDE_LEFT_R, sinr, PFREAL_SHIFT - 2, 0);
    offsetX = xp - fmul(xs, cosr) + fmuln(xp,
        zo + fmuln(xs, sinr, PFREAL_SHIFT - 2, 0), PFREAL_SHIFT - 2, 0) / CAM_DIST;
    {
        PFreal cx_last;
        if (set_parallel) {
            PFreal edge_r = fdiv(CAM_DIST * fmul(-xs, cosr),
                CAM_DIST_R + zo + fmul(-xs, sinr));
            PFreal target = -DISPLAY_LEFT_R - edge_r;
            cx_last = target + fmuln(target, zo, PFREAL_SHIFT - 2, 0) / CAM_DIST;
        } else
            cx_last = (-DISPLAY_LEFT_R) + fmul(xs, cosr);
        PFreal span = cx_last - offsetX;
        if (span < PFREAL_ONE) span = PFREAL_ONE;
        auto_slide_spacing = span / 2;
    }
}

static void coverflow_idle(void)
{
    int i;
    center_slide.angle = 0; center_slide.cx = 0; center_slide.cy = 0;
    center_slide.distance = 0;
    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        left_slides[i].angle = itilt;
        left_slides[i].cx = -(offsetX + auto_slide_spacing * i);
        left_slides[i].cy = 0; left_slides[i].distance = 0;
        right_slides[i].angle = -itilt;
        right_slides[i].cx = offsetX + auto_slide_spacing * i;
        right_slides[i].cy = 0; right_slides[i].distance = 0;
    }
}

static void coverflow_animate(int s, int tick, int neg, PFreal ftick)
{
    int i;
    center_slide.angle = (s * tick * itilt) >> 16;
    center_slide.cx = -s * fmul(offsetX, ftick);
    center_slide.cy = 0;
    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        left_slides[i].angle = itilt;
        left_slides[i].cx = -(offsetX + auto_slide_spacing * i
                              + s * fmul(auto_slide_spacing, ftick));
        left_slides[i].cy = 0;
        right_slides[i].angle = -itilt;
        right_slides[i].cx = offsetX + auto_slide_spacing * i
                              - s * fmul(auto_slide_spacing, ftick);
        right_slides[i].cy = 0;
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

static int slide_x_range(struct slide_data *slide, int *x0, int *x1)
{
    struct dim *bmp = surface(slide);
    PFreal cosr, sinr, zo, screen_cx, render_cx, xs, xp;
    int sw, lo, hi;

    if (!bmp || slide->angle > 255 || slide->angle < -255)
        return 0;

    sw = bmp->width;
    cosr = fcos(slide->angle);
    sinr = fsin(slide->angle);
    zo = PFREAL_ONE * slide->distance
       - fmuln(MAXSLIDE_LEFT_R, fabsr(sinr), PFREAL_SHIFT - 2, 0);
    screen_cx = (set_parallel && slide->angle != 0)
        ? fdiv(CAM_DIST * slide->cx, CAM_DIST_R + zo) : 0;
    render_cx = (screen_cx != 0) ? 0 : slide->cx;

    xs = -sw * PFREAL_HALF + PFREAL_HALF;
    xp = fdiv(CAM_DIST * (render_cx + fmul(xs, cosr)),
              CAM_DIST_R + zo + fmul(xs, sinr)) + screen_cx;
    lo = (fmax(DISPLAY_LEFT_R, xp) - DISPLAY_LEFT_R + PFREAL_ONE - 1)
         >> PFREAL_SHIFT;

    xs = sw * PFREAL_HALF;
    xp = fdiv(CAM_DIST * (render_cx + fmul(xs, cosr)),
              CAM_DIST_R + zo + fmul(xs, sinr)) + screen_cx;
    hi = (xp - DISPLAY_LEFT_R + PFREAL_ONE - 1) >> PFREAL_SHIFT;

    if (lo < 0) lo = 0;
    if (hi > LCD_WIDTH) hi = LCD_WIDTH;
    *x0 = lo; *x1 = hi;
    return lo < hi;
}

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
       - fmuln(MAXSLIDE_LEFT_R, fabsr(sinr), PFREAL_SHIFT - 2, 0);
    screen_cx = (set_parallel && slide->angle != 0)
        ? fdiv(CAM_DIST * slide->cx, CAM_DIST_R + zo) : 0;
    render_cx = (screen_cx != 0) ? 0 : slide->cx;

    xp_local = (DISPLAY_LEFT_R + x * PFREAL_ONE) - screen_cx;
    xsnum = CAM_DIST * (render_cx - xp_local)
          - fmuln(xp_local, zo, PFREAL_SHIFT - 2, 0);
    xsden = fmuln(xp_local, sinr, PFREAL_SHIFT - 2, 0) - CAM_DIST * cosr;
    xs = fdiv(xsnum, xsden);

    slide_left = -bmp->width * PFREAL_HALF + PFREAL_HALF;
    if (xs < slide_left)
        xs = slide_left;

    return (CAM_DIST_R + zo + fmul(xs, sinr)) / CAM_DIST;
}

/* the every-column version, which is what the sampled one is checked against */
static int exhaustive;

static int slide_covers(struct slide_data *near, struct slide_data *far,
                        int a, int b)
{
    struct dim n, f;
    int mid = a + (b - a) / 2, x;

    n = *surface(near); f = *surface(far);

    if (b < a)
        return 0;
    if (n.height != f.height || near->cy != far->cy)
        return 0;
    if (near->angle == 0 && near->distance == 0)
        return 1;
    if (exhaustive) {
        for (x = a; x <= b; x++)
            if (slide_dy_at(near, x) > slide_dy_at(far, x)) return 0;
        return 1;
    }
    return slide_dy_at(near, a)   <= slide_dy_at(far, a)
        && slide_dy_at(near, mid) <= slide_dy_at(far, mid)
        && slide_dy_at(near, b)   <= slide_dy_at(far, b);
}

static void cull_side(struct slide_data *side, int nside, const int *alpha,
                      int center_alpha, int *edge_out, int right)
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

        if (alpha[i] <= 0)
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

                if (cover_hi[k] <= reached)
                    continue;
                if (cover_lo[k] > reached)
                    break;

                last = MIN(cover_hi[k], MIN(hi, edge)) - 1;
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

        if (lo > edge)
        {
            n_cover = 0;
            span = lo;
            edge = hi;
        }
        else if (hi > edge)
        {
            edge = hi;
            span = MIN(span, lo);
        }
        else
            continue;

        cover[n_cover] = &side[i];
        cover_lo[n_cover] = lo;
        cover_hi[n_cover] = hi;
        n_cover++;
    }
}

static int slide_voff(int sh, PFreal cy)
{
    int voff = ((pf_half_height + pf_lower_half) - pf_reflect - sh) / 2;

    if (cy > 0)
        voff += cy >> PFREAL_SHIFT;
    if (voff > pf_half_height)
        voff = pf_half_height;
    return voff;
}

static void slide_rows(struct slide_data *slide, int *y0, int *y1)
{
    struct dim *bmp = surface(slide);
    int voff, sh;

    if (!bmp)
    {
        *y0 = pf_half_height + pf_lower_half;
        *y1 = 0;
        return;
    }
    sh = bmp->height;
    voff = slide_voff(sh, slide->cy);
    *y0 = MAX(0, voff - PF_ROW_MARGIN);
    *y1 = MIN(pf_half_height + pf_lower_half,
              voff + sh + MIN(pf_reflect, sh) + PF_ROW_MARGIN);
}

/* carousel.c's cover_rows() without the union against the previous frame --
 * what the clear and the flush are sized from. */
static void cover_rows(int *y0, int *y1)
{
    int lo, hi, a, b, i;

    slide_rows(&center_slide, &lo, &hi);
    for (i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        slide_rows(&left_slides[i], &a, &b);
        lo = MIN(lo, a); hi = MAX(hi, b);
        slide_rows(&right_slides[i], &a, &b);
        lo = MIN(lo, a); hi = MAX(hi, b);
    }
    *y0 = lo; *y1 = hi;
}

/* ======================= END CAROUSEL MIRROR =========================== */

/* Stands in for the framebuffer: which slide wrote each pixel last. Two renders
 * of the same frame have to agree on this everywhere -- the topmost writer is
 * what decides the colour, so anything else is a visible artefact. */
#define FBH 256
static short fb_top[LCD_WIDTH * FBH];
static short fb_ref[LCD_WIDTH * FBH];
static int fb_mark_id;

/* -m only: the nearest writer of each pixel by depth, to compare with which
 * writer the painter's order left on top; and the columns drawn, which is
 * what an anti-aliased top and bottom edge costs. */
static int zcheck;
static short fb_zid[LCD_WIDTH * FBH];
static PFreal fb_zd[LCD_WIDTH * FBH];
static long cols_drawn;

static inline void stamp(int y, int x, PFreal d)
{
    int i;

    if (y < 0 || y >= FBH)
        return;
    i = y * LCD_WIDTH + x;
    fb_top[i] = fb_mark_id;
    if (zcheck && d < fb_zd[i]) {
        fb_zd[i] = d;
        fb_zid[i] = fb_mark_id;
    }
}

/* render_slide_clipped()'s column walk, counting and stamping instead of
 * blending. Everything that decides *which* pixels are written is copied; the
 * blend itself is not, because the cull cannot change a colour, only whether a
 * pixel is reached. */
static long refl_px;            /* of the pixels returned, how many reflection */
static long long refl_culled;   /* refl_px summed over the culled renders */
static long long refl_bad_reads;    /* reflection rows read outside its source */

static long render_slide_clipped(struct slide_data *slide, int x_from, int x_to)
{
    struct dim *bmp = surface(slide);
    long px = 0;

    if (!bmp || slide->angle > 255 || slide->angle < -255)
        return 0;
    if (x_from >= x_to)
        return 0;

    const int sw = bmp->width, sh = bmp->height;
    const PFreal slide_left = -sw * PFREAL_HALF + PFREAL_HALF;
    const int w = LCD_WIDTH;

    PFreal cosr = fcos(slide->angle);
    PFreal sinr = fsin(slide->angle);
    PFreal zo = PFREAL_ONE * slide->distance
              - fmuln(MAXSLIDE_LEFT_R, fabsr(sinr), PFREAL_SHIFT - 2, 0);
    PFreal screen_cx = (set_parallel && slide->angle != 0)
        ? fdiv(CAM_DIST * slide->cx, CAM_DIST_R + zo) : 0;
    PFreal render_cx = (screen_cx != 0) ? 0 : slide->cx;

    PFreal xs = slide_left, xsnum, xsnumi, xsden, xsdeni;
    PFreal xp = fdiv(CAM_DIST * (render_cx + fmul(xs, cosr)),
                     (CAM_DIST_R + zo + fmul(xs, sinr)));
    xp += screen_cx;
    int xi = (fmax(DISPLAY_LEFT_R, xp) - DISPLAY_LEFT_R + PFREAL_ONE - 1)
             >> PFREAL_SHIFT;
    xp = DISPLAY_LEFT_R + xi * PFREAL_ONE;
    if (xi >= w)
        return 0;
    PFreal xp_local = xp - screen_cx;
    xsnum = CAM_DIST * (render_cx - xp_local)
          - fmuln(xp_local, zo, PFREAL_SHIFT - 2, 0);
    xsden = fmuln(xp_local, sinr, PFREAL_SHIFT - 2, 0) - CAM_DIST * cosr;
    xs = fdiv(xsnum, xsden);
    xsnumi = -CAM_DIST_R - zo;
    xsdeni = sinr;

    int x, dy = PFREAL_ONE;
    const int half_height = pf_half_height, lower_half = pf_lower_half;
    const int perspective = (zo != 0 || slide->angle != 0);
    int voff = slide_voff(sh, slide->cy);
    const int p_start_upper = (half_height - 1 - voff) * PFREAL_ONE;
    const int p_start_lower = (half_height - voff) * PFREAL_ONE;
    const int refl = MIN(pf_reflect, sh);
    const int rbase = sh - refl;

    for (x = xi; x < x_to; x++) {
        if (xs < slide_left) xs = slide_left;
        int column = (unsigned)(xs - slide_left) >> PFREAL_SHIFT;
        if (column >= sw) break;
        if (x < x_from) {
            int k = x_from - x;
            if (perspective) {
                xsnum += k * xsnumi; xsden += k * xsdeni;
                xs = fdiv(xsnum, xsden);
            } else
                xs += k * PFREAL_ONE;
            x = x_from - 1;
            continue;
        }
        if (perspective) dy = div_cam_dist(CAM_DIST_R + zo + fmul(xs, sinr));
        const PFreal depth = perspective ? CAM_DIST_R + zo + fmul(xs, sinr)
                                         : CAM_DIST_R;
        cols_drawn++;

        {
            int p = p_start_upper;
            int plim = MAX(0, p - (half_height - 1) * dy);
            int y = half_height - 1;
            while (p >= plim) {
                px++;
                stamp(y, x, depth);
                p -= dy; y--;
            }
            p = p_start_lower;
            plim = MIN(sh * PFREAL_ONE, p + lower_half * dy);
            y = half_height;
            int n_lo = 0;
            while (p < plim) {
                px++;
                n_lo++;
                stamp(y, x, depth);
                p += dy; y++;
            }

            /* the reflection, counted the way carousel.c counts it */
            if (refl > 0) {
                unsigned int recip = 0xffffffffu / dy;
                int rem = (plim == sh * PFREAL_ONE) ? lower_half - n_lo : 0;
                int q = 2 * sh * PFREAL_ONE - 1 - (p_start_lower + n_lo * dy);
                int n = (rem > 0 && q >= rbase * PFREAL_ONE)
                      ? div_by_recip(q - rbase * PFREAL_ONE, dy, recip) + 1 : 0;

                n = MIN(n, rem);
                for (int r = 0; r < n; r++) {
                    int src = (q - r * dy) >> PFREAL_SHIFT;
                    if (src < rbase || src >= sh)
                        refl_bad_reads++;
                    px++;
                    refl_px++;
                    stamp(y, x, depth);
                    y++;
                }
            }
        }
        if (perspective) { xsnum += xsnumi; xsden += xsdeni; xs = fdiv(xsnum, xsden); }
        else xs += PFREAL_ONE;
    }
    return px;
}

/* coverflow_render(), with the cull switchable off. */
static long render_frame(int with_cull)
{
    const int n = ALBUM_COVERS_NUM_SLIDES;
    int left_alpha[MAX_SLIDES_COUNT], right_alpha[MAX_SLIDES_COUNT];
    int left_to[MAX_SLIDES_COUNT], right_from[MAX_SLIDES_COUNT];
    int center_alpha = 256;
    int redraw_left_0 = 0, redraw_right_0 = 0;
    int alpha, index;
    long px = 0;

    for (index = 0; index < n; index++)
        left_alpha[index] = right_alpha[index] = 0;

    if (step == 0) {
        for (index = n - 2; index >= 0; index--) {
            alpha = (index < n - 2) ? 256 : 128;
            if (alpha > 0)
                left_alpha[index] = right_alpha[index] = alpha;
        }
    } else {
        PFreal cd = fabsr(center_slide.cx);

        if (step > 0) redraw_right_0 = (fabsr(right_slides[0].cx) < cd);
        else          redraw_left_0  = (fabsr(left_slides[0].cx) < cd);

        alpha = ((step > 0) ? 0 : ((n == 1) ? 256 : 128)) - fade / 2;
        for (index = n - 1; index >= 0; index--) {
            if (alpha > 0 && !(index == 0 && redraw_left_0))
                left_alpha[index] = alpha;
            alpha += 128;
            if (alpha > 256) alpha = 256;
        }
        alpha = ((step > 0) ? ((n == 1) ? 128 : 0) : -128) + fade / 2;
        for (index = n - 1; index >= 0; index--) {
            if (alpha > 0 && !(index == 0 && redraw_right_0))
                right_alpha[index] = alpha;
            alpha += 128;
            if (alpha > 256) alpha = 256;
        }
        if (n <= 2)
            center_alpha = (step > 0) ? 256 - fade / 2 : 128 + fade / 2;
    }

    if (with_cull) {
        cull_side(left_slides, n, left_alpha, center_alpha, left_to, 0);
        cull_side(right_slides, n, right_alpha, center_alpha, right_from, 1);
    } else {
        for (index = 0; index < n; index++)
            { left_to[index] = LCD_WIDTH; right_from[index] = 0; }
    }

    for (index = n - 1; index >= 0; index--)
        if (left_alpha[index] > 0) {
            fb_mark_id = 1 + index;
            px += render_slide_clipped(&left_slides[index], 0, left_to[index]);
        }
    for (index = n - 1; index >= 0; index--)
        if (right_alpha[index] > 0) {
            fb_mark_id = 11 + index;
            px += render_slide_clipped(&right_slides[index],
                                       right_from[index], LCD_WIDTH);
        }
    fb_mark_id = 21;
    px += render_slide_clipped(&center_slide, 0, LCD_WIDTH);

    if (redraw_right_0) {
        fb_mark_id = 11;
        px += render_slide_clipped(&right_slides[0], 0, LCD_WIDTH);
    } else if (redraw_left_0) {
        fb_mark_id = 1;
        px += render_slide_clipped(&left_slides[0], 0, LCD_WIDTH);
    }
    return px;
}

static void pose(int dir, int tick)
{
    step = dir;
    if (dir == 0) {
        fade = 256;
        coverflow_idle();
    } else {
        fade = ((dir < 0) ? (65536 - tick) : tick) / 256;
        coverflow_animate(dir, tick, 65536 - tick, (tick * PFREAL_ONE) >> 16);
    }
}

/* Rows the frame in fb_top actually wrote to. */
static void written_rows(int *y0, int *y1)
{
    int y, x, lo = -1, hi = -1;

    for (y = 0; y < FBH; y++)
        for (x = 0; x < LCD_WIDTH; x++)
            if (fb_top[y*LCD_WIDTH + x]) {
                if (lo < 0) lo = y;
                hi = y + 1;
                break;
            }
    *y0 = (lo < 0) ? 0 : lo;
    *y1 = (hi < 0) ? 0 : hi;
}

/* Rows the clear and the flush are sized from must contain every row the render
 * wrote, or a cover comes out with a band of it missing. */
static long long rows_short;
static int rows_over_max;
static long long rows_band, rows_view, rows_frames;

static void check_rows(void)
{
    int by0, by1, wy0, wy1;

    cover_rows(&by0, &by1);
    written_rows(&wy0, &wy1);

    if (wy1 > wy0 && (wy0 < by0 || wy1 > by1)) {
        int over = MAX(by0 - wy0, wy1 - by1);
        rows_short++;
        if (over > rows_over_max) rows_over_max = over;
    }
    rows_band += (by1 > by0) ? by1 - by0 : 0;
    rows_view += pf_half_height + pf_lower_half;
    rows_frames++;
}

/* One frame, both ways round. Returns pixels the cull saved; *bad gets the
 * count of pixels the two renders disagree on, which must be zero. */
static long check_frame(int dir, int tick, long *plain, long long *bad)
{
    long culled;
    int i;

    pose(dir, tick);
    memset(fb_top, 0, sizeof fb_top);
    *plain = render_frame(0);
    memcpy(fb_ref, fb_top, sizeof fb_top);

    pose(dir, tick);
    memset(fb_top, 0, sizeof fb_top);
    refl_px = 0;
    culled = render_frame(1);
    refl_culled += refl_px;
    check_rows();

    for (i = 0; i < LCD_WIDTH * FBH; i++)
        if (fb_ref[i] != fb_top[i]) (*bad)++;

    return *plain - culled;
}

/* The render divides by multiplying (div_cam_dist(), div_by_recip()), and a
 * quotient one out moves a row or a column, so both are checked against plain
 * division over everything the render can hand them -- and well past it:
 * dy's numerator stays under 2^19, a row count's under 2^18, and dy itself
 * between 1024 and about 1600. Returns the number of wrong quotients. */
static long long check_divisions(void)
{
    long long bad = 0;
    unsigned int n, d;

    for (n = 0; n < (1u << 24); n++)
        if (div_cam_dist(n) != (int)(n / CAM_DIST))
            bad++;
    for (d = 1; d < 4096; d++) {
        unsigned int recip = 0xffffffffu / d;
        for (n = 0; n < (1u << 18); n++)
            if (div_by_recip(n, d, recip) != (int)(n / d))
                bad++;
    }
    return bad;
}

/* ======================= MOTION COMPARISON (-m) ========================
 * Today's 3D motion against the stock iPod's (.specifications/
 * stock-coverflow-motion.md), on the same wheel scripts at the 5G's frame
 * periods: what each costs a frame, how long it keeps drawing, whether the
 * cull still holds, and where the painter's order disagrees with depth.
 * ====================================================================== */

#define SM_W 12             /* start poses kept each side of the selection */
#define SM_ALBUMS 1000      /* a library long enough never to reach its ends */

struct sm_pose { int angle; PFreal cx; int alpha; };

static struct sm_pose sm_start[2 * SM_W + 1];
static int sm_sel;
static long sm_t0;
static int sm_dur = 700;    /* ms, carousel_stock.h's STOCK_EASE_US */
static int shape_mode;      /* 0 all square, 1 album-keyed mixture */
static int sort_depth;      /* 1: draw by depth (how turned), not by |cx| */

static void album_shape(int album, struct slide_data *s)
{
    static const int SW[] = { 128, 128, 128, 100,  80, 128 };
    static const int SH[] = { 128,  64,  96, 128, 160,  40 };
    int k = shape_mode ? (int)((album * 2654435761u) >> 13) % 6 : 0;

    s->sw = SW[k];
    s->sh = SH[k];
}

static struct sm_pose sm_slot(int k)
{
    struct sm_pose p = { 0, 0, 256 };
    int m = k < 0 ? -k : k;

    if (k == 0)
        return p;
    p.angle = k > 0 ? -itilt : itilt;
    p.cx = offsetX + auto_slide_spacing * (m - 1);
    if (k < 0)
        p.cx = -p.cx;
    p.alpha = m <= 2 ? 256 : m == 3 ? 128 : 0;
    return p;
}

/* 1 - (1 - t)^5, Q16 */
static int sm_ease(long now)
{
    long t = now - sm_t0;
    int64_t u, q;

    if (t >= sm_dur)
        return 65536;
    if (t <= 0)
        return 0;
    u = 65536 - t * 65536 / sm_dur;
    q = (u * u) >> 16;
    q = (q * q) >> 16;
    q = (q * u) >> 16;
    return (int)(65536 - q);
}

static struct sm_pose sm_start_of(int a)
{
    int i = a - sm_sel, edge;
    struct sm_pose p;

    if (i >= -SM_W && i <= SM_W)
        return sm_start[i + SM_W];
    edge = i < 0 ? -SM_W : SM_W;
    p = sm_start[edge + SM_W];
    p.cx += (i - edge) * auto_slide_spacing;
    p.alpha = 0;
    return p;
}

/* The resting alphas by position, as carousel_stock.c's fade_at() */
static int sm_fade_at(PFreal cx)
{
    long d = labs((long)cx) - (offsetX + auto_slide_spacing);

    if (d <= 0)
        return 256;
    if (d >= 2 * auto_slide_spacing)
        return 0;
    if (d <= auto_slide_spacing)
        return 256 - (int)(d * 128 / auto_slide_spacing);
    return 128 - (int)((d - auto_slide_spacing) * 128 / auto_slide_spacing);
}

static struct sm_pose sm_pose_of(int a, int e)
{
    struct sm_pose s = sm_start_of(a), g = sm_slot(a - sm_sel), r;

    r.angle = s.angle + (int)(((int64_t)(g.angle - s.angle) * e) >> 16);
    r.cx = s.cx + (PFreal)(((int64_t)(g.cx - s.cx) * e) >> 16);
    r.alpha = sm_fade_at(r.cx);
    return r;
}

static void sm_rest(int sel)
{
    sm_sel = sel;
    for (int i = 0; i < 2 * SM_W + 1; i++)
        sm_start[i] = sm_slot(i - SM_W);
    sm_t0 = -1000000;
}

static void sm_step(int n, long now)
{
    struct sm_pose next[2 * SM_W + 1];
    int to = MAX(0, MIN(SM_ALBUMS - 1, sm_sel + n)), e = sm_ease(now);

    if (to == sm_sel)
        return;
    for (int i = -SM_W; i <= SM_W; i++)
        next[i + SM_W] = sm_pose_of(to + i, e);
    memcpy(sm_start, next, sizeof next);
    sm_sel = to;
    sm_t0 = now;
}

/* The largest movement left, in tenths of a pixel, as carousel_stock.c's
 * stock_moving(): a cx in PFreal is a pixel at the slide's own depth, and a
 * turn moves a 128-wide cover's edge by 0.39 px an IANGLE unit. */
static long sm_left(long now)
{
    int e = sm_ease(now);
    long most = 0;

    if (e >= 65536)
        return 0;
    for (int i = -SM_W; i <= SM_W; i++) {
        struct sm_pose s = sm_start[i + SM_W], g = sm_slot(i);
        long dc = labs((long)(g.cx - s.cx)) * 10 >> PFREAL_SHIFT;
        long da = labs((long)(g.angle - s.angle)) * 39 / 10;

        if (s.alpha == 0 && g.alpha == 0)
            continue;
        most = MAX(most, MAX(dc, da));
    }
    return most * (65536 - e) >> 16;
}

static int sm_moving(long now)
{
    if (sm_left(now) >= 10)  /* a pixel */
        return 1;
    if (sm_t0 > -1000000)
        sm_rest(sm_sel);
    return 0;
}

/* One stock frame, rendered with or without the cull: covers sorted by |cx|,
 * the nearest the middle drawn last as the centre, the cull per side on that
 * order. */
static long sm_render(long now, int with_cull)
{
    struct { struct slide_data s; int alpha, album; } c[2 * SM_W + 1], t;
    int n = 0, nl = 0, nr = 0, e = sm_ease(now), i, j;
    int left_alpha[MAX_SLIDES_COUNT], right_alpha[MAX_SLIDES_COUNT];
    int left_to[MAX_SLIDES_COUNT], right_from[MAX_SLIDES_COUNT];
    int lmark[MAX_SLIDES_COUNT], rmark[MAX_SLIDES_COUNT];
    long px = 0;

    for (i = -SM_W; i <= SM_W; i++) {
        int a = sm_sel + i;
        struct sm_pose p;

        if (a < 0 || a >= SM_ALBUMS)
            continue;
        p = sm_pose_of(a, e);
        if (p.alpha <= 0)
            continue;
        memset(&c[n], 0, sizeof c[n]);
        c[n].s.angle = p.angle;
        c[n].s.cx = p.cx;
        album_shape(a, &c[n].s);
        c[n].alpha = p.alpha;
        c[n].album = a;
        n++;
    }
    /* nearest first: the one nearest the middle, or the least turned */
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && (sort_depth
                 ? (abs(c[j].s.angle) < abs(c[j-1].s.angle) ||
                    (abs(c[j].s.angle) == abs(c[j-1].s.angle) &&
                     fabsr(c[j].s.cx) < fabsr(c[j-1].s.cx)))
                 : fabsr(c[j].s.cx) < fabsr(c[j-1].s.cx)); j--)
            { t = c[j]; c[j] = c[j-1]; c[j-1] = t; }
    if (!n)
        return 0;

    center_slide = c[0].s;
    for (i = 1; i < n; i++) {
        if (c[i].s.cx < 0 && nl < MAX_SLIDES_COUNT) {
            left_slides[nl] = c[i].s;
            left_alpha[nl] = c[i].alpha;
            lmark[nl] = 1 + c[i].album % 1000;
            nl++;
        } else if (c[i].s.cx >= 0 && nr < MAX_SLIDES_COUNT) {
            right_slides[nr] = c[i].s;
            right_alpha[nr] = c[i].alpha;
            rmark[nr] = 1 + c[i].album % 1000;
            nr++;
        }
    }

    if (with_cull) {
        cull_side(left_slides, nl, left_alpha, c[0].alpha, left_to, 0);
        cull_side(right_slides, nr, right_alpha, c[0].alpha, right_from, 1);
    } else {
        for (i = 0; i < MAX_SLIDES_COUNT; i++)
            { left_to[i] = LCD_WIDTH; right_from[i] = 0; }
    }

    /* farthest first, both sides interleaved */
    for (i = nl - 1, j = nr - 1; i >= 0 || j >= 0; ) {
        int take_left = j < 0 || (i >= 0 && (sort_depth
                        ? abs(left_slides[i].angle) >= abs(right_slides[j].angle)
                        : fabsr(left_slides[i].cx) >= fabsr(right_slides[j].cx)));
        if (take_left) {
            fb_mark_id = lmark[i];
            px += render_slide_clipped(&left_slides[i], 0, left_to[i]);
            i--;
        } else {
            fb_mark_id = rmark[j];
            px += render_slide_clipped(&right_slides[j], right_from[j],
                                       LCD_WIDTH);
            j--;
        }
    }
    fb_mark_id = 1 + c[0].album % 1000;
    px += render_slide_clipped(&center_slide, 0, LCD_WIDTH);
    return px;
}

/* Today's motion, its timing out of update_scroll_animation() and
 * scroll_speed() (no glide, frames a constant period apart), and the
 * targeting out of show_next_slide()/show_previous_slide(). */
static int cm_center, cm_target, cm_step, cm_frame, cm_frac;
static int cm_ss = 175, cm_ts = 325;

static int cm_speed(int frame)
{
    const int max = 2 * 65536;
    int fi = frame - (cm_target << 16);

    if (fi < 0)
        fi = -fi;
    fi = MIN(fi, max);
    int ia = IANGLE_MAX * (fi - max / 2) / (max * 2);
    int accel = 16384 * (PFREAL_ONE + fsin(ia)) / PFREAL_ONE;
    return 512 * cm_ts / 100 + accel * cm_ss / 100;
}

static void cm_rest(int c)
{
    cm_center = cm_target = c;
    cm_step = 0;
    cm_frame = c << 16;
    cm_frac = 0;
}

static void cm_advance(int dt);

static void cm_click(int dir)
{
    if (cm_step == 0) {
        cm_target = cm_center + dir;
        cm_step = dir;
        cm_frac = 0;
    } else if (cm_step == -dir) {
        cm_target = cm_center;
        cm_step = (dir < 0) ? -1 : 1;
        cm_advance(0);
    } else {
        cm_target = (dir > 0) ? cm_center + 2 : cm_center - 2;
    }
}

static void cm_advance(int dt)
{
    int remain, left = dt * 30, adv = 0, index;

    if (cm_step == 0)
        return;
    remain = (cm_step < 0) ? cm_frame - (cm_target << 16)
                           : (cm_target << 16) - cm_frame;
    if (remain < 0)
        remain = 0;
    while (left > 0 && adv < remain) {
        int part = MIN(left, 1000);
        int num = cm_speed(cm_frame + adv * cm_step) * part + cm_frac;
        int a = num / 1000;

        cm_frac = num - a * 1000;
        adv = MIN(adv + a, remain);
        left -= part;
    }
    cm_frame += adv * cm_step;
    index = (cm_step < 0) ? ((cm_frame + 0xffff) >> 16) : (cm_frame >> 16);
    if (cm_center != index) {
        cm_center = index;
        cm_frame = index << 16;
    }
    if (cm_center == cm_target) {
        cm_rest(cm_center);
        return;
    }
    if (cm_target < index && cm_step > 0)
        cm_step = -1;
    if (cm_target > index && cm_step < 0)
        cm_step = 1;
}

static long cm_render(int with_cull)
{
    int tick = (cm_step < 0) ? ((-cm_frame) & 0xffff) : (cm_frame & 0xffff);

    album_shape(cm_center, &center_slide);
    for (int i = 0; i < ALBUM_COVERS_NUM_SLIDES; i++) {
        album_shape(cm_center - 1 - i, &left_slides[i]);
        album_shape(cm_center + 1 + i, &right_slides[i]);
    }
    pose(cm_step, cm_step ? tick : 0);
    return render_frame(with_cull);
}

struct script { const char *name; int n; int dir[64]; int at[64]; };

static void script_rate(struct script *s, const char *name, int per_s,
                        int count, int dir)
{
    s->name = name;
    s->n = count;
    for (int i = 0; i < count; i++) {
        s->at[i] = i * 1000 / per_s;
        s->dir[i] = dir;
    }
}

struct tally {
    long frames, busy_ms, travelled;
    long long px, px_max, order_bad, stale, aa_cols, rest_cols;
};

/* One frame of either motion, both ways round; the tallies take the culled
 * one, which is what the device draws. */
static void tally_frame(int stock, long now, struct tally *t)
{
    long plain, culled;
    int i;

    zcheck = 1;
    memset(fb_top, 0, sizeof fb_top);
    for (i = 0; i < LCD_WIDTH * FBH; i++) {
        fb_zd[i] = 0x7fffffff;
        fb_zid[i] = 0;
    }
    plain = stock ? sm_render(now, 0) : cm_render(0);
    zcheck = 0;
    memcpy(fb_ref, fb_top, sizeof fb_top);
    for (i = 0; i < LCD_WIDTH * FBH; i++)
        if (fb_ref[i] != fb_zid[i])
            t->order_bad++;

    memset(fb_top, 0, sizeof fb_top);
    cols_drawn = 0;
    culled = stock ? sm_render(now, 1) : cm_render(1);
    for (i = 0; i < LCD_WIDTH * FBH; i++)
        if (fb_ref[i] != fb_top[i])
            t->stale++;
    (void)plain;
    t->frames++;
    t->px += culled;
    t->px_max = MAX(t->px_max, culled);
    t->aa_cols += cols_drawn;
}

/* Runs a script at one frame period: a frame is drawn whenever a click
 * arrives or the covers are moving, and once more as they land. */
static void run_script(int stock, const struct script *s, int period,
                       struct tally *t)
{
    long now = 0;
    int next = 0, moving = 0;

    memset(t, 0, sizeof *t);
    if (stock)
        sm_rest(SM_ALBUMS / 2);
    else
        cm_rest(SM_ALBUMS / 2);

    for (;;) {
        int clicked = 0;

        while (next < s->n && s->at[next] <= now) {
            if (stock)
                sm_step(s->dir[next], now);
            else
                cm_click(s->dir[next]);
            next++;
            clicked = 1;
        }
        if (!stock && now > 0)
            cm_advance(period);
        int still = stock ? !sm_moving(now) : cm_step == 0;

        if (clicked || !still || moving) {
            tally_frame(stock, now, t);
            t->busy_ms = now + period;
        }
        if (still && moving) {
            /* the landing frame just drawn is the one an at-rest smoothing
             * pass would redo */
            t->rest_cols += cols_drawn;
        }
        moving = !still;
        if (still && next >= s->n) {
            t->travelled = (stock ? sm_sel : cm_center) - SM_ALBUMS / 2;
            break;
        }
        now += period;
        if (now > 60000)
            break;
    }
}

static void set_layout(int par, int tuck, int margin, int sbs, int band,
                       int refl)
{
    int draw_h = (LCD_HEIGHT - sbs) - band;

    set_parallel = par;
    set_slide_tuck = tuck;
    set_center_margin = margin;
    pf_reflect = MIN(refl, draw_h / 4);
    pf_half_height = (draw_h - pf_reflect) / 2;
    pf_lower_half = draw_h - pf_half_height;
    recalc_offsets();
}

static int motion_main(int sweep, int par)
{
    static struct script sc[5];
    static const int PERIOD[] = { 50, 70 };
    int ns = 0;

    script_rate(&sc[ns++], "one click", 1, 1, 1);
    script_rate(&sc[ns++], "4/s for 2 s", 4, 8, 1);
    script_rate(&sc[ns++], "10/s for 2 s", 10, 20, 1);
    script_rate(&sc[ns++], "25/s for 1.5 s", 25, 38, 1);
    script_rate(&sc[ns], "reversal", 10, 12, 1);
    for (int i = 8; i < 12; i++) {
        sc[ns].dir[i] = -1;
    }
    ns++;

    /* the defaults: Spacing on, Number of Slides 32, Centre Margin 0, Scrim's
     * bar and two-line caption, the short reflection */
    shape_mode = 0;
    set_layout(par, 32, 0, 20, 49, 12);
    printf("Spacing %s, square covers, stock drawn by %s. px are culled pixels "
           "drawn; AA is two edge pixels a drawn column.\n\n",
           par ? "on" : "off", sort_depth ? "depth" : "|cx|");
    printf("%-15s %4s %-6s %4s %6s %6s %7s %7s %8s %7s %7s %6s\n", "script",
           "ms", "motion", "trav", "frames", "busy", "px/fr", "worst",
           "total K", "AA/fr", "restAA", "order");
    for (int p = 0; p < 2; p++)
    for (int i = 0; i < ns; i++)
    for (int stock = 0; stock <= 1; stock++) {
        struct tally t;

        run_script(stock, &sc[i], PERIOD[p], &t);
        printf("%-15s %4d %-6s %4ld %6ld %6ld %7lld %7lld %8lld %7lld %7lld %6lld%s\n",
               sc[i].name, PERIOD[p], stock ? "stock" : "today", t.travelled,
               t.frames,
               t.busy_ms, t.px / MAX(t.frames, 1), t.px_max, t.px / 1000,
               2 * t.aa_cols / MAX(t.frames, 1), 2 * t.rest_cols,
               t.order_bad / MAX(t.frames, 1),
               t.stale ? "  STALE" : "");
    }

    if (!sweep)
        return 0;
    /* the cull against the stock motion across the settings that move the
     * geometry, mixed cover shapes, frames 16 ms apart */
    {
        static const int TUCK[] = { 0, 8, 32, 56 };
        static const int MARGIN[] = { 0, 12, 28 };
        static const int SBS[] = { 0, 20, 40 };
        static const int BAND[] = { 0, 30, 49, 70 };
        static const int REFL[] = { 0, 12, 24 };
        long long stale = 0, frames = 0;

        shape_mode = 1;
        for (int par = 0; par <= 1; par++)
        for (unsigned a = 0; a < 4; a++)
        for (unsigned b = 0; b < 3; b++)
        for (unsigned c = 0; c < 3; c++)
        for (unsigned d = 0; d < 4; d++)
        for (unsigned r = 0; r < 3; r++) {
            if ((LCD_HEIGHT - SBS[c]) - BAND[d] < 40)
                continue;
            set_layout(par, TUCK[a], MARGIN[b], SBS[c], BAND[d], REFL[r]);
            for (int i = 0; i < ns; i++) {
                struct tally t;

                run_script(1, &sc[i], 16, &t);
                stale += t.stale;
                frames += t.frames;
            }
        }
        printf("\nstock motion, settings sweep with mixed shapes: %lld frames, "
               "%lld stale pixels%s\n", frames, stale,
               stale ? "  *** FAILED ***" : "  (pass)");
        return stale ? 1 : 0;
    }
}

int main(int argc, char **argv)
{
    /* Cover shapes: covers are scaled into DISPLAY_WIDTH x DISPLAY_HEIGHT
     * keeping their aspect, so a square one comes out 128x128 and anything
     * else does not -- which is the case the cull's height test is for. */
    static const int SW_SET[] = { 128, 128, 128, 100,  80, 128 };
    static const int SH_SET[] = { 128,  64,  96, 128, 160,  40 };
    static const int TUCK[]   = { 0, 8, 32, 56 };          /* setting: 0..64 */
    static const int MARGIN[] = { 0, 12, 28 };             /* setting: 0..80 */
    static const int SBS[]    = { 0, 20, 40 };             /* status bar      */
    static const int BAND[]   = { 0, 30, 49, 70 };         /* caption band    */
    const int TICKS = 40;

    long long saved = 0, plain_total = 0, bad = 0;
    long long frames = 0, configs = 0;
    unsigned seed = 12345;
    int verbose = 0;

    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "-v")) verbose = 1;
        else if (!strcmp(argv[a], "-x")) exhaustive = 1;
        else if (!strcmp(argv[a], "-r") && a + 1 < argc)
            reflect_rows = atoi(argv[++a]);
        else if (!strcmp(argv[a], "-z"))
            sort_depth = 1;
        else if (!strcmp(argv[a], "-m") || !strcmp(argv[a], "-mm"))
            return motion_main(argv[a][2] == 'm', 1);
        else if (!strcmp(argv[a], "-m0"))
            return motion_main(0, 0);
    }
    printf("reflection: %d rows\n", reflect_rows);

    long long div_bad = check_divisions();
    printf("division by multiplying: %lld wrong quotients%s\n", div_bad,
           div_bad ? "  *** FAILED ***" : "  (pass)");

    if (exhaustive)
        printf("comparing every column rather than sampling three\n");

    for (int par = 0; par <= 1; par++)
    for (unsigned t = 0; t < sizeof TUCK / sizeof *TUCK; t++)
    for (unsigned g = 0; g < sizeof MARGIN / sizeof *MARGIN; g++)
    for (unsigned s = 0; s < sizeof SBS / sizeof *SBS; s++)
    for (unsigned b = 0; b < sizeof BAND / sizeof *BAND; b++)
    for (int shapes = 0; shapes < 3; shapes++)
    {
        int draw_h = (LCD_HEIGHT - SBS[s]) - BAND[b];
        if (draw_h < 40)
            continue;

        set_parallel = par;
        set_slide_tuck = TUCK[t];
        set_center_margin = MARGIN[g];
        pf_reflect = MIN(reflect_rows, draw_h / 4);
        pf_half_height = (draw_h - pf_reflect) / 2;
        pf_lower_half = draw_h - pf_half_height;
        recalc_offsets();

        for (int k = 0; k < ALBUM_COVERS_NUM_SLIDES; k++) {
            int il = 0, ir = 0;
            if (shapes == 1) il = ir = 1;               /* all the same, wide */
            if (shapes == 2) {                          /* a mixture */
                seed = seed * 1103515245u + 12345u; il = (seed >> 16) % 6;
                seed = seed * 1103515245u + 12345u; ir = (seed >> 16) % 6;
            }
            left_slides[k].sw  = SW_SET[il]; left_slides[k].sh  = SH_SET[il];
            right_slides[k].sw = SW_SET[ir]; right_slides[k].sh = SH_SET[ir];
        }
        {
            int ic = (shapes == 2) ? ((seed >> 8) % 6) : (shapes == 1);
            center_slide.sw = SW_SET[ic]; center_slide.sh = SH_SET[ic];
        }
        configs++;

        for (int dir = 1; dir >= -1; dir--) {
            int n = (dir == 0) ? 1 : TICKS;
            for (int k = 0; k < n; k++) {
                long plain, was_bad = bad;
                int tick = (dir == 0) ? 0 : (int)((long long)k * 65536 / TICKS);

                saved += check_frame(dir, tick, &plain, &bad);
                plain_total += plain;
                frames++;
                if (bad != was_bad || verbose)
                    printf("%s par=%d tuck=%d margin=%d sbs=%d band=%d "
                           "shapes=%d dir=%d tick=%d: %lld stale pixels\n",
                           bad != was_bad ? "ARTEFACT" : "ok", par, TUCK[t],
                           MARGIN[g], SBS[s], BAND[b], shapes, dir, tick,
                           bad - was_bad);
            }
        }
    }

    printf("\n%lld configurations, %lld frames\n", configs, frames);
    printf("unculled  %lld pixels/frame\n", plain_total / frames);
    printf("culled    %lld pixels/frame  (%lld%% less)\n",
           (plain_total - saved) / frames, saved * 100 / plain_total);
    printf("stale pixels: %lld%s\n", bad, bad ? "  *** FAILED ***" : "  (pass)");
    printf("reflection %lld pixels/frame of those culled; "
           "%lld read outside its rows%s\n", refl_culled / frames,
           refl_bad_reads, refl_bad_reads ? "  *** FAILED ***" : "  (pass)");

    /* The clear and the flush are sized from cover_rows() rather than the whole
     * viewport, so that band has to contain everything the render wrote. */
    printf("\ncover band  %lld%% of the drawable height "
           "(what the clear and flush cost instead of all of it)\n",
           rows_band * 100 / rows_view);
    printf("frames written outside the band: %lld, worst overshoot %d rows%s\n",
           rows_short, rows_over_max,
           rows_short ? "  *** FAILED ***" : "  (pass)");

    return (bad || rows_short || div_bad || refl_bad_reads) ? 1 : 0;
}
