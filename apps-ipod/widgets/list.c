/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/list.c
 * Copyright (C) 2005 by Kevin Ferrare
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The scrollable list widget: state, selection, scrolling, voicing, and
 * the standard input loop (list_do_action, simplelist_show_list).
 * Delegates painting to list_render.c or list_skinned.c.
 *
 * The list never holds the items. Callers give it a count and a set of
 * callbacks -- get_name, get_icon, get_color, get_talk -- and it asks for one
 * item at a time by index, only for the rows currently on screen. That is why
 * a list of ten thousand tracks costs nothing to open, and why the callbacks
 * must be cheap and must not yield.
 *
 * "Synclist" means synchronised across screens: one logical list can be shown
 * on the main LCD and the remote at once, so per-screen state (which line is
 * at the top, how many lines fit) is arrays indexed by screen, while the
 * selection is shared. Most FOR_NB_SCREENS loops here exist for that reason.
 *
 * Parts, in order:
 *   - geometry: item height, how many lines fit, title space
 *   - init and display settings
 *   - selection and scrolling, keeping the selection on screen
 *   - voicing the selected item
 *   - list_do_action(): turning button actions into list movement
 *   - simplelist_*: the convenience wrapper for a quick list screen
 ****************************************************************************/
#include <stdarg.h>
#include "config.h"
#include "lcd.h"
#include "font.h"
#include "button.h"
#include "string.h"
#include "settings/settings.h"
#include "kernel.h"
#include "system.h"

#include "input/action.h"
#include "draw/screen_access.h"
#include "list.h"
#include "draw/scrollbar.h"
#include "lang.h"
#include "sound.h"
#include "system/app_util.h"
#include "audio/sound_feedback.h"
#include "system/shutdown.h"
#include "system/volume.h"
#include "audio.h"                /* audio_next, audio_prev */
#include "speech/talk.h"
#include "speech/speech.h"
#include "draw/viewport.h"
#include "system/appevents.h"
#include "skin/statusbar_skinned.h"
#include "skin/skin_albumart_color.h"
#include "database/tagcache.h"
#include "metadata/art_cache.h"
#include "draw/transition.h"
#include "choice_card.h"

/* The minimum number of pending button events in queue before starting
 * to limit list drawing interval.
 */
#define FRAMEDROP_TRIGGER 6

void list_draw(struct screen *display, struct gui_synclist *list);

static long last_dirty_tick;
static struct viewport parent[NB_SCREENS];
static struct gui_synclist *current_lists;
static bool need_full_update = false;
static unsigned last_generation;   /* the last gui_synclist.generation issued */

bool list_need_full_update(void)
{
    bool ret = need_full_update;
    need_full_update = false;
    return ret;
}

void list_flush(struct screen *display, struct viewport *parent)
{
    struct skin_dirty_rect dr[SKIN_MAX_DIRTY_RECTS];
    int nrects = skin_take_dirty_rects(display->screen_type, dr);

    if (list_need_full_update())
    {
        display->set_viewport(NULL);
        display->update();
        sb_skin_force_next_update();
    }
    else
    {
        /* Whatever the skin repainted around the list, then the rows.
         * Several small regions beat one whole screen: the skin usually
         * owes a clock and a scrollbar, which together are a couple of
         * thousand pixels against the display's seventy-odd. The viewport
         * is put back before the rows so this leaves it where the plain
         * update_viewport() always did. */
        if (nrects > 0)
        {
            display->set_viewport(NULL);
            for (int r = 0; r < nrects; r++)
                display->update_rect(dr[r].x, dr[r].y, dr[r].w, dr[r].h);
            display->set_viewport(parent);
            sb_skin_force_next_update();
        }
        display->update_viewport();
    }
}

static bool list_is_dirty(struct gui_synclist *list)
{
    return TIME_BEFORE(list->dirty_tick, last_dirty_tick);
}

static void list_force_reinit(unsigned short id, void *param)
{
    (void)id;
    (void)param;
    last_dirty_tick = current_tick;
}

void list_init(void)
{
    last_dirty_tick = current_tick;
    add_event(GUI_EVENT_THEME_CHANGED, list_force_reinit);
}

/* Has the .sbs moved the UI viewport out from under us?
 *
 * A skin can switch %VI from inside a conditional, so the themed viewport can
 * change shape while a list is on screen. %VI is SKIN_REFRESH_STATIC and only
 * reaches us through list_init_viewports(), but the row config (%Lb) is
 * DYNAMIC and takes effect immediately -- so the skin can widen its rows while
 * our parent is still narrow. The rows then draw outside the parent, and since
 * skinlist_draw() clears only the parent, whatever lands beyond it is never
 * erased and accumulates as the selection moves.
 *
 * This is checked on the draw path rather than driven by an event, because the
 * event that would announce it (GUI_EVENT_NEED_UI_UPDATE) is only sent on a
 * full statusbar refresh, which does not happen for every skin state change.
 * Only lists on the shared themed parent follow the UI viewport. */
static bool list_ui_viewport_moved(struct gui_synclist *list)
{
    if (*list->parent != &parent[SCREEN_MAIN])
        return false;

    FOR_NB_SCREENS(i)
    {
        struct viewport vp;
        viewport_set_defaults(&vp, i);
        if (vp.x != parent[i].x || vp.y != parent[i].y ||
            vp.width != parent[i].width || vp.height != parent[i].height)
            return true;
    }
    return false;
}

static void list_init_viewports(struct gui_synclist *list)
{
    bool parent_used = (*list->parent == &parent[SCREEN_MAIN]);

    if (parent_used)
    {
        FOR_NB_SCREENS(i)
        {
            gui_synclist_set_viewport_defaults(list->parent[i], i);
        }
    }
    list->dirty_tick = last_dirty_tick;
}

static int list_nb_lines(struct gui_synclist *list, enum screen_type screen)
{
    struct viewport *vp = list->parent[screen];
    return vp->height / list->line_height[screen];
}

