/***************************************************************************
 * Modal box primitive shared by the popup and every dialog: a centred card
 * with rounded corners and a soft shadow, its heading and button row, and the
 * loop that runs it.
 *
 * Parts, in order:
 *   - the style and its defaults
 *   - colours: the built-in screens' palette, and resolving a style's colours
 *   - the frame: the halo, the shadow and the card
 *   - buttons, the button row, the input field and the compact width
 *   - the heading, word wrap
 *   - dialog_init(), drawing one pass, dialog_run()
 ****************************************************************************/

#include "config.h"
#include "lcd.h"
#include "font.h"
#include "kernel.h"
#include "draw/screen_access.h"
#include "draw/viewport.h"
#include "input/action.h"
#include "backlight.h"
#include "draw/icon.h"          /* Icon_NOICON */
#include "draw/color.h"         /* color_blend, color_contrast, chroma */
#include "draw/grey_art.h"      /* grey_exact */
#include "draw/round_rect.h"
#include "draw/text_wrap.h"
#include "settings/settings.h"  /* font_get_ui_bold */
#include "skin/statusbar_skinned.h"
#include "skin/skin_engine.h" /* skin_inhibit_flush */
#include "skin/skin_albumart_color.h" /* dynamic_colors_screen */
#include "draw/transition.h"
#include "dialog.h"

#define DIALOG_MARGIN 10   /* default content inset inside the box */

/* Larger corners are clamped: the masks below are cut to this */
#define DIALOG_MAX_RADIUS 16

#define DIALOG_HEADING_GAP DIALOG_PX_Y(6)  /* under the heading */
#define DIALOG_BTN_GAP     DIALOG_PX_X(8)  /* between two buttons */
#define DIALOG_BTN_PAD_Y   DIALOG_PX_Y(5)  /* above and below a label */
#define DIALOG_FIELD_PAD_X DIALOG_PX_X(6)
#define DIALOG_FIELD_PAD_Y DIALOG_PX_Y(4)

extern struct frame_buffer_t lcd_framebuffer_default;

/* ---------------------------------------------------------------------- *
 * Style                                                                  *
 * ---------------------------------------------------------------------- */

void dialog_style_default(struct dialog_style *s)
{
    s->box_fg           = DIALOG_COLOR_INHERIT;
    s->box_bg           = DIALOG_COLOR_INHERIT;
    s->box_border_color = DIALOG_COLOR_INHERIT;
    s->box_border_width  = 1;
    s->box_radius        = 0;
    s->box_margin        = DIALOG_MARGIN;
    s->box_font          = DIALOG_FONT_INHERIT;
    s->box_shadow_color  = LCD_BLACK;
    s->box_shadow_size   = 0;

    s->button_fg                     = DIALOG_COLOR_INHERIT;
    s->button_bg                     = DIALOG_COLOR_INHERIT;
    s->button_border_color           = DIALOG_COLOR_INHERIT;
    s->button_fg_selected            = DIALOG_COLOR_INHERIT;
    s->button_bg_selected            = DIALOG_COLOR_INHERIT;
    s->button_border_color_selected  = DIALOG_COLOR_INHERIT;
    s->button_border_width           = 1;
    s->button_border_radius          = 0;
    s->button_font                   = DIALOG_FONT_INHERIT;
}

static struct dialog_style default_style;
static bool default_style_valid;

void dialog_set_default_style(const struct dialog_style *s)
{
    if (s)
        default_style = *s;
    else
        dialog_style_default(&default_style);
    default_style_valid = true;
}

const struct dialog_style *dialog_get_default_style(void)
{
    if (!default_style_valid)
        dialog_set_default_style(NULL);
    return &default_style;
}

void dialog_get_insets(const struct dialog_style *style,
                       struct dialog_insets *out)
{
    out->left = out->top = out->right = out->bottom = style->box_margin;
}

/* ---------------------------------------------------------------------- *
 * Colours                                                                *
 * ---------------------------------------------------------------------- */

/* An unusable theme pair. A dialog fills with the background, borders and
 * draws its text in the foreground, so a pair with no contrast between them
 * renders the whole box invisible rather than merely ugly.
 *
 * Tested where the pair is resolved rather than where it is drawn, so every
 * colour derived from it comes off the substitute too. Idempotent: the
 * substitute below is not itself broken. */
static bool theme_pair_broken(unsigned fg, unsigned bg)
{
    return (fg == bg) ||
           (bg == 63422 && fg == 65535); /* iPod reFresh '22 themes */
}

/* The legible pair swapped in when the theme's is not: a gray box with a
 * black border and black text. */
#define DIALOG_FALLBACK_FG  LCD_BLACK
#define DIALOG_FALLBACK_BG  LCD_LIGHTGRAY

/* Out of 256: a light ground lifted toward white for the card; the hairline
 * toward the text, stronger on a dark card, where it is what sets the card
 * off the ground; and the well, a little toward the text. */
