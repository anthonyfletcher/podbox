/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/bitmap/list-skinned.c
 * Copyright (C) 2011 by Jonathan Gordon
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * Paints a list using a skin-defined %Vl viewport instead of the core
 * renderer, including album-art rows. Configured per screen by the skin
 * engine.
 *
 * Parts, in order:
 *   - the row layout per screen: skinlist_set_cfg(), and skinlist_settle()
 *     for a draw that would come before the bar sets it again
 *   - the row being drawn, as the skin's %L tags ask after it: text, icon,
 *     kind, value, range, disc, track position and art
 *   - the list's geometry: art rows, row heights, columns, line count and
 *     the scrollbar
 *   - skinlist_draw(): each visible row through the layout's %Vl viewports,
 *     the selected row on its own copies so its scrolling lines keep their
 *     place
 ****************************************************************************/

#include "config.h"
#include "system.h"
#include "lcd.h"
#include "font.h"
#include "button.h"
#include "string.h"
#include "settings/settings.h"
#include "kernel.h"
#include "file.h"

#include "input/action.h"
#include "draw/screen_access.h"
#include "list.h"
#include "list_select.h"
#include "draw/scrollbar.h"
#include "lang.h"
#include "sound.h"
#include "draw/viewport.h"
#include "skin/statusbar_skinned.h"
#include "skin/skin_engine.h"
#include "skin/skin_display.h"
#include "skin/skin_albumart_color.h"
#include "system/appevents.h"

static struct listitem_viewport_cfg *listcfg[NB_SCREENS] = {NULL};
static struct gui_synclist *current_list;

/* Working copies of the selected row's viewports, one per %Vl in the layout.
 *
 * The selected row cannot draw straight from the skin buffer the way the other
 * rows do: its scrolling lines outlive the draw, and the scroll engine keeps a
 * *pointer* to the viewport rather than a snapshot of it. So each viewport that
 * can hold a live line needs its own address: in a shared one, a later
 * viewport's geometry captures an earlier viewport's scrolling line, which then
 * animates at the wrong y.
 *
 * Static rather than per-cfg because only one list draws at a time per screen,
 * and skinlist_set_cfg() retires the lines when that changes. A layout with
 * more viewports than slots shares the last one among the overflow, which then
 * has that fault. */
#define SKINLIST_SEL_VPS 24
static struct skin_viewport selected_vps[NB_SCREENS][SKINLIST_SEL_VPS];

static void skinlist_stop_selected_scroll(enum screen_type screen)
{
    for (int i = 0; i < SKINLIST_SEL_VPS; i++)
        screens[screen].scroll_stop_viewport(&selected_vps[screen][i].vp);
}

static int current_row;
static int current_column;
static bool needs_scrollbar[NB_SCREENS];
/* What %?LB last answered, and whether the skin asks at all: a skin that
 * lays its rows out by it must hear the answer before the rows draw */
static bool scrollbar_seen[NB_SCREENS], scrollbar_asked[NB_SCREENS];

/* Times the row layout has been dropped, which skinlist_settle() asks after */
static unsigned cfg_drops[NB_SCREENS];
static unsigned cfg_settled[NB_SCREENS];

void skinlist_set_cfg(enum screen_type screen,
                      struct listitem_viewport_cfg *cfg)
{
    if (!cfg)
        cfg_drops[screen]++;
    if (listcfg[screen] != cfg)
    {
        if (listcfg[screen])
            skinlist_stop_selected_scroll(screen);
        listcfg[screen] = cfg;
        /* The old list's scrollbar, and whether the skin asks after one, go
         * with the layout, but only when the layout goes: a skin choosing
         * between two by %?LB swaps them for the same list, and clearing it
         * then would swap them back. The render that sets a layout again
         * asks again, before the list draws by it. */
        if (!cfg)
            needs_scrollbar[screen] = scrollbar_seen[screen]
                                    = scrollbar_asked[screen] = false;
        current_list = NULL;
        current_column = -1;
        current_row = -1;
    }
}

