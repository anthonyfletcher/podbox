/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Build a Playlist: the screens that make a playlist from rules.
 *
 * A built-in screen, never skinned: drawn on the built-in screen palette in
 * the theme's UI font and its bold, with every value a word on the right of
 * its row. The lists are gui_synclists in plain mode, so the wheel, keys and
 * scrolling behave as in every other list; this file paints their rows and
 * the title line above them.
 *
 * The playlist being edited is one, held here; each screen edits it in
 * place, and only Save writes it.
 *
 * Parts, in order:
 *   - drawing: the palette, the title, a row
 *   - the list loop every screen shares
 *   - the number picker
 *   - the values list
 *   - the rules list, the rule menu and Add a Rule
 *   - options and save
 *   - entry points
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "button.h"
#include "font.h"
#include "file.h"
#include "dir.h"
#include "pathfuncs.h"
#include "string-extra.h"
#include "lang.h"
#include "input/action.h"
#include "settings/settings.h"
#include "system/shutdown.h"
#include "system/strutil.h"
#include "draw/viewport.h"
#include "draw/color.h"
#include "draw/grey_art.h"
#include "draw/line.h"
#include "skin/skin_albumart_color.h"
#include "widgets/list.h"
#include "widgets/choice_card.h"
#include "widgets/dialog.h"
#include "widgets/keyboard.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "screens/browse/browser.h"
#include "screens/browse/browser_disk.h"
#include "playlist/catalog.h"
#include "playlist/stations.h"
#include "playlist/builder.h"
#include "playlist/builder_screen.h"
#include "root_menu.h"

/* How a screen was left. Past LEAVE_BACK, every screen under it is left
 * too. */
enum leave
{
    LEAVE_IDLE = -1,            /* nothing happened: no redraw */
    LEAVE_STAY = 0,
    LEAVE_BACK,
    LEAVE_DONE,                 /* saved: out of the builder */
    LEAVE_ROOT,
    LEAVE_USB,
    LEAVE_WPS,
};

/* The playlist being edited, the name it is saved under and the file it
 * came from, if any */
static struct builder_playlist pl;
static char pl_name[BUILDER_NAME_MAX];
static char pl_file[MAX_PATH];
static bool dirty;

/** Drawing **/

static struct
{
    unsigned fg, bg, dim, shade, surface, line, sel_dim;
    int bold, font_h, pad, row_h, title_h;
} ui;

/* The whole screen, with the theme off */
static struct viewport screen_vp;

static void load_palette(void)
{
    struct screen_palette p;

    dynamic_colors_screen(&p);
    ui.bg = p.bg;
    ui.fg = p.fg;
    ui.dim = p.dim;
    ui.surface = p.surface;
    ui.shade = color_blend(ui.bg, p.accent, 70);
    ui.line = color_blend(ui.bg, ui.fg, 40);
    ui.sel_dim = color_blend(ui.shade, ui.fg, 170);
#ifdef HAVE_LCD_SHADOW_GREY
    /* Flat greys, or every fill and label is dithered */
    ui.bg = grey_exact(ui.bg);
    ui.fg = grey_exact_apart(ui.fg, ui.bg);
    ui.dim = grey_exact_apart(ui.dim, ui.bg);
    ui.shade = grey_exact_apart(ui.shade, ui.bg);
    ui.surface = ui.shade;
    ui.line = ui.dim;
    ui.sel_dim = ui.fg;
#endif
    ui.bold = font_get_ui_bold();
    if (ui.bold < 0)
        ui.bold = FONT_UI;
    ui.font_h = font_get(FONT_UI)->height;
    ui.pad = MAX(2, ui.font_h / 4);
    ui.row_h = ui.font_h + 2 * ui.pad;
    ui.title_h = ui.font_h + 2 * ui.pad + 1;
}

/* The title line: 'title' in bold on the left, 'right' on the right, sent
 * to the panel once */
static void draw_title(const char *title, const char *right)
{
    struct screen *d = &screens[SCREEN_MAIN];
    struct viewport vp = screen_vp, tvp, *last;
    int rw = 0, h, bold_h = font_get(ui.bold)->height;

    vp.height = ui.title_h;
    vp.fg_pattern = ui.fg;
    vp.bg_pattern = ui.bg;
    vp.font = FONT_UI;
    last = d->set_viewport(&vp);
    d->clear_viewport();
    if (right && *right)
    {
        int tw;

        d->getstringsize(right, &rw, &h);
        vp.font = ui.bold;
        d->getstringsize(title, &tw, &h);
        vp.font = FONT_UI;
        /* A count that does not fit beside the title is dropped */
        if (ui.pad * 8 + tw + rw > vp.width)
            right = NULL;
    }
    if (right && *right)
    {
        d->getstringsize(right, &rw, &h);
        d->set_foreground(ui.dim);
        d->putsxy(vp.width - ui.pad * 2 - rw, (ui.title_h - 1 - h) / 2,
                  right);
        rw += ui.pad * 2;
    }
    d->set_foreground(ui.line);
    d->hline(0, vp.width - 1, ui.title_h - 1);

    /* The title, clipped short of the count */
    tvp = vp;
    tvp.fg_pattern = ui.fg;
    tvp.width -= rw + ui.pad * 2;
    tvp.height = ui.title_h - 1;
    tvp.font = ui.bold;
    d->set_viewport(&tvp);
    d->putsxy(ui.pad * 2, (ui.title_h - 1 - bold_h) / 2, title);

    d->set_viewport(&vp);
    d->update_viewport();
    d->set_viewport(last);
}

/* Every screen's list */
struct plain
{
    const char *title;
    char right[32];             /* the title's right: a count */
    int count;
    int selected;
    int top;                    /* height of a header under the title */
    list_get_name *name;
    /* Optional: the row's value on the right; a word after its name in the
     * secondary colour; whether the value is bold */
    const char *(*value)(int i, void *data, char *buf, size_t len);
    const char *(*extra)(int i, void *data, char *buf, size_t len);
    bool (*value_bold)(int i, void *data);
    /* An action on row 'sel': a leave, LEAVE_STAY to stay */
    int (*action)(struct plain *p, int action, int sel);
    /* Optional: the count in the title, worked out again */
    void (*refresh)(struct plain *p);
    void (*draw_header)(struct plain *p);
    void *data;
    int editing;                /* the row whose value is being edited, plus
                                 * one; 0 for none */
};