bool list_display_title(struct gui_synclist *list, enum screen_type screen)
{
    /* Deliberately the *uniform* line count: this asks "is the viewport tall
     * enough to spare a row for a title", which is about text rows, not about
     * however tall the items happen to be. */
    return list->title != NULL &&
        !sb_set_title_text(list->title, list->title_icon, screen) &&
        list_nb_lines(list, screen) > 2;
}

int list_item_height(struct gui_synclist *list, enum screen_type screen)
{
    /* A height the skin named for art rows wins, then an explicit uniform
     * override, then the skin's own row height (%Lb) for a skinned list -- NOT
     * the font height, so an ordinary row keeps the pitch the theme drew its
     * decoration for -- else the viewport font.
     *
     * The skin comes first so that declaring the height is the whole opt-in: a
     * theme that says nothing goes on taking the override, which the browser
     * fills from `database art row height`. */
    int a = skinlist_art_row_height(screen, list);
    if (a > 0)
        return a;

    if (list->line_height_override > 0)
        return list->line_height_override;

    int h = skinlist_row_height(screen, list);
    if (h < 1)
        h = list->line_height[screen];
    return h;
}

/* Pixels the items themselves get: the parent viewport, less the title row when
 * the list draws its own title. A skin-configured list draws items across the
 * whole parent (the SBS owns its title), so nothing is reserved there. */
static int list_items_avail_height(struct gui_synclist *list,
                                   enum screen_type screen)
{
    int h = list->parent[screen]->height;
    if (skinlist_get_line_count(screen, list) < 0 &&
        list_display_title(list, screen))
    {
        h -= list->line_height[screen];
    }
    return h;
}

int list_get_nb_lines(struct gui_synclist *list, enum screen_type screen)
{
    int lines = skinlist_get_line_count(screen, list);
    if (lines >= 0)
        return lines;

    /* Non-skinned list: uniform rows, so it's just how many fit. */
    return list_items_avail_height(list, screen) /
           list_item_height(list, screen);
}

void list_init_item_height(struct gui_synclist *list, enum screen_type screen)
{
    struct viewport *vp = list->parent[screen];
    int line_height = font_get(vp->font)->height;
    list->line_height[screen] = line_height;
}

static void gui_synclist_init_display_settings(struct gui_synclist * list)
{
    struct user_settings *gs = &global_settings;
    list->scrollbar = gs->scrollbar;
    list->show_icons = gs->show_icons;
    list->scroll_paginated = gs->scroll_paginated;
    list->keyclick = gs->keyclick;
    list->talk_menu = gs->talk_menu;
    list->wraparound = gs->list_wraparound;
    list->cursor_style = gs->cursor_style;
}

/*
 * Initializes a scrolling list
 *  - gui_list : the list structure to initialize
 *  - callback_get_item_name : pointer to a function that associates a label
 *    to a given item number
 *  - data : extra data passed to the list callback
 *  - scroll_all :
 *  - selected_size :
 *  - parent : the parent viewports to use. NULL means the full screen minus
 *             statusbar if enabled. NOTE: new screens should NOT set this to NULL.
 */
void gui_synclist_init(struct gui_synclist * gui_list,
    list_get_name callback_get_item_name,
    void * data,
    bool scroll_all,
    int selected_size, struct viewport list_parent[NB_SCREENS]
    )
{
    gui_list->callback_get_item_icon = NULL;
    /* Every list starts without art. Left uninitialised this is stack garbage
     * for the many screens whose synclist is a local, and a skin asking a row
     * for its art then calls it as a function pointer. */
    gui_list->callback_get_item_albumart = NULL;
    gui_list->callback_get_item_name = callback_get_item_name;
    gui_list->line_height_override = 0;   /* default skin/font row height */
    gui_list->callback_speak_item = NULL;
    gui_list->callback_draw_item = NULL;
    gui_list->plain = false;
    gui_list->nb_items = 0;
    gui_list->selected_item = 0;
    gui_synclist_init_display_settings(gui_list);
    FOR_NB_SCREENS(i)
    {
        gui_list->start_item[i] = 0;
        gui_list->offset_position[i] = 0;
        if (list_parent)
            gui_list->parent[i] = &list_parent[i];
        else
            gui_list->parent[i] = &parent[i];
    }
    list_init_viewports(gui_list);
    FOR_NB_SCREENS(i)
        list_init_item_height(gui_list, i);
    gui_list->data = data;
    gui_list->scroll_all = scroll_all;
    gui_list->selected_size = selected_size;
    /* the skinned list draws one item per row; a multi-row selection cannot
     * be rendered from a stale cfg, so drop it */
    if (selected_size != 1)
        FOR_NB_SCREENS(i)
            skinlist_set_cfg(i, NULL);
    gui_list->title = NULL;
    gui_list->title_icon = Icon_NOICON;

    gui_list->scheduled_talk_tick = 0;

    gui_list->title_color = -1;
    gui_list->callback_get_item_color = NULL;
    gui_list->selection_color = NULL;
    gui_list->callback_get_item_kind = NULL;
    gui_list->callback_get_item_value = NULL;
    gui_list->callback_get_item_range = NULL;
    gui_list->callback_item_is_playing = NULL;
    gui_list->callback_get_item_description = NULL;
    gui_list->count_down = false;
    gui_list->unnumbered = false;
    gui_list->callback_get_item_disc = NULL;
    gui_list->callback_get_item_length = NULL;
    gui_list->callback_get_item_number = NULL;
    gui_list->generation = ++last_generation;
}

int gui_list_get_item_offset(struct gui_synclist * gui_list,
                            int item_width,
                            int text_pos,
                            struct screen * display,
                            struct viewport *vp)
{
    int item_offset = gui_list->offset_position[display->screen_type];

