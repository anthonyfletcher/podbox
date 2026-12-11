/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Info cards: a screen of cards along a line, as Signal Path and System
 * Info draw them. A node on the line for each card, the current one large
 * and filled, its card of a name and two details below, and a dot for each
 * along the top. The wheel slides the line from card to card; Menu leaves.
 * A screen gives its cards and, optionally, what is its own: the
 * overview's line and the line behind the nodes, each node's colour, work
 * each frame, Select, speech, and what to undo on leaving.
 *
 * A card's node can be a gauge: when it is the current card, a ring round
 * it, apart from it by a gap, filled clockwise from the top, optionally
 * after a base in a second colour.
 *
 * The icons are a small RB12 file the screen names, read into a static
 * buffer and drawn through the alpha blitter, never through font_load():
 * that allocates, and an allocation while music plays stops and rebuffers
 * it.
 *
 * Parts, in order:
 *   - layout, colours and icons
 *   - drawing
 *   - motion: the slide between cards
 *   - speech
 *   - the input loop
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "lcd.h"
#include "font.h"
#include "settings/settings.h"
#include "speech/talk.h"
#include "input/action.h"
#include "system/shutdown.h"        /* default_event_handler */
#include "draw/viewport.h"
#include "draw/color.h"
#include "draw/grey_art.h"
#include "skin/skin_albumart_color.h"
#include "info_cards.h"

/** layout, colours and icons **/

/* The icon files' glyphs, from 0x21; a screen has at most this many */
#define ICONS_MAX   24

#if LCD_HEIGHT >= 240
#define R_SEL       35          /* the current card */
#define R_NEAR      27          /* the cards beside it */
#define GAP         110         /* between nodes */
#define RING        2
#define GAUGE_W     4           /* a gauge's ring */
#define GAUGE_GAP   3           /* between the ring and the node inside */
#define DOT_SEL     4
#define DOT         2
#elif LCD_HEIGHT >= 176
/* the 240-row icons, in nodes a little smaller and closer together */
#define R_SEL       30
#define R_NEAR      23
#define GAP         76
#define RING        2
#define GAUGE_W     3
#define GAUGE_GAP   2
#define DOT_SEL     3
#define DOT         2
#else
#define R_SEL       19
#define R_NEAR      16
#define GAP         56
#define RING        1
#define GAUGE_W     2
#define GAUGE_GAP   2
#define DOT_SEL     2
#define DOT         1
#endif

#define BAND_TOP    (INFO_LINE_Y - R_SEL - 2)
#define BAND_H      (2 * R_SEL + 5)

#define SLIDE_TICKS (HZ * 24 / 100)     /* 240 ms */
#define BUMP_TICKS  (HZ * 24 / 100)
#define BUMP_PX     6

struct info_cards_colours info_colours;

static struct
{
    int font_ui, font_bold, h;
    int card_y, card_lines;
} ui;

/* The built-in screens' colours, as the EQ editor takes them, the gauges in
 * the second accent. The 4G keeps to the panel's own greys, each off the
 * ground's, or every fill and edge is dithered. */
static void load_colours(void)
{
    struct info_cards_colours *c = &info_colours;
    struct screen_palette p;

    dynamic_colors_screen(&p);
    c->fg = p.fg;
    c->bg = p.bg;
    c->accent = p.accent;
    c->gauge = p.accent2;
    c->dim = p.dim;
    /* Faded from the accent, so the nodes, dots and lines keep one colour */
    c->faint = color_blend(c->accent, c->bg, 120);
    c->surface = p.surface;
#ifdef HAVE_LCD_SHADOW_GREY
    c->bg = grey_exact(c->bg);
    c->fg = grey_exact_apart(c->fg, c->bg);
    c->accent = c->fg;
    c->gauge = c->fg;
    c->dim = grey_exact_apart(c->dim, c->bg);
    c->faint = grey_exact_apart(color_blend(c->fg, c->bg, 190), c->bg);
    c->surface = c->bg;
#endif
}

/* The card sits above the foot, as many lines of it as fit below the
 * line: the name, then up to two details */
