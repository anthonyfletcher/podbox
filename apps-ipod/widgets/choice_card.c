/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * One of a list of choices, picked from a dialog card over the screen it was
 * opened from: a setting's values, a theme option's, a hotkey's actions.
 *
 * Parts, in order:
 *   - geometry
 *   - the list under the card
 *   - measure, draw
 *   - actions
 *   - the entry point
 ****************************************************************************/

#include <stdbool.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "font.h"
#include "audio.h"
#include "events.h"
#include "input/action.h"
#include "draw/round_rect.h"
#include "draw/screen_access.h"
#include "draw/transition.h"        /* the screen kept under a wide card */
#include "settings/settings.h"
#include "skin/skin_engine.h"
#include "skin/statusbar_skinned.h"
#include "speech/talk.h"
#include "system/activity.h"
#include "system/appevents.h"
#include "system/shutdown.h"      /* default_event_handler */
#include "system/volume.h"
#include "widgets/dialog.h"
#include "screens/system/usb_choice.h" /* the card holds When Connected's Ask */
#include "widgets/list.h"
#include "choice_card.h"

/* ---- geometry ----------------------------------------------------------- */

/* Spacing in pixels of a 320x240 screen, scaled to this one */
#define CARD_EDGE_Y     DIALOG_PX_Y(10)  /* least clearance above and below */
#define ROW_PAD_Y       DIALOG_PX_Y(3)
#define ROW_GAP         DIALOG_PX_Y(2)
#define MIN_ROWS        3
#define LABEL_PAD       4                /* dialog_draw_button_ex()'s inset */
/* The dot on the choice it opened at */
#define MARK            DIALOG_PX_X(6)
#define BAR_W           MAX(DIALOG_PX_X(3), 2)
#define BAR_GAP         DIALOG_PX_X(4)

/* A range longer than this is sampled for its widest choice, not read whole:
 * the widths of a run of numbers change only at a digit's boundary. */
#define MEASURE_MAX     64

struct card
{
    const struct choice_card_ops *ops;
    void *data;
    struct dialog *dlg;
    struct gui_synclist *beneath;   /* the list the card is over, or NULL */
    int count, selected, start, top, visible_rows;
    int choices_w;                  /* widest choice's row, -1 until measured */
    bool wrap, live_look;
    bool flush_all;                 /* the screen under the card was redrawn */
    bool redrawing;                 /* drawing the list under the card */
    bool drawn;                     /* the card is on screen */
    bool list_stale;                /* wiped before the card was drawn */
    bool placed;                    /* over_screen decided */
    bool over_screen;               /* over a list, but too wide for it */
    bool usb;
};

static int row_height(struct screen *display)
{
    return display->getcharheight() + 2 * ROW_PAD_Y;
}

static const char *choice_text(const struct card *c, int item, char *buf,
                               int len)
{
    buf[0] = '\0';
    return c->ops->name(item, c->data, buf, len);
}

/* ---- the list under the card -------------------------------------------- */

static struct gui_synclist *list_beneath;
static enum current_activity activity_beneath;

struct gui_synclist *choice_card_over(struct gui_synclist *list)
{
    struct gui_synclist *was = list_beneath;

    list_beneath = list;
    activity_beneath = get_current_activity();
    return was;
}

/* The list registered, if it is still what is on screen: the last list
 * drawn, and no screen of another activity opened over it since */
static struct gui_synclist *list_on_screen(void)
{
    if (list_beneath && gui_synclist_drawn_last(list_beneath)
        && get_current_activity() == activity_beneath)
        return list_beneath;
    return NULL;
}

/* The list under the card, drawn again without reaching the screen: the card
 * goes over it before anything is flushed */
static void draw_list(struct card *c)
{
    c->redrawing = true;
    gui_synclist_inhibit_flush(true);
    gui_synclist_draw(c->beneath);
    gui_synclist_inhibit_flush(false);
    c->redrawing = false;
}

/* A choice that changes how the list looks is shown on the list, so the list
 * is drawn again under the card. What was under the shadow is put back first
 * and taken again after, or the next pass would restore the old list there. */
static void redraw_beneath(struct card *c)
{
    if (!c->beneath || !c->live_look)
        return;
    dialog_halo_close(&c->dlg->halo, NULL);
    draw_list(c);
    dialog_halo_open(&c->dlg->halo);
    c->flush_all = true;
}

/* The status bar was drawn whole -- waking the backlight does it, and the
 * theme coming on as the card opens -- and took the list with it. The list
 * redraws itself on this event only while it is the one reading the buttons,
 * so it is drawn here, and the card over it. */