static bool skinlist_is_configured(enum screen_type screen,
                                    struct gui_synclist *list)
{
    return (listcfg[screen] != NULL) &&
            (!list || (list && list->selected_size == 1));
}

/* The row layout is dropped by every theme toggle -- a screen pushed or
 * popped, a dialog, a UI viewport switch -- and only a render of the bar sets
 * it again, which can come after the list's next draw: that draw is then
 * unskinned, at the font's row height. So a list about to draw with none, on
 * a bar that has one, renders the bar first, with the list's own title for
 * a skin that chooses by %Lt. Once per drop: a skin that leaves this list
 * plain leaves it unset again, and is not rendered for it on every draw. */
void skinlist_settle(enum screen_type screen, struct gui_synclist *list)
{
    static bool settling;

    if (settling || listcfg[screen] || list->selected_size != 1
        || cfg_settled[screen] == cfg_drops[screen]
        || !viewportmanager_theme_enabled(screen)
        || !sb_skin_has_rows(screen))
        return;
    cfg_settled[screen] = cfg_drops[screen];
    settling = true;
    if (list->title)
        sb_set_title_text(list->title, list->title_icon, screen);
    sb_skin_settle(screen);
    settling = false;
}
static int current_drawing_line;
static int offset_to_item(int offset, bool wrap)
{
    int item = current_drawing_line + offset;
    if (!current_list || current_list->nb_items == 0)
        return -1;
    if (item < 0)
    {
        if (!wrap)
            return -1;
        else
            item = (item + current_list->nb_items) % current_list->nb_items;
    }
    else if (item >= current_list->nb_items && !wrap)
        return -1;
    else
        item = item % current_list->nb_items;
    return item;
}

int skinlist_get_item_number()
{
    return current_drawing_line;
}

int skinlist_get_item_row()
{
    return current_row;
}

int skinlist_get_item_column()
{
    return current_column;
}


const char* skinlist_get_item_text(int offset, bool wrap, char* buf, size_t buf_size)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list)
        return NULL;
    const char* ret = current_list->callback_get_item_name(
                    item, current_list->data, buf, buf_size);
    ret = P2STR((unsigned char*)ret);
    /* A skin with %Lm draws the mark itself */
    if (sb_skin_has_mark(SCREEN_MAIN))
        return ret;
    return list_select_decorate(current_list, item, ret, buf, buf_size);
}

int skinlist_item_mark(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list)
        return -1;
    return list_select_row_state(current_list, item);
}

enum themable_icons skinlist_get_item_icon(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list || current_list->callback_get_item_icon == NULL)
        return Icon_NOICON;
    return current_list->callback_get_item_icon(item, current_list->data);
}

enum list_row_kind skinlist_get_item_kind(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list || !current_list->callback_get_item_kind)
        return LIST_ROW_PLAIN;
    return current_list->callback_get_item_kind(item, current_list->data);
}

const char* skinlist_get_item_value(int offset, bool wrap,
                                    char* buf, size_t buf_size)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list || !current_list->callback_get_item_value)
        return NULL;
    const char* ret = current_list->callback_get_item_value(
                    item, current_list->data, buf, buf_size);
    return ret ? P2STR((unsigned char*)ret) : NULL;
}

const char *skinlist_get_selected_description(char *buf, int buf_size)
{
    if (!current_list || !current_list->callback_get_item_description
        || current_list->selected_item < 0
        || current_list->selected_item >= current_list->nb_items)
        return NULL;
    return current_list->callback_get_item_description(
                current_list->selected_item, current_list->data, buf, buf_size);
}

int skinlist_get_item_range(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list || !current_list->callback_get_item_range)
        return -1;
    return current_list->callback_get_item_range(item, current_list->data);
}

bool skinlist_item_is_playing(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list || !current_list->callback_item_is_playing)
        return false;
    return current_list->callback_item_is_playing(item, current_list->data);
}