#define DIALOG_LIGHT_LIFT    150
#define DIALOG_TINT_DARK     40
#define DIALOG_TINT_LIGHT    28
#define DIALOG_WELL          20

/* A selection with no colour in it on a ground with none -- white on black --
 * is dimmed this far toward the card, out of 256, so it is not a block of
 * pure white: white on black gives #d0d0d0. */
#define DIALOG_GREY_DIM      47
#define DIALOG_GREY_CHROMA   1311   /* 0.02 in color_chroma()'s units */

/* The shadow's strength at its darkest, out of 256: a dark card's shadow
 * falls on a dark ground and needs more to show at all */
#define DIALOG_SHADOW_DARK   160
#define DIALOG_SHADOW_LIGHT  96

struct dialog_palette
{
    unsigned fg, bg, dim;
    unsigned surface, tint, well;
    unsigned accent, on_accent;
};

/* The built-in screens' palette, and what a dialog makes of it. Kept until
 * the palette changes: every colour of every button comes through here. */
static const struct dialog_palette *dialog_palette(void)
{
    static struct dialog_palette p;
    static unsigned key_fg, key_bg, key_accent;
    static bool valid;
    unsigned black = LCD_RGBPACK(0, 0, 0), white = LCD_RGBPACK(255, 255, 255);
    struct screen_palette sp;
    bool dark;

    dynamic_colors_screen(&sp);
    if (!sp.album && theme_pair_broken(sp.fg, sp.bg))
    {
        sp.fg = DIALOG_FALLBACK_FG;
        sp.bg = DIALOG_FALLBACK_BG;
        sp.accent = sp.fg;
        sp.dim = color_blend(sp.fg, sp.bg, 100);
        sp.surface = sp.bg;
    }
    if (valid && sp.fg == key_fg && sp.bg == key_bg && sp.accent == key_accent)
        return &p;

    dark = color_contrast(sp.bg, black) < color_contrast(sp.fg, black);
    p.fg = sp.fg;
    p.bg = sp.bg;
    p.dim = sp.dim;
    p.surface = dark ? sp.surface
                     : color_blend(sp.bg, white, DIALOG_LIGHT_LIFT);
    p.tint = color_blend(p.surface, sp.fg,
                         dark ? DIALOG_TINT_DARK : DIALOG_TINT_LIGHT);
    p.well = color_blend(p.surface, sp.fg, DIALOG_WELL);
    /* Four greys have no step this small: kept one grey off the card, or the
     * edge and the wells vanish into it */
    p.tint = grey_exact_apart(p.tint, grey_exact(p.surface));
    p.well = grey_exact_apart(p.well, grey_exact(p.surface));
    p.accent = sp.accent;
    if (color_chroma(p.accent) < DIALOG_GREY_CHROMA &&
        color_chroma(sp.bg) < DIALOG_GREY_CHROMA)
        p.accent = color_blend(p.accent, p.surface, DIALOG_GREY_DIM);
    p.on_accent = color_contrast(p.accent, sp.bg) >=
                  color_contrast(p.accent, sp.fg) ? sp.bg : sp.fg;

    key_fg = sp.fg;
    key_bg = sp.bg;
    key_accent = sp.accent;
    valid = true;
    return &p;
}

/* The absolute sentinels. Returns false for anything else, including INHERIT,
 * which is screen-relative and resolved by the callers below. */
static bool resolve_derived(unsigned color, unsigned *out)
{
    const struct dialog_palette *p;

    if (color < DIALOG_COLOR_DIM || color == DIALOG_COLOR_INHERIT)
        return false;
    p = dialog_palette();
    switch (color)
    {
        case DIALOG_COLOR_FG:        *out = p->fg;        return true;
        case DIALOG_COLOR_BG:        *out = p->bg;        return true;
        case DIALOG_COLOR_DIM:       *out = p->dim;       return true;
        case DIALOG_COLOR_SURFACE:   *out = p->surface;   return true;
        case DIALOG_COLOR_TINT:      *out = p->tint;      return true;
        case DIALOG_COLOR_WELL:      *out = p->well;      return true;
        case DIALOG_COLOR_ACCENT:    *out = p->accent;    return true;
        case DIALOG_COLOR_ON_ACCENT: *out = p->on_accent; return true;
    }
    return false;
}

/* A theme's own colour: as written, or a palette word (`vivid<50:186dbd`)
 * taken from the album now. The sentinels above share its high bits, so they
 * are resolved first. */
static unsigned resolve_named(unsigned color)
{
    return (color & COLOR_WORD) ? dynamic_colors_resolve(color) : color;
}

/* INHERIT takes the screen's own pair, which is the theme's whenever the box
 * has not already been framed -- so it needs the same guard as the derived
 * colours above. Inside a framed box the screen carries the resolved pair,
 * which the test then passes through unchanged. */
