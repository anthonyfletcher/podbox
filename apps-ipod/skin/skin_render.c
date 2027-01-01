/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/skin_engine/skin_render.c
 * $Id: skin_parser.c 26752 2010-06-10 21:22:16Z bieber $
 *
 * Copyright (C) 2010 Jonathan Gordon
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * Walks the parsed element tree and draws it: viewports, conditionals,
 * alternators and progress bars, resolving each tag as it goes.
 *
 * The counterpart to skin_parser.c: that file builds the tree, this one
 * executes it, once per repaint. It recurses through the tree structure, so a
 * conditional's branches and a viewport's contents are walked by the same
 * code as the top level.
 *
 * Rendering is two passes over each line. The first evaluates tags into a
 * text buffer and notes what is dynamic; the second draws. That split is what
 * lets a line containing a scrolling tag be handed to the scroller as a whole
 * rather than redrawn piecemeal.
 *
 * Same offset rule as the parser: the tree is in a movable buflib block, so
 * everything is reached through SKINOFFSETTOPTR rather than by pointer.
 *
 * Parts, in order:
 *   - the render state carried down the walk
 *   - evaluating conditionals and alternators to pick a branch
 *   - building a line's text from its tags
 *   - drawing a line, including the scrolling case
 *   - the backdrop layer kept: a %VB viewport hashed by a run that draws
 *     nothing, and left alone when that matches what the buffer holds
 *   - %Vk stacks: members packed and aligned by which are on show
 *   - viewport handling and the top-level skin_render() entry points
 ****************************************************************************/
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include "strlcat.h"

#include "config.h"
#include "core_alloc.h"
#include "kernel.h"
#include "system/appevents.h"
#include "metadata/albumart.h"
#include "settings/settings.h"
#include "skin_display.h"
#include "skin_engine.h"
#include "skin_parser.h"
#include "skin_buffer.h"
#include "tag_table.h"
#include "skin_scan.h"
#include "draw/viewport.h"
#include "draw/round_rect.h"
#include "metadata/cuesheet.h"
#include "speech/language.h"
#include "audio/playback.h"
#include "audio/spectrum_meter.h"
#include "playlist/playlist.h"
#include "root_menu.h"
#include "system/activity.h"
#include "widgets/list.h"
#include "screens/playback/wps.h"
#include "strmemccpy.h"
#include "skin_albumart_color.h"
#include "font.h"
#include "rbunicode.h"
#include "diacritic.h"
#include "custom_tokens.h"
#include "screens/browse/browser.h"   /* %LH(art) */
#include "draw/text_wrap.h"
#include "draw/grey_art.h"
#include "skin_radio.h"                /* %tP */
#include "playlist/stations.h"         /* %Vp on the tuner */
#include "scroll_engine.h"

#define MAX_LINE 1024

/* Tinted %dr rectangles held back per viewport; see pending_blend below. Beyond
 * this many in one viewport the extras are dropped rather than mis-ordered. */
#define SKIN_MAX_PENDING_BLENDS 8

struct skin_draw_info {
    struct gui_wps *gwps;
    struct skin_viewport *skin_vp;
    int line_number;
    unsigned long refresh_type;
    struct line_desc line_desc;

    char* cur_align_start;
    struct align_pos align;
    bool no_line_break;
    bool line_scrolls;
    bool force_redraw;

    char *buf;
    size_t buf_size;

    int offset; /* used by the playlist viewer */

    /* List album art (%La) is blitted like text tokens are, i.e. before the
     * line's write_line() runs -- but write_line() clears the line background
     * first, which would wipe the top of the cover. So stash it here and blit
     * it AFTER write_line(), the same way real images are drawn after the line
     * loop. NULL when the current line has no album art. */
    const struct bitmap *pending_aa;
    const struct listitem *pending_aa_item;   /* the %La that asked for it */
    /* Anything in this viewport actually reached the framebuffer, so the
     * viewport's rectangle has to be flushed. See do_non_text_tags(). */
    bool drew;
    /* An %xd whose subimage has not changed may be held: left as it is in the
     * framebuffer rather than cleared and drawn again, unless something else
     * in the viewport draws. Set only where nothing could have drawn over it
     * since its last pass -- see skin_render_viewport(). */
    bool hold_images;
    bool redraw_images; /* an %xd cleared its area: held ones draw too */

    /* Same problem one step further out. A tinted %dr composites with whatever
     * is under it, and the album art and images are drawn once for the whole
     * viewport by wps_display_images() -- after every line. Drawn where the tag
     * sits, a tint would land under the art and vanish. Queued here instead and
     * flushed after wps_display_images().
     *
     * So a tint only ever covers content from its OWN viewport. The viewport's
     * clear_viewport() fills with bg_pattern when drawing into the backdrop
     * buffer (lcd-16bit-common.c), which destroys whatever an earlier viewport
     * put there -- so a tint in a viewport of its own has nothing to blend
     * with. It belongs in the same viewport as the art it darkens. */
    const struct draw_rectangle *pending_blend[SKIN_MAX_PENDING_BLENDS];
    int pending_blend_count;
};

extern void sb_set_info_vp(enum screen_type screen, OFFSETTYPE(char*) label);
extern void sb_unset_info_vp(enum screen_type screen, OFFSETTYPE(char*) label);

typedef bool (*skin_render_func)(struct skin_element* alternator, struct skin_draw_info *info);
bool skin_render_alternator(struct skin_element* alternator, struct skin_draw_info *info);

static void skin_render_playlistviewer(struct playlistviewer* viewer,
                                       struct gui_wps *gwps,
                                       struct skin_viewport* skin_viewport,
                                       unsigned long refresh_type);

static char* skin_buffer;

/* A conditional in a backdrop viewport changed branch during a partial
 * refresh, or a backdrop viewport was hidden or shown. What was drawn there
 * cannot be taken back out -- the foreground has already copied it -- so
 * skin_render() repaints everything. */
static bool backdrop_flipped;
/* ...and outside the WPS, that repaint owes the ground between the viewports
 * a clear, which nothing else there gives it */
static bool flip_clear_owed;

/* A screen whose skin covers the whole display: Now Playing, or the tuner
 * with its .fms */
static bool whole_screen_activity(void)
{
    enum current_activity now = get_current_activity();

    return now == ACTIVITY_WPS || now == ACTIVITY_FM;
}
/* That repaint is one pass deep: a backdrop conditional the pass itself
 * flips again would otherwise recurse until the stack runs out */
static bool flip_repainting;
/* True during a full refresh, which draws every conditional's branch, not
 * only the ones whose value changed: a viewport skipped with refresh mode 0
 * would otherwise leave an unchanged %?C<%Cd|> showing the last cover. */
static bool full_refresh;

static inline struct skin_element*
get_child(OFFSETTYPE(struct skin_element**) children, int child)
{
    OFFSETTYPE(struct skin_element*) *kids = SKINOFFSETTOPTR(skin_buffer, children);
    return SKINOFFSETTOPTR(skin_buffer, kids[child]);
}

/* The deferred list-row cover, rounded if its %La asked for that. By this
 * point write_line() has drawn the row's background, so a rounded corner
 * blends with the row rather than with whatever was there before it. Only a
 * plain native bitmap can take the rounded path -- a mono or already-alpha'd
 * one needs bmp_part()'s own dispatch. A cover narrower or shorter than the
 * box, a book's, is centred in it with the row showing at its sides, and
 * drawn square-cornered: the corner mask is cut for the whole box. */
static void draw_pending_aa(struct screen *display,
                            const struct viewport *vp,
                            const struct skin_draw_info *info)
{
    const struct bitmap *bmp = info->pending_aa;
    const struct listitem *li = info->pending_aa_item;
    int aw = MIN(bmp->width, vp->width);
    int ah = MIN(bmp->height, vp->height);
    int ax = (vp->width - aw) / 2;
    int ay = (vp->height - ah) / 2;
    bool whole = bmp->width == bmp->height;
    bool centre = !whole || (li && li->centre);
    bool native = bmp->format == FORMAT_NATIVE && !bmp->alpha_offset;
    int stride = LCD_FBSTRIDE(bmp->width, bmp->height);
    const fb_data *pic = native ?
            grey_art((const fb_data *)bmp->data, &stride, aw, ah) : NULL;

    if (li && li->radius && whole && native)
    {
        display->set_drawmode(DRMODE_FG);
        bitmap_part_round(display, pic, stride,
                          centre ? ax : 0, centre ? ay : 0, aw, ah,
                          li->radius, SKINOFFSETTOPTR(skin_buffer, li->mask));
    }
    else if (native)
    {
        /* A cover is a picture: bmp_part() would take its pure cyan for the
         * text colour and its pure magenta for transparent */
        display->set_drawmode(DRMODE_SOLID);
        display->bitmap_part(pic, 0, 0, stride,
                             centre ? ax : 0, centre ? ay : 0, aw, ah);
    }
    else
    {
        display->set_drawmode(DRMODE_SOLID);
        display->bmp_part(bmp, 0, 0, centre ? ax : 0, centre ? ay : 0, aw, ah);
    }
    display->set_drawmode(DRMODE_SOLID);
}

/* A %dr given a corner radius, drawn through the coverage mask cut for it when
 * the skin was parsed. The corners blend with what is under them, which is
 * what DRMODE_FG means here; the caller has already set the foreground. */
static void draw_rounded_rect(struct screen *display,
                              const struct draw_rectangle *rect)
{
    const unsigned char *mask = SKINOFFSETTOPTR(skin_buffer, rect->mask);

    display->set_drawmode(DRMODE_FG);
    fill_round_rect_aa(display, rect->x, rect->y, rect->width, rect->height,
                       rect->radius, mask, rect->opacity);
    display->set_drawmode(DRMODE_SOLID);
}


#define WT_MAX_LINES 8
#define WT_BUF 512

/* Truncate line so line + "..." fits maxwidth, then append the "..." after
 * the last character that is not a space or ,;:. ("York..." not "York...."). */
static void wt_ellipsize(char *line, int size, struct font *pf, int maxwidth)
{
    int ellw = 3 * font_get_width(pf, '.');
    int width = 0;
    unsigned char *p = (unsigned char *)line;
    unsigned char *cut = p;
    ucschar_t ch;

    while (*p)
    {
        unsigned char *prev = p;
        p = (unsigned char *)utf8decode(p, &ch);
        if (IS_DIACRITIC(ch))
            continue;
        if (width + font_get_width(pf, ch) + ellw > maxwidth)
        {
            p = prev;
            break;
        }
        width += font_get_width(pf, ch);
        cut = p;
    }
    while (cut > (unsigned char *)line && strchr(" ,;:.", cut[-1]))
        cut--;
    if ((cut - (unsigned char *)line) + 4 <= size)
        strcpy((char *)cut, "...");
    else if (size >= 4)
        strcpy(line + size - 4, "...");
}

/* Where a scrolling %wt's text sits, from the clock: at the top for the
 * scroll delay, then a pixel up for every step Vertical Scroll Speed sets,
 * until its last line reaches the bottom; still there for the delay, then
 * back to the top. Scroll step is not used: more than a pixel
 * at a time looks jerky going up. New text starts again from the top.
 * `range` is how far the text overflows. */
static void textbox_scroll(struct wps_data *data, struct skin_textbox *tb,
                           const char *text, int range)
{
    /* Scroll Speed's steps, the ticks a pixel takes at each */
    static const unsigned char speed_ticks[18] = {
        100, 80, 64, 50, 40, 32, 25, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1
    };
    long delay = global_settings.scroll_delay * HZ / 1000;
    long tick = speed_ticks[MIN((unsigned)global_settings.scroll_box_speed,
                                ARRAYLEN(speed_ticks) - 1)];
    unsigned hash = 5381;
    const char *c;

    for (c = text; *c; c++)
        hash = hash * 33 + (unsigned char)*c;

    if (hash != tb->hash || tb->offset > range)
    {
        tb->hash = hash;
        tb->offset = 0;
        tb->due = current_tick + delay;
    }
    else if (!TIME_BEFORE(current_tick, tb->due))
    {
        if (tb->offset >= range)
        {
            tb->offset = 0;
            tb->due = current_tick + delay;
        }
        else
        {
            /* a late refresh catches up rather than slowing the crawl */
            int steps = (current_tick - tb->due) / tick + 1;
            tb->offset = MIN(tb->offset + steps, range);
            if (tb->offset == range)
                tb->due = current_tick + delay;
            else
                tb->due += steps * tick;
        }
    }

    if (!data->textbox_moving || TIME_BEFORE(tb->due, data->textbox_due))
        data->textbox_due = tb->due;
    data->textbox_moving = true;
}