    if (!global_settings.offset_out_of_view)
    {
        int view_width = (vp->width - text_pos);
        /* if text is smaller than view */
        if (item_width <= view_width)
        {
            item_offset = 0;
        }
        /* if text got out of view  */
        else if (item_offset > item_width - view_width)
        {
            item_offset = item_width - view_width;
        }
    }

    return item_offset;
}

/* When set, the list draw renders to the framebuffer but skips the LCD flush.
 * Used to do a "settling" first pass (e.g. the double draw on a row-height
 * change) without the transient frame reaching the screen. */
static bool list_flush_inhibited = false;
void gui_synclist_inhibit_flush(bool inhibit)
{
    list_flush_inhibited = inhibit;
}
bool gui_synclist_flush_inhibited(void)
{
    return list_flush_inhibited;
}

/* The opening draw of a list screen, drawn twice.
 *
 * A skinned list's conditionals are shared state: on the first pass they still
 * hold whatever the previous screen left them at -- most visibly %?La, whose
 * album-layout viewports render the top row at the wrong height -- and only a
 * second pass sees what this screen set. Any keypress already produces that
 * second pass, which is why the wrong frame never survives interaction.
 *
 * The first pass is flush-inhibited, so it settles the conditionals without
 * ever reaching the panel. Only the opening draw needs this; redraws inside an
 * event loop already start from a settled state. */
void gui_synclist_draw_settled(struct gui_synclist *lists)
{
    gui_synclist_inhibit_flush(true);
    gui_synclist_draw(lists);
    gui_synclist_inhibit_flush(false);
    gui_synclist_draw(lists);
}

/*
 * Force a full screen update.
 */
void gui_synclist_layout(struct gui_synclist *gui_list)
{
    if (list_is_dirty(gui_list) || list_ui_viewport_moved(gui_list))
    {
        list_init_viewports(gui_list);
        FOR_NB_SCREENS(i)
            list_init_item_height(gui_list, i);
        gui_synclist_select_item(gui_list, gui_list->selected_item);
        need_full_update = true;
    }
}

/* Compared, never followed: the list it named may be gone */
static const struct gui_synclist *last_drawn;

bool gui_synclist_drawn_last(const struct gui_synclist *list)
{
    return list == last_drawn;
}

void gui_synclist_draw(struct gui_synclist *gui_list)
{
    last_drawn = gui_list;
    /* First, as it can move the UI viewport the layout is taken from */
    FOR_NB_SCREENS(i)
        skinlist_settle(i, gui_list);
    sb_skin_release();
    gui_synclist_layout(gui_list);
    FOR_NB_SCREENS(i)
    {
        if (gui_list->plain || !skinlist_draw(&screens[i], gui_list))
            list_draw(&screens[i], gui_list);
    }
}

/* sets up the list so the selection is shown correctly on the screen */
static void gui_list_put_selection_on_screen(struct gui_synclist * gui_list,
                                             enum screen_type screen)
{
    int nb_lines = list_get_nb_lines(gui_list, screen);
    int bottom = MAX(0, gui_list->nb_items - nb_lines);
    int new_start_item = gui_list->start_item[screen];
    int difference = gui_list->selected_item - gui_list->start_item[screen];
    const int scroll_limit_up   = (nb_lines < gui_list->selected_size+2 ? 0:1);
    const int scroll_limit_down = (scroll_limit_up+gui_list->selected_size);

    /* A grid scrolls by a row. The arithmetic below counts items, which on a
     * tiled list moves the top by one tile and shuffles every column sideways;
     * nothing is mis-drawn, so it reads as the grid being restless rather than
     * as a fault here. Working in rows and multiplying back keeps start_item a
     * multiple of the column count by construction, at both ends.
     *
     * Deliberately no lookahead. The linear path keeps a row of context below
     * the selection; with the two visible rows a cover grid actually has, that
     * would mean the selection could never occupy the bottom row and the grid
     * would scroll on every step through it. */
    int cols = skinlist_get_columns(screen, gui_list);
    if (cols > 1)
    {
        const int rows    = MAX(1, nb_lines / cols);
        const int visible = rows * cols;
        /* MAX() so an empty list does not lean on truncation toward zero. */
        const int last    = MAX(1, gui_list->nb_items) - 1;
        int start = gui_list->start_item[screen];
        int delta = gui_list->selected_item - start;
        int offset, full;

        /* Whole rows, and the top row keeps whatever offset into the list it
         * already had rather than being snapped to a multiple of the columns.
         * A database level opens scrolled past its special rows; holding the
         * offset leaves those in a part-row above the grid instead of giving
         * them two cells of the first screen, and moving down from there
         * costs nothing. Scrolling up to the very top is the one place the
         * offset can change, because item 0 has to reach the top row to be
         * seen at all. */
        if (delta < 0)
            start -= ((-delta + cols - 1) / cols) * cols;
        else if (delta >= visible)
            start += ((delta - visible) / cols + 1) * cols;
        if (start < 0)
            start = 0;

        /* Keep the last screenful full rather than trailing off into empty
         * rows -- in whole rows from wherever the top row sits, so the last
         * screen keeps its columns and shows a part-filled final row rather
         * than repeating tiles to fill itself. */
        offset = start % cols;
        full = last >= offset
             ? offset + MAX(0, (last - offset) / cols + 1 - rows) * cols : 0;
        if (start > full)
            start = full;

        gui_list->start_item[screen] = start;
        return;
    }