static void load_layout(void)
{
    ui.font_ui = screens[SCREEN_MAIN].getuifont();
    ui.font_bold = font_get_ui_bold();
    if (ui.font_bold < 0)
        ui.font_bold = ui.font_ui;
    ui.h = font_get(ui.font_ui)->height;

    int foot = LCD_HEIGHT / 12;
    ui.card_lines = 3;
    while (ui.card_lines > 1 &&
           LCD_HEIGHT - foot - ui.card_lines * ui.h
               < INFO_LINE_Y + R_SEL + 2)
        ui.card_lines--;
    ui.card_y = LCD_HEIGHT - foot - ui.card_lines * ui.h;
    if (ui.card_y < INFO_LINE_Y + R_SEL + 2)
        ui.card_y = INFO_LINE_Y + R_SEL + 2;
}

static struct
{
    unsigned char buf[12288];
    const unsigned char *glyph[ICONS_MAX];
    int size;                   /* every glyph is size by size */
} icons;

static unsigned rd16(const unsigned char *p)
{
    return p[0] | p[1] << 8;
}

static unsigned long rd32(const unsigned char *p)
{
    return rd16(p) | (unsigned long)rd16(p + 2) << 16;
}

/* An RB12 file of square 4bpp glyphs from 0x21. Missing or not that, the
 * nodes are simply empty. */
static void icons_load(const char *file, int count)
{
    const unsigned char *b = icons.buf;
    int fd = open(file, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, icons.buf, sizeof icons.buf) : -1;

    if (fd >= 0)
        close(fd);
    memset(icons.glyph, 0, sizeof icons.glyph);
    count = MIN(count, ICONS_MAX);
    if (n < 36 || memcmp(b, "RB12", 4) || rd16(b + 10) != 1)
        return;

    unsigned long first = rd32(b + 12), size = rd32(b + 20);
    unsigned long nbits = rd32(b + 24);
    int h = rd16(b + 6);
    size_t offs = (36 + nbits + 1) & ~1, widths = offs + 2 * size;

    if (nbits >= 0xFFDB || widths + size > (size_t)n || first > 0x21 ||
        first + size < 0x21 + (unsigned long)count)
        return;
    for (int i = 0; i < count; i++)
    {
        unsigned long at = rd16(b + offs + 2 * (0x21 + i - first));
        if (b[widths + 0x21 + i - first] != h ||
            at + (h * h + 1) / 2 > nbits)
        {
            memset(icons.glyph, 0, sizeof icons.glyph);
            return;
        }
        icons.glyph[i] = b + 36 + at;
    }
    icons.size = h;
}

/** drawing **/

static struct info_cards *scr;
static int sel;                 /* the card the cursor is on */
static int shown;               /* the card at the centre, drawn current */
static int cam;                 /* the centred place, in 256ths of a card */
static int bump;                /* the end-of-line nudge, in pixels */

/* By bits: a gauge takes one a pixel */
unsigned info_cards_isqrt(unsigned v)
{
    unsigned r = 0, b = 1u << 30;

    while (b > v)
        b >>= 2;
    while (b)
    {
        if (v >= r + b)
        {
            v -= r + b;
            r = (r >> 1) + b;
        }
        else
            r >>= 1;
        b >>= 2;
    }
    return r;
}

/* Filled, centred on a pixel. Anti-aliased in colour; on the 4G hard-edged,
 * since an edge blended between two greys is a grey the panel dithers. */
