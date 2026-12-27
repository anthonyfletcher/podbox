/* pfgeom -- checks the carousel's occlusion cull, on the host.
 *
 * apps-ipod/screens/covers/carousel.c skips drawing the parts of a cover that
 * a nearer one already hides. That is a claim about projection geometry, and
 * the cost of getting it wrong is a stripe of stale framebuffer that no later
 * pass repairs -- on one album shape, at one point in one scroll, on hardware.
 *
 * So the claim is checked rather than argued about. This builds the
 * carousel's own projection, cull, slide render and motions from
 * carousel_core.c, the file carousel.c and the 5G's VideoCore image build
 * from, renders each frame twice -- once with the cull and once without --
 * and compares which slide ended up on top of every pixel. The two must agree
 * exactly. It also counts the pixels saved, which is the only reason the
 * cull exists. Only the pixel loops are its own: they record which slide
 * wrote each pixel instead of blending.
 *
 * See tools/pfgeom/README.md.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define MAX(a,b) ((a)>(b)?(a):(b))
#define MIN(a,b) ((a)<(b)?(a):(b))

/* ======================= THE CAROUSEL'S CORE ========================== */

typedef uint16_t pix_t;
struct dim { int width, height; };

#define LCD_WIDTH  320
#define LCD_HEIGHT 240
#define DISPLAY_HEIGHT (LCD_HEIGHT * 2 / 3)
#define DISPLAY_WIDTH MAX((LCD_HEIGHT / 2), (LCD_WIDTH * 2 / 5))

/* A slide carries its own bitmap size here; on the device that comes from
 * surface(), and covers keep their aspect, so it genuinely varies. */
#define PF_SLIDE_EXTRA int sw, sh;
/* -x: slide_covers() compares every column rather than sampling three */
static int exhaustive;
#define PF_COVERS_EXHAUSTIVE exhaustive
/* The depth of each column drawn, and how many were */
static int32_t col_depth[LCD_WIDTH];
static long cols_drawn;
#define PF_COLUMN(x, depth) (col_depth[(x)] = (depth), cols_drawn++)
#define PF_TILE_LOOPS_EXTERN
#include "../../apps-ipod/screens/covers/carousel_core.c"

#define FBH 256
static pix_t fb_pix[LCD_WIDTH * FBH];   /* what the core draws into, unread */
static int fb_mark_id;

/* The slide being drawn marks its pixels by where it stands: 1.. on the
 * left, 11.. on the right, 21 in the middle. render_slide_clipped() asks for
 * the surface last before it draws, so that is where the mark is taken. */
static int mark_of(const struct slide_data *s)
{
    if (s == &center_slide)
        return 21;
    if (s >= left_slides && s < left_slides + MAX_SLIDES_COUNT)
        return 1 + (int)(s - left_slides);
    if (s >= right_slides && s < right_slides + MAX_SLIDES_COUNT)
        return 11 + (int)(s - right_slides);
    return 0;
}

/* A bitmap a mark, as two slides' are compared side by side */
static struct { struct dim d; pix_t px[DISPLAY_WIDTH * DISPLAY_HEIGHT]; }
    bmp[22];
static int cur_sh;      /* the slide being drawn's height */

static inline struct dim *surface(struct slide_data *s)
{
    fb_mark_id = mark_of(s);
    cur_sh = s->sh;
    bmp[fb_mark_id].d.width = s->sw;
    bmp[fb_mark_id].d.height = s->sh;
    return &bmp[fb_mark_id].d;
}

static const pix_t *colour_column(int slide_index, int sh)
{
    (void)slide_index;
    (void)sh;
    return NULL;
}

/* the viewport split, from set_layout() */
static int reflect_rows = 24;           /* PF_REFLECT_TALL, or -r N */
static int fade, step;

static void set_split(int draw_h, int refl)
{
    pf_reflect = MIN(refl, draw_h / 4);
    pf_half_height = (draw_h - pf_reflect) / 2;
    pf_lower_half = draw_h - pf_half_height;
    pf_height = pf_half_height + pf_lower_half;
    pf_draw_y_shift = 0;
    buffer = fb_pix;
}

/* carousel.c's cover_rows() without the union against the previous frame --
 * what the clear and the flush are sized from. */
static void cover_rows(int *y0, int *y1)
{
    slides_rows(ALBUM_COVERS_NUM_SLIDES, y0, y1);
}

/* ==================== END OF THE CAROUSEL'S CORE ====================== */

/* Stands in for the framebuffer: which slide wrote each pixel last. Two renders
 * of the same frame have to agree on this everywhere -- the topmost writer is
 * what decides the colour, so anything else is a visible artefact. */
static short fb_top[LCD_WIDTH * FBH];
static short fb_ref[LCD_WIDTH * FBH];

/* -m only: the nearest writer of each pixel by depth, to compare with which
 * writer the painter's order left on top. */
static int zcheck;
static short fb_zid[LCD_WIDTH * FBH];
static PFreal fb_zd[LCD_WIDTH * FBH];