static unsigned resolve_fg_any(struct screen *s, unsigned color)
{
    unsigned derived;

    if (resolve_derived(color, &derived))
        return derived;
    if (color != DIALOG_COLOR_INHERIT)
        return resolve_named(color);
    return theme_pair_broken(s->get_foreground(), s->get_background())
           ? DIALOG_FALLBACK_FG : s->get_foreground();
}

static unsigned resolve_bg_any(struct screen *s, unsigned color)
{
    unsigned derived;

    if (resolve_derived(color, &derived))
        return derived;
    if (color != DIALOG_COLOR_INHERIT)
        return resolve_named(color);
    return theme_pair_broken(s->get_foreground(), s->get_background())
           ? DIALOG_FALLBACK_BG : s->get_background();
}

/* Every colour a dialog draws comes through these two, so on a grey panel
 * they are where it is held to the four exact greys and drawn undithered */
static unsigned resolve_fg(struct screen *s, unsigned color)
{
    return grey_exact(resolve_fg_any(s, color));
}

static unsigned resolve_bg(struct screen *s, unsigned color)
{
    return grey_exact(resolve_bg_any(s, color));
}

/* Flushes the part of the drop shadow that falls outside `box`: the strip down
 * its right edge and the one along its bottom. The caller flushes `box` and
 * nothing else, so without this the shadow would sit in the framebuffer and
 * never reach the display. The part *under* the box is deliberately not sent --
 * it is about to be overdrawn, and flushing it here would put a half-drawn box
 * on screen for a frame.
 *
 * lcd_update_rect() does not clip (it walks the framebuffer straight from
 * FBADDR(x, y)), so a box against the right or bottom edge would run off the
 * end. The strips are clamped here rather than trusting the driver.
 *
 * Call this only once the box itself has been drawn -- the same routine rounds
 * x down and width up to even, so a strip can overlap the box by a column, and
 * sending that column before it is drawn is what makes the edge flicker. */
static void update_shadow_strips(struct screen *screen,
                                 const struct viewport *box, int off)
{
    int sx = box->x + off;               /* shadow rect origin */
    int sy = box->y + off;
    int rx = box->x + box->width;        /* right strip starts here */
    int by = box->y + box->height;       /* bottom strip starts here */
    int x2 = sx + box->width;            /* shadow rect far edge */
    int y2 = sy + box->height;

    if (x2 > screen->lcdwidth)
        x2 = screen->lcdwidth;
    if (y2 > screen->lcdheight)
        y2 = screen->lcdheight;

    if (x2 > rx && y2 > sy)
        screen->update_rect(rx, sy, x2 - rx, y2 - sy);
    if (y2 > by && x2 > sx)
        screen->update_rect(sx, by, x2 - sx, y2 - by);
}

/* ---------------------------------------------------------------------- *
 * The frame                                                              *
 * ---------------------------------------------------------------------- */

/* The halo dialog_frame_box() draws into: the open dialog being drawn, or
 * NULL for a box outside dialog_run(), which takes the transient one */
static struct dialog_halo *halo_active;

/* Corner masks, rebuilt when the radius changes: the card's outer edge, and
 * its fill inside the border */
static unsigned char mask_outer[2 * DIALOG_MAX_RADIUS * DIALOG_MAX_RADIUS];
static unsigned char mask_inner[2 * DIALOG_MAX_RADIUS * DIALOG_MAX_RADIUS];
static int mask_outer_r = -1, mask_inner_r = -1;

static const unsigned char *corner_mask(unsigned char *mask, int *built, int r)
{
    if (r <= 0)
        return NULL;
    if (*built != r)
    {
        round_rect_build_mask(mask, r, LCD_BLEND_OPAQUE);
        *built = r;
    }
    return mask;
}

/* Button masks, kept apart from the card's: their radius is the buttons'.
 * A grey panel keeps hard corners, as its card does. */
#if defined(HAVE_LCD_COLOR) && !defined(HAVE_LCD_SHADOW_GREY)
#define DIALOG_SOFT_CORNERS
static unsigned char mask_btn[2 * DIALOG_MAX_RADIUS * DIALOG_MAX_RADIUS];
static unsigned char mask_btn_inner[2 * DIALOG_MAX_RADIUS * DIALOG_MAX_RADIUS];
static int mask_btn_r = -1, mask_btn_inner_r = -1;
#endif

/* The card with smooth corners, over a halo already put back. The border is
 * the outer shape in its colour with the fill laid inside it, so the inner
 * edge is as smooth as the outer. */