/* %wt: word-wrap text to the current viewport, align the block vertically
 * (valign t/c/b) and each line horizontally (halign l/c/r), and draw it. A
 * line break in the text (\n, \r\n or \r) ends a line, so a tag can carry
 * paragraphs. Text taller than the box scrolls if the box does, and
 * otherwise its last line runs on to the end of its paragraph and
 * wt_ellipsize() cuts it at the width, mid-word if need be.
 *
 * noinline and with its own buffers so the ~1KB of scratch lives here, on the
 * stack only while a %wt actually renders -- NOT baked into do_non_text_tags's
 * frame, which runs at every level of the (deeply nested) skin render and would
 * otherwise overflow the tight skin stack even on screens with no %wt. */
static void __attribute__((noinline))
draw_textbox(struct gui_wps *gwps, struct skin_draw_info *info,
             struct skin_textbox *tb)
{
    struct screen *display = gwps->display;
    struct viewport *vp = &info->skin_vp->vp;
    struct wps_token *ttok = SKINOFFSETTOPTR(skin_buffer, tb->token);
    struct font *pf = font_get(vp->font);
    int fh = pf->height;
    int maxlines, nlines = 0, yoff = 0, i;
    const char *lstart[WT_MAX_LINES];
    int llen[WT_MAX_LINES];
    char src[WT_BUF], line[WT_BUF];
    const char *text, *p;
    bool overflow;
    int len;

    display->set_viewport(vp);
    display->clear_viewport();          /* box may have held a longer title */
    if (fh <= 0)
        return;
    text = get_token_value(gwps, ttok, info->offset, src, sizeof(src), NULL);
    if ((!text || !*text) && tb->fallback != INVALID_OFFSET)
    {
        struct wps_token *ftok = SKINOFFSETTOPTR(skin_buffer, tb->fallback);
        if (ftok)
            text = get_token_value(gwps, ftok, info->offset, src,
                                   sizeof(src), NULL);
    }
    if (!text || !*text)
        return;
    if (text != src)
        strmemccpy(src, text, sizeof(src));
    /* a trailing line break would draw as an empty last line */
    len = strlen(src);
    while (len > 0 && (src[len - 1] == '\n' || src[len - 1] == '\r'))
        src[--len] = '\0';
    if (!len)
        return;

    display->set_drawmode(DRMODE_SOLID);
    if (tb->scroll && global_settings.scrolling_enabled)
    {
        int range = text_wrap_count(src, vp->width, vp->font) * fh
                    - vp->height;
        if (range > 0)
        {
            textbox_scroll(gwps->data, tb, src, range);
            text_wrap_draw(display, src, 0, -tb->offset, vp->width,
                           tb->halign);
            return;
        }
    }

    maxlines = vp->height / fh;
    if (maxlines < 1) maxlines = 1;
    if (maxlines > WT_MAX_LINES) maxlines = WT_MAX_LINES;

    font_lock(vp->font, true);
    p = src;
    while (*p && nlines < maxlines)
    {
        const char *lend;
        lstart[nlines] = p;
        p = text_wrap_next(p, vp->width, pf, &lend);
        llen[nlines] = lend - lstart[nlines];
        nlines++;
    }
    overflow = (*p != 0);

    if (tb->valign == 'b')      yoff = vp->height - nlines * fh;
    else if (tb->valign == 'c') yoff = (vp->height - nlines * fh) / 2;
    if (yoff < 0) yoff = 0;

    for (i = 0; i < nlines; i++)
    {
        int w, h, x = 0;
        bool last = overflow && i == nlines - 1;
        len = last ? (int)strcspn(lstart[i], "\r\n") : llen[i];
        if (len >= WT_BUF)
            len = WT_BUF - 1;
        memcpy(line, lstart[i], len);
        line[len] = '\0';
        if (last)
            wt_ellipsize(line, WT_BUF, pf, vp->width);
        display->getstringsize((const unsigned char *)line, &w, &h);
        if (tb->halign == 'r')      x = vp->width - w;
        else if (tb->halign == 'c') x = (vp->width - w) / 2;
        if (x < 0) x = 0;
        display->putsxy(x, yoff + i * fh, (const unsigned char *)line);
    }
    font_lock(vp->font, false);
}

/* The art a %Cd draws: its own %Cl, or the skin's first for a %Cd written
 * above every %Cl, which the parser could not bind. */
static struct skin_albumart *cd_albumart(struct wps_data *data,
                                         struct skin_albumart_draw *ad)
{
    struct skin_albumart *aa =
            ad ? SKINOFFSETTOPTR(skin_buffer, ad->art) : NULL;

    return aa ? aa : skin_albumart_first(skin_buffer, data->albumart);
}

/* One %Sb bar drawn as segments: whole ones only, on a grid that starts at the
 * baseline -- the floor, or for a centred bar the middle, mirrored outward --
 * so a bar's top and its cap always land on a segment boundary. Nothing is
 * drawn in the gaps, so whatever is behind the viewport shows through. */
static void draw_spectrum_segments(struct screen *display,
                                   const struct spectrum_bars *sb,
                                   int x, int w, int vp_h, int level, int peak,
                                   int cap_h, unsigned bar_fg, unsigned cap_fg)
{
    int pitch = sb->seg_h + sb->seg_gap;
    int mid = vp_h / 2;
    int half_gap = sb->seg_gap / 2;
    int space = sb->center_aligned ? mid - half_gap : vp_h;
    int slots = MAX((space + sb->seg_gap) / pitch, 1);
    /* Nearest whole segment, and never none: as with the continuous bar, an
     * empty column reads as the meter having stopped. */
    int lit = MIN(MAX((level * slots + 50) / 100, 1), slots);
    int from = 0, to = lit;

    for (int pass = 0; pass < (cap_h > 0 ? 2 : 1); pass++)
    {
        if (pass == 1)
        {
            /* The cap rounds up to whole segments and sits in the slots
             * nearest its peak, never lower than its own height. */
            int cap_slots = MIN((cap_h + pitch - 1) / pitch, slots);
            to = MIN(MAX((peak * slots + 50) / 100, cap_slots), slots);
            from = to - cap_slots;
            if (cap_fg != bar_fg)
                display->set_foreground(cap_fg);
        }
        for (int k = from; k < to; k++)
        {
            int rise = k * pitch + sb->seg_h;
            if (sb->center_aligned)
            {
                fill_round_rect(display, x, mid - half_gap - rise,
                                w, sb->seg_h, sb->radius);
                fill_round_rect(display,
                                x, mid + sb->seg_gap - half_gap + k * pitch,
                                w, sb->seg_h, sb->radius);
            }
            else
                fill_round_rect(display, x, vp_h - rise,
                                w, sb->seg_h, sb->radius);
        }
    }
    if (cap_h > 0 && cap_fg != bar_fg)
        display->set_foreground(bar_fg);
}

static bool do_non_text_tags(struct gui_wps *gwps, struct skin_draw_info *info,
                             struct skin_element *element)
{
    struct wps_token *token = (struct wps_token *)SKINOFFSETTOPTR(skin_buffer, element->data);
    if (!token) return false;
    struct skin_viewport *skin_vp = info->skin_vp;
    struct wps_data *data = gwps->data;
    bool do_refresh = (element->tag->flags & info->refresh_type) > 0;

    /* Most of the cases below put pixels on the screen themselves rather than
     * contributing text to the line, and they all gate on do_refresh -- so
     * this is the one place that catches every direct draw. It is deliberately
     * before the switch: a tag that refreshes without drawing costs a flush of
     * a region that did not change, where a draw that went unreported would
     * leave a stale one on the LCD. Note that `needs_update` cannot stand in
     * for this, as it only tracks tags that produce text.
     *
     * %Lb is the exception: it hands the list its row skin and draws nothing,
     * yet refreshes on every pass. Counting it would report its whole viewport
     * each time -- often the full screen -- and a screen drawing under the
     * status bar would then repaint itself on every status bar refresh. */
    if (do_refresh && token->type != SKIN_TOKEN_LIST_ITEM_CFG)
        info->drew = true;