int skinlist_get_item_disc(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);

    if (item < 0 || !current_list || !current_list->callback_get_item_disc
        || !current_list->callback_get_item_kind
        || current_list->callback_get_item_kind(item, current_list->data)
           != LIST_ROW_TRACK)
        return -1;
    return current_list->callback_get_item_disc(item, current_list->data);
}

long skinlist_get_item_length(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);

    if (item < 0 || !current_list || !current_list->callback_get_item_length
        || !current_list->callback_get_item_kind
        || current_list->callback_get_item_kind(item, current_list->data)
           != LIST_ROW_TRACK)
        return 0;
    return current_list->callback_get_item_length(item, current_list->data);
}

/* The tracks in rows [0, counted_to) of the list whose generation is
 * counted_generation. The count is kept across draws and walked to each row
 * asked for, so a wheel step costs a few kind() calls, not a recount. */
static unsigned counted_generation;
static int counted_nb_items, counted_to = -1, counted;

int skinlist_get_item_position(int offset, bool wrap)
{
    int item = offset_to_item(offset, wrap);
    list_get_kind *kind;
    void *data;

    if (item < 0 || !current_list || !current_list->callback_get_item_kind)
        return -1;
    kind = current_list->callback_get_item_kind;
    data = current_list->data;
    if (kind(item, data) != LIST_ROW_TRACK || current_list->unnumbered)
        return -1;
    if (current_list->callback_get_item_number)
    {
        int own = current_list->callback_get_item_number(item, data);

        if (own > 0)
            return own;
    }
    if (current_list->count_down)
        return current_list->nb_items - item;
    if (current_list->callback_get_item_disc)
    {
        /* A disc is a few dozen rows at most, so walked back each time */
        list_get_disc *disc = current_list->callback_get_item_disc;
        int d = disc(item, data), n = 1;

        while (--item >= 0 && kind(item, data) == LIST_ROW_TRACK
               && disc(item, data) == d)
            n++;
        return n;
    }

    if (counted_generation != current_list->generation
        || counted_nb_items != current_list->nb_items
        || counted_to < 0 || item < counted_to - item)  /* nearer the top */
    {
        counted_generation = current_list->generation;
        counted_nb_items = current_list->nb_items;
        counted_to = 0;
        counted = 0;
    }
    for (; counted_to < item; counted_to++)
    {
        if (kind(counted_to, data) == LIST_ROW_TRACK)
            counted++;
    }
    for (; counted_to > item; counted_to--)
    {
        if (kind(counted_to - 1, data) == LIST_ROW_TRACK)
            counted--;
    }
    return counted + 1;
}

const struct bitmap* skinlist_get_item_albumart(int offset, bool wrap,
                                                struct dim *size,
                                                const struct img_filter *filter,
                                                uint32_t filter_hash)
{
    int item = offset_to_item(offset, wrap);
    if (item < 0 || !current_list || current_list->callback_get_item_albumart == NULL)
        return NULL;
    return current_list->callback_get_item_albumart(item, current_list->data,
                                                    size, filter, filter_hash);
}

/* Whether the current list is an album-art list -- one with an album-art
 * callback and a row height named for that case. This is what %?La tests, so a
 * theme can lay art rows out differently (art + inset text) from ordinary rows
 * sharing the same list config. It's a list-level property (every row is the
 * same height), so the item offset is irrelevant.
 *
 * The art height only has to match the skin's own pitch, not beat it. A cover
 * that fills its row exactly is a deliberate layout -- one row's art meets the
 * next's with no gap down the screen -- and requiring a taller row would take
 * the theme's art rows away with nothing to say why. Shorter than the pitch is
 * not an art row; a height that small names nothing to lay out. */