static void draw_card_aa(struct screen *s, int w, int h, int r, int bw,
                         unsigned fill, unsigned border)
{
    s->set_drawmode(DRMODE_FG);
    if (bw > 0 && 2 * bw < MIN(w, h))
    {
        int ri = MAX(r - bw, 0);

        s->set_foreground(border);
        fill_round_rect_aa(s, 0, 0, w, h, r,
                           corner_mask(mask_outer, &mask_outer_r, r),
                           LCD_BLEND_OPAQUE);
        s->set_foreground(fill);
        fill_round_rect_aa(s, bw, bw, w - 2 * bw, h - 2 * bw, ri,
                           corner_mask(mask_inner, &mask_inner_r, ri),
                           LCD_BLEND_OPAQUE);
    }
    else
    {
        s->set_foreground(fill);
        fill_round_rect_aa(s, 0, 0, w, h, r,
                           corner_mask(mask_outer, &mask_outer_r, r),
                           LCD_BLEND_OPAQUE);
    }
}

/* The fallback where nothing can be blended: hard corners, and a solid copy
 * of the card a quarter of the shadow's size down and right. Solid pixels
 * drawn twice come out the same, so this needs no halo. */
static int hard_shadow_offset(int size)
{
    return size > 0 ? (size + 3) / 4 : 0;
}

static void draw_card_hard(struct screen *s, struct viewport *box, int r,
                           int bw, int off, unsigned fill, unsigned border,
                           unsigned shadow)
{
    if (off > 0)
    {
        struct viewport full, *prev;
        struct frame_buffer_t *fb = box->buffer;

        /* Both fields before the call, not after: viewport_set_fullscreen()
         * hands straight to lcd_init_viewport(), which reads
         * vp->buffer->elems -- on an uninitialised stack viewport that is a
         * garbage pointer and a data abort. */
        full.buffer = fb;
        full.flags  = VP_DEFAULT_FLAGS;
        viewport_set_fullscreen(&full, s->screen_type);
        if (fb && fb != &lcd_framebuffer_default && fb->stride > 0)
        {
            full.width = fb->stride;
            full.height = fb->elems / fb->stride;
        }
        prev = s->set_viewport(&full);
        s->set_drawmode(DRMODE_FG);
        s->set_foreground(shadow);
        fill_round_rect(s, box->x + off, box->y + off, box->width,
                        box->height, r);
        s->set_viewport(prev);
    }

    s->set_drawmode(DRMODE_FG);
    s->set_foreground(fill);
    fill_round_rect(s, 0, 0, box->width, box->height, r);
    s->set_foreground(border);
    draw_round_rect(s, 0, 0, box->width, box->height, r, bw);
}

void dialog_frame_box(struct screen *screen, struct viewport *box,
                      const struct dialog_style *style,
                      struct viewport *content_out)
{
    /* box must already be the active viewport: set_viewport() reloads fg/bg
     * from the viewport's stored patterns on colour targets, which would undo
     * a caller's colour override (e.g. the popup's broken-theme fallback, which
     * is what DIALOG_COLOR_INHERIT picks up here). */
    int bw = style->box_border_width;
    int w = box->width, h = box->height;
    int r = MIN(style->box_radius, DIALOG_MAX_RADIUS);
    struct dialog_insets in;

    r = MAX(MIN(r, MIN(w, h) / 2), 0);

    /* Fill an opaque box, then the border. On colour targets fill with a SOLID
     * background colour via DRMODE_FG -- not DRMODE_INVERSEVID, which draws the
     * "background" and, when the theme has a backdrop active, copies the
     * backdrop image into the box (leaving it looking unfilled with unreadable
     * text over it). */
    if (screen->depth > 1)
    {
        /* Every colour is resolved BEFORE any viewport switch: resolve_*()
         * read the screen's current fg/bg, and for the popup those are the
         * broken-theme override that DIALOG_COLOR_INHERIT is there to pick
         * up -- set_viewport() reloads them from the viewport's own patterns
         * and would lose it. */
        unsigned fg = resolve_fg(screen, style->box_fg);
        unsigned bg = resolve_bg(screen, style->box_bg);
        unsigned bc = resolve_fg(screen, style->box_border_color);
        unsigned sc = resolve_fg(screen, style->box_shadow_color);
        int size = style->box_shadow_size;
        int dy = (size + 1) / 2;
        bool on_lcd = !box->buffer || box->buffer == &lcd_framebuffer_default;
        struct dialog_halo *halo = halo_active ? halo_active
                                               : dialog_halo_transient();
        unsigned black = LCD_RGBPACK(0, 0, 0);
        unsigned white = LCD_RGBPACK(255, 255, 255);
        /* A message over a screen opened and still loading -- drawn in the
         * framebuffer, while the panel shows the one before -- goes over
         * what the panel shows, so it sends its own pixels alone: no shadow
         * and no corner blended from the framebuffer, which would show the
         * new screen in a band round it. The new screen arrives whole once
         * it draws. A dialog is a screen of its own and sends the one it
         * opened over first. */
        bool unsent = on_lcd && !halo_active
                      && skin_owes_opened(screen->screen_type);

        /* What is about to be copied from under the box is sent to the
         * panel with the shadow, so the panel must show it already: a skin
         * render not yet flushed would otherwise appear only in the band
         * round the box. An open dialog sends it once: the status bar
         * renders under the box at every poll, and a greyscale panel keeps
         * no copy, so sending it each time flashes the screen beneath. */
        if (on_lcd && !unsent && !dialog_halo_current(halo)
            && !(halo_active && halo_active->sent))
            skin_flush_dirty();
        if (on_lcd && halo_active)
            halo_active->sent = true;

        if (unsent)
            draw_card_hard(screen, box, 0, bw, 0, bg, bc, sc);
        else if (dialog_halo_prepare(halo, box->buffer, box->x, box->y, w, h,
                                     r, size, MAX(size - dy, 0), size,
                                     size + dy))
        {
            if (size > 0)
                dialog_halo_shadow(halo, sc,
                                   color_contrast(bg, black) <
                                   color_contrast(bg, white)
                                   ? DIALOG_SHADOW_DARK : DIALOG_SHADOW_LIGHT,
                                   size, dy);
            draw_card_aa(screen, w, h, r, bw, bg, bc);
            dialog_halo_finish(halo, on_lcd ? screen : NULL);
        }
        else
        {
            int off = hard_shadow_offset(size);

            draw_card_hard(screen, box, r, bw, off, bg, bc, sc);
            if (off > 0 && on_lcd)
                update_shadow_strips(screen, box, off);
        }

        screen->set_foreground(fg);          /* interior draws in the box fg */
        screen->set_drawmode(DRMODE_SOLID);

        /* so set_viewport(content) reloads the style's colours, not the
         * theme's */
        box->fg_pattern = fg;
        box->bg_pattern = bg;
    }
    else
    {
        screen->set_drawmode(DRMODE_SOLID | DRMODE_INVERSEVID);
        fill_round_rect(screen, 0, 0, w, h, r);
        screen->set_drawmode(DRMODE_SOLID);
        draw_round_rect(screen, 0, 0, w, h, r, bw);
    }