static void draw_row(struct list_putlineinfo_t *li)
{
    static char vbuf[64], ebuf[24];
    struct plain *p = li->list->data;
    struct screen *d = li->display;
    struct viewport *vp = li->vp, tv;
    struct line_desc ld = *li->linedes;
    const char *value = NULL, *extra = NULL;
    bool sel = li->is_selected, bold = false;
    int tw, vw = 0, ew = 0, h, ty, font = vp->font;

    if (p->value)
        value = p->value(li->line, p, vbuf, sizeof(vbuf));
    if (p->extra)
        extra = p->extra(li->line, p, ebuf, sizeof(ebuf));
    d->getstringsize(li->dsp_text, &tw, &h);
    if (value && *value)
    {
        bold = (p->value_bold && p->value_bold(li->line, p))
               || li->line + 1 == p->editing;
        vp->font = bold ? ui.bold : font;
        d->getstringsize(value, &vw, &h);
        vp->font = font;
        /* A value that does not fit beside its row's text is dropped */
        if (ui.pad * 6 + tw + vw > vp->width)
            value = NULL;
    }
    else
        value = NULL;

    tv = *vp;
    if (value)
        tv.width -= vw + ui.pad * 4;
    ld.style = sel ? STYLE_COLORBAR : STYLE_DEFAULT;
    ld.line_color = ui.shade;
    ld.text_color = ui.fg;
    ld.scroll = sel;
    ld.separator_height = 0;
    d->set_viewport(&tv);
    d->put_line(0, li->y, &ld, "$*s$t", ui.pad * 2, li->dsp_text);

    ty = li->y + (ld.height - ui.font_h) / 2;
    d->set_background(sel ? ui.shade : ui.bg);
    if (extra && *extra)
    {
        d->getstringsize(extra, &ew, &h);
        if (ui.pad * 4 + tw + ui.pad * 2 + ew <= tv.width)
        {
            d->set_foreground(sel ? ui.sel_dim : ui.dim);
            d->putsxy(ui.pad * 2 + tw + ui.pad * 2, ty, extra);
        }
    }
    d->set_viewport(vp);
    if (value)
    {
        int vx = vp->width - ui.pad * 2 - vw;

        d->set_background(sel ? ui.shade : ui.bg);
        d->set_foreground(sel ? ui.shade : ui.bg);
        d->fillrect(tv.width, li->y, vp->width - tv.width, ld.height);
        d->set_foreground(bold ? ui.fg : sel ? ui.sel_dim : ui.dim);
        vp->font = bold ? ui.bold : font;
        d->putsxy(vx, ty, value);
        vp->font = font;
        if (li->line + 1 == p->editing)
        {
            /* Two pixels of outline, as the wheel turns this value */
            int bx = vx - ui.pad, by = li->y + ui.pad / 2;
            int bw = vw + ui.pad * 2, bh = ld.height - ui.pad;

            d->set_foreground(ui.fg);
            d->drawrect(bx, by, bw, bh);
            d->drawrect(bx + 1, by + 1, bw - 2, bh - 2);
        }
    }
    d->set_foreground(ui.fg);
    d->set_background(ui.bg);
}

/** The list loop every screen shares **/

static int depth;
static struct gui_synclist lists[6];  /* by depth: off the main stack */
static struct plain *plains[6];

static void full_draw(struct plain *p, struct gui_synclist *list)
{
    draw_title(p->title, p->right);
    if (p->draw_header)
        p->draw_header(p);
    gui_synclist_draw(list);
}

/* The screen on top drawn again, after a box that was over it has gone */
static void redraw_top(void)
{
    if (depth > 0)
        full_draw(plains[depth - 1], &lists[depth - 1]);
}

/* What every screen does with an action it has no use for */
static int default_leave(int action)
{
    switch (action)
    {
    case ACTION_STD_CANCEL:
        return LEAVE_BACK;
    case ACTION_STD_MENU:
        return LEAVE_ROOT;
    case ACTION_TREE_WPS:
        return LEAVE_WPS;
    case ACTION_REDRAW:
        return LEAVE_STAY;
    default:
        if (default_event_handler(action) == SYS_USB_CONNECTED)
            return LEAVE_USB;
        return LEAVE_IDLE;
    }
}

static int run_plain(struct plain *p)
{
    struct gui_synclist *list;
    struct viewport parent[NB_SCREENS];
    int action, leave = LEAVE_STAY, rows;

    if (depth >= (int)ARRAYLEN(lists))
        return LEAVE_BACK;
    plains[depth] = p;
    list = &lists[depth++];
    parent[SCREEN_MAIN] = screen_vp;
    parent[SCREEN_MAIN].y += ui.title_h + p->top;
    parent[SCREEN_MAIN].height -= ui.title_h + p->top;
    parent[SCREEN_MAIN].font = FONT_UI;
    gui_synclist_init(list, p->name, p, false, 1, parent);
    list->plain = true;
    list->callback_draw_item = draw_row;
    /* Rows stretched to fill the screen, rather than a strip left under
     * the last whole one */
    rows = MAX(1, parent[SCREEN_MAIN].height / ui.row_h);
    gui_synclist_set_row_height(list, parent[SCREEN_MAIN].height / rows);
    if (p->refresh)
        p->refresh(p);
    gui_synclist_set_nb_items(list, p->count);
    gui_synclist_select_item(list, MIN(p->selected, p->count - 1));
    full_draw(p, list);

    while (leave == LEAVE_STAY)
    {
        bool moved = list_do_action(CONTEXT_TREE, HZ / 2, list, &action);

        p->selected = gui_synclist_get_sel_pos(list);
        if (moved || action == ACTION_NONE)
        {
            if (action == ACTION_NONE && dynamic_colors_needs_repaint())
            {
                load_palette();
                full_draw(p, list);
            }
            continue;
        }
        leave = p->action ? p->action(p, action, p->selected)
                          : default_leave(action);
        if (leave == LEAVE_IDLE)
        {
            leave = LEAVE_STAY;
            continue;
        }
        if (leave != LEAVE_STAY)
            break;
        /* Whatever the action opened has drawn over this screen */
        if (p->refresh)
            p->refresh(p);
        gui_synclist_set_nb_items(list, p->count);
        gui_synclist_select_item(list, MIN(p->selected, p->count - 1));
        full_draw(p, list);
    }
    depth--;
    return leave;
}

/* A choice card over the list on screen: the choice, or -1 */
static const char *card_name(int item, void *data, char *buf, int len)
{
    (void)buf;
    (void)len;
    return str(((const int16_t *)data)[item]);
}

static int card(const char *title, const int16_t *ids, int n, int selected)
{
    static const struct choice_card_ops ops = { .name = card_name };
    int c = choice_card_run(title, n, selected, false, false, &ops,
                            (void *)ids);

    return c < 0 ? -1 : c;
}

static void count_text(int n, char *buf, size_t size)
{
    if (n < 0)
        buf[0] = '\0';
    else if (n == 1)
        strlcpy(buf, str(LANG_BUILDER_ONE_SONG), size);
    else
        snprintf(buf, size, str(LANG_BUILDER_SONGS), n);
}

/** Numbers **/

static const int8_t field_ops[BUILDER_FIELDS][4] = {
    [BUILDER_YEAR]      = { BUILDER_IS, BUILDER_BEFORE, BUILDER_AFTER,
                            BUILDER_BETWEEN },
    [BUILDER_RATING]    = { BUILDER_ATLEAST, BUILDER_ATMOST, BUILDER_IS, -1 },
    [BUILDER_PLAYCOUNT] = { BUILDER_IS, BUILDER_ATLEAST, BUILDER_ATMOST,
                            BUILDER_BETWEEN },
    [BUILDER_LENGTH]    = { BUILDER_SHORTER, BUILDER_LONGER, -1, -1 },
    [BUILDER_ADDED]     = { BUILDER_WITHIN, BUILDER_NOTWITHIN, -1, -1 },
};