bool skinlist_item_is_art_row(enum screen_type screen, int offset, bool wrap)
{
    (void)offset; (void)wrap;
    if (!current_list ||
        current_list->callback_get_item_albumart == NULL ||
        listcfg[screen] == NULL || listcfg[screen]->tile)
    {
        return false;
    }
    return list_item_height(current_list, screen) >= listcfg[screen]->height;
}

static bool is_selected = false;
bool skinlist_is_selected_item(void)
{
    return is_selected;
}

/* The skin's own row pitch (%Lb height) when a non-tiled skinned list is drawing
 * `list`; -1 otherwise, so list_item_height() falls back to the font height. */
int skinlist_row_height(enum screen_type screen, struct gui_synclist *list)
{
    if (!skinlist_is_configured(screen, list) || listcfg[screen]->tile)
        return -1;
    return listcfg[screen]->height;
}

/* Zero unless this list draws art AND the skin named a height for that case, so
 * a caller can ask without first working out which of the two it is looking at.
 * The art test is the callback, the same one skinlist_item_is_art_row() opens
 * with -- a list has art rows exactly when something can supply the art. */
int skinlist_art_row_height(enum screen_type screen, struct gui_synclist *list)
{
    /* skinlist_is_configured() tolerates a NULL list; this one reads a field of
     * it, so the check has to be its own. */
    if (!list || !skinlist_is_configured(screen, list) || listcfg[screen]->tile)
        return 0;
    if (listcfg[screen]->art_height <= 0 ||
        list->callback_get_item_albumart == NULL)
        return 0;
    return listcfg[screen]->art_height;
}

/* One unless the config tiles, so a caller can divide by this unconditionally.
 * The MAX() is not decoration: a %Lb wider than its %Vi divides to zero, and
 * the caller's next move is to divide by what comes back. */
int skinlist_get_columns(enum screen_type screen, struct gui_synclist *list)
{
    if (!list || !skinlist_is_configured(screen, list) || !listcfg[screen]->tile)
        return 1;
    return MAX(1, list->parent[screen]->width / listcfg[screen]->width);
}

int skinlist_get_line_count(enum screen_type screen, struct gui_synclist *list)
{
    struct viewport *parent = (list->parent[screen]);
    if (!skinlist_is_configured(screen, list))
        return -1;
    /* Zero is a real answer, and must stay one: a %Vi UI viewport smaller than a
     * single %Lb row fits no rows, and skinlist_draw() hands the list back to
     * the core renderer rather than drawing an empty box (see there). Do not
     * floor this at one to "always draw something" -- that makes the skinned
     * renderer lay out a row against a config that has no room for it, and it
     * faults inside skin_render_viewport(). */
    if (listcfg[screen]->tile == true)
    {
        int rows = (parent->height / listcfg[screen]->height);
        int cols = (parent->width / listcfg[screen]->width);
        return rows*cols;
    }
    /* uniform rows: how many of the list's row height fit in the viewport */
    return parent->height / list_item_height(list, screen);
}

static int current_item;
static int current_nbitems;
static int current_first, current_shown;
bool skinlist_needs_scrollbar(enum screen_type screen)
{
    scrollbar_asked[screen] = true;
    scrollbar_seen[screen] = needs_scrollbar[screen];
    return needs_scrollbar[screen];
}

void skinlist_get_scrollbar(int* nb_item, int* first_shown, int* last_shown)
{
    if (!skinlist_is_configured(0, NULL))
    {
        *nb_item = 0;
        *first_shown = 0;
        *last_shown = 0;
    }
    else
    {
        *nb_item = current_item;
        *first_shown = 0;
        *last_shown = current_nbitems - 1; /* an index, not a count */
    }
}

void skinlist_get_scrollbar_page(int *nb_items, int *first, int *shown)
{
    bool live = skinlist_is_configured(0, NULL);

    *nb_items = live ? current_nbitems : 0;
    *first = live ? current_first : 0;
    *shown = live ? current_shown : 0;
}