    /* content sub-viewport: the box inset by the margin. It inherits the box's
     * (styled) colours and font. */
    dialog_get_insets(style, &in);
    *content_out = *box;
    content_out->x      += in.left;
    content_out->y      += in.top;
    content_out->width  -= in.left + in.right;
    content_out->height -= in.top + in.bottom;
}

/* ---------------------------------------------------------------------- *
 * Buttons                                                                *
 * ---------------------------------------------------------------------- */

#define BTN_PAD_X    4   /* gap from the border to the icon or label */
#define BTN_ICON_GAP 4   /* gap between the icon and the label */

/* Draw the icon and label inside a button already filled and bordered.
 *
 * The label goes into a sub-viewport covering only the button's interior, so
 * it is clipped rather than drawn over the border -- a bare putsxy() of a label
 * wider than the button spills out of it in both directions, which is what a
 * list row does all the time and a Cancel/OK pair never does.
 *
 * `pad_left` already includes the icon, so the sub-viewport starts past it. */
static void draw_button_content(struct screen *screen, int x, int y,
                                int w, int h, int lw, int lh,
                                const char *label,
                                enum dialog_button_align align,
                                const struct bitmap *icon,
                                int scroll_px, int *overflow_out,
                                bool selected, bool colour,
                                unsigned fill, unsigned text)
{
    struct viewport *cur = *screen->current_viewport;
    struct viewport tvp;
    struct viewport *prev;
    int icon_w = icon ? icon->width + BTN_ICON_GAP : 0;
    int overflow, tx = 0;

    if (overflow_out)
        *overflow_out = 0;

    if (icon)
    {
        /* mono_bitmap paints set bits in the current foreground, so the icon
         * takes the label's colour and needs no palette of its own. */
        screen->set_drawmode(selected && !colour
                             ? DRMODE_SOLID | DRMODE_INVERSEVID : DRMODE_FG);
        if (colour)
            screen->set_foreground(text);
        screen->mono_bitmap(icon->data, x + BTN_PAD_X,
                            y + (h - icon->height) / 2,
                            icon->width, icon->height);
        screen->set_drawmode(DRMODE_SOLID);
    }

    /* A sub-viewport covering just the label's space, so putsxy() below is
     * clipped to it however wide the label is. */
    tvp = *cur;                        /* flags and buffer come with it */
    tvp.x = cur->x + x + BTN_PAD_X + icon_w;
    tvp.y = cur->y + y + (h - lh) / 2;
    tvp.width = w - 2 * BTN_PAD_X - icon_w;
    tvp.height = lh;
    if (tvp.width < 1 || tvp.height < 1)
        return;

    if (colour)
    {
        tvp.fg_pattern = text;
        tvp.bg_pattern = fill;
    }

    overflow = lw - tvp.width;
    if (overflow < 0)
        overflow = 0;
    if (overflow_out)
        *overflow_out = overflow;

    if (scroll_px > overflow)
        scroll_px = overflow;
    if (scroll_px < 0)
        scroll_px = 0;

    prev = screen->set_viewport(&tvp);

    if (overflow == 0 && align == DIALOG_BTN_CENTRE)
        tx = (tvp.width - lw) / 2;
    else
        tx = -scroll_px;

    screen->set_drawmode(selected && !colour ? DRMODE_SOLID | DRMODE_INVERSEVID
                                             : DRMODE_FG);
    screen->putsxy(tx, 0, (const unsigned char *)label);

    screen->set_drawmode(DRMODE_SOLID);
    screen->set_viewport(prev);
}