static void fill_circle(int cx, int cy, int r, unsigned colour)
{
    lcd_set_foreground(colour);
#ifdef HAVE_LCD_SHADOW_GREY
    /* Centred half a pixel up and left of (cx, cy), as the 20 px icons
     * are, out to r + 1/2: in doubled units, (2dx + 1)^2 + (2dy + 1)^2
     * within (2r + 1)^2 - 1 */
    for (int dy = -r - 1; dy <= r; dy++)
    {
        int v = 2 * dy + 1, lim = 4 * (r * r + r) - v * v;
        if (lim < 1)
            continue;
        int s = info_cards_isqrt(lim);
        lcd_hline(cx - (s + 1) / 2, cx + (s - 1) / 2, cy + dy);
    }
#else
    /* Coverage in sixteenths of a pixel, as the EQ editor's: r + 1/2 less
     * the distance, without a square root */
    int r16 = r * 16 + 8;
    for (int dy = -r - 1; dy <= r + 1; dy++)
    {
        int run = 0;
        for (int dx = -r - 1; dx <= r + 2; dx++)
        {
            int e = dx > r + 1 ? 0
                  : r16 * r16 - dx * dx * 256 - dy * dy * 256;
            int cov = e <= 0 ? 0
                    : (e * LCD_BLEND_OPAQUE + 16 * r16) / (32 * r16);
            if (cov >= LCD_BLEND_OPAQUE)
            {
                run++;
                continue;
            }
            if (run)
                lcd_hline(cx + dx - run, cx + dx - 1, cy + dy);
            run = 0;
            if (cov > 0)
                lcd_blendrect(cx + dx, cy + dy, 1, 1, cov);
        }
    }
#endif
}

/* How far round (dx, dy) is, clockwise from straight up, in 1024ths of a
 * turn: atan by t(pi/4) + 0.273 t(1 - t), within a quarter of a degree */
static int turn(int dx, int dy)
{
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, q;

    if (ax <= ay)
    {
        int t = ay ? ax * 1024 / ay : 0;
        q = (128 * t + 44 * t * (1024 - t) / 1024) / 1024;
    }
    else
    {
        int t = ay * 1024 / ax;
        q = 256 - (128 * t + 44 * t * (1024 - t) / 1024) / 1024;
    }
    if (dx >= 0)
        return dy <= 0 ? q : 512 - q;
    return dy > 0 ? 512 + q : (1024 - q) & 1023;
}

/* The ring's arc from the top clockwise to lim (of 1024), in colour */
static void gauge_arc(int cx, int cy, int r, int lim, unsigned colour)
{
    int inner = r - GAUGE_W;

    if (lim <= 0)
        return;
    lcd_set_foreground(colour);
#ifdef HAVE_LCD_SHADOW_GREY
    /* Centred as fill_circle() centres it here, in doubled units */
    for (int dy = -r - 1; dy <= r; dy++)
        for (int dx = -r - 1; dx <= r; dx++)
        {
            int u = 2 * dx + 1, v = 2 * dy + 1, d2 = u * u + v * v;
            if (d2 > 4 * (r * r + r) || d2 < 4 * (inner - 1) * (inner - 1))
                continue;
            if (turn(u, v) < lim)
                lcd_drawpixel(cx + dx, cy + dy);
        }
#else
    /* Each pixel's coverage, of 256: the lesser of how much lies inside the
     * outer edge, as fill_circle()'s, and how much inside the arc's ends,
     * a pixel being 1024 / (2 pi d) of a turn wide at distance d */
    for (int dy = -r - 1; dy <= r + 1; dy++)
        for (int dx = -r - 1; dx <= r + 1; dx++)
        {
            int d2 = dx * dx + dy * dy, d16, cov, a, w;
            if (d2 > (r + 1) * (r + 1) || d2 < (inner - 1) * (inner - 1))
                continue;
            d16 = info_cards_isqrt(d2 * 256);
            cov = r * 16 + 8 - d16;
            if (cov <= 0)
                continue;
            cov = MIN(cov, 16) * 16;
            if (lim < 1024)
            {
                a = turn(dx, dy);
                w = MAX(1, d16 ? 2608 / d16 : 1024);
                cov = MIN(cov, (lim - a) * 256 / w + 128);
                cov = MIN(cov, a * 256 / w + 128);
            }
            if (cov >= 256)
                lcd_drawpixel(cx + dx, cy + dy);
            else if (cov > 0)
                lcd_blendrect(cx + dx, cy + dy, 1, 1,
                              cov * LCD_BLEND_OPAQUE / 256);
        }
#endif
}