    switch (token->type)
    {
        case SKIN_TOKEN_VIEWPORT_BGCOLOUR:
        case SKIN_TOKEN_VIEWPORT_FGCOLOUR:
        {
            struct viewport_colour *col = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            if (!col) return false;
            unsigned colour = dynamic_colors_resolve(col->colour);
            if (token->type == SKIN_TOKEN_VIEWPORT_FGCOLOUR)
                skin_vp->vp.fg_pattern = colour;
            else
                skin_vp->vp.bg_pattern = colour;
            skin_vp->fgbg_changed = true;
        }
        break;
        case SKIN_TOKEN_VIEWPORT_TEXTSTYLE:
        {
            struct line_desc *data = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            struct line_desc *linedes = &info->line_desc;
            if (!data || !linedes) return false;
            /* %Vy's height and %Vt's shadow outlive this, so writing them in
             * any order means the same thing. */
            struct line_desc keep = *linedes;
            /* gradient colors are handled with a separate tag
             * (SKIN_TOKEN_VIEWPORT_GRADIENT_SETUP, see below). since it may
             * come before the text style tag color fields need to be preserved */
            if (data->style & STYLE_GRADIENT)
            {
                unsigned tc  = linedes->text_color,
                         lc  = linedes->line_color,
                         lec = linedes->line_end_color;
                *linedes = *data;
                linedes->text_color     = tc;
                linedes->line_color     = lc;
                linedes->line_end_color = lec;
            }
            else
            {
                *linedes = *data;
                /* Resolved from the parsed original every frame, like the
                 * viewport colours are, so it follows the album. Only under
                 * STYLE_COLORED, because that is the only style the field
                 * means anything in -- resolving it unconditionally would put
                 * an unused zero through the mapping, and a theme whose
                 * foreground happens to be black would see it come back as
                 * something else. */
                if (data->style & STYLE_COLORED)
                    linedes->text_color =
                        dynamic_colors_resolve(data->text_color);
            }
            linedes->height = keep.height;
            linedes->style |= keep.style & STYLE_SHADOW;
            linedes->shadow_color = keep.shadow_color;
            linedes->shadow_x = keep.shadow_x;
            linedes->shadow_y = keep.shadow_y;
            linedes->shadow_blur = keep.shadow_blur;
            linedes->shadow_opacity = keep.shadow_opacity;
        }
        break;
        case SKIN_TOKEN_VIEWPORT_TEXTSHADOW:
        {
            struct line_desc *data = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            struct line_desc *linedes = &info->line_desc;
            if (!data) return false;
            if (data->style & STYLE_SHADOW)
            {
                linedes->style |= STYLE_SHADOW;
                /* Resolved every frame like the viewport colours, so a shadow
                 * named as a palette colour follows the album. */
                linedes->shadow_color = dynamic_colors_resolve(data->shadow_color);
                linedes->shadow_x = data->shadow_x;
                linedes->shadow_y = data->shadow_y;
                linedes->shadow_blur = data->shadow_blur;
                linedes->shadow_opacity = data->shadow_opacity;
            }
            else
                linedes->style &= ~STYLE_SHADOW;
        }
        break;
        case SKIN_TOKEN_LINE_HEIGHT:
            /* 0 from the parser means the viewport's own height. print_line()
             * centres the string in this, and style_line() fills it for
             * %Vs(invert), so one number squares the text and the selection
             * bar with a row taller than its font. */
            info->line_desc.height = token->value.i > 0 ?
                                     token->value.i : info->skin_vp->vp.height;
            break;
        case SKIN_TOKEN_VIEWPORT_GRADIENT_SETUP:
        {
            struct gradient_config *cfg = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            struct line_desc *linedes = &info->line_desc;
            if (!cfg || !linedes) return false;
            linedes->text_color     = dynamic_colors_resolve(cfg->text);
            linedes->line_color     = dynamic_colors_resolve(cfg->start);
            linedes->line_end_color = dynamic_colors_resolve(cfg->end);
        }
        break;
        case SKIN_TOKEN_VIEWPORT_ENABLE:
        {
            char *label = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            char temp = VP_DRAW_HIDEABLE;
            struct skin_element *viewport = SKINOFFSETTOPTR(skin_buffer, gwps->data->tree);
            while (viewport)
            {
                struct skin_viewport *skinvp = SKINOFFSETTOPTR(skin_buffer, viewport->data);

                if (skinvp) {
                    char *vplabel = SKINOFFSETTOPTR(skin_buffer, skinvp->label);
                    if (skinvp->label == VP_DEFAULT_LABEL)
                        vplabel = VP_DEFAULT_LABEL_STRING;
                    if (vplabel && !skinvp->is_infovp &&
                        !strcmp(vplabel, label))
                    {
                        if (skinvp->hidden_flags&VP_DRAW_HIDDEN)
                        {
                            temp |= VP_DRAW_WASHIDDEN;
                        }
                        skinvp->hidden_flags = temp;
                    }
                }
                viewport = SKINOFFSETTOPTR(skin_buffer, viewport->next);
            }
        }
        break;
        case SKIN_TOKEN_LIST_ITEM_CFG:
            skinlist_set_cfg(gwps->display->screen_type,
                                SKINOFFSETTOPTR(skin_buffer, token->value.data));
            break;
        case SKIN_TOKEN_UIVIEWPORT_ENABLE:
            sb_set_info_vp(gwps->display->screen_type, token->value.data);
            break;
        case SKIN_TOKEN_VAR_SET:
            {
                struct skin_var_changer *data = SKINOFFSETTOPTR(skin_buffer, token->value.data);
                struct skin_var *var = SKINOFFSETTOPTR(skin_buffer, data->var);
                if (data->direct)
                    var->value = data->newval;
                else
                {
                    var->value += data->newval;
                    if (data->max)
                    {
                        if (var->value > data->max)
                            var->value = 1;
                        else if (var->value < 1)
                            var->value = data->max;
                    }
                }
                if (var->value < 1)
                    var->value = 1;
                var->last_changed = current_tick;
            }
            break;
        case SKIN_TOKEN_PEAKMETER:
            data->peak_meter_enabled = true;
            if (do_refresh)
                draw_peakmeters(gwps, info->line_number, &skin_vp->vp);
            break;
        case SKIN_TOKEN_DRAWRECTANGLE:
            if (do_refresh)
            {
                struct draw_rectangle *rect =
                        SKINOFFSETTOPTR(skin_buffer, token->value.data);
                if (!rect) break;
                if (rect->opacity < LCD_BLEND_OPAQUE)
                {
                    /* Held back until after the art -- see pending_blend. */
                    if (info->pending_blend_count < SKIN_MAX_PENDING_BLENDS)
                        info->pending_blend[info->pending_blend_count++] = rect;
                    break;
                }
                unsigned dr_start = dynamic_colors_resolve(rect->start_colour);
                unsigned dr_end = dynamic_colors_resolve(rect->end_colour);
                /* Rounding wins over a gradient, the way an opacity already
                 * does: the corners blend one colour with what is under
                 * them, and a per-row one would have to be interpolated
                 * twice over and agree with the driver both times. */
                if (dr_start != dr_end && !rect->radius &&
                    gwps->display->screen_type == SCREEN_MAIN)
                {
                    gwps->display->gradient_fillrect(rect->x, rect->y, rect->width,
                        rect->height, dr_start, dr_end);
                }
                else
                {
                    unsigned backup = skin_vp->vp.fg_pattern;
                    skin_vp->vp.fg_pattern = dr_start;
                    if (rect->radius)
                        draw_rounded_rect(gwps->display, rect);
                    else
                        gwps->display->fillrect(rect->x, rect->y, rect->width,
                            rect->height);
                    skin_vp->vp.fg_pattern = backup;
                }
            }
            break;
        case SKIN_TOKEN_STATION_MARKS:
            if (do_refresh)
            {
                struct station_marks *marks =
                        SKINOFFSETTOPTR(skin_buffer, token->value.data);
                if (marks)
                    radio_skin_marks(gwps, data, marks);
            }
            break;
        case SKIN_TOKEN_PEAKMETER_LEFTBAR:
        case SKIN_TOKEN_PEAKMETER_RIGHTBAR:
            data->peak_meter_enabled = true;
            /* fall through to the progressbar code */
        case SKIN_TOKEN_VOLUMEBAR:
        case SKIN_TOKEN_BATTERY_PERCENTBAR:
        case SKIN_TOKEN_PLAYLIST_PERCENTBAR:
        case SKIN_TOKEN_PLAYLIST_PROGRESSBAR:
        case SKIN_TOKEN_SETTINGBAR:
        case SKIN_TOKEN_PROGRESSBAR:
        case SKIN_TOKEN_TUNER_RSSI_BAR:
        case SKIN_TOKEN_LIST_SCROLLBAR:
        {
            struct progressbar *bar = (struct progressbar*)SKINOFFSETTOPTR(skin_buffer, token->value.data);
            if (do_refresh)
                draw_progressbar(gwps, info->skin_vp, info->line_number, bar);
        }
        break;
        case SKIN_TOKEN_IMAGE_DISPLAY:
        {
            struct gui_img *img = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            if (img && img->loaded && do_refresh)
                img->display = 0;
        }
        break;
        case SKIN_TOKEN_IMAGE_DISPLAY_LISTICON:
        case SKIN_TOKEN_IMAGE_PRELOAD_DISPLAY:
        case SKIN_TOKEN_IMAGE_DISPLAY_9SEGMENT:
        {
            struct image_display *id = SKINOFFSETTOPTR(skin_buffer, token->value.data);
            if (!id) break;
            const char* label = SKINOFFSETTOPTR(skin_buffer, id->label);
            struct gui_img *img = skin_find_item(label,SKIN_FIND_IMAGE, data);
            if (img && img->loaded)
            {
                bool hold = info->hold_images &&
                    (info->refresh_type & SKIN_REFRESH_ALL) != SKIN_REFRESH_ALL;

                if (SKINOFFSETTOPTR(skin_buffer, id->token) == NULL)
                {
                    img->display = id->subimage;
                    if (!hold)
                        img->forced = true;
                }
                else
                {
                    char buf[16];
                    const char *out;
                    int a = img->num_subimages;
                    out = get_token_value(gwps, SKINOFFSETTOPTR(skin_buffer, id->token),
                            info->offset, buf, sizeof(buf), &a);

                    /* NOTE: get_token_value() returns values starting at 1! */
                    if (a == -1)
                        a = (out && *out) ? 1 : 2;
                    if (token->type == SKIN_TOKEN_IMAGE_DISPLAY_LISTICON)
                        a -= 2; /* 2 is added in statusbar-skinned.c! */
                    else
                        a--;
                    a += id->offset;

                    /* Drawn without its clear when the viewport is touched, so
                     * held only if a redraw over itself is a no-op: an alpha
                     * bitmap would darken a step each time. */
                    bool changed = a != id->last;
                    id->last = a;
                    if (changed || img->bm.alpha_offset > 0)
                        hold = false;

                    if (!hold)
                    {
                        /* Clear the image, as in conditionals. The clear can
                         * take a neighbouring image with it, so every image in
                         * the viewport draws again; only a new subimage is
                         * owed a flush. */
                        clear_image_pos(gwps, img);
                        img->forced = true;
                        info->redraw_images = true;
                        if (changed)
                            info->drew = true;
                    }

                    /* If the token returned a value which is higher than
                     * the amount of subimages, don't draw it. */
                    if (a >= 0 && a < img->num_subimages)
                    {
                        img->display = a;
                    }
                }
            }
            break;
        }
        case SKIN_TOKEN_ALBUMART_DISPLAY:
        {
            /* now draw the AA */
            if (do_refresh)
            {
                struct skin_albumart_draw *ad =
                        SKINOFFSETTOPTR(skin_buffer, token->value.data);
                struct skin_albumart *aa = cd_albumart(data, ad);
                if (aa)
                {
                    aa->draw_handle = playback_current_aa_hid(aa->slot);
                    aa->draw_win = PTRTOSKINOFFSET(skin_buffer, ad);
                }
            }
            break;
        }
        case SKIN_TOKEN_LIST_ITEM_ALBUMART:
        {
            if (do_refresh)
            {
                struct listitem *li = (struct listitem *)
                        SKINOFFSETTOPTR(skin_buffer, token->value.data);
                if (!li) break;
                struct dim size = { skin_vp->vp.width, skin_vp->vp.height };
                const struct bitmap *bmp =
                        skinlist_get_item_albumart(li->offset, li->wrap, &size,
                            SKINOFFSETTOPTR(skin_buffer, li->filter),
                            li->filter_hash);
                /* Defer the blit to after write_line() (see pending_aa) so the
                 * line-background clear can't wipe the cover's top. */
                if (bmp)
                {
                    info->pending_aa = bmp;
                    info->pending_aa_item = li;
                }
            }
            break;
        }
        case SKIN_TOKEN_LIST_HEADER:
        {
            struct list_header *lh = (struct list_header *)
                SKINOFFSETTOPTR(skin_buffer, token->value.data);
            if (!lh || lh->field != BROWSER_HEADER_ART)
                return false;   /* a field: text, like any other tag */
            if (do_refresh
                && get_current_activity() == ACTIVITY_DATABASEBROWSER)
            {
                struct dim size = { skin_vp->vp.width, skin_vp->vp.height };
                const struct bitmap *bmp = browser_header_art(&size);

                if (bmp)
                {
                    info->pending_aa = bmp;
                    info->pending_aa_item = &lh->art;
                }
            }
            break;
        }
        case SKIN_TOKEN_SPECTRUM_BARS:
        {
            data->spectrum_enabled = true;
            if (do_refresh)
            {
                struct spectrum_bars *sb = (struct spectrum_bars *)
                        SKINOFFSETTOPTR(skin_buffer, token->value.data);
                if (!sb) break;

                int vp_w = skin_vp->vp.width;
                int vp_h = skin_vp->vp.height;
                int gap = sb->gap;
                /* Radiate puts up the whole band table twice, once per
                 * channel, so the tag's bar count is per side. */
                int cols = sb->radiate ? sb->bars * 2 : sb->bars;
                int bar_w = (vp_w - gap * (cols - 1)) / cols;
                int i;

                if (bar_w < 1)
                    bar_w = 1;

                /* This is a partial (~20fps) refresh, not a full redraw, so
                 * nothing else clears stale pixels between frames -- without
                 * this, a shrinking bar leaves the previous, taller fill in
                 * place next to the new, shorter one. Buffer-only op (no
                 * lcd_update() here), so it doesn't cause a visible blank
                 * frame -- the actual screen push happens once, after this
                 * whole token pass completes. */
                gwps->display->clear_viewport();

                /* The cap thickness is fitted here rather than at parse
                 * time, where the viewport it has to fit inside is not
                 * settled yet. */
                int cap_h = sb->peak_h > vp_h ? vp_h : sb->peak_h;
                unsigned bar_fg = gwps->display->get_foreground();
                unsigned cap_fg = bar_fg;

                if (cap_h > 0 && sb->peak_tinted)
                    cap_fg = dynamic_colors_resolve(sb->peak_colour);

                gwps->display->set_drawmode(DRMODE_SOLID);
                for (i = 0; i < cols; i++)
                {
                    int level, peak;
                    int bar_h;

                    if (sb->radiate)
                    {
                        /* Bass at the middle running out to treble at both
                         * edges, the left half fed from the left channel and
                         * the right half from the right -- so the two sides
                         * only match while the mix does. */
                        bool right = i >= sb->bars;
                        int band = right ? i - sb->bars : sb->bars - 1 - i;

                        level = spectrum_meter_get_bar_channel(band, sb->bars,
                                                               right ? 1 : 0);
                        peak = spectrum_meter_get_peak_channel(band, sb->bars,
                                                               right ? 1 : 0);
                    }
                    else
                    {
                        level = spectrum_meter_get_bar(i, sb->bars);
                        peak = spectrum_meter_get_peak(i, sb->bars);
                    }

                    int x = i * (bar_w + gap);
                    int y;

                    if (sb->seg_h > 0)
                    {
                        draw_spectrum_segments(gwps->display, sb, x, bar_w,
                                               vp_h, level, peak, cap_h,
                                               bar_fg, cap_fg);
                        continue;
                    }

                    bar_h = (level * vp_h) / 100;

                    /* Always show at least a sliver -- a fully-empty gap
                     * reads as "the meter stopped", not "it's quiet". */
                    if (bar_h < 1)
                        bar_h = 1;

                    if (sb->center_aligned)
                        y = (vp_h - bar_h) / 2;
                    else
                        y = vp_h - bar_h;

                    /* Both ends round. A quiet (one-pixel) bar squares off
                     * on its own -- fill_round_rect() fits the radius to
                     * the bar and falls back to a plain fillrect. */
                    fill_round_rect(gwps->display, x, y, bar_w, bar_h,
                                    sb->radius);

                    if (cap_h > 0)
                    {
                        /* How far the cap stands off the baseline, never
                         * less than the cap itself so it stays whole when
                         * the band is silent. */
                        int reach = (peak * vp_h) / 100;

                        if (reach < cap_h)
                            reach = cap_h;
                        if (cap_fg != bar_fg)
                            gwps->display->set_foreground(cap_fg);
                        if (sb->center_aligned)
                        {
                            /* Two moving edges, so two caps. They overlap
                             * rather than crossing once the bar is shorter
                             * than both of them, which draws as the solid
                             * block that height should look like. */
                            int top = (vp_h - reach) / 2;

                            fill_round_rect(gwps->display, x, top,
                                            bar_w, cap_h, sb->radius);
                            fill_round_rect(gwps->display,
                                            x, top + reach - cap_h,
                                            bar_w, cap_h, sb->radius);
                        }
                        else
                            fill_round_rect(gwps->display, x, vp_h - reach,
                                            bar_w, cap_h, sb->radius);
                        if (cap_fg != bar_fg)
                            gwps->display->set_foreground(bar_fg);
                    }
                }
            }
            break;
        }
        case SKIN_TOKEN_TEXT_BOX:
        {
            struct skin_textbox *tb = (struct skin_textbox *)
                    SKINOFFSETTOPTR(skin_buffer, token->value.data);
            /* A scrolling box also moves on the WPS's scroll refresh, which
             * no other tag here answers to. */
            if (tb && (do_refresh || (tb->scroll
                       && (info->refresh_type & SKIN_REFRESH_SCROLL))))
            {
                info->drew = true;
                draw_textbox(gwps, info, tb);
            }
            break;
        }
        case SKIN_TOKEN_DRAW_INBUILTBAR:
            gui_statusbar_draw(&(statusbars.statusbars[gwps->display->screen_type]),
                               info->refresh_type == SKIN_REFRESH_ALL,
                               SKINOFFSETTOPTR(skin_buffer, token->value.data));
            break;
        case SKIN_TOKEN_VIEWPORT_CUSTOMLIST:
            if (do_refresh)
                skin_render_playlistviewer(SKINOFFSETTOPTR(skin_buffer, token->value.data), gwps,
                                           info->skin_vp, info->refresh_type);
            break;
        default:
            return false;
    }
    return true;
}