static const int16_t op_lang[BUILDER_OPS] = {
    LANG_BUILDER_OP_IS, LANG_BUILDER_OP_ISNOT, LANG_BUILDER_OP_BEFORE,
    LANG_BUILDER_OP_AFTER, LANG_BUILDER_OP_BETWEEN, LANG_BUILDER_OP_ATLEAST,
    LANG_BUILDER_OP_ATMOST, LANG_BUILDER_OP_SHORTER, LANG_BUILDER_OP_LONGER,
    LANG_BUILDER_OP_WITHIN, LANG_BUILDER_OP_NOTWITHIN,
};

static int year_first, year_last;

static void number_range(int field, int *lo, int *hi)
{
    switch (field)
    {
    case BUILDER_YEAR:
        *lo = year_first ? year_first : 1900;
        *hi = year_last ? year_last : 2100;
        break;
    case BUILDER_RATING:    *lo = 0; *hi = 10;   break;
    case BUILDER_PLAYCOUNT: *lo = 0; *hi = 9999; break;
    case BUILDER_LENGTH:    *lo = 1; *hi = 120;  break;
    default:                *lo = 1; *hi = 3650; break;
    }
}

static void number_text(int field, long v, char *buf, size_t size)
{
    if (field == BUILDER_RATING)
    {
        if (v & 1)
            snprintf(buf, size, "%ld.5", v / 2);
        else
            snprintf(buf, size, "%ld", v / 2);
    }
    else
        snprintf(buf, size, "%ld", v);
}

/* A fresh rule of a number field, from what the library holds */
static void number_defaults(struct builder_rule *r)
{
    switch (r->field)
    {
    case BUILDER_YEAR:
        r->op = BUILDER_BETWEEN;
        r->a = year_first ? year_first : 1990;
        r->b = year_last ? year_last : 1999;
        break;
    case BUILDER_RATING:
        r->op = BUILDER_ATLEAST;
        r->a = 8;
        break;
    case BUILDER_PLAYCOUNT:
        r->op = BUILDER_IS;
        r->a = 0;
        break;
    case BUILDER_LENGTH:
        r->op = BUILDER_LONGER;
        r->a = 6;
        break;
    default:
        r->op = BUILDER_WITHIN;
        r->a = 30;
        break;
    }
}

/** The values list **/

static struct
{
    struct builder_rule *r;
    int n;
    int on_count;
    bool on[4096];
} vals;

static const char *values_name(int i, void *data, char *buf, size_t len)
{
    (void)data;
    if (i == 0)
        return str(LANG_BUILDER_MATCH);
    if (!builder_values_name(i - 1, buf, len))
        return "";
    if (vals.r->field == BUILDER_DECADE)
        strlcat(buf, "s", len);
    return buf;
}

static const char *values_value(int i, void *data, char *buf, size_t len)
{
    (void)data;
    (void)buf;
    (void)len;
    if (i == 0)
        return str(vals.r->op == BUILDER_ISNOT ? LANG_BUILDER_OP_ISNOT
                                               : LANG_BUILDER_OP_IS);
    return str(vals.on[i - 1] ? LANG_ON : LANG_OFF);
}

static bool values_bold(int i, void *data)
{
    (void)data;
    return i > 0 && vals.on[i - 1];
}

static const char *values_extra(int i, void *data, char *buf, size_t len)
{
    (void)data;
    if (i == 0)
        return NULL;
    snprintf(buf, len, "%d", builder_values_count(i - 1));
    return buf;
}

static void values_refresh(struct plain *p)
{
    snprintf(p->right, sizeof(p->right), str(LANG_BUILDER_N_ON),
             vals.on_count);
}

static int values_action(struct plain *p, int action, int sel)
{
    (void)p;
    if (action != ACTION_STD_OK)
        return default_leave(action);
    if (sel == 0)
        vals.r->op = vals.r->op == BUILDER_ISNOT ? BUILDER_IS
                                                 : BUILDER_ISNOT;
    else if (vals.on[sel - 1])
    {
        vals.on[sel - 1] = false;
        vals.on_count--;
    }
    else if (vals.on_count < BUILDER_VALUES_MAX)
    {
        vals.on[sel - 1] = true;
        vals.on_count++;
    }
    dirty = true;
    return LEAVE_STAY;
}

/* The rule takes the values On, none at all when none is */
static bool values_keep(void)
{
    static char text[BUILDER_POOL];
    static const char *ptrs[BUILDER_VALUES_MAX];
    int i, n = 0, used = 0;

    for (i = 0; i < vals.n && n < BUILDER_VALUES_MAX; i++)
    {
        int len;

        if (!vals.on[i])
            continue;
        if (!builder_values_name(i, text + used, sizeof(text) - used))
            continue;
        len = strlen(text + used) + 1;
        ptrs[n++] = text + used;
        used += len;
        if (used >= (int)sizeof(text) - 1)
            break;
    }
    if (!builder_set_values(&pl, vals.r, ptrs, n))
        splash(HZ * 2, ID2P(LANG_BUILDER_TOO_MANY));
    return vals.r->n_vals > 0;
}

static int values_screen(struct builder_rule *r, const char *title)
{
    static char name[128];
    struct plain p = {
        .title = title, .name = values_name, .value = values_value,
        .extra = values_extra, .value_bold = values_bold,
        .action = values_action, .refresh = values_refresh,
    };
    bool left_out;
    int i, j, leave;

    splash(0, ID2P(LANG_WAIT));
    vals.r = r;
    vals.n = MIN(builder_values_survey(r->field, pl.spoken_out, &left_out),
                 (int)ARRAYLEN(vals.on));
    vals.on_count = 0;
    for (i = 0; i < vals.n; i++)
    {
        vals.on[i] = false;
        if (!builder_values_name(i, name, sizeof(name)))
            continue;
        for (j = 0; j < r->n_vals && !vals.on[i]; j++)
            vals.on[i] = !strcasecmp(name, builder_value(&pl, r, j));
        vals.on_count += vals.on[i];
    }
    if (left_out)
        splash(HZ, ID2P(LANG_BUILDER_SOME_LEFT_OUT));
    p.count = vals.n + 1;
    p.selected = vals.n > 0 ? 1 : 0;
    leave = run_plain(&p);
    values_keep();
    return leave == LEAVE_BACK ? LEAVE_STAY : leave;
}

/** The rules list **/

struct rules_ctx
{
    struct builder_list *l;
    int group;                  /* the group's list, or -1 for the top */
};

/* The rows: Match, the rules, Add a Rule (while there is room), and on the
 * top list Options and Save */
enum { ROW_MATCH, ROW_RULE, ROW_ADD, ROW_OPTIONS, ROW_SAVE };

static int rules_room(const struct rules_ctx *c)
{
    return c->l->n < (c->group < 0 ? BUILDER_LIST_MAX : BUILDER_GROUP_MAX);
}

static int row_kind(const struct rules_ctx *c, int i, int *rule)
{
    int add = rules_room(c) ? 1 : 0;

    if (i == 0)
        return ROW_MATCH;
    if (i <= c->l->n)
    {
        *rule = i - 1;
        return ROW_RULE;
    }
    i -= c->l->n + 1;
    if (i < add)
        return ROW_ADD;
    return i - add == 0 ? ROW_OPTIONS : ROW_SAVE;
}