static void ui_update(unsigned short id, void *event_data, void *user_data)
{
    struct card *c = user_data;
    (void)id;
    (void)event_data;

    /* Drawing the list renders the status bar, which sends this again */
    if (c->redrawing)
        return;
    /* The theme coming on sends this before the card has a viewport to be
     * drawn in: the list is drawn before the card's first frame */
    if (!c->drawn)
    {
        c->list_stale = true;
        return;
    }
    draw_list(c);
    dialog_halo_forget(&c->dlg->halo);
    dialog_redraw(c->dlg);
    skin_flush_dirty();
}

/* ---- measure, draw ------------------------------------------------------ */

/* The widest row a choice needs, its mark included, in the active font */
static int choices_width(const struct card *c, struct screen *display)
{
    char buf[64];
    int step = MAX(c->count / MEASURE_MAX, 1);
    int widest = 0, w;

    for (int i = 0; i < c->count; i += step)
    {
        display->getstringsize((const unsigned char *)
                               choice_text(c, i, buf, sizeof buf), &w, NULL);
        widest = MAX(widest, w);
    }
    display->getstringsize((const unsigned char *)
                           choice_text(c, c->count - 1, buf, sizeof buf),
                           &w, NULL);
    widest = MAX(widest, w);
    return widest + 3 * LABEL_PAD + MARK;
}

/* The list's own area, inside which a card's shadow stays too */
static void list_area(const struct dialog *d, struct viewport *ui,
                      struct viewport *area)
{
    int size = d->style.box_shadow_size, dy = (size + 1) / 2;

    area->x = ui->x + size;
    area->y = ui->y + MAX(size - dy, 0);
    area->width = ui->width - 2 * size;
    area->height = ui->height - MAX(size - dy, 0) - (size + dy);
}

/* Where the card may go. Over a list it stays inside the list's own area,
 * shadow and all, so drawing the list again takes all of it away and nothing
 * else on the screen need be drawn -- unless the area is narrower than the
 * card would be over the screen, as a list beside an art panel is. Then, and
 * with no list under it, the screen, clear of its top and bottom edges. */
static void card_area(const struct card *c, const struct dialog *d,
                      struct screen *display, struct viewport *area)
{
    struct viewport *ui = c->beneath && !c->over_screen
                          ? sb_skin_get_info_vp(display->screen_type) : NULL;

    if (ui)
        list_area(d, ui, area);
    else
    {
        area->x = 0;
        area->y = CARD_EDGE_Y;
        area->width = display->lcdwidth;
        area->height = display->lcdheight - 2 * CARD_EDGE_Y;
    }
}

/* Over a list too narrow for it, the card takes the screen, and keeps what
 * is under it to put back as it closes: drawing the list again would leave
 * it on whatever is beside the list. Kept in the list's area when the copy
 * is not to be had. */
static void place(struct card *c, const struct dialog *d,
                  struct screen *display, int content_w)
{
    struct viewport *ui = sb_skin_get_info_vp(display->screen_type);
    struct viewport area;

    c->placed = true;
    if (!c->beneath || !ui)
        return;
    list_area(d, ui, &area);
    if (area.width < dialog_compact_width(&d->style, content_w,
                                          display->lcdwidth))
        c->over_screen = transition_keep_screen();
}

/* Whole rows, as many as fit and no more than there are. Over the whole
 * screen, one row less -- the search sheet's rule, so a long range still
 * reads as a card over what is under it; a list's area leaves the list
 * showing already. */
static void card_measure(struct dialog *d, struct screen *display,
                         struct viewport *box, void *data)
{
    struct card *c = data;
    struct dialog_insets in;
    struct viewport area;
    int row_h = row_height(display);
    int chrome, rows, content_w, title_w = 0, box_h;

    if (c->list_stale)
    {
        struct viewport *vp = *display->current_viewport;

        c->list_stale = false;
        draw_list(c);
        c->flush_all = true;
        display->set_viewport(vp);
    }

    if (c->choices_w < 0)
        c->choices_w = choices_width(c, display);
    if (d->title)
    {
        int bold = font_get_ui_bold();

        font_getstringsize((const unsigned char *)d->title, &title_w, NULL,
                           bold >= 0 ? bold : display->getuifont());
    }
    /* Placed by the width with a scroll bar, so the bar cannot push it out
     * of the list's area once the rows are counted */
    if (!c->placed)
        place(c, d, display,
              MAX(c->choices_w + BAR_GAP + BAR_W, title_w));