/* A gauge's ring: the track in the faint colour, the card's base (of 256)
 * in the dim one and its fill after that in colour. The inner edge is the
 * caller's: the circle it fills inside, over this. */
static void gauge_ring(int cx, int cy, int r, int base, int fill,
                       unsigned colour)
{
    fill_circle(cx, cy, r, info_colours.faint);
    /* The base over the fill, so their join is not blended with the track */
    gauge_arc(cx, cy, r, MIN(256, base + fill) * 4, colour);
    gauge_arc(cx, cy, r, MIN(256, base) * 4, info_colours.dim);
}

void info_cards_dashed(int x1, int x2, int y, int dash)
{
    for (int x = x1; x <= x2; x += 2 * dash)
        lcd_hline(x, MIN(x + dash - 1, x2), y);
}

/* One line of text, centred, cut to the screen at a character boundary */
static void text_centred(int font, int y, unsigned colour, const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    char buf[INFO_DETAIL_LEN + 8];
    int w, len, i;

    lcd_setfont(font);
    /* Room for the "...", and no part of a character at the end: the
     * detail's own buffer may have cut one */
    len = MIN(strlen(s), sizeof buf - 4);
    for (i = len; i > 0 && (u[i - 1] & 0xc0) == 0x80; i--)
        ;
    if (i > 0 && u[i - 1] >= 0xc0 &&
        len - i + 1 < (u[i - 1] >= 0xf0 ? 4 : u[i - 1] >= 0xe0 ? 3 : 2))
        len = i - 1;
    memcpy(buf, s, len);
    strcpy(buf + len, s[len] ? "..." : "");
    lcd_getstringsize(buf, &w, NULL);
    while (len > 0 && w > LCD_WIDTH - 12)
    {
        do
            len--;
        while (len > 0 && (buf[len] & 0xc0) == 0x80);
        strcpy(buf + len, "...");
        lcd_getstringsize(buf, &w, NULL);
    }
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(colour);
    lcd_putsxy((LCD_WIDTH - w) / 2, y, buf);
    lcd_set_drawmode(DRMODE_SOLID);
}

static void draw_icon(int icon, int cx, int cy, unsigned colour)
{
    int s = icons.size;

    if (icon >= ICONS_MAX || !icons.glyph[icon])
        return;
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(colour);
    lcd_alpha_bitmap_part(icons.glyph[icon], 0, 0, s,
                          cx - s / 2, cy - s / 2, s, s);
    lcd_set_drawmode(DRMODE_SOLID);
}

static unsigned colour_of(int i)
{
    return scr->colour ? scr->colour(i) : info_colours.accent;
}

int info_cards_x(int i)
{
    return LCD_WIDTH / 2 + (i * 256 - cam) * GAP / 256 + bump;
}

/* Every card in a row across the top: one dot each */
static void draw_overview(void)
{
    int x0 = 12, x1 = LCD_WIDTH - 12, n = scr->count;

    if (scr->overview)
        scr->overview(x0, x1);
    else
    {
        lcd_set_foreground(info_colours.faint);
        lcd_hline(x0, x1, INFO_OV_Y);
    }
    for (int i = 0; i < n; i++)
    {
        int x = n > 1 ? x0 + (x1 - x0) * i / (n - 1) : x0;
        fill_circle(x, INFO_OV_Y, i == shown ? DOT_SEL : DOT,
                    i == shown ? info_colours.accent : colour_of(i));
    }
}