static int rules_rows(const struct rules_ctx *c)
{
    return 1 + c->l->n + (rules_room(c) ? 1 : 0) + (c->group < 0 ? 2 : 0);
}

static const char *rules_name(int i, void *data, char *buf, size_t len)
{
    const struct rules_ctx *c = ((struct plain *)data)->data;
    int rule = 0;

    switch (row_kind(c, i, &rule))
    {
    case ROW_MATCH:
        return str(LANG_BUILDER_MATCH);
    case ROW_RULE:
        builder_describe(&pl, &c->l->r[rule], buf, len);
        return buf;
    case ROW_ADD:
        return str(LANG_BUILDER_ADD_RULE);
    case ROW_OPTIONS:
        return str(LANG_BUILDER_OPTIONS);
    default:
        return str(LANG_BUILDER_SAVE_ROW);
    }
}

static void limit_short(char *buf, size_t len)
{
    if (pl.limit == BUILDER_SONGS)
        snprintf(buf, len, "%d", pl.limit_n);
    else if (pl.limit == BUILDER_HOURS)
        snprintf(buf, len, str(LANG_BUILDER_HOURS_SHORT), pl.limit_n);
    else
        strlcpy(buf, str(LANG_ALL), len);
}

static const char *rules_value(int i, void *data, char *buf, size_t len)
{
    const struct rules_ctx *c = ((struct plain *)data)->data;
    int rule = 0;

    switch (row_kind(c, i, &rule))
    {
    case ROW_MATCH:
        return str(c->l->any ? LANG_BUILDER_ANY : LANG_ALL);
    case ROW_RULE:
        return c->l->r[rule].field == BUILDER_GROUP
               ? str(LANG_BUILDER_GROUP) : NULL;
    case ROW_OPTIONS:
        limit_short(buf, len);
        strlcat(buf, ", ", len);
        strlcat(buf, builder_choose_name(pl.choose), len);
        return buf;
    default:
        return NULL;
    }
}

static void rules_refresh(struct plain *p)
{
    const struct rules_ctx *c = p->data;

    p->count = rules_rows(c);
    count_text(c->group < 0 ? builder_count(&pl)
                            : builder_count_group(&pl, c->group),
               p->right, sizeof(p->right));
}

static int rules_screen(struct builder_list *l, int group, const char *title);

/** The rule screen **/

/* One screen for every rule: Field, Match, the rule's value rows, then Done
 * and Cancel. Nothing it changes is kept until Done: the playlist is copied
 * as the screen opens and put back on Cancel. */

/* The field of a new rule until one is chosen */
#define FIELD_NONE 0xff

enum { RS_FIELD, RS_MATCH, RS_VALUES, RS_A, RS_B, RS_DONE, RS_CANCEL };

static struct
{
    struct builder_list *l;
    int n;                      /* the rule's place in l */
    int group;                  /* l's group, or -1 for the top list */
    bool done;
    char title[64];
} rs;

static struct builder_playlist snap;
static bool snap_dirty;

static struct builder_rule *rs_rule(void)
{
    return &rs.l->r[rs.n];
}

/* The rows the rule shows, which depend on its field and its Match */
static int rs_layout(int8_t *rows)
{
    const struct builder_rule *r = rs_rule();
    int n = 0;

    rows[n++] = RS_FIELD;
    if (r->field != FIELD_NONE)
    {
        rows[n++] = RS_MATCH;
        if (builder_has_values(r->field))
            rows[n++] = RS_VALUES;
        else
        {
            rows[n++] = RS_A;
            if (r->op == BUILDER_BETWEEN)
                rows[n++] = RS_B;
        }
        rows[n++] = RS_DONE;
    }
    rows[n++] = RS_CANCEL;
    return n;
}

static int rs_kind(int i)
{
    int8_t rows[8];
    int n = rs_layout(rows);

    return i < n ? rows[i] : RS_CANCEL;
}

/* The label of a number's own row, when there is one number */
static int number_label(int field)
{
    switch (field)
    {
    case BUILDER_YEAR:      return LANG_ID3_YEAR;
    case BUILDER_RATING:    return LANG_BUILDER_ROW_STARS;
    case BUILDER_PLAYCOUNT: return LANG_PV_K_PLAYS;
    case BUILDER_LENGTH:    return LANG_PV_K_MINUTES;
    default:                return LANG_BUILDER_ROW_DAYS;
    }
}

static const char *rs_name(int i, void *data, char *buf, size_t len)
{
    const struct builder_rule *r = rs_rule();

    (void)data;
    (void)buf;
    (void)len;
    switch (rs_kind(i))
    {
    case RS_FIELD:  return str(LANG_BUILDER_FIELD);
    case RS_MATCH:  return str(LANG_BUILDER_MATCH);
    case RS_VALUES: return str(LANG_BUILDER_VALUES);
    case RS_A:
        return str(r->op == BUILDER_BETWEEN ? LANG_PV_K_FROM
                                            : number_label(r->field));
    case RS_B:      return str(LANG_PV_K_TO);
    case RS_DONE:   return str(LANG_BUILDER_DONE);
    default:        return str(LANG_CANCEL_0);
    }
}

/* The values On, as "Jazz, Rock", or how many where that is too many */
static void values_summary(const struct builder_rule *r, char *buf,
                           size_t len)
{
    int i;

    if (r->n_vals == 0)
    {
        strlcpy(buf, str(LANG_BUILDER_CHOOSE), len);
        return;
    }
    if (r->n_vals > 2)
    {
        snprintf(buf, len, str(LANG_BUILDER_N_ON), r->n_vals);
        return;
    }
    buf[0] = '\0';
    for (i = 0; i < r->n_vals; i++)
    {
        if (i > 0)
            strlcat(buf, ", ", len);
        strlcat(buf, builder_value(&pl, r, i), len);
        if (r->field == BUILDER_DECADE)
            strlcat(buf, "s", len);
    }
}

static const char *rs_value(int i, void *data, char *buf, size_t len)
{
    const struct builder_rule *r = rs_rule();

    (void)data;
    switch (rs_kind(i))
    {
    case RS_FIELD:
        if (r->field == FIELD_NONE)
            return str(LANG_BUILDER_CHOOSE);
        builder_field_name(r->field, buf, len);
        return buf;
    case RS_MATCH:
        return str(op_lang[r->op]);
    case RS_VALUES:
        values_summary(r, buf, len);
        return buf;
    case RS_A:
        number_text(r->field, r->a, buf, len);
        return buf;
    case RS_B:
        number_text(r->field, r->b, buf, len);
        return buf;
    default:
        return NULL;
    }
}

/* The title and the count: of the rule's list as it would be with the rule,
 * or nothing while the rule has nothing to match yet */