    card_area(c, d, display, &area);
    dialog_get_insets(&d->style, &in);
    chrome = in.top + in.bottom + dialog_heading_height(d);
    rows = (area.height - chrome + ROW_GAP) / (row_h + ROW_GAP);
    if ((!c->beneath || c->over_screen) && rows > MIN_ROWS)
        rows--;
    rows = MAX(MIN(rows, c->count), 1);
    c->visible_rows = rows;

    content_w = c->choices_w;
    if (c->count > rows)
        content_w += BAR_GAP + BAR_W;
    content_w = MAX(content_w, title_w);

    box_h = MIN(chrome + rows * (row_h + ROW_GAP) - ROW_GAP,
                area.height);
    box->width = MIN(dialog_compact_width(&d->style, content_w,
                                          display->lcdwidth), area.width);
    box->height = box_h;
    box->x = area.x + (area.width - box->width) / 2;
    box->y = area.y + (area.height - box_h) / 2;
}

static void fill_pill(struct screen *display, unsigned color,
                      int x, int y, int w, int h)
{
    unsigned fg = display->get_foreground();

    display->set_drawmode(DRMODE_FG);
    display->set_foreground(color);
    fill_round_rect(display, x, y, w, h, MIN(w, h) / 2);
    display->set_foreground(fg);
    display->set_drawmode(DRMODE_SOLID);
}

static void card_draw(struct dialog *d, struct screen *display,
                      struct viewport *content, void *data)
{
    struct card *c = data;
    char buf[64];
    int row_h = row_height(display);
    bool bar = c->count > c->visible_rows;
    int row_w = content->width - (bar ? BAR_GAP + BAR_W : 0);
    bool colour = display->depth > 1;

    /* It opens with the choice it is at in the middle, not at an edge */
    if (!c->drawn)
        c->top = c->selected - (c->visible_rows - 1) / 2;
    else if (c->selected < c->top)
        c->top = c->selected;
    else if (c->selected >= c->top + c->visible_rows)
        c->top = c->selected - c->visible_rows + 1;
    c->top = MAX(MIN(c->top, c->count - c->visible_rows), 0);

    for (int r = 0; r < c->visible_rows; r++)
    {
        int item = c->top + r;
        int y = r * (row_h + ROW_GAP);
        bool sel = item == c->selected;

        dialog_draw_button_ex(display, &d->style, 0, y, row_w, row_h,
                              choice_text(c, item, buf, sizeof buf), sel,
                              DIALOG_BTN_LEFT, NULL, 0, NULL);
        if (item == c->start && colour)
            fill_pill(display,
                      dialog_button_text_color(display, &d->style, sel),
                      row_w - LABEL_PAD - MARK, y + (row_h - MARK) / 2,
                      MARK, MARK);
    }

    if (bar && colour)
    {
        int track = c->visible_rows * (row_h + ROW_GAP) - ROW_GAP;
        int thumb = MAX(track * c->visible_rows / c->count, 2 * BAR_W);
        int x = content->width - BAR_W;

        fill_pill(display, dialog_color(display, DIALOG_COLOR_WELL),
                  x, 0, BAR_W, track);
        fill_pill(display, dialog_color(display, DIALOG_COLOR_DIM),
                  x, (track - thumb) * c->top / (c->count - c->visible_rows),
                  BAR_W, thumb);
    }

    c->drawn = true;

    /* The list under the card changed everywhere, not only round it */
    if (c->flush_all)
    {
        display->update();
        c->flush_all = false;
    }
}

/* ---- actions ------------------------------------------------------------ */

static void speak(const struct card *c)
{
    char buf[64];

    if (!global_settings.talk_menu)
        return;
    if (c->ops->speak)
        c->ops->speak(c->selected, c->data);
    else
        talk_text(choice_text(c, c->selected, buf, sizeof buf), false);
}

static void move(struct card *c, int action)
{
    /* A step count comes only with a wheel event; a remote's button moves
     * one. A repeat never wraps, as in a list. */
    int step = MAX(button_apply_acceleration(get_action_data()), 1);
    bool wrap = c->wrap && (action == ACTION_STD_PREV ||
                            action == ACTION_STD_NEXT);
    int sel;

    if (action == ACTION_STD_PREV || action == ACTION_STD_PREVREPEAT)
        step = -step;
    sel = c->selected + step;
    if (sel < 0)
        sel = wrap && c->selected == 0 ? c->count - 1 : 0;
    else if (sel >= c->count)
        sel = wrap && c->selected == c->count - 1 ? 0 : c->count - 1;
    if (sel == c->selected)
        return;

    c->selected = sel;
    if (c->ops->moved)
        c->ops->moved(sel, c->data);
    redraw_beneath(c);
    speak(c);
}