/* Erasing is drawing. Three of the cases below put pixels down -- an image
 * cleared, a hideable viewport cleared, album art cleared -- and none of them
 * reaches do_non_text_tags(), which is where every other direct draw is caught
 * for the flush. So each marks for itself.
 *
 * Two of them land in the current viewport, and `info->drew` covers those. The
 * viewport clear does not: it paints a *different* viewport, one the render
 * loop then skips outright (VP_DRAW_HIDDEN), so its rectangle would never be
 * marked by anyone and the clear would sit in the framebuffer unflushed. That
 * one asks for its own region. */
static void do_tags_in_hidden_conditional(struct skin_element* branch,
                                          struct skin_draw_info *info)
{
    struct gui_wps *gwps = info->gwps;
    struct wps_data *data = gwps->data;

    /* the skin is drawn from deeper in the UI than it was parsed: a branch
     * nested deeper than the stack left allows is skipped, not drawn */
    if (thread_stack_left() < SKIN_RENDER_STACK_RESERVE)
        return;

    /* Tags here are ones which need to be "turned off" or cleared
     * if they are in a conditional branch which isnt being used */
    if (branch->type == LINE_ALTERNATOR)
    {
        int i;
        for (i=0; i<branch->children_count; i++)
        {
            do_tags_in_hidden_conditional(get_child(branch->children, i), info);
        }
    }
    else if (branch->type == LINE && branch->children_count)
    {
        struct skin_element *child = get_child(branch->children, 0);
        struct wps_token *token;
        while (child)
        {
            if (child->type == CONDITIONAL)
            {
                int i;
                for (i=0; i<child->children_count; i++)
                {
                    do_tags_in_hidden_conditional(get_child(child->children, i), info);
                }
                goto skip;
            }
            else if (child->type != TAG || !SKINOFFSETTOPTR(skin_buffer, child->data))
            {
                goto skip;
            }

            token = (struct wps_token *)SKINOFFSETTOPTR(skin_buffer, child->data);

            /* clear all pictures in the conditional and nested ones */
            if (token->type == SKIN_TOKEN_IMAGE_PRELOAD_DISPLAY)
            {
                struct image_display *id = SKINOFFSETTOPTR(skin_buffer, token->value.data);
                if (!id) goto skip;

                struct gui_img *img = skin_find_item(SKINOFFSETTOPTR(skin_buffer, id->label),
                                                     SKIN_FIND_IMAGE, data);
                clear_image_pos(gwps, img);
                info->drew = true;
            }
            else if (token->type == SKIN_TOKEN_PEAKMETER)
            {
                data->peak_meter_enabled = false;
            }
            else if (token->type == SKIN_TOKEN_SPECTRUM_BARS)
            {
                data->spectrum_enabled = false;
            }
            else if (token->type == SKIN_TOKEN_UIVIEWPORT_ENABLE)
            {
                sb_unset_info_vp(gwps->display->screen_type, token->value.data);
            }
            else if (token->type == SKIN_TOKEN_VIEWPORT_ENABLE)
            {
                char *label = SKINOFFSETTOPTR(skin_buffer, token->value.data);
                struct skin_element *viewport;
                for (viewport = SKINOFFSETTOPTR(skin_buffer, data->tree);
                     viewport;
                     viewport = SKINOFFSETTOPTR(skin_buffer, viewport->next))
                {
                    struct skin_viewport *skin_viewport = SKINOFFSETTOPTR(skin_buffer, viewport->data);
                    if (!skin_viewport) continue;
                    char *vplabel = SKINOFFSETTOPTR(skin_buffer, skin_viewport->label);
                    if (skin_viewport->label == VP_DEFAULT_LABEL)
                        vplabel = VP_DEFAULT_LABEL_STRING;
                    if (vplabel && strcmp(vplabel, label))
                        continue;
                    if (skin_viewport->hidden_flags&VP_NEVER_VISIBLE)
                    {
                        continue;
                    }
                    if (skin_viewport->hidden_flags&VP_DRAW_HIDEABLE)
                    {
                        if (skin_viewport->hidden_flags&VP_DRAW_HIDDEN)
                            skin_viewport->hidden_flags |= VP_DRAW_WASHIDDEN;
                        else
                        {
                            if (skin_viewport->output_to_backdrop_buffer)
                            {
                                skin_backdrop_set_buffer(data->backdrop_id, skin_viewport);
                                skin_backdrop_show(-1);
                            }

                            gwps->display->set_viewport_ex(&skin_viewport->vp, VP_FLAG_VP_SET_CLEAN);
                            skin_viewport->vp.bg_pattern =
                                dynamic_colors_resolve(skin_viewport->dc_orig_bg);
                            gwps->display->clear_viewport();
                            /* Nobody else will: the render loop skips this
                             * viewport from here on. */
                            skin_mark_dirty_rect(gwps->display->screen_type,
                                                 skin_viewport->vp.x,
                                                 skin_viewport->vp.y,
                                                 skin_viewport->vp.width,
                                                 skin_viewport->vp.height);
                            gwps->display->set_viewport_ex(&info->skin_vp->vp, VP_FLAG_VP_SET_CLEAN);

                            if (skin_viewport->output_to_backdrop_buffer)
                            {
                                skin_backdrop_set_buffer(-1, skin_viewport);
                                skin_backdrop_show(data->backdrop_id);
                                backdrop_flipped = true;
                            }
                            skin_viewport->hidden_flags |= VP_DRAW_HIDDEN;
                        }
                    }
                }
            }
            else if (token->type == SKIN_TOKEN_ALBUMART_DISPLAY)
            {
                struct skin_albumart_draw *ad =
                        SKINOFFSETTOPTR(skin_buffer, token->value.data);
                struct skin_albumart *aa = cd_albumart(data, ad);
                if (aa)
                {
                    /* Clear the same rectangle this %Cd would have drawn */
                    aa->draw_win = PTRTOSKINOFFSET(skin_buffer, ad);
                    draw_album_art(gwps, aa,
                                   playback_current_aa_hid(aa->slot), true);
                    info->drew = true;
                }
            }
        skip:
            child = SKINOFFSETTOPTR(skin_buffer, child->next);
        }
    }
}

static void fix_line_alignment(struct skin_draw_info *info, struct skin_element *element)
{
    struct align_pos *align = &info->align;
    char *cur_pos = info->cur_align_start + strlen(info->cur_align_start);
    char *next_pos = cur_pos + 1;
    switch (element->tag->type)
    {
        case SKIN_TOKEN_ALIGN_LEFT:
            align->left = next_pos;
            break;
        case SKIN_TOKEN_ALIGN_LEFT_RTL:
            if (UNLIKELY(lang_is_rtl()))
                align->right = next_pos;
            else
                align->left = next_pos;
            break;
        case SKIN_TOKEN_ALIGN_CENTER:
            align->center = next_pos;
            break;
        case SKIN_TOKEN_ALIGN_RIGHT:
            align->right = next_pos;
            break;
        case SKIN_TOKEN_ALIGN_RIGHT_RTL:
            if (UNLIKELY(lang_is_rtl()))
                align->left = next_pos;
            else
                align->right = next_pos;
            break;
        default:
            return;
    }
    info->cur_align_start = next_pos;
    *cur_pos = '\0';
    *next_pos = '\0';
}

/* Draw a LINE element onto the display */
static bool skin_render_line(struct skin_element* line, struct skin_draw_info *info)
{
    bool needs_update = false;

    int last_value, value;

    if (line->children_count == 0)
        return false; /* empty line, do nothing */

    struct skin_element *child = get_child(line->children, 0);
    struct conditional *conditional;
    skin_render_func func = skin_render_line;
    int old_refresh_mode = info->refresh_type;
    while (child)
    {
        switch (child->type)
        {
            case CONDITIONAL:
                conditional = SKINOFFSETTOPTR(skin_buffer, child->data);
                if (!conditional) break;
                last_value = conditional->last_value;
                value = evaluate_conditional(info->gwps, info->offset,
                                             conditional, child->children_count);
                conditional->last_value = value;
                if (child->children_count == 1)
                {
                    /* special handling so
                     * %?aa<true> and %?<true|false> need special handlng here */

                    if (value == -1) /* tag is false */
                    {
                        /* we are in a false branch of a %?aa<true> conditional */
                        if (last_value == 0)
                        {
                            do_tags_in_hidden_conditional(get_child(child->children, 0), info);
                            if (info->skin_vp->output_to_backdrop_buffer)
                                backdrop_flipped = true;
                        }
                        break;
                    }
                }
                else
                {
                    if (last_value >= 0 && value != last_value && last_value < child->children_count)
                        do_tags_in_hidden_conditional(get_child(child->children, last_value), info);
                }

                struct skin_element* se_child =  get_child(child->children, value);
                if (se_child->type == LINE_ALTERNATOR)
                {
                    func = skin_render_alternator;
                }
                else if (se_child->type == LINE)
                    func = skin_render_line;

                if (value != last_value || full_refresh)
                {
                    info->refresh_type = SKIN_REFRESH_ALL;
                    info->force_redraw = true;
                    if (value != last_value && last_value >= 0 &&
                        info->skin_vp->output_to_backdrop_buffer)
                        backdrop_flipped = true;
                }

                /* When the chosen branch is nothing but another conditional,
                 * and nothing follows this one on the line, as in else-if
                 * chains (%?a<x|%?b<y|...>>): carry on with it here instead
                 * of recursing, so a long chain needs no stack per link.
                 * The refresh mode is restored when the chain ends. */
                if (se_child->type == LINE && se_child->children_count &&
                    !SKINOFFSETTOPTR(skin_buffer, child->next))
                {
                    struct skin_element *only = get_child(se_child->children, 0);
                    if (only->type == CONDITIONAL &&
                        !SKINOFFSETTOPTR(skin_buffer, only->next))
                    {
                        needs_update = needs_update || (last_value != value);
                        child = only;
                        continue;
                    }
                }

                if (thread_stack_left() < SKIN_RENDER_STACK_RESERVE)
                    break; /* nested deeper than the stack allows */

                if (func(se_child, info))
                    needs_update = true;
                else
                    needs_update = needs_update || (last_value != value);

                info->refresh_type = old_refresh_mode;
                break;
            case TAG:
                if (child->tag->flags & NOBREAK)
                    info->no_line_break = true;
                if (child->tag->type == SKIN_TOKEN_SUBLINE_SCROLL)
                    info->line_scrolls = true;

                fix_line_alignment(info, child);

                if (!SKINOFFSETTOPTR(skin_buffer, child->data))
                {
                    break;
                }

                if (!do_non_text_tags(info->gwps, info, child))
                {
                    size_t used = strlen(info->cur_align_start);
                    char *bufstart = info->cur_align_start + used;
                    size_t bufsz = info->buf_size - used;

                    const char *valuestr = get_token_value(info->gwps,
                                               SKINOFFSETTOPTR(skin_buffer, child->data),
                                               info->offset, bufstart, bufsz, NULL);
                    if (valuestr)
                    {
                        if (child->tag->flags&SKIN_RTC_REFRESH)
                            needs_update = needs_update || info->refresh_type&SKIN_REFRESH_DYNAMIC;
                        needs_update = needs_update ||
                                ((child->tag->flags&info->refresh_type)!=0);
                        if (valuestr != bufstart)
                        {
                            strmemccpy(bufstart, valuestr, bufsz);
                        }
                    }
                    else
                        bufstart[0] = '\0';
                }
                break;
            case TEXT:
                strlcat(info->cur_align_start, SKINOFFSETTOPTR(skin_buffer, child->data),
                        info->buf_size - (info->cur_align_start-info->buf));
                needs_update = needs_update ||
                                (info->refresh_type&SKIN_REFRESH_STATIC) != 0;
                break;
            case COMMENT:
            default:
                break;
        }

        child = SKINOFFSETTOPTR(skin_buffer, child->next);
    }
    info->refresh_type = old_refresh_mode; /* in case a chain changed it */
    return needs_update;
}