    if (gui_list->selected_size >= nb_lines)
    {
        new_start_item = gui_list->selected_item;
    }
    else if (gui_list->scroll_paginated)
    {
        nb_lines -= nb_lines%gui_list->selected_size;
        if (difference < 0 || difference >= nb_lines)
        {
            new_start_item = gui_list->selected_item -
                                (gui_list->selected_item%nb_lines);
        }
    }
    else if (difference <= scroll_limit_up) /* list moved up */
    {
        new_start_item = gui_list->selected_item - scroll_limit_up;
    }
    else if (difference > nb_lines - scroll_limit_down) /* list moved down */
    {
        new_start_item = gui_list->selected_item + scroll_limit_down - nb_lines;
    }
    if (new_start_item < 0)
        gui_list->start_item[screen] = 0;
    else if (new_start_item > bottom)
        gui_list->start_item[screen] = bottom;
    else
        gui_list->start_item[screen] = new_start_item;
}

static void edge_beep(struct gui_synclist * gui_list, bool wrap)
{
    if (gui_list->keyclick)
    {
        enum system_sound sound = SOUND_LIST_EDGE_BEEP_WRAP;
        if (!wrap) /* a bounce */
        {
            static long last_bounce_tick = 0;
            if(TIME_BEFORE(current_tick, last_bounce_tick+HZ/4))
                return;
            last_bounce_tick = current_tick;
            sound = SOUND_LIST_EDGE_BEEP_NOWRAP;
        }
        /* Next thing the list code will do is go speak the item, doing
           a talk_shutup() first. Shutup now so the beep is clearer, and
           make sure the subsequent shutup is skipped because otherwise
           it'd kill the pcm buffer. */
        if (gui_list->callback_speak_item) {
            talk_shutup();
            talk_force_enqueue_next();
            system_sound_play(sound);

            /* On at least x5: if, instead of the above shutup, I insert a
               sleep just after the beep_play() call, to delay the subsequent
               shutup and talk, then in some cases the beep is not played: if
               the end of a previous utterance is still playing from the pcm buf,
               the beep fails, even if there would seem to remain enough time
               to the utterance to mix in the beep. */

            /* Somehow, the following voice utterance is suppressed on e200,
               but not on x5. Work around... */
            sleep((40*HZ +999)/1000); /* FIXME:  Is this really needed? */
            talk_force_shutup();
        }
        else
            system_sound_play(sound);
    }
}

/* A list that says nothing of its own has its row read as it is shown,
 * once the synthesiser can. */
static int speak_row_text(int selected_item, void *data)
{
    struct gui_synclist *lists = data;
    char buf[MAX_PATH], value[64];
    const char *text = lists->callback_get_item_name(selected_item,
                                                     lists->data,
                                                     buf, sizeof(buf));
    if (text && *text)
        talk_text(text, false);
    if (lists->callback_get_item_value)
    {
        text = lists->callback_get_item_value(selected_item, lists->data,
                                              value, sizeof(value));
        if (text && *text)
            talk_text(text, true);
    }
    return 0;
}

/* Say the selected row: at once, or once the selection has stayed put for
 * TALK_SETTLE. */
static void _gui_synclist_speak_item(struct gui_synclist *lists, bool now)
{
    list_speak_item *cb = lists->callback_speak_item;
    void *cb_data = lists->data;
    if (!cb && lists->talk_menu && lists->callback_get_item_name
        && speech_enabled())
    {
        cb = speak_row_text;
        cb_data = lists;
    }
    if (cb && lists->nb_items != 0)
    {
        talk_shutup();
        if (!now)
            lists->scheduled_talk_tick = current_tick + TALK_SETTLE;
        else
        {
            lists->scheduled_talk_tick = 0; /* work done */
            cb(lists->selected_item, cb_data);
        }
    }
}

void gui_synclist_speak_item(struct gui_synclist *lists)
{
    if (lists->talk_menu)
    {
        /* Say List Titles: where this is, then what is selected in it */
        if (global_settings.talk_list_title && lists->title
            && lists->title[0])
        {
            talk_string(lists->title, false);
            talk_force_enqueue_next();
        }
        if (lists->nb_items == 0)
            talk_id(VOICE_EMPTY_LIST, true);
        else
            _gui_synclist_speak_item(lists, true);
    }
}

/*
 * Selects an item in the list
 *  - gui_list : the list structure
 *  - item_number : the number of the item which will be selected
 */
void gui_synclist_select_item(struct gui_synclist * gui_list, int item_number)
{
    if (item_number >= gui_list->nb_items || item_number < 0)
        return;
    if (item_number != gui_list->selected_item)
    {
        gui_list->selected_item = item_number;
        _gui_synclist_speak_item(gui_list, false);
    }
    FOR_NB_SCREENS(i)
        gui_list_put_selection_on_screen(gui_list, i);
}

/* Force the row drawn at the top of the screen, overriding the scroll margin
 * gui_synclist_select_item() applies. Call it right after selecting; it holds
 * until the selection next moves. */
int gui_synclist_get_nb_lines(struct gui_synclist * gui_list,
                              enum screen_type screen)
{
    return list_get_nb_lines(gui_list, screen);
}

void gui_synclist_set_top_item(struct gui_synclist * gui_list, int item_number)
{
    FOR_NB_SCREENS(i)
    {
        int bottom = MAX(0, gui_list->nb_items - list_get_nb_lines(gui_list, i));
        int top = item_number;
        if (top < 0)
            top = 0;
        else if (top > bottom)
            top = bottom;
        gui_list->start_item[i] = top;
    }
}

static void gui_list_select_at_offset(struct gui_synclist * gui_list,
                                      int offset, bool allow_wrap)
{
    if (gui_list->selected_size > 1)
    {
        offset *= gui_list->selected_size;
    }

    int new_selection = gui_list->selected_item + offset;
    int remain = (gui_list->nb_items - gui_list->selected_size);

    if (new_selection >= gui_list->nb_items)
    {
        new_selection = allow_wrap ? 0 : remain;
        edge_beep(gui_list, allow_wrap);
    }
    else if (new_selection < 0)
    {
        new_selection = allow_wrap ? remain : 0;
        edge_beep(gui_list, allow_wrap);
    }

    gui_synclist_select_item(gui_list, new_selection);
}