static void rs_refresh(struct plain *p)
{
    const struct builder_rule *r = rs_rule();
    int8_t rows[8];

    p->count = rs_layout(rows);
    if (r->field == FIELD_NONE)
        strlcpy(rs.title, str(LANG_BUILDER_NEW_RULE), sizeof(rs.title));
    else
        builder_field_name(r->field, rs.title, sizeof(rs.title));
    p->title = rs.title;
    if (r->field == FIELD_NONE
        || (builder_has_values(r->field) && r->n_vals == 0))
        p->right[0] = '\0';
    else
        count_text(builder_count_group(&pl, rs.group), p->right,
                   sizeof(p->right));
}

/* The comparisons a rule's Match turns through */
static int match_ops(const struct builder_rule *r, int8_t *ops)
{
    int n = 0;

    if (builder_has_values(r->field))
    {
        ops[n++] = BUILDER_IS;
        ops[n++] = BUILDER_ISNOT;
        return n;
    }
    while (n < 4 && field_ops[r->field][n] >= 0)
    {
        ops[n] = field_ops[r->field][n];
        n++;
    }
    return n;
}

/* One turn of the wheel on the row being edited */
static void turn(int kind, int step, bool fast)
{
    struct builder_rule *r = rs_rule();
    int8_t ops[4];
    int n, i, lo, hi;
    int32_t *v;

    if (kind == RS_MATCH)
    {
        n = match_ops(r, ops);
        for (i = 0; i < n && ops[i] != r->op; i++)
            ;
        r->op = ops[(i + n + step) % n];
        number_range(r->field, &lo, &hi);
        if (r->op == BUILDER_BETWEEN && r->b <= r->a)
            r->b = MIN(hi, r->a + 9);
        return;
    }
    number_range(r->field, &lo, &hi);
    if (fast)
        step *= hi - lo > 200 ? 10 : 1;
    v = kind == RS_A ? &r->a : &r->b;
    *v = MAX(lo, MIN(hi, *v + step));
}

/* Select on a Match or number row: the wheel turns its value until Select,
 * Left or Menu puts it down. The count follows once the wheel stops. */
static int edit_row(struct plain *p, int row)
{
    struct gui_synclist *list = &lists[depth - 1];
    int kind = rs_kind(row), leave = LEAVE_STAY;
    bool counted = true, redraw = true;

    p->editing = row + 1;
    while (leave == LEAVE_STAY)
    {
        int action;

        if (!counted && button_queue_empty())
        {
            p->refresh(p);
            counted = true;
            redraw = true;
        }
        if (redraw)
        {
            gui_synclist_set_nb_items(list, p->count);
            full_draw(p, list);
        }
        redraw = true;
        action = get_action(CONTEXT_SETTINGS, HZ / 2);
        switch (action)
        {
        case ACTION_SETTINGS_INC:
        case ACTION_SETTINGS_INCREPEAT:
            turn(kind, 1, action == ACTION_SETTINGS_INCREPEAT);
            counted = false;
            break;
        case ACTION_SETTINGS_DEC:
        case ACTION_SETTINGS_DECREPEAT:
            turn(kind, -1, action == ACTION_SETTINGS_DECREPEAT);
            counted = false;
            break;
        case ACTION_STD_OK:
        case ACTION_STD_PREV:
        case ACTION_STD_NEXT:
        case ACTION_STD_CANCEL:
            leave = LEAVE_BACK;
            break;
        case ACTION_NONE:
            redraw = false;
            break;
        case ACTION_REDRAW:
            break;
        default:
            redraw = false;
            if (default_event_handler(action) == SYS_USB_CONNECTED)
                leave = LEAVE_USB;
            break;
        }
    }
    p->editing = 0;
    if (rs_rule()->op == BUILDER_BETWEEN && rs_rule()->b < rs_rule()->a)
    {
        int32_t t = rs_rule()->a;

        rs_rule()->a = rs_rule()->b;
        rs_rule()->b = t;
    }
    return leave == LEAVE_BACK ? LEAVE_STAY : leave;
}

/* Field: the fields, as Add a Rule lists them */
static const char *field_row(int i, void *data, char *buf, size_t len)
{
    (void)data;
    builder_field_name(i, buf, len);
    return buf;
}

static int field_action(struct plain *p, int action, int sel)
{
    if (action == ACTION_STD_OK)
    {
        *(int *)p->data = sel;
        return LEAVE_DONE;
    }
    return default_leave(action);
}

/* A field chosen into *field; a leave */
static int pick_field(int *field)
{
    struct plain p = {
        .title = str(LANG_BUILDER_FIELD_TITLE), .name = field_row,
        .count = BUILDER_FIELDS, .action = field_action, .data = field,
    };
    int leave;

    p.selected = *field == FIELD_NONE ? 0 : *field;
    leave = run_plain(&p);
    return leave == LEAVE_DONE || leave == LEAVE_BACK ? LEAVE_STAY : leave;
}

/* The rule takes 'field', its values cleared and its numbers set from the
 * library */
static void set_field(struct builder_rule *r, int field)
{
    if (builder_has_values(r->field) && r->n_vals > 0)
        builder_set_values(&pl, r, NULL, 0);
    r->field = (uint8_t)field;
    r->a = r->b = 0;
    if (builder_has_values(field))
        r->op = BUILDER_IS;
    else
        number_defaults(r);
}

/* Left or Menu: straight out when nothing has changed, else asked */
static int rs_leave(int leave)
{
    if (!memcmp(&pl, &snap, sizeof(pl))
        || yesno_pop(ID2P(LANG_KBD_DISCARD)))
        return leave;
    return LEAVE_STAY;
}

static int rs_action(struct plain *p, int action, int sel)
{
    struct builder_rule *r = rs_rule();
    int kind = rs_kind(sel), field, leave;

    if (action == ACTION_STD_CANCEL)
        return rs_leave(LEAVE_BACK);
    if (action == ACTION_STD_MENU)
        return rs_leave(LEAVE_ROOT);
    if (action != ACTION_STD_OK)
        return default_leave(action);
    switch (kind)
    {
    case RS_FIELD:
        field = r->field;
        leave = pick_field(&field);
        if (leave != LEAVE_STAY)
            return leave;
        if (field != r->field)
        {
            set_field(r, field);
            /* A list field goes on to its values, which it is nothing
             * without */
            if (builder_has_values(field))
            {
                p->selected = 2;
                builder_field_name(field, rs.title, sizeof(rs.title));
                return values_screen(r, rs.title);
            }
            p->selected = 2;
        }
        return LEAVE_STAY;
    case RS_VALUES:
        builder_field_name(r->field, rs.title, sizeof(rs.title));
        return values_screen(r, rs.title);
    case RS_MATCH:
    case RS_A:
    case RS_B:
        return edit_row(p, sel);
    case RS_DONE:
        if (builder_has_values(r->field) && r->n_vals == 0)
        {
            splash(HZ * 2, ID2P(LANG_BUILDER_NEED_VALUE));
            return LEAVE_STAY;
        }
        rs.done = true;
        return LEAVE_BACK;
    default:
        return LEAVE_BACK;
    }
}