static int get_subline_timeout(struct gui_wps *gwps, struct skin_element* line)
{
    struct skin_element *element=line;
    struct wps_token *token = NULL;
    int retval = DEFAULT_SUBLINE_TIME_MULTIPLIER*TIMEOUT_UNIT;
    if (element->type == LINE)
    {
        if (element->children_count == 0)
            return retval; /* empty line, so force redraw */
        element = get_child(element->children, 0);
    }
    while (element)
    {
        int type = element->type;
        if (type == TAG && element->tag->type == SKIN_TOKEN_SUBLINE_TIMEOUT)
        {
            token = SKINOFFSETTOPTR(skin_buffer, element->data);
            if (token)
            {
                if (token->type == SKIN_TOKEN_SUBLINE_TIMEOUT_HIDE)
                {
                    struct wps_subline_timeout *st;
                    st = SKINOFFSETTOPTR(skin_buffer, token->value.data);
                    retval = st->show * TIMEOUT_UNIT;
                    if (st->hide != 0)
                    {
                        if(TIME_BEFORE(current_tick, st->next_tick))
                            retval = 0; /* don't display yet.. */
                        else
                            st->next_tick = current_tick + st->hide * TIMEOUT_UNIT;
                    }
                }
                else
                    retval = token->value.i;
            }
        }
        else if (type == CONDITIONAL)
        {
            struct conditional *conditional = SKINOFFSETTOPTR(skin_buffer, element->data);
            int val = evaluate_conditional(gwps, 0, conditional, element->children_count);

            if (val >= 0 || (token && token->type == SKIN_TOKEN_SUBLINE_TIMEOUT_HIDE))
            {/* only need tmoval in false case if SKIN_TOKEN_SUBLINE_TIMEOUT_HIDE */
                int tmoval = get_subline_timeout(gwps, get_child(element->children, val));
                if (tmoval >= 0)
                    return MAX(retval, tmoval); /* Bugfix %t()%?CONDITIONAL tmo ignored */
            }
        }
        else if (type == COMMENT)
        {
            retval = 0; /* don't display this item */
        }
        element = SKINOFFSETTOPTR(skin_buffer, element->next);
    }
    return retval;
}

bool skin_render_alternator(struct skin_element* element, struct skin_draw_info *info)
{
    bool changed_lines = false;
    struct line_alternator *alternator = SKINOFFSETTOPTR(skin_buffer, element->data);
    unsigned old_refresh = info->refresh_type;

    if (info->refresh_type == SKIN_REFRESH_ALL)
    {
        alternator->current_line = element->children_count-1;
        changed_lines = true;
    }
    else if (TIME_AFTER(current_tick, alternator->next_change_tick))
    {
        changed_lines = true;
    }

    if (changed_lines)
    {
        struct skin_element *current_line;
        int start = alternator->current_line;
        int try_line = start;
        bool suitable = false;
        int rettimeout = DEFAULT_SUBLINE_TIME_MULTIPLIER*TIMEOUT_UNIT;

        /* find a subline which has at least one token in it,
         * and that line doesnt have a timeout set to 0 through conditionals */
        do {
            try_line++;
            if (try_line >= element->children_count)
                try_line = 0;

            struct skin_element* child =  get_child(element->children, try_line);
            if (child->children_count != 0)
            {
                current_line = child;
                rettimeout = get_subline_timeout(info->gwps,
                                    get_child(current_line->children, 0));
                if (rettimeout > 0)
                {
                    suitable = true;
                }
            }
        }
        while (try_line != start && !suitable);

        if (info->refresh_type == SKIN_REFRESH_ALL
            || try_line != alternator->current_line)
        {
            info->force_redraw = true;
        }
        info->refresh_type = SKIN_REFRESH_ALL;

        if (suitable)
        {
            alternator->current_line = try_line;
            alternator->next_change_tick = current_tick + rettimeout;
        }
    }
    bool ret = skin_render_line(get_child(element->children, alternator->current_line), info);
    info->refresh_type = old_refresh;
    return changed_lines || ret;
}

/* Lay down the tinted %dr rectangles a viewport's lines held back.
 *
 * Last, because they blend with what is beneath them, which includes the album
 * art and the images wps_display_images() draws once for the whole viewport.
 *
 * Both renderers call this. The playlist viewer builds its own draw_info and
 * runs the same line loop, so its lines can queue a blend just as readily --
 * and with nothing to flush them a translucent %dr inside a %Vp parsed,
 * evaluated, queued and vanished. */
static void flush_pending_blends(struct screen *display,
                                 struct skin_viewport *skin_viewport,
                                 struct skin_draw_info *info)
{
    for (int i = 0; i < info->pending_blend_count; i++)
    {
        const struct draw_rectangle *rect = info->pending_blend[i];
        unsigned backup = skin_viewport->vp.fg_pattern;
        /* Start colour only. A tinted gradient would need a per-row blend and
         * nothing wants one yet. */
        skin_viewport->vp.fg_pattern = dynamic_colors_resolve(rect->start_colour);
        if (rect->radius)
            draw_rounded_rect(display, rect);
        else
            display->blendrect(rect->x, rect->y, rect->width, rect->height,
                               rect->opacity);
        skin_viewport->vp.fg_pattern = backup;
        info->drew = true;
    }
    info->pending_blend_count = 0;
}

/* Returns whether anything was drawn, so the caller knows if this viewport's
 * rectangle is owed a flush. */
bool skin_render_viewport(struct skin_element* viewport, struct gui_wps *gwps,
                        struct skin_viewport* skin_viewport, unsigned long refresh_type)
{
    struct screen *display = gwps->display;
    char linebuf[MAX_LINE];
    skin_render_func func = skin_render_line;
    struct skin_element* line = viewport;
    struct skin_draw_info info = {
        .gwps = gwps,
        .buf = linebuf,
        .buf_size = sizeof(linebuf),
        .line_number = 0,
        .no_line_break = false,
        .line_scrolls = false,
        .refresh_type = refresh_type,
        .skin_vp = skin_viewport,
        .offset = 0,
        .line_desc = LINE_DESC_DEFINIT,
    };

    struct align_pos * align = &info.align;
    bool needs_update, update_all = false;
    skin_buffer = get_skin_buffer(gwps->data);
    if (!skin_buffer)       /* unloaded skin -- see skin_render() */
        return false;
    /* Set images to not to be displayed */
    struct skin_token_list *imglist = SKINOFFSETTOPTR(skin_buffer, gwps->data->images);
    while (imglist)
    {
        struct wps_token *token = SKINOFFSETTOPTR(skin_buffer, imglist->token);
        if (token) {
            struct gui_img *img = (struct gui_img *)SKINOFFSETTOPTR(skin_buffer, token->value.data);
        if (img)
            {
                img->display = -1;
                img->forced = false;
            }
        }
        imglist = SKINOFFSETTOPTR(skin_buffer, imglist->next);
    }

    /* Holding an %xd trusts the framebuffer to still have it. A full refresh
     * clears the viewport first; a pending region over it means an earlier
     * viewport drew there since the last flush; the status bar's images
     * can sit over the list, which repaints and flushes outside any pass;
     * and no_hold marks a viewport something else can draw over. */
    info.hold_images =
        !skin_viewport->no_hold
        && (refresh_type & SKIN_REFRESH_ALL) != SKIN_REFRESH_ALL
        && gwps != skin_get_gwps(CUSTOM_STATUSBAR, display->screen_type)
        && !skin_dirty_rect_intersects(display->screen_type,
                                       skin_viewport->vp.x, skin_viewport->vp.y,
                                       skin_viewport->vp.width,
                                       skin_viewport->vp.height);

    /* fix font ID's */
    if (skin_viewport->parsed_fontid == 1)
        skin_viewport->vp.font = display->getuifont();

    while (line)
    {
        linebuf[0] = '\0';
        info.no_line_break = false;
        info.line_scrolls = false;
        info.force_redraw = false;
        info.pending_aa = NULL;
        info.pending_aa_item = NULL;
        skin_viewport->fgbg_changed = false;
        if (info.line_desc.style&STYLE_GRADIENT)
        {
            if (++info.line_desc.line > info.line_desc.nlines)
                info.line_desc.style = STYLE_DEFAULT;
        }
        info.cur_align_start = info.buf;
        align->left = info.buf;
        align->center = NULL;
        align->right = NULL;

        if (line->type == LINE_ALTERNATOR)
            func = skin_render_alternator;
        else if (line->type == LINE)
            func = skin_render_line;

        needs_update = func(line, &info);
        if (skin_viewport->fgbg_changed)
        {
            /* if fg/bg changed due to a conditional tag the colors
             * need to be set (2bit displays requires set_{fore,back}ground
             * for this. the rest of the viewport needs to be redrawn
             * to get the new colors */
            display->set_foreground(skin_viewport->vp.fg_pattern);
            display->set_background(skin_viewport->vp.bg_pattern);
            if (needs_update)
                update_all = true;
        }
        /* only update if the line needs to be, and there is something to
         * write. A %VB line with no text is not cleared: its strip would wipe
         * what the lines above it drew into the layer, and the layer needs
         * none -- a full pass clears the viewport first, and a branch
         * changed in a partial one repaints in full (backdrop_flipped). */
        if (refresh_type && (needs_update || update_all)
            && !(skin_viewport->output_to_backdrop_buffer
                 && !linebuf[0] && !(align->center && *align->center)
                 && !(align->right && *align->right)))
        {
            if (info.force_redraw)
            {
                int h = display->getcharheight();
                display->scroll_stop_viewport_rect(&skin_viewport->vp,
                    0, info.line_number*h, skin_viewport->vp.width, h);
            }
            write_line(display, align, info.line_number,
                    info.line_scrolls, &info.line_desc);
            info.drew = true;
        }
        /* Blit deferred list album art now, after write_line()'s background
         * clear, so the cover's top row isn't wiped (see pending_aa). */
        if (info.pending_aa)
            draw_pending_aa(display, &skin_viewport->vp, &info);
        if (!info.no_line_break)
            info.line_number++;
        line = SKINOFFSETTOPTR(skin_buffer, line->next);
    }
    /* Nothing touched the viewport, so the held images are still on it */
    if (info.hold_images && !info.drew && !info.redraw_images)
    {
        imglist = SKINOFFSETTOPTR(skin_buffer, gwps->data->images);
        while (imglist)
        {
            struct wps_token *token = SKINOFFSETTOPTR(skin_buffer, imglist->token);
            struct gui_img *img = token ? (struct gui_img *)
                SKINOFFSETTOPTR(skin_buffer, token->value.data) : NULL;
            if (img && !img->forced)
                img->display = -1;
            imglist = SKINOFFSETTOPTR(skin_buffer, imglist->next);
        }
    }
    wps_display_images(gwps, &skin_viewport->vp);