static inline void stamp(const pix_t *at)
{
    long i = at - buffer;
    int x;

    if (i < 0 || i >= LCD_WIDTH * FBH)
        return;
    x = (int)(i % LCD_WIDTH);
    fb_top[i] = fb_mark_id;
    if (zcheck && col_depth[x] < fb_zd[i]) {
        fb_zd[i] = col_depth[x];
        fb_zid[i] = fb_mark_id;
    }
}

/* The core's tile loops, stamping instead of blending: the cull cannot
 * change a colour, only whether a pixel is reached. */
static long drawn_px;           /* every pixel the loops reached */
static long refl_px;            /* of those, how many reflection */
static long long refl_culled;   /* refl_px summed over the culled renders */
static long long refl_bad_reads;    /* reflection rows read outside its source */

int pf_tile_half(struct pf_col *cols, int ncols, int step,
                 const struct pf_fade *f)
{
    int total = 0;

    (void)f;
    for (int c = 0; c < ncols; c++) {
        struct pf_col *k = &cols[c];

        for (int n = 0; n < k->n; n++)
            stamp(k->px + n * step);
        total += k->n;
        k->n = 0;
    }
    drawn_px += total;
    return total;
}

int pf_tile_reflect(struct pf_col *rf, int ncols, const struct pf_fade *t,
                    int base)
{
    int total = 0;

    (void)t;
    for (int c = 0; c < ncols; c++) {
        struct pf_col *k = &rf[c];
        int p = k->p;

        for (int n = 0; n < k->n; n++, p += k->dp) {
            int row = p >> PFREAL_SHIFT;

            if (row < base || row >= cur_sh)
                refl_bad_reads++;
            stamp(k->px + n * BUFFER_WIDTH);
        }
        total += k->n;
    }
    drawn_px += total;
    refl_px += total;
    return total;
}

/* coverflow_frame(), with the cull switchable off. Returns pixels drawn. */
static long render_frame(int with_cull)
{
    struct pf_frame fr;
    long px0 = drawn_px;

    coverflow_plan(&fr, step, fade);
    if (with_cull)
        coverflow_cull(&fr);
    coverflow_draw(&fr, step, fade);
    return drawn_px - px0;
}

static void pose(int dir, int tick)
{
    step = dir;
    if (dir == 0) {
        fade = 256;
        coverflow_idle(0);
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
 * Today's 3D motion against the stock iPod's, on the same wheel scripts at
 * the 5G's frame periods: what each costs a frame, how long it keeps
 * drawing, whether the cull still holds, and where the painter's order
 * disagrees with depth.
 * ====================================================================== */

#define SM_ALBUMS 1000      /* a library long enough never to reach its ends */

static int shape_mode;      /* 0 all square, 1 album-keyed mixture */

static void album_shape(int album, struct slide_data *s)
{
    static const int SW[] = { 128, 128, 128, 100,  80, 128 };
    static const int SH[] = { 128,  64,  96, 128, 160,  40 };
    int k = shape_mode ? (int)((album * 2654435761u) >> 13) % 6 : 0;

    s->sw = SW[k];
    s->sh = SH[k];
}

/* The stock motion is the core's own, on a clock in ms */
static void sm_rest(int sel)
{
    stock_rest(sel);
}

static void sm_step(int n, long now)
{
    stock_retarget(MAX(0, MIN(SM_ALBUMS - 1, stock_selected() + n)),
                   (uint32_t)now * 1000);
}

static int sm_moving(long now)
{
    return stock_moving((uint32_t)now * 1000);
}

/* One stock frame, rendered with or without the cull */
static long sm_render(long now, int with_cull)
{
    int left_to[MAX_SLIDES_COUNT], right_from[MAX_SLIDES_COUNT], i;
    long px0 = drawn_px;

    if (!stock_arrange((uint32_t)now * 1000, SM_ALBUMS))
        return 0;
    album_shape(center_slide.slide_index, &center_slide);
    for (i = 0; i < pf_stock_nl; i++)
        album_shape(left_slides[i].slide_index, &left_slides[i]);
    for (i = 0; i < pf_stock_nr; i++)
        album_shape(right_slides[i].slide_index, &right_slides[i]);
    if (with_cull) {
        cull_side(left_slides, pf_stock_nl, pf_stock_lalpha, pf_stock_calpha,
                  left_to, false);
        cull_side(right_slides, pf_stock_nr, pf_stock_ralpha, pf_stock_calpha,
                  right_from, true);
    } else {
        for (i = 0; i < MAX_SLIDES_COUNT; i++)
            { left_to[i] = LCD_WIDTH; right_from[i] = 0; }
    }
    stock_draw(left_to, right_from);
    return drawn_px - px0;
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
            t->travelled = (stock ? stock_selected() : cm_center) - SM_ALBUMS / 2;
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
    set_split((LCD_HEIGHT - sbs) - band, refl);
    recalc_offsets(par, margin, tuck);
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
    printf("Spacing %s, square covers. px are culled pixels drawn; AA is two "
           "edge pixels a drawn column.\n\n", par ? "on" : "off");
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

        set_split(draw_h, reflect_rows);
        recalc_offsets(par, MARGIN[g], TUCK[t]);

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