/*
 * Adds an item to the list (the callback will be asked for one more item)
 * - gui_list : the list structure
 */
void gui_synclist_add_item(struct gui_synclist * gui_list)
{
    gui_list->nb_items++;
    gui_list->generation = ++last_generation;
    /* if only one item in the list, select it */
    if (gui_list->nb_items == 1)
        gui_list->selected_item = 0;
}

/*
 * Removes an item to the list (the callback will be asked for one less item)
 * - gui_list : the list structure
 */
void gui_synclist_del_item(struct gui_synclist * gui_list)
{
    if (gui_list->nb_items > 0)
    {
        if (gui_list->selected_item == gui_list->nb_items-1)
            gui_list->selected_item--;
        gui_list->nb_items--;
        gui_list->generation = ++last_generation;
        gui_synclist_select_item(gui_list, gui_list->selected_item);
    }
}

/*
 * Set the title and title icon of the list. Setting title to NULL disables
 * both the title and icon. Use NOICON if there is no icon.
 */
void gui_synclist_set_title(struct gui_synclist * gui_list,
                            const char * title, enum themable_icons icon)
{
    gui_list->title = title;
    gui_list->title_icon = icon;
    FOR_NB_SCREENS(i)
        sb_set_title_text(title, icon, i);
    send_event(GUI_EVENT_ACTIONREDRAW, (void*)1);
}

void gui_synclist_set_nb_items(struct gui_synclist * lists, int nb_items)
{
    lists->nb_items = nb_items;
    lists->generation = ++last_generation;
    FOR_NB_SCREENS(i)
    {
        lists->offset_position[i] = 0;
    }
}
int gui_synclist_get_nb_items(struct gui_synclist * lists)
{
    return lists->nb_items;
}
int  gui_synclist_get_sel_pos(struct gui_synclist * lists)
{
    return lists->selected_item;
}
void gui_synclist_set_icon_callback(struct gui_synclist * lists,
                                    list_get_icon icon_callback)
{
    lists->callback_get_item_icon = icon_callback;
}

void gui_synclist_set_albumart_callback(struct gui_synclist * lists,
                                        list_get_albumart albumart_callback)
{
    lists->callback_get_item_albumart = albumart_callback;
}

void gui_synclist_set_row_height(struct gui_synclist * lists, int height)
{
    lists->line_height_override = height;
}

void gui_synclist_set_voice_callback(struct gui_synclist * lists,
                                     list_speak_item voice_callback)
{
    lists->callback_speak_item = voice_callback;
}

void gui_synclist_set_viewport_defaults(struct viewport *vp,
                                        enum screen_type screen)
{
    viewport_set_defaults(vp, screen);
}

void gui_synclist_set_color_callback(struct gui_synclist * lists,
                                     list_get_color color_callback)
{
    lists->callback_get_item_color = color_callback;
}

void gui_synclist_set_row_callbacks(struct gui_synclist * lists,
                                    list_get_kind kind_callback,
                                    list_get_name value_callback,
                                    list_is_playing playing_callback)
{
    lists->callback_get_item_kind = kind_callback;
    lists->generation = ++last_generation;
    lists->callback_get_item_value = value_callback;
    lists->callback_item_is_playing = playing_callback;
}

void gui_synclist_set_range_callback(struct gui_synclist * lists,
                                     list_get_range range_callback)
{
    lists->callback_get_item_range = range_callback;
}

void gui_synclist_set_number_callback(struct gui_synclist * lists,
                                      list_get_number number_callback)
{
    lists->callback_get_item_number = number_callback;
}

void gui_synclist_set_count_down(struct gui_synclist * lists, bool count_down)
{
    lists->count_down = count_down;
}

void gui_synclist_set_unnumbered(struct gui_synclist * lists, bool unnumbered)
{
    lists->unnumbered = unnumbered;
}

void gui_synclist_set_disc_callback(struct gui_synclist * lists,
                                    list_get_disc disc_callback)
{
    lists->callback_get_item_disc = disc_callback;
}

void gui_synclist_set_length_callback(struct gui_synclist * lists,
                                      list_get_length length_callback)
{
    lists->callback_get_item_length = length_callback;
}

void gui_synclist_set_description_callback(struct gui_synclist * lists,
                                           list_get_name callback)
{
    lists->callback_get_item_description = callback;
}

void gui_synclist_set_sel_color(struct gui_synclist * lists,
                                struct list_selection_color *list_sel_color)
{
    lists->selection_color = list_sel_color;
    if(list_sel_color)
    {
        FOR_NB_SCREENS(i) /* might need to be only SCREEN_MAIN */
        {
            lists->parent[i]->fg_pattern = list_sel_color->fg_color;
            lists->parent[i]->bg_pattern = list_sel_color->bg_color;
        }
    }
    else
        list_init_viewports(lists);
}

static void gui_synclist_select_next_page(struct gui_synclist * lists,
                                          enum screen_type screen,
                                          bool allow_wrap)
{
    int nb_lines = list_get_nb_lines(lists, screen);
    if (lists->selected_size > 1)
        nb_lines = MAX(1, nb_lines/lists->selected_size);

    gui_list_select_at_offset(lists, nb_lines, allow_wrap);
}

static void gui_synclist_select_previous_page(struct gui_synclist * lists,
                                              enum screen_type screen,
                                              bool allow_wrap)
{
    int nb_lines = list_get_nb_lines(lists, screen);
    if (lists->selected_size > 1)
        nb_lines = MAX(1, nb_lines/lists->selected_size);

    gui_list_select_at_offset(lists, -nb_lines, allow_wrap);
}

/*
 * Makes all the item in the list scroll by one step to the right.
 * Should stop increasing the value when reaching the widest item value
 * in the list.
 */