    flush_pending_blends(display, skin_viewport, &info);
    return info.drew;
}

/* ---- the backdrop layer kept ---------------------------------------------
 *
 * A %VB viewport draws into the backdrop buffer, and the buffer keeps what it
 * drew. A full refresh redraws it all the same -- the bar's panels and cover
 * are most of what a bar render costs -- though usually nothing in it has
 * changed. So a %VB viewport is first run against a screen that draws
 * nothing and instead hashes every call it is given, with the viewport's
 * colours, draw mode and font at each one, and the state of every cover the
 * skin has, whose pixels change behind a pointer that does not. A match with
 * the last pass that drew, while the buffer still holds that pass, is the
 * same pixels, and the viewport is left as it is.
 *
 * Anything that keeps state of its own across a pass -- an alternator, a
 * %wt, a meter, a variable set, a viewport shown or hidden, a cover read
 * from the list's cache -- would be stepped twice by that, so a viewport
 * holding one is never kept and draws as it always did. When the real pass
 * does follow, the conditionals are put back first, so it sees the branch
 * changes the run in front of it already took. */

#define VB_MAX_CONDS 48

struct vb_walk
{
    struct conditional *cond[VB_MAX_CONDS];
    int last[VB_MAX_CONDS];
    int n;
    bool unkeepable;
};

static void vb_walk_line(struct skin_element *line, struct vb_walk *w);

static void vb_walk_element(struct skin_element *e, struct vb_walk *w)
{
    struct conditional *c;

    switch (e->type)
    {
        case TAG:
            switch (e->tag->type)
            {
                case SKIN_TOKEN_VIEWPORT_ENABLE:
                case SKIN_TOKEN_VAR_SET:
                case SKIN_TOKEN_PEAKMETER:
                case SKIN_TOKEN_PEAKMETER_LEFTBAR:
                case SKIN_TOKEN_PEAKMETER_RIGHTBAR:
                case SKIN_TOKEN_SPECTRUM_BARS:
                case SKIN_TOKEN_TEXT_BOX:
                case SKIN_TOKEN_VIEWPORT_CUSTOMLIST:
                case SKIN_TOKEN_DRAW_INBUILTBAR:
                case SKIN_TOKEN_LIST_ITEM_ALBUMART:
                case SKIN_TOKEN_LIST_HEADER:
                case SKIN_TOKEN_SUBLINE_SCROLL:
                    w->unkeepable = true;
                    break;
                default:
                    break;
            }
            break;
        case CONDITIONAL:
            c = SKINOFFSETTOPTR(skin_buffer, e->data);
            if (c && w->n < VB_MAX_CONDS)
            {
                w->cond[w->n] = c;
                w->last[w->n++] = c->last_value;
            }
            else if (c)
                w->unkeepable = true;
            for (int i = 0; i < e->children_count; i++)
                vb_walk_line(get_child(e->children, i), w);
            break;
        default:
            break;
    }
}

/* One line as skin_render_line() walks it: its elements, and the branch
 * lines of its conditionals */
static void vb_walk_line(struct skin_element *line, struct vb_walk *w)
{
    if (!line)
        return;
    if (line->type == LINE_ALTERNATOR)
    {
        w->unkeepable = true;
        return;
    }
    if (line->children_count == 0)
        return;
    for (struct skin_element *e = get_child(line->children, 0); e;
         e = SKINOFFSETTOPTR(skin_buffer, e->next))
        vb_walk_element(e, w);
}

static void vb_walk_viewport(struct skin_element *viewport, struct vb_walk *w)
{
    w->n = 0;
    w->unkeepable = false;
    if (!viewport->children_count)
        return;
    for (struct skin_element *line = get_child(viewport->children, 0); line;
         line = SKINOFFSETTOPTR(skin_buffer, line->next))
        vb_walk_line(line, w);
}

static void vb_restore(const struct vb_walk *w)
{
    for (int i = 0; i < w->n; i++)
        w->cond[i]->last_value = w->last[i];
}

static uint32_t vb_hash;
static bool vb_unhashable;
static struct screen *vb_real;
static struct screen vb_screen;
/* The skin whose %VB viewports drew into the buffer last, and the buffer's
 * generation then: another skin's draw there, or the buffer being loaded
 * afresh, leaves nothing to keep */
static const struct wps_data *vb_writer;
static unsigned vb_writer_gen;

#define VB_MIX(v)  (vb_hash = (vb_hash ^ (uint32_t)(uintptr_t)(v)) * 16777619u)

static void vb_call(int op, int x, int y, int w, int h)
{
    const struct viewport *vp = *vb_real->current_viewport;

    VB_MIX(op); VB_MIX(x); VB_MIX(y); VB_MIX(w); VB_MIX(h);
    VB_MIX(vp->fg_pattern); VB_MIX(vp->bg_pattern);
    VB_MIX(vp->drawmode); VB_MIX(vp->font);
}

static void vb_mix_str(const unsigned char *s)
{
    while (s && *s)
        VB_MIX(*s++);
    VB_MIX(0x100);
}

static void vb_mix_bm(const struct bitmap *bm)
{
    VB_MIX(bm->data); VB_MIX(bm->width); VB_MIX(bm->height);
    VB_MIX(bm->format);
}

static void vb_fillrect(int x, int y, int w, int h) { vb_call(1, x, y, w, h); }
static void vb_drawrect(int x, int y, int w, int h) { vb_call(2, x, y, w, h); }
static void vb_fill_viewport(void) { vb_call(3, 0, 0, 0, 0); }
static void vb_draw_border_viewport(void) { vb_call(4, 0, 0, 0, 0); }
static void vb_clear_viewport(void) { vb_call(5, 0, 0, 0, 0); }
static void vb_clear_display(void) { vb_call(6, 0, 0, 0, 0); }
static void vb_drawpixel(int x, int y) { vb_call(7, x, y, 0, 0); }
static void vb_drawline(int x1, int y1, int x2, int y2)
{
    vb_call(8, x1, y1, x2, y2);
}
static void vb_vline(int x, int y1, int y2) { vb_call(9, x, y1, y2, 0); }
static void vb_hline(int x1, int x2, int y) { vb_call(10, x1, x2, y, 0); }
static void vb_blendrect(int x, int y, int w, int h, unsigned opacity)
{
    vb_call(11, x, y, w, h);
    VB_MIX(opacity);
}
static void vb_mono_bitmap(const unsigned char *src, int x, int y, int w,
                           int h)
{
    vb_call(12, x, y, w, h);
    VB_MIX(src);
}
static void vb_mono_bitmap_part(const unsigned char *src, int sx, int sy,
                                int stride, int x, int y, int w, int h)
{
    vb_call(13, x, y, w, h);
    VB_MIX(src); VB_MIX(sx); VB_MIX(sy); VB_MIX(stride);
}
static void vb_bitmap(const void *src, int x, int y, int w, int h)
{
    vb_call(14, x, y, w, h);
    VB_MIX(src);
}
static void vb_bitmap_part(const void *src, int sx, int sy, int stride,
                           int x, int y, int w, int h)
{
    vb_call(15, x, y, w, h);
    VB_MIX(src); VB_MIX(sx); VB_MIX(sy); VB_MIX(stride);
}
static void vb_transparent_bitmap(const void *src, int x, int y, int w, int h)
{
    vb_call(16, x, y, w, h);
    VB_MIX(src);
}
static void vb_transparent_bitmap_part(const void *src, int sx, int sy,
                                       int stride, int x, int y, int w, int h)
{
    vb_call(17, x, y, w, h);
    VB_MIX(src); VB_MIX(sx); VB_MIX(sy); VB_MIX(stride);
}
static void vb_bmp(const struct bitmap *bm, int x, int y)
{
    vb_call(18, x, y, 0, 0);
    vb_mix_bm(bm);
}
static void vb_bmp_part(const struct bitmap *bm, int sx, int sy, int x, int y,
                        int w, int h)
{
    vb_call(19, x, y, w, h);
    VB_MIX(sx); VB_MIX(sy);
    vb_mix_bm(bm);
}
static void vb_alpha_bitmap_part(const unsigned char *src, int sx, int sy,
                                 int stride, int x, int y, int w, int h)
{
    vb_call(20, x, y, w, h);
    VB_MIX(src); VB_MIX(sx); VB_MIX(sy); VB_MIX(stride);
}
static void vb_alpha_bitmap_part_img(const fb_data *image,
                                     const unsigned char *alpha, int sx,
                                     int sy, int x, int y, int w, int h,
                                     int stride_image, int stride_alpha)
{
    vb_call(21, x, y, w, h);
    VB_MIX(image); VB_MIX(alpha); VB_MIX(sx); VB_MIX(sy);
    VB_MIX(stride_image); VB_MIX(stride_alpha);
}
static void vb_gradient_fillrect(int x, int y, int w, int h, unsigned start,
                                 unsigned end)
{
    vb_call(22, x, y, w, h);
    VB_MIX(start); VB_MIX(end);
}
static void vb_gradient_fillrect_part(int x, int y, int w, int h,
                                      unsigned start, unsigned end,
                                      int src_height, int row_skip)
{
    vb_call(23, x, y, w, h);
    VB_MIX(start); VB_MIX(end); VB_MIX(src_height); VB_MIX(row_skip);
}
static void vb_nine_segment_bmp(const struct bitmap *bm, int x, int y, int w,
                                int h)
{
    vb_call(24, x, y, w, h);
    vb_mix_bm(bm);
}
static void vb_putsxy(int x, int y, const unsigned char *str)
{
    vb_call(25, x, y, 0, 0);
    vb_mix_str(str);
}
static void vb_puts(int x, int y, const unsigned char *str)
{
    vb_call(26, x, y, 0, 0);
    vb_mix_str(str);
}
static bool vb_puts_scroll(int x, int y, const unsigned char *str)
{
    vb_call(27, x, y, 0, 0);
    vb_mix_str(str);
    return false;
}
static bool vb_putsxy_scroll_func(int x, int y, const unsigned char *str,
                                  void (*scroll_func)(struct scrollinfo *),
                                  void *data, int x_offset)
{
    (void)x; (void)y; (void)str; (void)scroll_func; (void)data;
    (void)x_offset;
    vb_unhashable = true;
    return false;
}
static void vb_putsf(int x, int y, const unsigned char *fmt, ...)
{
    (void)x; (void)y; (void)fmt;
    vb_unhashable = true;
}
static void vb_putsxyf(int x, int y, const unsigned char *fmt, ...)
{
    (void)x; (void)y; (void)fmt;
    vb_unhashable = true;
}

/* put_line()'s arguments, read as line.c reads its format: a '$' before
 * another is plain text, and otherwise starts a code -- $t a string, $* a
 * number for the code after it, $i and $I an icon, digits a number in
 * place */
static void vb_put_line(int x, int y, struct line_desc *line,
                        const char *fmt, ...)
{
    va_list ap;

    vb_call(28, x, y, 0, 0);
    VB_MIX(line->height); VB_MIX(line->nlines); VB_MIX(line->line);
    VB_MIX(line->text_color); VB_MIX(line->line_color);
    VB_MIX(line->line_end_color); VB_MIX(line->shadow_color);
    VB_MIX(line->shadow_x); VB_MIX(line->shadow_y);
    VB_MIX(line->shadow_blur); VB_MIX(line->shadow_opacity);
    VB_MIX(line->style); VB_MIX(line->scroll); VB_MIX(line->separator_height);
    va_start(ap, fmt);
    for (const char *f = fmt; *f; f++)
    {
        VB_MIX(*f);
        if (*f != '$' || f[1] == '$')
            continue;
        while (*++f)
        {
            VB_MIX(*f);
            if (*f == '*' || *f == 'i' || *f == 'I')
                VB_MIX(va_arg(ap, int));
            else if (*f == 't')
                vb_mix_str((const unsigned char *)va_arg(ap, const char *));
            else if (*f >= '0' && *f <= '9')
                continue;
            else if (*f != 's' && *f != 'S')
                vb_unhashable = true;
            if (*f != '*')
                break;
        }
        if (!*f)
            break;
    }
    va_end(ap);
}
static void vb_no_update(void) {}
static void vb_no_update_rect(int x, int y, int w, int h)
{
    (void)x; (void)y; (void)w; (void)h;
}
static void vb_scroll_step(int pixels) { (void)pixels; }
static bool vb_backdrop_load(const char *filename, char *buffer)
{
    (void)filename; (void)buffer;
    vb_unhashable = true;
    return false;
}
static void vb_backdrop_show(char *buffer)
{
    (void)buffer;
    vb_unhashable = true;
}