/* The line, whatever the screen draws on it, and the nodes over both */
static void draw_line(void)
{
    int n = scr->count;
    int first = info_cards_x(0), last = info_cards_x(n - 1);

    lcd_set_foreground(info_colours.bg);
    lcd_fillrect(0, BAND_TOP, LCD_WIDTH, BAND_H);

    if (scr->line)
        scr->line(first, last);
    else
    {
        lcd_set_foreground(info_colours.faint);
        lcd_hline(first, last, INFO_LINE_Y);
    }

    for (int i = 0; i < n; i++)
    {
        const struct info_card *c = &scr->card[i];
        int x = info_cards_x(i), d = i * 256 - cam;
        int t = 256 - MIN(256, d < 0 ? -d : d);
        int r = R_NEAR + (R_SEL - R_NEAR) * t / 256;
        bool current = i == shown;
        unsigned side = colour_of(i);

        if (x < -r || x > LCD_WIDTH + r)
            continue;
        /* The current card is always the filled one, the same size with
         * or without a gauge; a gauge is a ring round it. Only the current
         * card's: at the others' size the arc does not read. */
        if (current)
        {
            if (c->gauge >= 0)
            {
                gauge_ring(x, INFO_LINE_Y, r, c->gauge_base, c->gauge,
                           info_colours.gauge);
                fill_circle(x, INFO_LINE_Y, r - GAUGE_W, info_colours.bg);
            }
            fill_circle(x, INFO_LINE_Y, r - GAUGE_W - GAUGE_GAP,
                        info_colours.accent);
            draw_icon(c->icon, x, INFO_LINE_Y, info_colours.bg);
            continue;
        }
        fill_circle(x, INFO_LINE_Y, r, side);
        fill_circle(x, INFO_LINE_Y, r - RING, info_colours.surface);
        draw_icon(c->icon, x, INFO_LINE_Y, info_colours.fg);
    }
}

static void draw_card(void)
{
    const struct info_card *c = &scr->card[shown];
    int y = ui.card_y;

    lcd_set_foreground(info_colours.bg);
    lcd_fillrect(0, BAND_TOP + BAND_H, LCD_WIDTH,
                 LCD_HEIGHT - BAND_TOP - BAND_H);
    /* With no bold face the name stands out by colour instead */
    text_centred(ui.font_bold, y, ui.font_bold != ui.font_ui ?
                 info_colours.fg : info_colours.accent, c->name);
    for (int j = 0; j < 2 && j + 1 < ui.card_lines; j++)
        if (c->detail[j][0])
            text_centred(ui.font_ui, y += ui.h, info_colours.dim,
                         c->detail[j]);
}

/* Only the line changes as things move; the rest is drawn and sent when
 * the cursor or the cards change */