static int card_on_action(struct dialog *d, int action, void *data)
{
    struct card *c = data;
    int was = c->selected;
    (void)d;

    switch (action)
    {
        case ACTION_STD_PREV:
        case ACTION_STD_PREVREPEAT:
        case ACTION_STD_NEXT:
        case ACTION_STD_NEXTREPEAT:
            move(c, action);
            return DIALOG_CONTINUE;

        case ACTION_STD_OK:
            return DIALOG_ACCEPT;

        case ACTION_STD_CANCEL:
        case ACTION_STD_MENU:
            return DIALOG_CANCEL;

        case ACTION_NONE:
            if (c->ops->tick && c->ops->tick(c->data))
                return DIALOG_CANCEL;
            return DIALOG_CONTINUE;
    }

    if (c->ops->action && c->ops->action(action, &c->selected, c->data))
    {
        if (c->selected != was)
        {
            redraw_beneath(c);
            speak(c);
        }
        return DIALOG_CONTINUE;
    }

    switch (action)
    {
        case ACTION_LIST_VOLUP:
        case ACTION_LIST_VOLDOWN:
            adjust_volume(action == ACTION_LIST_VOLUP ? 1 : -1);
            break;

        case ACTION_LIST_SKIPPREV:
        case ACTION_LIST_SKIPNEXT:
            if (audio_status() & AUDIO_STATUS_PLAY)
            {
                if (action == ACTION_LIST_SKIPNEXT)
                    audio_next();
                else
                    audio_prev();
            }
            break;

        default:
            if (default_event_handler(action) == SYS_USB_CONNECTED)
            {
                c->usb = true;
                return DIALOG_ABORT;
            }
            break;
    }
    return DIALOG_CONTINUE;
}

/* ---- the entry point ---------------------------------------------------- */

int choice_card_run(const char *title, int count, int selected, bool wrap,
                    bool live_look, const struct choice_card_ops *ops,
                    void *data)
{
    static const struct dialog_callbacks cb = {
        .measure   = card_measure,
        .draw      = card_draw,
        .on_action = card_on_action,
    };
    /* Static, off the UI stack: one card is open at a time, and nothing it
     * runs opens another */
    static struct card c;
    static struct dialog d;
    int res;

    if (count <= 0)
        return CHOICE_CANCEL;
    /* Ask is a card too: it waits for this one, whose statics it would take */
    usb_choice_hold(true);

    c.ops = ops;
    c.data = data;
    c.dlg = &d;
    c.count = count;
    c.selected = c.start = MAX(MIN(selected, count - 1), 0);
    c.top = 0;
    c.visible_rows = 1;
    c.choices_w = -1;
    c.wrap = wrap;
    c.live_look = live_look;
    c.flush_all = false;
    c.redrawing = false;
    c.drawn = false;
    c.list_stale = false;
    c.placed = false;
    c.over_screen = false;
    c.usb = false;
    c.beneath = list_on_screen();

    speak(&c);

    dialog_init(&d, CONTEXT_LIST, title, NULL, &cb, &c);
    /* Rows as the search sheet's: borderless and in the box's own fill, so
     * only the selected choice is a shape */
    d.style.button_border_width = 0;
    d.style.button_bg = DIALOG_COLOR_INHERIT;
    d.style.button_fg = DIALOG_COLOR_INHERIT;
    d.redraws_beneath = c.beneath != NULL;
    if (c.beneath)
        add_event_ex(GUI_EVENT_NEED_UI_UPDATE, false, ui_update, &c);
    res = dialog_run(&d, ops->tick ? HZ : TIMEOUT_BLOCK);
    if (c.beneath)
    {
        remove_event_ex(GUI_EVENT_NEED_UI_UPDATE, ui_update, &c);
        /* The list takes back all the card covered, shadow included, and
         * the panel has it in one frame; beside the list, the screen kept */
        if (c.over_screen)
        {
            transition_put_back(0, 0, LCD_WIDTH, LCD_HEIGHT);
            /* The copy is the screen as the card opened: the status bar
             * draws whole at its next update, over anything since */
            skin_request_full_update(CUSTOM_STATUSBAR);
            sb_skin_force_next_update();
        }
        draw_list(&c);
        FOR_NB_SCREENS(i)
            screens[i].update();
    }

    usb_choice_hold(false);
    if (res == DIALOG_ACCEPT)
        return c.selected;
    if (res == DIALOG_ABORT && c.usb)
        return CHOICE_USB;
    return CHOICE_CANCEL;
}