static void gui_synclist_scroll_right(struct gui_synclist * lists)
{
    FOR_NB_SCREENS(i)
    {
        /* FIXME: This is a fake right boundry limiter. there should be some
        * callback function to find the longest item on the list in pixels,
        * to stop the list from scrolling past that point */
        lists->offset_position[i] += global_settings.screen_scroll_step;
        if (lists->offset_position[i] > 1000)
            lists->offset_position[i] = 1000;
    }
}

/*
 * Makes all the item in the list scroll by one step to the left.
 * stops at starting position.
 */
static void gui_synclist_scroll_left(struct gui_synclist * lists)
{
    FOR_NB_SCREENS(i)
    {
        lists->offset_position[i] -= global_settings.screen_scroll_step;
        if (lists->offset_position[i] < 0)
            lists->offset_position[i] = 0;
    }
}

bool gui_synclist_keyclick_callback(int action, void* data)
{
    struct gui_synclist *lists = (struct gui_synclist *)data;

    /* Block the beep if we're at the end of the list and we're not wrapping. */
    if (lists->selected_item == 0)
    {
        if (action == ACTION_STD_PREVREPEAT)
            return false;
        if (action == ACTION_STD_PREV && !lists->wraparound)
            return false;
    }

    if (lists->selected_item == lists->nb_items - lists->selected_size)
    {
        if (action == ACTION_STD_NEXTREPEAT)
            return false;
        if (action == ACTION_STD_NEXT && !lists->wraparound)
            return false;
    }

    return action != ACTION_NONE && !IS_SYSEVENT(action);
}

/*
 * Magic to make sure the list gets updated correctly if the skin does
 * something naughty like a full screen update when we are in a button
 * loop.
 *
 * The GUI_EVENT_NEED_UI_UPDATE event is registered for in list_do_action_timeout()
 * as a oneshot and current_lists updated. later current_lists is set to NULL
 * in gui_synclist_do_button() effectively disabling the callback.
*  This is done because if something is using the list UI they *must* be calling those
 * two functions in the correct order or the list wont work.
 */

static void _lists_uiviewport_update_callback(unsigned short id,
                                              void *data, void *userdata)
{
    (void)id;
    (void)data;
    (void)userdata;

    if (current_lists)
    {
        gui_synclist_draw(current_lists);
        /* Nothing else will put this on screen. GUI_EVENT_ACTIONUPDATE is sent
         * from the top of get_action(), so this runs with list_do_action()'s
         * flush inhibition already set and the thread about to block for input:
         * viewportmanager_update() returns without flushing, and the next
         * update is the next get_action(), which inhibits again. Waking from a
         * dimmed backlight is the case that shows it -- the status bar does a
         * full refresh, the list repaints correctly into the framebuffer, and
         * none of it reaches the LCD until a second keypress. */
        skin_flush_dirty();
    }
}

bool gui_synclist_do_button(struct gui_synclist * lists, int *actionptr)
{
    int action = *actionptr;
    static bool pgleft_allow_cancel = false;

    /* A step count comes only with a wheel event. A button -- an accessory
     * remote's up and down -- carries none and moves one row. */
    int next_item_modifier = button_apply_acceleration(get_action_data());
    if (next_item_modifier < 1)
        next_item_modifier = 1;

    /* Disable the skin redraw callback */
    current_lists = NULL;

    /* repeat actions block list wraparound */
    bool allow_wrap = lists->wraparound;

    switch (action)
    {
        case ACTION_REDRAW:
            gui_synclist_draw(lists);
            return true;

        case ACTION_LIST_VOLUP:
            adjust_volume(1);
            return true;
        case ACTION_LIST_VOLDOWN:
            adjust_volume(-1);
            return true;
        case ACTION_LIST_SKIPPREV:
        case ACTION_LIST_SKIPNEXT:
            if (audio_status() & AUDIO_STATUS_PLAY)
            {
                if (action == ACTION_LIST_SKIPNEXT)
                    audio_next();
                else
                    audio_prev();
            }
            return true;

        case ACTION_STD_PREVREPEAT:
            allow_wrap = false; /* Prevent list wraparound on repeating actions */
            /*Fallthrough*/
        case ACTION_STD_PREV:

            gui_list_select_at_offset(lists, -next_item_modifier, allow_wrap);
                gui_synclist_draw(lists);
            yield();
            *actionptr = ACTION_STD_PREV;
            return true;

        case ACTION_STD_NEXTREPEAT:
            allow_wrap = false; /* Prevent list wraparound on repeating actions */
            /*Fallthrough*/
        case ACTION_STD_NEXT:
            gui_list_select_at_offset(lists, next_item_modifier, allow_wrap);
                gui_synclist_draw(lists);
            yield();
            *actionptr = ACTION_STD_NEXT;
            return true;

        case ACTION_TREE_PGRIGHT:
            gui_synclist_scroll_right(lists);
            gui_synclist_draw(lists);
            yield();
            return true;
        case ACTION_TREE_ROOT_INIT:
         /* After this button press ACTION_TREE_PGLEFT is allowed
            to skip to root. ACTION_TREE_ROOT_INIT must be defined in the
            keymaps as a repeated button press (the same as the repeated
            ACTION_TREE_PGLEFT) with the pre condition being the non-repeated
            button press. Leave out ACTION_TREE_ROOT_INIT in your keymaps to
            disable cancel action by PGLEFT key (e.g. if PGLEFT and CANCEL
            are mapped to different keys) */
            if (lists->offset_position[0] == 0)
            {
                pgleft_allow_cancel = true;
                *actionptr = ACTION_STD_MENU;
                return true;
            }
            *actionptr = ACTION_TREE_PGLEFT;
            /* fallthrough */
        case ACTION_TREE_PGLEFT:
            if(pgleft_allow_cancel && (lists->offset_position[0] == 0))
            {
                *actionptr = ACTION_STD_CANCEL;
                return false;
            }
            gui_synclist_scroll_left(lists);
            gui_synclist_draw(lists);
            pgleft_allow_cancel = false; /* stop ACTION_TREE_PAGE_LEFT
                                            skipping to root */
            yield();
            return true;
/* for pgup / pgdown, we are obliged to have a different behaviour depending
 * on the screen for which the user pressed the key since for example, remote
 * and main screen doesn't have the same number of lines */
        case ACTION_LISTTREE_PGUP:
        {
            int screen = SCREEN_MAIN;
            gui_synclist_select_previous_page(lists, screen, false);
            gui_synclist_draw(lists);
            yield();
            *actionptr = ACTION_STD_NEXT;
        }
        return true;

        case ACTION_LISTTREE_PGDOWN:
        {
            int screen = SCREEN_MAIN;
            gui_synclist_select_next_page(lists, screen, false);
            gui_synclist_draw(lists);
            yield();
            *actionptr = ACTION_STD_PREV;
        }
        return true;
    }
    if(lists->scheduled_talk_tick
       && TIME_AFTER(current_tick, lists->scheduled_talk_tick))
        /* scheduled postponed item announcement is due */
        _gui_synclist_speak_item(lists, true);
    {
        static bool was_recolouring = false;
        bool dc_active = dynamic_colors_needs_repaint() || dynamic_colors_pending();
        if (dc_active || was_recolouring)
        {
            was_recolouring = dc_active;
            if (action == ACTION_NONE)
            {
                gui_synclist_draw(lists);
                return true;
            }
        }
    }
    return false;
}