static void draw(bool whole)
{
    lcd_set_viewport(NULL);
    lcd_set_backdrop(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    if (whole)
    {
        lcd_set_foreground(info_colours.bg);
        lcd_fillrect(0, 0, LCD_WIDTH, BAND_TOP);
        draw_overview();
        draw_card();
    }
    draw_line();
    lcd_setfont(FONT_UI);
    if (whole)
        lcd_update();
    else
        lcd_update_rect(0, BAND_TOP, LCD_WIDTH, BAND_H);
}

/** motion **/

static struct
{
    long slide_at, bump_at;     /* when each began; 0 when still */
    int slide_from, bump_dir;
    long speak_at;              /* when the card settled; 0 when said */
} mo;

/* True while either movement is under way */
static bool animate(void)
{
    long now = current_tick;
    bool moving = false;

    if (mo.slide_at)
    {
        int p = (now - mo.slide_at) * 256 / SLIDE_TICKS;
        if (p >= 256)
        {
            cam = sel * 256;
            mo.slide_at = 0;
        }
        else
        {
            /* Ease out, cubic */
            int q = 256 - p;
            int e = 256 - q * q / 256 * q / 256;
            cam = mo.slide_from + (sel * 256 - mo.slide_from) * e / 256;
            moving = true;
        }
    }
    if (mo.bump_at)
    {
        int p = (now - mo.bump_at) * 256 / BUMP_TICKS;
        if (p >= 256)
        {
            bump = 0;
            mo.bump_at = 0;
        }
        else
        {
            bump = -mo.bump_dir * BUMP_PX * 4 * p * (256 - p) / 65536;
            moving = true;
        }
    }
    return moving;
}

/* A move past either end nudges the line and settles back: from rest
 * only, since a slide still running shows the end already, and a bump
 * restarted by each turn of a fast spin wobbles */
static bool step(int d)
{
    int to = sel + d;

    if (to < 0 || to >= scr->count)
    {
        if (!mo.slide_at && !mo.bump_at)
        {
            mo.bump_dir = d;
            mo.bump_at = current_tick | 1;
        }
        return false;
    }
    mo.slide_from = cam;
    mo.slide_at = current_tick | 1;
    sel = to;
    mo.speak_at = current_tick | 1;
    return true;
}

/* New cards keep the cursor on the same one if it is still there */
static void refresh(void)
{
    int icon = scr->count ? scr->card[sel].icon : -1;
    const char *name = scr->count ? scr->card[sel].name : NULL;

    scr->collect();
    for (int i = 0; i < scr->count; i++)
        if (scr->card[i].icon == icon && scr->card[i].name == name)
        {
            if (i != sel)
                cam += (i - sel) * 256;
            sel = i;
            return;
        }
    sel = MIN(sel, scr->count - 1);
    cam = sel * 256;
    mo.slide_at = 0;
}

/** speech **/

/* Once the cursor has stayed put a moment: scrolling past says nothing */
static void speak(void)
{
    const struct info_card *c = &scr->card[sel];

    mo.speak_at = 0;
    if (!global_settings.talk_menu)
        return;
    if (scr->speak)
    {
        scr->speak(sel);
        return;
    }
    talk_text(c->name, false);
    for (int j = 0; j < 2; j++)
        if (c->detail[j][0])
            talk_text(c->detail[j], true);
}

/** the input loop **/

bool info_cards_screen(struct info_cards *s)
{
    struct viewport vp;
    bool ret = false, whole = true;
    long next_collect;

    scr = s;
    icons_load(s->icon_file, s->icon_count);
    load_colours();
    load_layout();
    memset(&mo, 0, sizeof mo);
    sel = cam = bump = shown = 0;
    s->collect();
    next_collect = current_tick + HZ;
    mo.speak_at = current_tick | 1;

    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);

    while (true)
    {
        int action, wait;
        bool moving;

        if (TIME_AFTER(current_tick, next_collect))
        {
            refresh();
#ifndef HAVE_LCD_SHADOW_GREY
            if (dynamic_colors_needs_repaint())
                load_colours();
#endif
            next_collect = current_tick + HZ;
            whole = true;
        }

        wait = s->frame ? s->frame() : 0;
        moving = animate();
        /* What is drawn current follows the line, not the cursor, which a
         * fast spin runs ahead of it */
        int centre = MAX(0, MIN(s->count - 1, (cam + 128) >> 8));
        if (centre != shown)
        {
            shown = centre;
            whole = true;
        }
        draw(whole);
        whole = false;
        if (mo.speak_at && !moving &&
            TIME_AFTER(current_tick, mo.speak_at + TALK_SETTLE))
            speak();

        if (!wait)
            wait = HZ / 2;
        if (mo.speak_at)
            wait = MAX(1, MIN(wait, mo.speak_at + TALK_SETTLE + 1
                                    - current_tick));
        action = get_action(CONTEXT_STD, moving ? HZ / 50 : wait);
        switch (action)
        {
        case ACTION_STD_OK:
            if (s->select && s->select(sel))
            {
                refresh();
                whole = true;
                mo.speak_at = current_tick | 1;
                break;
            }
            /* fallthrough */
        case ACTION_STD_NEXT:
        case ACTION_STD_NEXTREPEAT:
            whole = step(1);
            break;
        case ACTION_STD_PREV:
        case ACTION_STD_PREVREPEAT:
            whole = step(-1);
            break;
        case ACTION_STD_CANCEL:
            goto done;
        case ACTION_STD_MENU:
            ret = true;
            goto done;
        case ACTION_REDRAW:
            whole = true;
            break;
        case ACTION_NONE:
            break;
        default:
            if (default_event_handler(action) == SYS_USB_CONNECTED)
            {
                ret = true;
                goto done;
            }
            break;
        }
    }

done:
    if (s->leave)
        s->leave();
    lcd_setfont(FONT_UI);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
    return ret;
}