/* Rule n of the list, or a new one at its end for n < 0. A leave. */
static int rule_screen(struct rules_ctx *c, int n)
{
    struct plain p = {
        .name = rs_name, .value = rs_value, .action = rs_action,
        .refresh = rs_refresh,
    };
    struct builder_rule *r;
    int leave;

    snap = pl;
    snap_dirty = dirty;
    if (n < 0)
    {
        n = c->l->n++;
        r = &c->l->r[n];
        memset(r, 0, sizeof(*r));
        r->field = FIELD_NONE;
        r->group = -1;
        r->vals = pl.pool_used;
    }
    rs.l = c->l;
    rs.n = n;
    rs.group = c->group;
    rs.done = false;
    p.selected = rs_rule()->field == FIELD_NONE ? 0 : 1;

    leave = run_plain(&p);
    if (rs.done)
        dirty |= memcmp(&pl, &snap, sizeof(pl)) != 0;
    else
    {
        pl = snap;
        dirty = snap_dirty;
    }
    return leave == LEAVE_BACK ? LEAVE_STAY : leave;
}

/* Rule n opened: a group's own list, any other rule's screen */
static int edit_rule(struct rules_ctx *c, int n)
{
    struct builder_rule *r = &c->l->r[n];

    if (r->field == BUILDER_GROUP)
        return rules_screen(&pl.groups[r->group], r->group,
                            str(LANG_BUILDER_GROUP));
    return rule_screen(c, n);
}

static int add_rule(struct rules_ctx *c)
{
    return rule_screen(c, -1);
}

/* The rule menu */

static bool reversible(const struct builder_rule *r)
{
    switch (r->op)
    {
    case BUILDER_IS:
        return builder_has_values(r->field);
    case BUILDER_ISNOT: case BUILDER_BEFORE: case BUILDER_AFTER:
    case BUILDER_ATLEAST: case BUILDER_ATMOST: case BUILDER_SHORTER:
    case BUILDER_LONGER: case BUILDER_WITHIN: case BUILDER_NOTWITHIN:
        return r->field != BUILDER_GROUP;
    default:
        return false;
    }
}

static void reverse(struct builder_rule *r)
{
    static const uint8_t pair[BUILDER_OPS] = {
        BUILDER_ISNOT, BUILDER_IS, BUILDER_AFTER, BUILDER_BEFORE,
        BUILDER_BETWEEN, BUILDER_ATMOST, BUILDER_ATLEAST, BUILDER_LONGER,
        BUILDER_SHORTER, BUILDER_NOTWITHIN, BUILDER_WITHIN,
    };

    r->op = pair[r->op];
}

static void swap_rules(struct builder_list *l, int a, int b)
{
    struct builder_rule t = l->r[a];

    l->r[a] = l->r[b];
    l->r[b] = t;
}

/* Rules n and n+1 of the top list become a group, set to Any */
static void group_with_next(int n)
{
    int g = builder_new_group(&pl);
    struct builder_rule *r = &pl.top.r[n];

    if (g < 0)
        return;
    pl.groups[g].r[0] = r[0];
    pl.groups[g].r[1] = r[1];
    pl.groups[g].n = 2;
    memmove(&r[1], &r[2], (pl.top.n - n - 2) * sizeof(*r));
    pl.top.n--;
    memset(r, 0, sizeof(*r));
    r->field = BUILDER_GROUP;
    r->group = (int8_t)g;
}

/* The group at top rule n gives its rules back to the top list, in place */
static void ungroup(int n)
{
    struct builder_list *g = &pl.groups[pl.top.r[n].group];
    int k = g->n;

    memmove(&pl.top.r[n + k], &pl.top.r[n + 1],
            (pl.top.n - n - 1) * sizeof(pl.top.r[0]));
    memcpy(&pl.top.r[n], g->r, k * sizeof(g->r[0]));
    pl.top.n += k - 1;
    g->n = 0;
    g->used = false;
}

/* Rule n of group 'group' goes to the top list, after the group */
static void move_out(int group, int n)
{
    struct builder_list *g = &pl.groups[group];
    int at;

    for (at = 0; at < pl.top.n; at++)
        if (pl.top.r[at].field == BUILDER_GROUP && pl.top.r[at].group == group)
            break;
    memmove(&pl.top.r[at + 2], &pl.top.r[at + 1],
            (pl.top.n - at - 1) * sizeof(pl.top.r[0]));
    pl.top.r[at + 1] = g->r[n];
    pl.top.n++;
    memmove(&g->r[n], &g->r[n + 1], (g->n - n - 1) * sizeof(g->r[0]));
    g->n--;
    if (g->n == 0)
        builder_remove(&pl, &pl.top, at);
}

static bool group_free(void)
{
    int g;

    for (g = 0; g < BUILDER_GROUPS; g++)
        if (!pl.groups[g].used)
            return true;
    return false;
}

enum
{
    MENU_CHANGE, MENU_REVERSE, MENU_GROUP, MENU_UNGROUP, MENU_MOVE_OUT,
    MENU_UP, MENU_DOWN, MENU_DELETE,
};

static int rule_menu(struct rules_ctx *c, int n, struct plain *p)
{
    static const int16_t lang[] = {
        LANG_BUILDER_CHANGE, LANG_BUILDER_REVERSE, LANG_BUILDER_GROUP_NEXT,
        LANG_BUILDER_UNGROUP, LANG_BUILDER_MOVE_OUT, LANG_BUILDER_MOVE_UP,
        LANG_BUILDER_MOVE_DOWN, LANG_DELETE,
    };
    static int16_t ids[8];
    static int8_t what[8];
    static char title[96];
    struct builder_rule *r = &c->l->r[n];
    struct builder_list *l = c->l;
    int count = 0, choice;
    bool top = c->group < 0;

#define OFFER(m) do { what[count] = (m); ids[count++] = lang[m]; } while (0)
    if (r->field != BUILDER_GROUP)
        OFFER(MENU_CHANGE);
    if (reversible(r))
        OFFER(MENU_REVERSE);
    if (top && r->field != BUILDER_GROUP && n + 1 < l->n
        && l->r[n + 1].field != BUILDER_GROUP && group_free())
        OFFER(MENU_GROUP);
    if (top && r->field == BUILDER_GROUP
        && l->n - 1 + pl.groups[r->group].n <= BUILDER_LIST_MAX)
        OFFER(MENU_UNGROUP);
    if (!top && pl.top.n < BUILDER_LIST_MAX)
        OFFER(MENU_MOVE_OUT);
    if (n > 0)
        OFFER(MENU_UP);
    if (n + 1 < l->n)
        OFFER(MENU_DOWN);
    OFFER(MENU_DELETE);
#undef OFFER

    builder_describe(&pl, r, title, sizeof(title));
    choice = card(title, ids, count, 0);
    if (choice < 0)
        return LEAVE_STAY;
    dirty = true;
    switch (what[choice])
    {
    case MENU_CHANGE:
        return edit_rule(c, n);
    case MENU_REVERSE:
        reverse(r);
        break;
    case MENU_GROUP:
        group_with_next(n);
        break;
    case MENU_UNGROUP:
        ungroup(n);
        break;
    case MENU_MOVE_OUT:
        move_out(c->group, n);
        if (l->n == 0 || !pl.groups[c->group].used)
            return LEAVE_BACK;
        break;
    case MENU_UP:
        swap_rules(l, n, n - 1);
        p->selected--;
        break;
    case MENU_DOWN:
        swap_rules(l, n, n + 1);
        p->selected++;
        break;
    default:
        builder_remove(&pl, l, n);
        if (!top && l->n == 0)
        {
            /* An emptied group goes from the top list too */
            int at;

            for (at = 0; at < pl.top.n; at++)
                if (pl.top.r[at].field == BUILDER_GROUP
                    && pl.top.r[at].group == c->group)
                    break;
            if (at < pl.top.n)
                builder_remove(&pl, &pl.top, at);
            return LEAVE_BACK;
        }
        break;
    }
    return LEAVE_STAY;
}