/* The screen a %VB viewport is run against to be hashed: the real one for
 * everything that only measures or sets state, the above for everything
 * that would put a pixel anywhere */
static void vb_screen_from(const struct screen *real)
{
    vb_screen = *real;
    vb_screen.mono_bitmap = vb_mono_bitmap;
    vb_screen.mono_bitmap_part = vb_mono_bitmap_part;
    vb_screen.bitmap = vb_bitmap;
    vb_screen.bitmap_part = vb_bitmap_part;
    vb_screen.transparent_bitmap = vb_transparent_bitmap;
    vb_screen.transparent_bitmap_part = vb_transparent_bitmap_part;
    vb_screen.bmp = vb_bmp;
    vb_screen.bmp_part = vb_bmp_part;
    vb_screen.update_rect = vb_no_update_rect;
    vb_screen.update_viewport_rect = vb_no_update_rect;
    vb_screen.fillrect = vb_fillrect;
    vb_screen.drawrect = vb_drawrect;
    vb_screen.fill_viewport = vb_fill_viewport;
    vb_screen.draw_border_viewport = vb_draw_border_viewport;
    vb_screen.drawpixel = vb_drawpixel;
    vb_screen.drawline = vb_drawline;
    vb_screen.vline = vb_vline;
    vb_screen.hline = vb_hline;
    vb_screen.putsxy = vb_putsxy;
    vb_screen.puts = vb_puts;
    vb_screen.putsf = vb_putsf;
    vb_screen.putsxyf = vb_putsxyf;
    vb_screen.puts_scroll = vb_puts_scroll;
    vb_screen.putsxy_scroll_func = vb_putsxy_scroll_func;
    vb_screen.clear_display = vb_clear_display;
    vb_screen.clear_viewport = vb_clear_viewport;
    vb_screen.scroll_step = vb_scroll_step;
    vb_screen.update = vb_no_update;
    vb_screen.update_viewport = vb_no_update;
    vb_screen.backdrop_load = vb_backdrop_load;
    vb_screen.backdrop_show = vb_backdrop_show;
    vb_screen.blendrect = vb_blendrect;
    vb_screen.alpha_bitmap_part = vb_alpha_bitmap_part;
    vb_screen.alpha_bitmap_part_img = vb_alpha_bitmap_part_img;
    vb_screen.gradient_fillrect = vb_gradient_fillrect;
    vb_screen.gradient_fillrect_part = vb_gradient_fillrect_part;
    vb_screen.nine_segment_bmp = vb_nine_segment_bmp;
    vb_screen.put_line = vb_put_line;
}

/* What a full refresh of this %VB viewport would draw, as a hash; 0 for a
 * viewport that cannot be kept. Runs the viewport, so its conditionals have
 * moved on: w holds where they were. */
static uint32_t vb_key(struct gui_wps *gwps, struct skin_element *viewport,
                       struct skin_viewport *svp, unsigned refresh_mode,
                       struct vb_walk *w)
{
    struct wps_data *data = gwps->data;
    struct skin_token_list *node;

    vb_walk_viewport(viewport, w);
    if (svp->vb_unkeepable || w->unkeepable)
    {
        svp->vb_unkeepable = true;
        return 0;
    }

    vb_real = gwps->display;
    vb_screen_from(vb_real);
    vb_hash = 2166136261u;
    vb_unhashable = false;
    VB_MIX(svp); VB_MIX(data->backdrop_id);
    VB_MIX(svp->vp.x); VB_MIX(svp->vp.y);
    VB_MIX(svp->vp.width); VB_MIX(svp->vp.height);

    gwps->display = &vb_screen;
    vb_screen.clear_viewport();
    if (viewport->children_count)
        skin_render_viewport(get_child(viewport->children, 0), gwps, svp,
                             refresh_mode);
    gwps->display = vb_real;

    for (node = SKINOFFSETTOPTR(skin_buffer, data->albumart); node;
         node = SKINOFFSETTOPTR(skin_buffer, node->next))
    {
        struct skin_albumart *aa = skin_albumart_of(skin_buffer, node);
        int handle;

        if (!aa)
            continue;
        handle = playback_current_aa_hid(aa->slot);
        VB_MIX(handle);
        VB_MIX(handle >= 0 ? skin_albumart_gen(handle) : 0);
        VB_MIX(aa->filtered_art); VB_MIX(aa->filtered_gen);
        VB_MIX(aa->filtered_width); VB_MIX(aa->filtered_height);
    }
    if (vb_unhashable)
        return 0;
    return vb_hash ? vb_hash : 1;
}

/* The WPS's full-screen clear copies the backdrop, so it has to wait for the
 * %VB viewports ahead of it to redraw the buffer. Trap: the .sbs shares that
 * buffer (backdrops are matched by name) and draws into it while the WPS is
 * away, so clearing first puts the .sbs's layer on the WPS. ground_bg is
 * the skin's background as parsed. Trap: never resolve the default
 * viewport's bg_pattern instead -- it can already hold a resolved colour,
 * which resolving turns a second time. */
static void clear_wps_screen(struct screen *display, unsigned ground_bg)
{
    display->set_viewport_ex(NULL, 0);
    unsigned saved_bg = display->get_background();
    display->set_background(dynamic_colors_resolve(ground_bg));
    display->clear_viewport();
    display->set_background(saved_bg);
}

/* ---- %Vk stacks -----------------------------------------------------------
 *
 * Laid out when the render reaches a stack's first member, so the %Vd that
 * show or hide its members must come earlier in the skin. Only whether a
 * member is on show is weighed, never what it holds: a skin that wants a row
 * to close up when it is empty hides it. When anything moves, every member
 * that drew last pass is cleared where it stood and all of them draw in full,
 * so the clears land before any member's new pixels. */

static bool stack_shown(const struct skin_viewport *vp)
{
    return !(vp->hidden_flags & (VP_DRAW_HIDDEN | VP_NEVER_VISIBLE));
}

static void stack_layout(struct screen *display, struct skin_element *from)
{
    struct skin_viewport *first = SKINOFFSETTOPTR(skin_buffer, from->data);
    struct skin_viewport *m[SKIN_STACK_MAX];
    int off[SKIN_STACK_MAX];
    int n = 0, i, j, total = 0;
    struct skin_element *el;

    for (el = from; el && n < SKIN_STACK_MAX;
         el = SKINOFFSETTOPTR(skin_buffer, el->next))
    {
        struct skin_viewport *vp = SKINOFFSETTOPTR(skin_buffer, el->data);
        if (vp && skin_vp_same_stack(vp, first))
            m[n++] = vp;
    }
    /* by declared y; insertion keeps file order within a row */
    for (i = 1; i < n; i++)
    {
        struct skin_viewport *v = m[i];
        for (j = i; j > 0 && m[j - 1]->stack_decl_y > v->stack_decl_y; j--)
            m[j] = m[j - 1];
        m[j] = v;
    }
    for (i = 0; i < n; i = j)
    {
        int h = 0;
        for (j = i; j < n && m[j]->stack_decl_y == m[i]->stack_decl_y; j++)
        {
            off[j] = total;
            if (stack_shown(m[j]) && m[j]->vp.height > h)
                h = m[j]->vp.height;
        }
        total += h;
    }

    int y = first->stack_top;
    if (total < first->stack_height)
    {
        if (first->stack_align == 'c')
            y += (first->stack_height - total) / 2;
        else if (first->stack_align == 'b')
            y += first->stack_height - total;
    }

    for (i = 0; i < n; i++)
        if (stack_shown(m[i]) && m[i]->vp.y != y + off[i])
            break;
    if (i == n)
        return;

    for (i = 0; i < n; i++)
    {
        /* On show and not appearing: it drew last pass, where it stands */
        if (stack_shown(m[i]) && !(m[i]->hidden_flags & VP_DRAW_WASHIDDEN))
        {
            display->scroll_stop_viewport(&m[i]->vp);
            display->set_viewport_ex(&m[i]->vp, VP_FLAG_VP_SET_CLEAN);
            m[i]->vp.bg_pattern = dynamic_colors_resolve(m[i]->dc_orig_bg);
            display->clear_viewport();
            skin_mark_dirty_rect(display->screen_type, m[i]->vp.x,
                                 m[i]->vp.y, m[i]->vp.width,
                                 m[i]->vp.height);
        }
    }
    for (i = 0; i < n; i++)
    {
        m[i]->vp.y = y + off[i];
        m[i]->stack_moved = stack_shown(m[i]);
    }
}