void dialog_draw_button_ex(struct screen *screen,
                           const struct dialog_style *style,
                           int x, int y, int w, int h,
                           const char *label, bool selected,
                           enum dialog_button_align align,
                           const struct bitmap *icon,
                           int scroll_px, int *overflow_out)
{
    int r  = style->button_border_radius;
    int bw = style->button_border_width;
    int old_font = (*screen->current_viewport)->font;
    bool colour = screen->depth > 1;
    unsigned fill = 0, text = 0, box_fg = 0;
    int lw, lh;

    if (style->button_font != DIALOG_FONT_INHERIT)
        screen->setfont(style->button_font);

    screen->getstringsize((const unsigned char *)label, &lw, &lh);

    if (colour)
    {
        /* Inheriting reproduces the old inverse-video selector exactly: the
         * selected button takes the box's foreground as its fill and its
         * background as its text, and the unselected one fills with the box's
         * own background, so it reads as the plain outline drawn before. */
        unsigned border;

        box_fg = screen->get_foreground();

        fill   = selected ? resolve_fg(screen, style->button_bg_selected)
                          : resolve_bg(screen, style->button_bg);
        text   = selected ? resolve_bg(screen, style->button_fg_selected)
                          : resolve_fg(screen, style->button_fg);
        border = resolve_fg(screen,
                            selected ? style->button_border_color_selected
                                     : style->button_border_color);
        text   = grey_exact_apart(text, fill);

        screen->set_drawmode(DRMODE_FG);
#ifdef DIALOG_SOFT_CORNERS
        /* Smooth, as the card is. A button is only ever drawn inside a card
         * repainted whole on each pass, so its corners blend with the card's
         * fresh fill and never with their own last frame. */
        if (r > 0 && r <= DIALOG_MAX_RADIUS && 2 * r <= MIN(w, h))
        {
            int ri = MAX(r - bw, 0);

            if (bw > 0 && 2 * bw < MIN(w, h))
            {
                screen->set_foreground(border);
                fill_round_rect_aa(screen, x, y, w, h, r,
                                   corner_mask(mask_btn, &mask_btn_r, r),
                                   LCD_BLEND_OPAQUE);
                screen->set_foreground(fill);
                fill_round_rect_aa(screen, x + bw, y + bw, w - 2 * bw,
                                   h - 2 * bw, ri,
                                   corner_mask(mask_btn_inner,
                                               &mask_btn_inner_r, ri),
                                   LCD_BLEND_OPAQUE);
            }
            else
            {
                screen->set_foreground(fill);
                fill_round_rect_aa(screen, x, y, w, h, r,
                                   corner_mask(mask_btn, &mask_btn_r, r),
                                   LCD_BLEND_OPAQUE);
            }
        }
        else
#endif
        {
            screen->set_foreground(fill);
            fill_round_rect(screen, x, y, w, h, r);
            screen->set_foreground(border);
            draw_round_rect(screen, x, y, w, h, r, bw);
        }
    }
    else if (selected)
    {
        screen->set_drawmode(DRMODE_FG);
        fill_round_rect(screen, x, y, w, h, r);
    }
    else
    {
        screen->set_drawmode(DRMODE_SOLID);
        draw_round_rect(screen, x, y, w, h, r, bw);
    }

    draw_button_content(screen, x, y, w, h, lw, lh, label, align, icon,
                        scroll_px, overflow_out, selected, colour, fill, text);

    /* Restored for the rest of the box */
    if (colour)
        screen->set_foreground(box_fg);
    screen->set_drawmode(DRMODE_SOLID);

    if (style->button_font != DIALOG_FONT_INHERIT)
        screen->setfont(old_font);
}

unsigned dialog_color(struct screen *screen, unsigned color)
{
    return resolve_fg(screen, color);
}

unsigned dialog_button_text_color(struct screen *screen,
                                  const struct dialog_style *style,
                                  bool selected)
{
    unsigned fill = selected ? resolve_fg(screen, style->button_bg_selected)
                             : resolve_bg(screen, style->button_bg);
    unsigned text = selected ? resolve_bg(screen, style->button_fg_selected)
                             : resolve_fg(screen, style->button_fg);

    (void)fill;     /* read only on a grey panel */
    return grey_exact_apart(text, fill);
}