static int options_screen(void);
static int save_screen(void);

static int rules_action(struct plain *p, int action, int sel)
{
    struct rules_ctx *c = p->data;
    int rule = 0, kind = row_kind(c, sel, &rule), leave;

    if (action == ACTION_STD_CONTEXT && kind == ROW_RULE)
        return rule_menu(c, rule, p);
    if (action != ACTION_STD_OK)
        return default_leave(action);
    switch (kind)
    {
    case ROW_MATCH:
        c->l->any = !c->l->any;
        dirty = true;
        return LEAVE_STAY;
    case ROW_RULE:
        return edit_rule(c, rule);
    case ROW_ADD:
        return add_rule(c);
    case ROW_OPTIONS:
        leave = options_screen();
        return leave == LEAVE_BACK ? LEAVE_STAY : leave;
    default:
        leave = save_screen();
        return leave == LEAVE_BACK ? LEAVE_STAY : leave;
    }
}

static int rules_screen(struct builder_list *l, int group, const char *title)
{
    struct rules_ctx c = { l, group };
    struct plain p = {
        .title = title, .name = rules_name, .value = rules_value,
        .action = rules_action, .refresh = rules_refresh, .data = &c,
    };
    int leave = run_plain(&p);

    return leave == LEAVE_BACK && group >= 0 ? LEAVE_STAY : leave;
}

/** Options and save **/

enum { OPT_LIMIT, OPT_CHOOSE, OPT_UPDATE, OPT_SPOKEN, OPT_COUNT };

static const char *options_name(int i, void *data, char *buf, size_t len)
{
    static const int16_t lang[OPT_COUNT] = {
        LANG_BUILDER_LIMIT, LANG_BUILDER_CHOOSE_BY, LANG_BUILDER_UPDATE,
        LANG_BUILDER_SPOKEN_OUT,
    };

    (void)data;
    (void)buf;
    (void)len;
    return str(lang[i]);
}

static void limit_text(int limit, int n, char *buf, size_t len)
{
    if (limit == BUILDER_SONGS)
        snprintf(buf, len, str(LANG_BUILDER_LIMIT_SONGS), n);
    else if (limit == BUILDER_HOURS)
        snprintf(buf, len, str(n == 1 ? LANG_BUILDER_ONE_HOUR
                                      : LANG_BUILDER_LIMIT_HOURS), n);
    else
        strlcpy(buf, str(LANG_ALL), len);
}

static const char *options_value(int i, void *data, char *buf, size_t len)
{
    (void)data;
    switch (i)
    {
    case OPT_LIMIT:
        limit_text(pl.limit, pl.limit_n, buf, len);
        return buf;
    case OPT_CHOOSE:
        return builder_choose_name(pl.choose);
    case OPT_UPDATE:
        return str(pl.update ? LANG_ON : LANG_OFF);
    default:
        return str(pl.spoken_out ? LANG_ON : LANG_OFF);
    }
}

/* The Limit card: All, then songs, then hours */
static const uint8_t limit_kind[] = {
    BUILDER_ALL, BUILDER_SONGS, BUILDER_SONGS, BUILDER_SONGS, BUILDER_SONGS,
    BUILDER_HOURS, BUILDER_HOURS, BUILDER_HOURS, BUILDER_HOURS,
};
static const uint16_t limit_n[] = { 0, 25, 50, 100, 250, 1, 2, 5, 10 };

static const char *limit_name(int item, void *data, char *buf, int len)
{
    (void)data;
    limit_text(limit_kind[item], limit_n[item], buf, len);
    return buf;
}

static const char *choose_card_name(int item, void *data, char *buf, int len)
{
    (void)data;
    (void)buf;
    (void)len;
    return builder_choose_name(item);
}

static void options_refresh(struct plain *p)
{
    p->count = OPT_COUNT;
}

static int options_action(struct plain *p, int action, int sel)
{
    static const struct choice_card_ops limit_ops = { .name = limit_name };
    static const struct choice_card_ops choose_ops = {
        .name = choose_card_name,
    };
    int c, i, at = 0;

    (void)p;
    if (action != ACTION_STD_OK)
        return default_leave(action);
    switch (sel)
    {
    case OPT_LIMIT:
        for (i = 0; i < (int)ARRAYLEN(limit_n); i++)
            if (limit_kind[i] == pl.limit
                && (pl.limit == BUILDER_ALL || limit_n[i] == pl.limit_n))
                at = i;
        c = choice_card_run(str(LANG_BUILDER_LIMIT), ARRAYLEN(limit_n), at,
                            false, false, &limit_ops, NULL);
        if (c >= 0)
        {
            pl.limit = limit_kind[c];
            pl.limit_n = limit_n[c];
        }
        break;
    case OPT_CHOOSE:
        c = choice_card_run(str(LANG_BUILDER_CHOOSE_BY), BUILDER_CHOOSES,
                            pl.choose, false, false, &choose_ops, NULL);
        if (c >= 0)
            pl.choose = c;
        break;
    case OPT_UPDATE:
        pl.update = !pl.update;
        break;
    default:
        pl.spoken_out = !pl.spoken_out;
        break;
    }
    dirty = true;
    return LEAVE_STAY;
}

static int options_screen(void)
{
    struct plain p = {
        .title = str(LANG_BUILDER_OPTIONS), .name = options_name,
        .value = options_value, .action = options_action,
        .refresh = options_refresh, .count = OPT_COUNT,
    };

    return run_plain(&p);
}

/* Save: the rules read back, then the ways to save */

#define SENTENCE_LINES 4
static char sentence[512];
static struct dialog_text_line lines[SENTENCE_LINES];
static int n_lines;

static void save_header(struct plain *p)
{
    struct screen *d = &screens[SCREEN_MAIN];
    struct viewport vp = screen_vp, *last;
    static char line[160];
    int i;

    vp.y += ui.title_h;
    vp.height = p->top;
    vp.fg_pattern = ui.dim;
    vp.bg_pattern = ui.bg;
    vp.font = FONT_UI;
    last = d->set_viewport(&vp);
    d->clear_viewport();
    for (i = 0; i < n_lines; i++)
    {
        int len = MIN(lines[i].len, (int)sizeof(line) - 1);

        memcpy(line, lines[i].str, len);
        line[len] = '\0';
        d->putsxy(ui.pad * 2, ui.pad + i * ui.font_h, line);
    }
    d->update_viewport();
    d->set_viewport(last);
}

enum { SAVE_NAME, SAVE_PLAY, SAVE_ONLY, SAVE_RADIO };