void skin_render(struct gui_wps *gwps, unsigned refresh_mode)
{
    const int vp_is_appearing = (VP_DRAW_WASHIDDEN|VP_DRAW_HIDEABLE);
    struct wps_data *data = gwps->data;
    struct screen *display = gwps->display;

    struct skin_element* viewport;
    struct skin_viewport* skin_viewport;
    char *label;

    int old_refresh_mode = refresh_mode;
    backdrop_flipped = false;
    skin_buffer = get_skin_buffer(gwps->data);
    /* No buffer means the skin is unloaded -- settings_apply_skins() frees
     * every skin before reloading, and `tree` still holds its offset until
     * gui_skin_reset() runs in the next loop. Without this the offsets below
     * resolve against a NULL base, which SKINOFFSETTOPTR turns into the raw
     * offset rather than NULL, so the `if (!viewport)` guards pass and the
     * dereference lands near address zero. That traps on the simulator and,
     * on the player, quietly reads mapped memory instead. */
    if (!skin_buffer)
        return;

    /* The ground between the viewports, as the skin's default viewport was
     * parsed: an original, so it can be resolved (see clear_wps_screen()). */
    unsigned ground_bg = global_settings.bg_color;
    viewport = SKINOFFSETTOPTR(skin_buffer, data->tree);
    skin_viewport = viewport ?
                    SKINOFFSETTOPTR(skin_buffer, viewport->data) : NULL;
    if (skin_viewport)
        ground_bg = skin_viewport->dc_orig_bg;

    /* Framebuffer is likely dirty */
    bool screen_clear_owed = false;
    if ((refresh_mode&SKIN_REFRESH_ALL) == SKIN_REFRESH_ALL)
    {
        /* A full refresh repaints the ground between the viewports as well as
         * the viewports themselves, so there is nothing a bounding box could
         * save here. Partial refreshes are where it pays, and they take the
         * per-viewport path at the bottom of the loop. */
        skin_mark_dirty(display->screen_type);
        /* should already be the default buffer */
        struct viewport * first_vp = display->set_viewport_ex(NULL, 0);
        if (whole_screen_activity())
        {
            bool dirty = (first_vp->flags & VP_FLAG_VP_SET_CLEAN)
                          == VP_FLAG_VP_DIRTY;
            /* The tuner's .fms stands in for the WPS skin */
            bool is_wps = gwps == skin_get_gwps(WPS, display->screen_type)
                || gwps == skin_get_gwps_loaded(FM_SCREEN,
                                                display->screen_type);
            /* A %VB skin always owes it: gwps_enter_wps()'s clear_display()
             * marks the screen clean, but what it copied was the .sbs's
             * layer, and whatever no foreground viewport covers keeps it.
             * Only the WPS skin clears, for that and for a palette's new
             * background alike: a %we bar clearing here blanks the WPS
             * under it, which then repaints only its changing lines. Trap:
             * the bar must not even ask about the palette's clear -- the
             * flag is taken once, and the WPS needs it. */
            screen_clear_owed = dirty
                || (is_wps
                    && (data->use_extra_framebuffer
                        || dynamic_colors_resolve(ground_bg) != ground_bg
                        || dynamic_colors_screen_clear_needed()));
            /* The clear takes a %we bar's static lines with it, such as its
             * screen label, so the bar owes a full pass of its own. */
            if (is_wps && screen_clear_owed)
                skin_request_full_update(CUSTOM_STATUSBAR);
        }
        screen_clear_owed |= flip_clear_owed;
    }
    flip_clear_owed = false;

    viewport = SKINOFFSETTOPTR(skin_buffer, data->tree);
    if (!viewport) return;
    skin_viewport = SKINOFFSETTOPTR(skin_buffer, viewport->data);
    if (!skin_viewport) return;
    label = SKINOFFSETTOPTR(skin_buffer, skin_viewport->label);
    if (skin_viewport->label == VP_DEFAULT_LABEL)
        label = VP_DEFAULT_LABEL_STRING;
    if (label && SKINOFFSETTOPTR(skin_buffer, viewport->next) &&
        !strcmp(label,VP_DEFAULT_LABEL_STRING))
        refresh_mode = 0;

    /* The backdrop layer can be kept while this skin drew it last and none of
     * its %VB viewports is hidden, whose old pixels a redraw would clear.
     * Once one viewport there redraws, the rest after it do, since they may
     * overlap it. */
    bool vb_keep = vb_writer == data
                   && vb_writer_gen == skin_backdrop_generation();
    for (viewport = SKINOFFSETTOPTR(skin_buffer, data->tree);
         viewport && vb_keep;
         viewport = SKINOFFSETTOPTR(skin_buffer, viewport->next))
    {
        skin_viewport = SKINOFFSETTOPTR(skin_buffer, viewport->data);
        if (skin_viewport && skin_viewport->output_to_backdrop_buffer
            && (skin_viewport->hidden_flags & VP_DRAW_HIDDEN))
            vb_keep = false;
    }

    bool art_checks_done = false;
    /* Taken and cleared before the pass, not after it: sb_busy_tick() sets
     * it from the tick, and a request landing mid-pass is then kept for the
     * next one rather than wiped. */
    bool busy_redraw = data->busy_redraw;
    data->busy_redraw = false;
    /* Every scrolling %wt on show draws in this pass and says again whether
     * it is still moving; one that is hidden now should not keep the WPS
     * awake. */
    if (old_refresh_mode & (SKIN_REFRESH_DYNAMIC | SKIN_REFRESH_SCROLL))
        data->textbox_moving = false;

    full_refresh = (old_refresh_mode&SKIN_REFRESH_ALL) == SKIN_REFRESH_ALL;
    for (viewport = SKINOFFSETTOPTR(skin_buffer, data->tree);
         viewport;
         viewport = SKINOFFSETTOPTR(skin_buffer, viewport->next))
    {

        /* SETUP */
        skin_viewport = SKINOFFSETTOPTR(skin_buffer, viewport->data);
        if (!skin_viewport) continue;

        /* A SCROLL-only pass is a scrolling %wt's next step. Nothing else
         * moves on it -- the scroll engine moves %s lines itself -- so the
         * rest of the skin is not evaluated at the scroll speed. */
        if (old_refresh_mode == SKIN_REFRESH_SCROLL
            && !skin_viewport->has_scroll_textbox)
        {
            refresh_mode = old_refresh_mode;
            continue;
        }

        /* The two once-per-art-change jobs, run once per render pass. The
         * filter goes second and must stay there: it rewrites the art in
         * place, and the palette has to come from the unfiltered image.
         *
         * Every %Cl is filtered -- each has its own chain -- but only the
         * first sources the palette. There is one palette for the whole UI,
         * so a later %Cl asking for a second one could only fight the first. */
        if (!art_checks_done)
        {
            struct skin_token_list *node =
                    SKINOFFSETTOPTR(skin_buffer, data->albumart);
            struct skin_albumart *first = skin_albumart_of(skin_buffer, node);

            dynamic_colors_check_extraction(first ? first->slot : -1);

            while (node)
            {
                struct skin_albumart *aa = skin_albumart_of(skin_buffer, node);
                if (aa)
                    skin_albumart_filter(aa->slot, aa);
                node = SKINOFFSETTOPTR(skin_buffer, node->next);
            }

            art_checks_done = true;
        }

        unsigned vp_refresh_mode = refresh_mode;
        if (skin_viewport->output_to_backdrop_buffer)
        {
            skin_backdrop_set_buffer(data->backdrop_id, skin_viewport);
            skin_backdrop_show(-1);
        }
        else
        {
            skin_backdrop_set_buffer(-1, skin_viewport);
            skin_backdrop_show(data->backdrop_id);
            /* A skipped default viewport has refresh_mode 0 and draws
             * nothing, so it does not count as the first foreground one. */
            if (screen_clear_owed && refresh_mode)
            {
                clear_wps_screen(display, ground_bg);
                screen_clear_owed = false;
            }
        }

        if (skin_viewport->stack_first)
            stack_layout(display, viewport);

        /* dont redraw the viewport if its disabled */
        if (skin_viewport->hidden_flags&VP_NEVER_VISIBLE)
        {   /* don't draw anything into this one */
            vp_refresh_mode = 0;
        }
        else if ((skin_viewport->hidden_flags&VP_DRAW_HIDDEN))
        {
            skin_viewport->hidden_flags |= VP_DRAW_WASHIDDEN;
            continue;
        }
        else if ((skin_viewport->hidden_flags & vp_is_appearing) == vp_is_appearing)
        {
            vp_refresh_mode = SKIN_REFRESH_ALL;
            skin_viewport->hidden_flags = VP_DRAW_HIDEABLE;
            if (skin_viewport->output_to_backdrop_buffer)
                backdrop_flipped = true;
        }
        else if (busy_redraw && skin_viewport->has_busy_tag
                 && vp_refresh_mode)
        {
            vp_refresh_mode = SKIN_REFRESH_ALL;
            if (skin_viewport->output_to_backdrop_buffer)
                backdrop_flipped = true;
        }
        if (skin_viewport->stack_moved)
        {
            skin_viewport->stack_moved = false;
            if (vp_refresh_mode)
                vp_refresh_mode = SKIN_REFRESH_ALL;
        }

        display->set_viewport_ex(&skin_viewport->vp, VP_FLAG_VP_SET_CLEAN);

        /* Dynamic colors: resolve from stored originals (not current vp values).
         * Colors stay in the viewport permanently so the scroll engine
         * reads the correct resolved colors (no save/restore). */
        skin_viewport->vp.fg_pattern =
            dynamic_colors_resolve(skin_viewport->dc_orig_fg);
        skin_viewport->vp.bg_pattern =
            dynamic_colors_resolve(skin_viewport->dc_orig_bg);
        display->set_foreground(skin_viewport->vp.fg_pattern);
        display->set_background(skin_viewport->vp.bg_pattern);

        bool drew = false;
        bool kept = false;
        bool full = (vp_refresh_mode&SKIN_REFRESH_ALL) == SKIN_REFRESH_ALL;
        if (skin_viewport->output_to_backdrop_buffer && full)
        {
            /* Static, as vb_screen is: about 400 B, off a frame that
             * skin_render_viewport()'s recursion sits under */
            static struct vb_walk w;
            uint32_t key = vb_key(gwps, viewport, skin_viewport,
                                  vp_refresh_mode, &w);

            kept = vb_keep && key && key == skin_viewport->vb_key;
            if (!kept)
            {
                vb_restore(&w);
                skin_viewport->vb_key = key;
            }
        }
        if (kept)
            drew = true;
        else
        {
            if (full)
            {
                display->clear_viewport();
                drew = true;
            }
            /* render */
            if (viewport->children_count)
                drew |= skin_render_viewport(get_child(viewport->children, 0),
                                             gwps, skin_viewport,
                                             vp_refresh_mode);
            if (skin_viewport->output_to_backdrop_buffer && drew)
            {
                vb_keep = false;
                vb_writer = data;
                vb_writer_gen = skin_backdrop_generation();
                if (!full)
                    skin_viewport->vb_key = 0;
            }
        }

        /* Backdrop viewports are marked too, though what they draw lands in
         * the backdrop buffer rather than on screen: the region is the same
         * one their foreground twin occupies, so the flush is owed anyway,
         * and guessing otherwise would risk holding back a real change. */
        if (drew)
            skin_mark_dirty_rect(display->screen_type,
                                 skin_viewport->vp.x, skin_viewport->vp.y,
                                 skin_viewport->vp.width,
                                 skin_viewport->vp.height);

        refresh_mode = old_refresh_mode;
    }
    full_refresh = false;
    skin_backdrop_set_buffer(-1, skin_viewport);
    skin_backdrop_show(data->backdrop_id);
    if (screen_clear_owed)
        clear_wps_screen(display, ground_bg);

    if (backdrop_flipped && !flip_repainting)
    {
        /* A changed backdrop shows only where something clears to it. The
         * WPS's full pass clears the ground between its viewports; nothing
         * else does, so elsewhere the repaint is told to. */
        flip_clear_owed = !whole_screen_activity();
        if (flip_clear_owed
            || (old_refresh_mode&SKIN_REFRESH_ALL) != SKIN_REFRESH_ALL)
        {
            flip_repainting = true;
            skin_render(gwps, SKIN_REFRESH_ALL);
            flip_repainting = false;
            return;
        }
    }

    if (((refresh_mode&SKIN_REFRESH_ALL) == SKIN_REFRESH_ALL))
    {
        /* If this is the UI viewport then let the UI know
         * to redraw itself */
        send_event(GUI_EVENT_NEED_UI_UPDATE, NULL);
    }
    /* Restore the default viewport. The screen is deliberately NOT updated
     * here -- skin_update() marks it dirty and the flush happens once, at the
     * end of the action, rather than mid-frame for every skin that renders. */
    display->set_viewport_ex(NULL, VP_FLAG_VP_SET_CLEAN);
}

static __attribute__((noinline))
void skin_render_playlistviewer(struct playlistviewer* viewer,
                                struct gui_wps *gwps,
                                struct skin_viewport* skin_viewport,
                                unsigned long refresh_type)
{
    struct screen *display = gwps->display;
    char linebuf[MAX_LINE];
    skin_render_func func = skin_render_line;
    struct skin_element* line;
    struct skin_draw_info info = {
        .gwps = gwps,
        .buf = linebuf,
        .buf_size = sizeof(linebuf),
        .line_number = 0,
        .no_line_break = false,
        .line_scrolls = false,
        .refresh_type = refresh_type,
        .skin_vp = skin_viewport,
        .offset = viewer->start_offset,
        .line_desc = LINE_DESC_DEFINIT,
    };

    struct align_pos * align = &info.align;
    bool needs_update;
    int cur_pos, start_item, max;
    int nb_lines = viewport_get_nb_lines(&skin_viewport->vp);
    /* On the tuner the rows are the stations, from the one tuned, which the
     * preset tags wrap round; each is shown once */
    if (gwps == skin_get_gwps_loaded(FM_SCREEN, display->screen_type))
    {
        start_item = 0;
        max = MIN(nb_lines, stations_count());
    }
    else
    {
        struct wps_state *state = get_wps_state();
        struct cuesheet *cue = state->id3 ? state->id3->cuesheet : NULL;
        cur_pos = playlist_get_display_index();
        max = playlist_amount()+1;
        if (cue)
            max += cue->track_count;
        start_item = MAX(0, cur_pos + viewer->start_offset);
    }
    if (max-start_item > nb_lines)
        max = start_item + nb_lines;

    line = SKINOFFSETTOPTR(skin_buffer, viewer->line);
    skin_tokens_offset_memo(true);
    while (start_item < max)
    {
        linebuf[0] = '\0';
        info.no_line_break = false;
        info.line_scrolls = false;
        info.force_redraw = false;
        info.pending_aa = NULL;
        info.pending_aa_item = NULL;

        info.cur_align_start = info.buf;
        align->left = info.buf;
        align->center = NULL;
        align->right = NULL;


        if (line->type == LINE_ALTERNATOR)
            func = skin_render_alternator;
        else if (line->type == LINE)
            func = skin_render_line;

        needs_update = func(line, &info);

        /* only update if the line needs to be, and there is something to write */
        if (refresh_type && needs_update)
        {
            struct viewport *vp = &skin_viewport->vp;
            if (!info.force_redraw)
            {
                int h = display->getcharheight();
                display->scroll_stop_viewport_rect(vp,
                    0, info.line_number*h, vp->width, h);
            }
            write_line(display, align, info.line_number,
                    info.line_scrolls, &info.line_desc);
        }
        if (info.pending_aa)
            draw_pending_aa(display, &skin_viewport->vp, &info);
        info.line_number++;
        info.offset++;
        start_item++;
    }
    skin_tokens_offset_memo(false);

    flush_pending_blends(display, skin_viewport, &info);
}