int list_do_action_timeout(struct gui_synclist *lists, int timeout)
/* Returns the lowest of timeout or the delay until a postponed
   scheduled announcement is due (if any). */
{
    /* Both caps below only keep a visible screen moving, so they hold only
     * while the panel is on. The press that wakes it ends the wait, and the
     * next pass caps it again. */
    bool visible = lcd_active();

    if (visible && (dynamic_colors_needs_repaint() || dynamic_colors_pending()))
    {
        int recolour_timeout = HZ / 20;
        if (timeout > recolour_timeout)
            timeout = recolour_timeout;
    }
    /* While the themed status bar shows its animated "busy" spinner -- the
     * database/thumbnail "Building.." indicator (%lb) or the generic "Working.."
     * one (%lw) -- that animation only advances when the status bar is redrawn.
     * An idle list would otherwise block on input and freeze it, so mirror the
     * recolouring case above and cap the wait to the spinner's frame rate for
     * as long as any such work is busy. */
    if (visible)
    {
        bool ui_busy = sb_show_working();
        ui_busy = ui_busy || (global_settings.show_background_tasks
                              && (tagcache_is_busy() || art_cache_is_busy()));
        if (ui_busy)
        {
            int busy_timeout = HZ / 10;
            if (timeout > busy_timeout || timeout == TIMEOUT_BLOCK)
                timeout = busy_timeout;
        }
    }
    add_event_ex(GUI_EVENT_NEED_UI_UPDATE, true, _lists_uiviewport_update_callback, NULL);
    current_lists = lists;
    if(lists->scheduled_talk_tick)
    {
        long delay = lists->scheduled_talk_tick -current_tick +1;
        /* +1 because the trigger condition uses TIME_AFTER(), which
           is implemented as strictly greater than. */
        if(delay < 0)
            delay = 0;
        if(timeout > delay || timeout == TIMEOUT_BLOCK)
            timeout = delay;
    }
    return timeout;
}

bool list_do_action(int context, int timeout,
                    struct gui_synclist *lists, int *action)
/* Combines the get_action() (with possibly overridden timeout) and
   gui_synclist_do_button() calls. Returns the list action from
   do_button, and places the action from get_action in *action. */
{
    timeout = list_do_action_timeout(lists, timeout);
    keyclick_set_callback(gui_synclist_keyclick_callback, lists);
    skin_inhibit_flush(true);
    *action = get_action(context, timeout);
    skin_inhibit_flush(false);
    bool ret = gui_synclist_do_button(lists, action);
    /* The skin redrawn at the top of get_action() waits for the list's own
     * flush, and an idle timeout draws no list: flush it here, or a header
     * change with no key behind it (Hold, battery) never reaches the LCD. */
    if (*action == ACTION_NONE)
        skin_flush_dirty();
    return ret;
}

/* Simple use list implementation */
static int simplelist_line_count = 0, simplelist_line_remaining;
static int simplelist_line_pos;
/* buffer shared with bitmap/list code */
char simplelist_buffer[SIMPLELIST_MAX_LINES * SIMPLELIST_MAX_LINELENGTH];
static const char *simplelist_text[SIMPLELIST_MAX_LINES];
/* reset the amount of lines shown in the list to 0 */
void simplelist_reset_lines(void)
{
    simplelist_line_pos = 0;
    simplelist_line_remaining = sizeof(simplelist_buffer);
    simplelist_line_count = 0;
}
/* get the current amount of lines shown */
int simplelist_get_line_count(void)
{
    return simplelist_line_count;
}

/* set/edit a line pointer in the list. */
void simplelist_setline(const char *text)
{
    int line_number = simplelist_line_count++;
    if (simplelist_line_count >= SIMPLELIST_MAX_LINES)
        simplelist_line_count = 0;
    simplelist_text[line_number] = text;
}

/* add/edit a line in the list.
   if line_number > number of lines shown it adds the line,
   else it edits the line */
void simplelist_addline(const char *fmt, ...)
{
    va_list ap;
    size_t len = simplelist_line_remaining;

    char *bufpos = &simplelist_buffer[simplelist_line_pos];
    simplelist_setline(bufpos);

    va_start(ap, fmt);
    len = vsnprintf(bufpos, simplelist_line_remaining, fmt, ap);
    va_end(ap);
    len++;
    simplelist_line_remaining -= len;
    simplelist_line_pos += len;
}