void dialog_draw_button(struct screen *screen,
                        const struct dialog_style *style,
                        int x, int y, int w, int h,
                        const char *label, bool selected)
{
    dialog_draw_button_ex(screen, style, x, y, w, h, label, selected,
                          DIALOG_BTN_CENTRE, NULL, 0, NULL);
}

int dialog_button_height(struct screen *screen)
{
    return screen->getcharheight() + 2 * DIALOG_BTN_PAD_Y;
}

void dialog_draw_button_row(struct screen *screen,
                            const struct dialog_style *style,
                            int width, int y, const char *left,
                            const char *right, int selected)
{
    int h = dialog_button_height(screen);
    int bw = (width - DIALOG_BTN_GAP) / 2;

    if (bw <= 0)
        return;
    dialog_draw_button(screen, style, 0, y, bw, h, left, selected == 0);
    dialog_draw_button(screen, style, width - bw, y, bw, h, right,
                       selected == 1);
}

int dialog_field_height(struct screen *screen)
{
    return screen->getcharheight() + 2 * DIALOG_FIELD_PAD_Y;
}

struct viewport dialog_draw_field(struct screen *screen,
                                  const struct dialog_style *style,
                                  int x, int y, int w, int h)
{
    struct viewport *cur = *screen->current_viewport;
    struct viewport tvp = *cur;
    int lh = screen->getcharheight();

    if (screen->depth > 1)
    {
        unsigned fg = screen->get_foreground();
        unsigned bg = screen->get_background();
        unsigned well = grey_exact_apart(color_blend(bg, fg, DIALOG_WELL), bg);

        screen->set_drawmode(DRMODE_FG);
        screen->set_foreground(well);
        fill_round_rect(screen, x, y, w, h, style->button_border_radius);
        screen->set_foreground(fg);
        tvp.bg_pattern = well;
    }
    else
    {
        screen->set_drawmode(DRMODE_SOLID);
        draw_round_rect(screen, x, y, w, h, style->button_border_radius, 1);
    }
    screen->set_drawmode(DRMODE_SOLID);

    tvp.x = cur->x + x + DIALOG_FIELD_PAD_X;
    tvp.y = cur->y + y + (h - lh) / 2;
    tvp.width = MAX(w - 2 * DIALOG_FIELD_PAD_X, 1);
    tvp.height = lh;
    return tvp;
}

int dialog_compact_width(const struct dialog_style *style, int content_w,
                         int screen_w)
{
    struct dialog_insets in;
    int w;

    dialog_get_insets(style, &in);
    w = content_w + in.left + in.right;
    w = MAX(w, screen_w * DIALOG_COMPACT_PCT / 100);
    return MIN(w, screen_w - 2 * DIALOG_EDGE);
}

/* ---------------------------------------------------------------------- *
 * The heading, word wrap                                                 *
 * ---------------------------------------------------------------------- */

static int heading_font(void)
{
    int bold = font_get_ui_bold();

    return bold >= 0 ? bold : screens[SCREEN_MAIN].getuifont();
}

int dialog_heading_height(const struct dialog *d)
{
    if (!d->title)
        return 0;
    return font_get(heading_font())->height + DIALOG_HEADING_GAP;
}

/* The title at the top of `content`, the active viewport, clipped to it */
static void draw_heading(struct screen *s, struct viewport *content,
                         const char *title)
{
    int body_font = content->font;

    content->font = heading_font();
    s->set_drawmode(DRMODE_FG);
    s->putsxy(0, 0, (const unsigned char *)title);
    s->set_drawmode(DRMODE_SOLID);
    content->font = body_font;
}

int dialog_wrap_text(const char *text, int max_width, int font,
                     struct dialog_text_line *out, int max_lines)
{
    struct font *pf = font_get(font);
    int count = 0;

    font_lock(font, true);
    while (*text && count < max_lines)
    {
        const char *end;

        out[count].str = text;
        text = text_wrap_next(text, max_width, pf, &end);
        out[count].len = (int)(end - out[count].str);
        count++;
    }
    font_lock(font, false);

    return count;
}

void dialog_init(struct dialog *d, int context, const char *title,
                 const struct dialog_style *style,
                 const struct dialog_callbacks *cb, void *data)
{
    d->cb = cb;
    d->data = data;
    d->context = context;
    d->title = title;
    d->style = style ? *style : *dialog_get_default_style();
    d->backlight_on = true;
    d->fb = NULL;
    d->present = NULL;
    d->keymap = NULL;
    d->redraws_beneath = false;
}

/* Frame + draw the dialog on one screen. The theme parent viewport supplies the
 * font and (unless the style overrides them) the colours; the heading is drawn
 * here and the rest of the interior is the callback's job. Only the box and
 * its shadow are flushed, so the rest of the screen is left untouched. */