/* The right edge of the widest %Vl in the row layout that fits the list's
 * viewport, `limit` wide: one reaching past it belongs to a wider %Vi's
 * layout sharing the label, and the list clips it anyway */
static int skinlist_rows_width(struct wps_data *data, const char *label,
                               int limit)
{
    int w = 0;
    struct skin_element *viewport;
    for (viewport = SKINOFFSETTOPTR(get_skin_buffer(data), data->tree);
         viewport;
         viewport = SKINOFFSETTOPTR(get_skin_buffer(data), viewport->next))
    {
        struct skin_viewport *svp =
            SKINOFFSETTOPTR(get_skin_buffer(data), viewport->data);
        char *vp_label = svp ?
            SKINOFFSETTOPTR(get_skin_buffer(data), svp->label) : NULL;
        if (!vp_label || strcmp(label, vp_label))
            continue;
        if (svp->vp.x + svp->vp.width > w &&
            svp->vp.x + svp->vp.width <= limit)
            w = svp->vp.x + svp->vp.width;
    }
    return w;
}

bool skinlist_draw(struct screen *display, struct gui_synclist *list)
{
    int cur_line, display_lines;
    const int screen = display->screen_type;
    struct viewport *parent = (list->parent[screen]);
    char* label = NULL;
    const int list_start_item = list->start_item[screen];
    struct gui_wps wps;
    if (!skinlist_is_configured(screen, list))
        return false;

    /* Re-assert the title, as the unskinned renderer does in list_render.c.
     * toggle_theme() clears it whenever the theme is switched off, which is
     * what any full-screen takeover does, and nothing restores it on the way
     * back -- so without this the list returns with no title and the default
     * icon until something calls gui_synclist_set_title() again. */
    if (list->title)
        sb_set_title_text(list->title, list->title_icon, screen);

    current_list = list;
    dynamic_colors_check_extraction(-1);
    wps.display = display;
    wps.data = listcfg[screen]->data;
    display_lines = skinlist_get_line_count(screen, list);
    /* No room for even one row -- a %Vi shorter than the skin's %Lb pitch. Give
     * the list back to the core renderer (gui_synclist_draw falls through to
     * list_draw when this returns false), which clips a row instead. An empty
     * box would be no better than the fault that comes of forcing a row
     * through a config with no room for it. */
    if (display_lines < 1)
        return false;
    label = (char *)SKINOFFSETTOPTR(get_skin_buffer(wps.data), listcfg[screen]->label);
    if (!label)
        return false;

    display->set_viewport(parent);
    unsigned int dc_saved_fg = parent->fg_pattern;
    unsigned int dc_saved_bg = parent->bg_pattern;

    /* The parent's colours are already resolved: it is a copy of the skin's UI
     * viewport, which skin_render() resolves in place from its own stored
     * originals. Resolving them again here maps an album-derived colour as
     * though it were a colour the theme had named -- the background comes back
     * turned a second time, and the area no row covers ends up a different
     * colour from the rows themselves.
     *
     * Only where there is no theme is there anything to resolve, because the
     * viewport was then filled from the global settings and nothing else has
     * touched it. Same rule as list_render.c. */
    if (!viewportmanager_theme_enabled(screen))
    {
        parent->fg_pattern = dynamic_colors_resolve(dc_saved_fg);
        parent->bg_pattern = dynamic_colors_resolve(dc_saved_bg);
    }
    display->set_foreground(parent->fg_pattern);
    display->set_background(parent->bg_pattern);
    current_item = list->selected_item;
    current_nbitems = list->nb_items;
    current_first = list_start_item;
    current_shown = display_lines;
    needs_scrollbar[screen] = list->nb_items > display_lines;
    /* The bar chose this layout before the list knew whether it overflows:
     * render the bar again with the answer, and draw by what it chooses */
    static bool resettling;
    if (scrollbar_asked[screen] && !resettling
        && scrollbar_seen[screen] != needs_scrollbar[screen])
    {
        bool drawn;
        resettling = true;
        sb_skin_settle(screen);
        drawn = skinlist_draw(display, list);
        resettling = false;
        return drawn;
    }
    /* A skin's scroll bar beside rows narrower than the list is the skin's to
     * draw: clearing it here would flush a frame without it on every move.
     * Trap: a skin may declare a %Lb width narrower than the rows it draws,
     * so the clear spans their %Vl extent too. */
    int rows_w = parent->width;
    if (scrollbar_asked[screen] && needs_scrollbar[screen]
        && !listcfg[screen]->tile)
        rows_w = MAX(listcfg[screen]->width,
                     skinlist_rows_width(wps.data, label, parent->width));
    if (rows_w < parent->width)
        screen_clear_area(display, 0, 0, rows_w, parent->height);
    else
        display->clear_viewport();

    const int row_height = list_item_height(list, screen);  /* uniform */
    int row_top = 0;    /* top of the current row, relative to parent */

    /* Tall (album) rows rarely divide the viewport evenly, leaving dead space at
     * the bottom. Centre them in that leftover so the list isn't top-heavy --
     * only for lists taller than the skin's own pitch; ordinary menus stay
     * top-aligned. The offset uses the (uniform) height, so it stays put while
     * scrolling rather than jumping near the list's end. */
    if (row_height > listcfg[screen]->height && list->nb_items > 0)
        row_top = (parent->height % row_height) / 2;

    for (cur_line = 0; cur_line < display_lines; cur_line++)
    {
        struct skin_element* viewport;
        struct skin_viewport* skin_viewport = NULL;
        if (list_start_item+cur_line+1 > list->nb_items)
            break;
        current_drawing_line = list_start_item+cur_line;
        is_selected = list_start_item+cur_line == list->selected_item;
        /* Nth matching %Vl takes the Nth slot, so a viewport keeps the same
         * address from one draw to the next and its scrolling line with it. */
        int sel_slot = 0;

        for (viewport = SKINOFFSETTOPTR(get_skin_buffer(wps.data), listcfg[screen]->data->tree);
             viewport;
             viewport = SKINOFFSETTOPTR(get_skin_buffer(wps.data), viewport->next))
        {
            int original_x, original_y, original_w, original_h;
            skin_viewport = SKINOFFSETTOPTR(get_skin_buffer(wps.data), viewport->data);
            char *viewport_label = NULL;
            if (skin_viewport)
                viewport_label = SKINOFFSETTOPTR(get_skin_buffer(wps.data), skin_viewport->label);
            if (viewport->children == 0 || !viewport_label ||
                (skin_viewport->label && strcmp(label, viewport_label))
                )
                continue;
            if (is_selected)
            {
                struct skin_viewport *sel = &selected_vps[screen][sel_slot];
                if (sel_slot < SKINLIST_SEL_VPS - 1)
                    sel_slot++;
                /* Retire last draw's line before reusing this slot, so it
                 * cannot animate against the geometry we are about to write. */
                display->scroll_stop_viewport(&sel->vp);
                memcpy(sel, skin_viewport, sizeof(struct skin_viewport));
                skin_viewport = sel;
            }
            original_x = skin_viewport->vp.x;
            original_y = skin_viewport->vp.y;
            original_w = skin_viewport->vp.width;
            original_h = skin_viewport->vp.height;
            if (listcfg[screen]->tile)
            {
                int cols = (parent->width / listcfg[screen]->width);
                current_column = (cur_line)%cols;
                current_row = (cur_line)/cols;

                skin_viewport->vp.x = parent->x + listcfg[screen]->width*current_column + original_x;
                skin_viewport->vp.y = parent->y + listcfg[screen]->height*current_row + original_y;
            }
            else
            {
                current_column = 1;
                current_row = cur_line;
                skin_viewport->vp.x = parent->x + original_x;
                skin_viewport->vp.y = parent->y + original_y + row_top;
                /* row_top is where this row starts; each %Vl keeps its declared
                 * height and positions its elements within the row (e.g. a cover
                 * on the left and the name bar centred beside it), rather than
                 * stretching to fill a taller row. */
            }
            /* Clip to the parent: a pitch smaller than the %Vl extent moves
             * the last row past it, and past the framebuffer when the %Vi
             * reaches the bottom of the LCD. */
            int room_w = parent->x + parent->width - skin_viewport->vp.x;
            int room_h = parent->y + parent->height - skin_viewport->vp.y;
            if (room_w <= 0 || room_h <= 0)
            {
                skin_viewport->vp.x = original_x;
                skin_viewport->vp.y = original_y;
                continue;
            }
            if (skin_viewport->vp.width > room_w)
                skin_viewport->vp.width = room_w;
            if (skin_viewport->vp.height > room_h)
                skin_viewport->vp.height = room_h;
            display->set_viewport(&skin_viewport->vp);
            /* Dynamic colors: resolve from stored originals */
            skin_viewport->vp.fg_pattern =
                dynamic_colors_resolve(skin_viewport->dc_orig_fg);
            skin_viewport->vp.bg_pattern =
                dynamic_colors_resolve(skin_viewport->dc_orig_bg);
            display->set_foreground(skin_viewport->vp.fg_pattern);
            display->set_background(skin_viewport->vp.bg_pattern);
            /* Set images to not to be displayed */
            struct skin_token_list *imglist = SKINOFFSETTOPTR(get_skin_buffer(wps.data), wps.data->images);
            while (imglist)
            {
                struct wps_token *token = SKINOFFSETTOPTR(get_skin_buffer(wps.data), imglist->token);
                struct gui_img *img = NULL;
                if (token)
                    img = SKINOFFSETTOPTR(get_skin_buffer(wps.data), token->value.data);
                if (img)
                    img->display = -1;
                imglist = SKINOFFSETTOPTR(get_skin_buffer(wps.data), imglist->next);
            }
            /* The child list holds skinoffset_t, not pointers. Reading it as
             * struct skin_element** takes a pointer's worth of bytes per entry,
             * which on a 64-bit host is twice the stride: the offset comes back
             * with the next entry's bytes stuck on its top half, and rendering
             * it lands far outside the buffer. Same declaration get_child()
             * uses in skin_render.c. On the player the two widths coincide, so
             * the fault shows only in the simulator. */
            OFFSETTYPE(struct skin_element*) *children =
                SKINOFFSETTOPTR(get_skin_buffer(wps.data), viewport->children);
            struct skin_element *first = children ?
                SKINOFFSETTOPTR(get_skin_buffer(wps.data), children[0]) : NULL;
            if (first)
                skin_render_viewport(first, &wps, skin_viewport,
                                     SKIN_REFRESH_ALL);
            wps_display_images(&wps, &skin_viewport->vp);
            /* force disableing scroll because it breaks later */
            if (!is_selected)
            {
                /* skin_viewport points into the skin buffer here (the selected
                 * row works on a copy), so every field we moved must go back */
                display->scroll_stop_viewport(&skin_viewport->vp);
                skin_viewport->vp.x = original_x;
                skin_viewport->vp.y = original_y;
                skin_viewport->vp.width = original_w;
                skin_viewport->vp.height = original_h;
            }
        }
        row_top += row_height;
    }
    current_column = -1;
    current_row = -1;
    parent->fg_pattern = dc_saved_fg;
    parent->bg_pattern = dc_saved_bg;
    display->set_viewport(parent);
    if (!gui_synclist_flush_inhibited())
        list_flush(display, parent);
    /* A custom scrollbar is drawn by the skin, and nothing else tells the skin
     * that the list moved -- so without this the bar lags behind the selection
     * by however long the status bar's rate limiter holds off the next update.
     * This only lifts the rate limit; it does not force a full refresh. */
    sb_skin_force_next_update();
    current_drawing_line = list->selected_item;
    return true;
}