static const char* simplelist_static_getname(int item,
                                             void * data,
                                             char *buffer,
                                             size_t buffer_len)
{
    (void)data; (void)buffer; (void)buffer_len;
    /* Note: buffer shouldn't be used..
     *  simplelist_buffer[] is already referenced by simplelist_text[] */
    return simplelist_text[item];
}

bool simplelist_show_list(struct simplelist_info *info)
{
    struct gui_synclist lists;
    int action, old_line_count = simplelist_line_count;
    list_get_name *getname;
    int line_count;
    bool ret = false;

    if (info->get_name)
    {
        getname = info->get_name;
        line_count = info->count;
    }
    else
    {
        getname = simplelist_static_getname;
        line_count = simplelist_line_count;
    }

    /* The picture is the opener's, so it is taken before anything redraws */
    if (info->slides)
        transition_begin(TRANSITION_FORWARD);

    FOR_NB_SCREENS(i)
    {
        sb_set_persistent_title(info->title, info->title_icon, i);
        viewportmanager_theme_enable(i, !info->hide_theme, NULL);
    }

    gui_synclist_init(&lists, getname,  info->callback_data,
                      info->scroll_all, info->selection_size, NULL);

    if (info->title)
        gui_synclist_set_title(&lists, info->title, info->title_icon);

    gui_synclist_set_icon_callback(&lists, info->get_icon);
    gui_synclist_set_voice_callback(&lists, info->get_talk);
    gui_synclist_set_color_callback(&lists, info->get_color);
    gui_synclist_set_row_callbacks(&lists, info->get_kind, info->get_value,
                                   NULL);
    gui_synclist_set_range_callback(&lists, info->get_range);
    gui_synclist_set_number_callback(&lists, info->get_number);
    gui_synclist_set_albumart_callback(&lists, info->get_albumart);
    gui_synclist_set_row_height(&lists, info->row_height);
    if (info->selection_color)
        gui_synclist_set_sel_color(&lists, info->selection_color);

    if (info->action_callback)
        info->action_callback(ACTION_REDRAW, &lists);

    gui_synclist_set_nb_items(&lists, line_count*info->selection_size);

    gui_synclist_select_item(&lists, info->selection);
    if (info->top_item >= 0)
        gui_synclist_set_top_item(&lists, info->top_item);

    /* Here rather than in each caller, so every simplelist screen gets it. */
    gui_synclist_draw_settled(&lists);

    if (info->speak_onshow)
        gui_synclist_speak_item(&lists);

    while(1)
    {
        list_do_action(CONTEXT_TREE, info->timeout, &lists, &action);

        /* We must yield in this case or no other thread can run */
        if (info->timeout == TIMEOUT_NOBLOCK)
            yield();

        if (info->action_callback)
        {
            bool stdok = action==ACTION_STD_OK;
            /* A choice it opens is a card over this list */
            struct gui_synclist *over = choice_card_over(&lists);
            action = info->action_callback(action, &lists);
            choice_card_over(over);
            if (stdok && action == ACTION_STD_CANCEL)
            {
                /* callback asked us to exit */
                info->selection = gui_synclist_get_sel_pos(&lists);
                break;
            }

            if (info->get_name == NULL)
                gui_synclist_set_nb_items(&lists,
                        simplelist_line_count*info->selection_size);
        }
        if (action == ACTION_STD_MENU)
        {
            /* Out to the root menu, as MENU does everywhere else. Reported
             * through the return value rather than the selection, because it
             * means to a caller what a USB attach means: do not just go back
             * to whoever opened this screen. */
            info->selection = -1;
            ret = true;
            break;
        }
        else if (action == ACTION_STD_CANCEL)
        {
            info->selection = -1;
            /* Before the theme undo below redraws the opener */
            if (info->slides)
                transition_begin(TRANSITION_BACK);
            break;
        }
        else if (action == ACTION_TREE_WPS && info->wps_on_play)
        {
            /* -2, distinct from -1 for cancel, so the caller can return
             * GO_TO_WPS rather than backing out to wherever it came from. */
            info->selection = -2;
            break;
        }
        else if (action == ACTION_STD_OK)
        {
            info->selection = gui_synclist_get_sel_pos(&lists);
            break;
        }
        else if ((action == ACTION_REDRAW) ||
                 (list_is_dirty(&lists)) ||
                 (old_line_count != simplelist_line_count))
        {
            if (info->get_name == NULL)
            {
                gui_synclist_set_nb_items(&lists,
                        simplelist_line_count*info->selection_size);
            }
            gui_synclist_draw(&lists);
            old_line_count = simplelist_line_count;
        }
        else if(default_event_handler(action) == SYS_USB_CONNECTED)
        {
            ret = true;
            break;
        }
    }
    talk_shutup();

    gui_synclist_scroll_stop(&lists);

    if (info->selection_color)
        gui_synclist_set_sel_color(&lists, NULL);

    FOR_NB_SCREENS(i)
    {
        sb_set_persistent_title(info->title, info->title_icon, i);
        viewportmanager_theme_undo(i, false);
    }
    return ret;
}

void simplelist_info_init(struct simplelist_info *info, char* title,
                          int count, void* data)
{
    info->title = title;
    info->count = count;
    info->selection_size = 1;
    info->scroll_all = false;
    info->hide_theme = false;
    info->speak_onshow = true;
    info->slides = false;
    info->wps_on_play = false;
    info->timeout = HZ/10;
    info->selection = 0;
    info->top_item = -1;
    info->action_callback = NULL;
    info->title_icon = Icon_NOICON;
    info->get_icon = NULL;
    info->get_name = NULL;
    info->get_talk = NULL;
    info->get_color = NULL;
    info->get_kind = NULL;
    info->get_value = NULL;
    info->get_range = NULL;
    info->get_number = NULL;
    info->get_albumart = NULL;
    info->row_height = 0;
    info->selection_color = NULL;
    info->callback_data = data;
    simplelist_line_count = 0;
}