static void dialog_draw_one(struct dialog *d, struct screen *s, int screen_nr)
{
    struct viewport parent = d->parent[screen_nr];  /* theme font/colours */
    struct viewport box, content;
    struct viewport *outer;

    if (d->style.box_font != DIALOG_FONT_INHERIT)
        parent.font = d->style.box_font;
    if (d->fb)
    {
        parent.buffer = d->fb;
        parent.x = parent.y = 0;
        parent.width = d->fb_w;
        parent.height = d->fb_h;
    }

    /* measure() runs with the parent active, so its text metrics see the font
     * the box will actually be drawn in */
    outer = s->set_viewport(&parent);

    box = parent;
    d->cb->measure(d, s, &box, d->data);            /* final geometry */
    s->set_viewport_ex(&box, VP_FLAG_VP_SET_CLEAN);
    halo_active = screen_nr == SCREEN_MAIN ? &d->halo : NULL;
    dialog_frame_box(s, &box, &d->style, &content);
    halo_active = NULL;

    s->set_viewport_ex(&content, VP_FLAG_VP_SET_CLEAN);
    if (d->title)
    {
        int hh = dialog_heading_height(d);

        draw_heading(s, &content, d->title);
        content.y += hh;
        content.height -= hh;
        s->set_viewport_ex(&content, VP_FLAG_VP_SET_CLEAN);
    }
    d->cb->draw(d, s, &content, d->data);

    s->set_viewport(&box);
    if (!d->fb)
        s->update_viewport();
    s->set_viewport(outer);
    if (d->fb)
        d->present();
}

void dialog_redraw(struct dialog *d)
{
    FOR_NB_SCREENS(i)
        dialog_draw_one(d, &screens[i], i);
}

static bool keep_theme_off;

void dialog_keep_theme_off(bool keep)
{
    keep_theme_off = keep;
}

int dialog_run(struct dialog *d, int poll_ticks)
{
    int disp = DIALOG_CONTINUE;
    bool theme_off[NB_SCREENS];

    /* A dialog opens over the screen at once, never slid to */
    transition_cancel();
    d->poll_ticks = poll_ticks;
    dialog_halo_open(&d->halo);

    /* The status bar is left as it is: its title is the screen's, the
     * dialog's is the heading in the box. Drawing the bar again whole would
     * wipe a skinned list under the box. */
    skin_hold_scrolling(true);
    FOR_NB_SCREENS(i)
    {
        screens[i].scroll_stop();
        theme_off[i] = keep_theme_off && !viewportmanager_theme_enabled(i);
        if (theme_off[i])
            viewportmanager_theme_enable(i, false, &d->parent[i]);
        else
            viewportmanager_theme_enable_over(i, &d->parent[i]);
    }

    /* eat any stray keypresses from before the dialog opened */
    action_wait_for_release();

    while (disp == DIALOG_CONTINUE)
    {
        /* Repaint every pass. The status-bar skin renders into the framebuffer
         * on GUI_EVENT_ACTIONUPDATE (fired inside get_action) and dirties the
         * box region -- its flush is inhibited, but we still have to repaint
         * over it, the same way the list and album-covers screens do. */
        FOR_NB_SCREENS(i)
            dialog_draw_one(d, &screens[i], i);

        /* sampled before get_action so a callback can ignore the keypress
         * that merely woke the screen (matches the old yes/no behaviour) */
        d->backlight_on = is_backlight_on(false);

        /* A dialog left open across a track change would otherwise hold the
         * previous album's colours: the loop only comes round on input, and a
         * caller waiting on TIMEOUT_BLOCK never does. Poll for as long as the
         * palette is asking to be repainted, then go back to whatever the
         * caller asked for. */
        int ticks = d->poll_ticks;
        if (dynamic_colors_needs_repaint()
            && (ticks == TIMEOUT_BLOCK || ticks > HZ / 10))
            ticks = HZ / 10;

        skin_inhibit_flush(true);
        int action = d->keymap ? get_custom_action(CONTEXT_PLUGIN, ticks,
                                                   d->keymap)
                               : get_action(d->context, ticks);
        skin_inhibit_flush(false);

        disp = d->cb->on_action(d, action, d->data);
    }

    /* Before on_close, which may draw over the screen the shadow lies on */
    dialog_halo_close(&d->halo, d->fb || d->redraws_beneath
                                ? NULL : &screens[SCREEN_MAIN]);

    if (d->cb->on_close)
        d->cb->on_close(d, d->data);

    FOR_NB_SCREENS(i)
    {
        screens[i].scroll_stop_viewport(&d->parent[i]);
        if (d->redraws_beneath && !theme_off[i])
            viewportmanager_theme_undo_over(i);
        else
            viewportmanager_theme_undo(i, false);
    }

    /* A held line was drawn static and only redraws when its text changes,
     * so ask for every line again to hand them back to the scroller -- once
     * no dialog this one sat on is still holding them. */
    if (skin_hold_scrolling(false))
    {
        skin_request_full_update(CUSTOM_STATUSBAR);
        sb_skin_force_next_update();
    }

    return disp;
}