static const char *save_name(int i, void *data, char *buf, size_t len)
{
    static const int16_t lang[] = {
        LANG_NAME, LANG_BUILDER_SAVE_PLAY, LANG_SAVE,
        LANG_BUILDER_SAVE_RADIO,
    };

    (void)data;
    (void)buf;
    (void)len;
    return str(lang[i]);
}

static const char *save_value(int i, void *data, char *buf, size_t len)
{
    (void)data;
    (void)buf;
    (void)len;
    return i == SAVE_NAME ? pl_name : NULL;
}

static void save_refresh(struct plain *p)
{
    p->count = stations_offered() ? 4 : 3;
    count_text(builder_count(&pl), p->right, sizeof(p->right));
}

/* A name to start from: the first value of the first rule that has values,
 * as "Jazz", else a plain one */
static void suggest_name(char *buf, size_t size)
{
    int i;

    for (i = 0; i < pl.top.n; i++)
        if (builder_has_values(pl.top.r[i].field) && pl.top.r[i].n_vals > 0)
        {
            strlcpy(buf, builder_value(&pl, &pl.top.r[i], 0), size);
            if (pl.top.r[i].field == BUILDER_DECADE)
                strlcat(buf, "s", size);
            return;
        }
    strlcpy(buf, str(LANG_BUILDER_DEFAULT_NAME), size);
}

/* Ask for a name until one is given; false when cancelled */
static bool ask_name(void)
{
    static char buf[BUILDER_NAME_MAX];

    strlcpy(buf, pl_name, sizeof(buf));
    if (!buf[0])
        suggest_name(buf, sizeof(buf));
    if (dialog_input(str(LANG_NAME), buf, sizeof(buf)) < 0 || !buf[0])
    {
        redraw_top();
        return false;
    }
    redraw_top();
    strlcpy(pl_name, buf, sizeof(pl_name));
    return true;
}

/* Whether two paths name one file: case and doubled slashes aside */
static bool same_path(const char *a, const char *b)
{
    while (*a && *b)
    {
        if (*a == '/' && *b == '/')
        {
            while (*a == '/')
                a++;
            while (*b == '/')
                b++;
            continue;
        }
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == *b;
}

/* Write the playlist; its path into 'file' and its name into 'base' */
static bool save_now(char *dir, size_t dir_size, char *base,
                     size_t base_size, char *file, size_t file_size)
{
    int n;

    if (!pl_name[0] && !ask_name())
        return false;
    catalog_get_directory(dir, dir_size);
    n = strlen(dir);
    if (n > 1 && dir[n - 1] == '/')
        dir[n - 1] = '\0';
    if (!dir_exists(dir))
        mkdir(dir);
    snprintf(base, base_size, "%s.m3u8", pl_name);
    fix_path_part(base, 0, strlen(base) - 5);
    snprintf(file, file_size, "%s/%s", dir, base);
    if (file_exists(file) && !same_path(file, pl_file)
        && !yesno_pop(ID2P(LANG_REALLY_OVERWRITE)))
        return false;
    splash(0, ID2P(LANG_WAIT));
    n = builder_save(&pl, file, false);
    if (n <= 0)
    {
        splash(HZ * 2, n == 0 ? ID2P(LANG_BUILDER_NONE) : ID2P(LANG_FAILED));
        return false;
    }
    strlcpy(pl_file, file, sizeof(pl_file));
    dirty = false;
    reload_directory();
    splashf(HZ, str(LANG_MIX_SAVED), n, pl_name);
    return true;
}

static int save_action(struct plain *p, int action, int sel)
{
    static char dir[MAX_PATH], base[BUILDER_NAME_MAX + 8], file[MAX_PATH];
    int add;

    (void)p;
    if (action != ACTION_STD_OK)
        return default_leave(action);
    if (sel == SAVE_NAME)
    {
        ask_name();
        return LEAVE_STAY;
    }
    if (!save_now(dir, sizeof(dir), base, sizeof(base), file, sizeof(file)))
        return LEAVE_STAY;
    if (sel == SAVE_PLAY)
        return browser_disk_play_playlist(dir, base) ? LEAVE_WPS : LEAVE_DONE;
    if (sel == SAVE_RADIO)
    {
        stations_load();
        add = stations_addable_find(STATION_PLAYLIST,
                                    stations_playlist_id(base));
        if (add == -2)
            splash(HZ, ID2P(LANG_STATIONS_FULL));
        else if (add >= 0 && stations_add(add))
            splash(HZ, ID2P(LANG_BUILDER_ON_RADIO));
        else if (stations_find_playlist(base) < 0)
            splash(HZ, ID2P(LANG_FAILED));
    }
    return LEAVE_DONE;
}

static int save_screen(void)
{
    struct plain p = {
        .title = str(LANG_SAVE), .name = save_name, .value = save_value,
        .action = save_action, .refresh = save_refresh,
        .draw_header = save_header, .selected = SAVE_PLAY,
    };

    builder_sentence(&pl, sentence, sizeof(sentence));
    n_lines = dialog_wrap_text(sentence, screen_vp.width - ui.pad * 4,
                               FONT_UI, lines, SENTENCE_LINES);
    p.top = n_lines * ui.font_h + ui.pad * 2;
    return run_plain(&p);
}

/** Entry points **/

static int run_builder(const char *title)
{
    int leave;

    if (!builder_offered())
    {
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
        return GO_TO_PREVIOUS;
    }
    splash(0, ID2P(LANG_WAIT));
    builder_year_range(&year_first, &year_last);
    load_palette();
    viewportmanager_theme_enable(SCREEN_MAIN, false, &screen_vp);
    dialog_keep_theme_off(true);
    depth = 0;

    while (true)
    {
        leave = rules_screen(&pl.top, -1, title);
        if (leave == LEAVE_BACK || leave == LEAVE_ROOT || leave == LEAVE_WPS)
        {
            /* Leaving with changes asks first */
            if (dirty && yesno_pop(ID2P(LANG_BUILDER_SAVE_CHANGES)))
            {
                int s = save_screen();

                if (s == LEAVE_BACK)
                    continue;
                if (s != LEAVE_STAY)
                    leave = s;
            }
        }
        break;
    }
    dialog_keep_theme_off(false);
    lcd_setfont(FONT_UI);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
    switch (leave)
    {
    case LEAVE_WPS:
        return GO_TO_WPS;
    case LEAVE_ROOT:
    case LEAVE_USB:
        return GO_TO_ROOT;
    default:
        return GO_TO_PREVIOUS;
    }
}

int builder_screen_new(void)
{
    builder_clear(&pl);
    pl_name[0] = '\0';
    pl_file[0] = '\0';
    dirty = false;
    return run_builder(str(LANG_BUILDER_NEW));
}

int builder_screen_edit(const char *file)
{
    const char *base;
    char *dot;

    if (!builder_load(&pl, file))
    {
        splash(HZ * 2, ID2P(LANG_FAILED));
        return GO_TO_PREVIOUS;
    }
    strlcpy(pl_file, file, sizeof(pl_file));
    path_basename(file, &base);
    strlcpy(pl_name, base, sizeof(pl_name));
    if ((dot = strrchr(pl_name, '.')) != NULL)
        *dot = '\0';
    dirty = false;
    return run_builder(pl_name);
}
