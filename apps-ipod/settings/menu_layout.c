/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Menu layouts: which of a menu's fixed rows are shown, and in what order,
 * the same way for every menu that has one.
 *
 * A menu declares its rows, each with a key that names it in config.cfg for
 * good; the layout is the state saved against them. The line is an ordered
 * list of keys, "!key" for a hidden one, written only where it differs from
 * the menu's own default: hidden rows alone while nothing has moved, every
 * row once something has. A row the line does not name -- one added in an
 * update -- keeps its default visibility and goes after the row it follows
 * by default, so nothing a menu gains is lost behind an old line.
 *
 * Parts, in order:
 *   - state: reset, read, hide, move
 *   - config.cfg: parse, format
 *   - a menu built from a file: bind, unbind
 *   - moving a row: hold Select's menu, the carry
 *   - the editor
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "lang.h"
#include "misc.h"               /* skip_whitespace */
#include "string-extra.h"       /* strmemccpy */
#include "settings/settings.h"
#include "input/action.h"
#include "widgets/list.h"
#include "widgets/menu.h"
#include "widgets/yesno.h"
#include "widgets/splash.h"
#include "root_menu.h"          /* MENU_ATTACHED_USB */
#include "speech/talk.h"
#include "system/activity.h"
#include "menu_layout.h"

/* ---- state ------------------------------------------------------------- */

static uint64_t default_hidden(const struct menu_layout *l)
{
    uint64_t hidden = 0;

    for (int i = 0; i < l->count; i++)
        if (l->rows[i].flags & LAYOUT_OFF)
            hidden |= 1ull << i;
    return hidden;
}

void layout_reset(const struct menu_layout *l)
{
    if (l->pending)
        l->pending[0] = '\0';
    l->state->hidden = default_hidden(l);
    for (int i = 0; i < l->count; i++)
        l->state->order[i] = i;
}

static bool moved(const struct menu_layout *l)
{
    for (int i = 0; i < l->count; i++)
        if (l->state->order[i] != i)
            return true;
    return false;
}

bool layout_is_default(const struct menu_layout *l)
{
    if (l->count == 0)
        return !l->pending || !l->pending[0];
    return l->state->hidden == default_hidden(l) && !moved(l);
}

bool layout_hidden(const struct menu_layout *l, int row)
{
    return (l->state->hidden >> row) & 1;
}

/* A row that must stay, or the last one shown, is never hidden: a menu with
 * nothing shown has nothing to select */
static bool may_hide(const struct menu_layout *l, int row)
{
    uint64_t all = l->count < 64 ? (1ull << l->count) - 1 : ~0ull;

    return !(l->rows[row].flags & LAYOUT_KEEP)
           && (all & ~(l->state->hidden | (1ull << row)));
}

void layout_set_hidden(const struct menu_layout *l, int row, bool hidden)
{
    if (!hidden || (l->rows[row].flags & LAYOUT_KEEP))
        l->state->hidden &= ~(1ull << row);
    else if (may_hide(l, row))
        l->state->hidden |= 1ull << row;
}

int layout_row_at(const struct menu_layout *l, int position)
{
    return l->state->order[position];
}

/* Moves the row at 'from' to 'to', positions counting hidden rows */
static void layout_move(const struct menu_layout *l, int from, int to)
{
    unsigned char *order = l->state->order;
    unsigned char row = order[from];

    if (from < to)
        memmove(&order[from], &order[from + 1], to - from);
    else
        memmove(&order[to + 1], &order[to], from - to);
    order[to] = row;
}

/* ---- config.cfg -------------------------------------------------------- */

static int find_key(const struct menu_layout *l, const char *key)
{
    for (int i = 0; i < l->count; i++)
        if (!strcmp(l->rows[i].key, key))
            return i;
    return -1;
}

void layout_parse(const struct menu_layout *l, char *value)
{
    unsigned char *order = l->state->order;

    /* Rows not known yet: kept as it is, for layout_bind() */
    if (l->count == 0)
    {
        if (l->pending)
            strmemccpy(l->pending, value, l->pending_size);
        return;
    }
    bool placed[LAYOUT_MAX_ROWS] = { false };
    uint64_t hidden = default_hidden(l);
    char *save, *tok;
    int n = 0;

    for (tok = strtok_r(value, ",", &save); tok;
         tok = strtok_r(NULL, ",", &save))
    {
        bool bang;
        char *end;
        int row;

        tok = skip_whitespace(tok);
        for (end = tok + strlen(tok); end > tok && end[-1] == ' '; end--)
            ;
        *end = '\0';
        bang = (*tok == '!');
        row = find_key(l, tok + bang);
        if (row < 0 || placed[row])
            continue;
        placed[row] = true;
        order[n++] = row;
        if (bang && !(l->rows[row].flags & LAYOUT_KEEP))
            hidden |= 1ull << row;
        else
            hidden &= ~(1ull << row);
    }

    /* The rest, in default order, each after the row it follows there --
     * already placed, since that row comes earlier in this walk */
    for (int row = 0; row < l->count; row++)
    {
        int at = 0;

        if (placed[row])
            continue;
        if (row > 0)
            while (order[at++] != row - 1)
                ;
        memmove(&order[at + 1], &order[at], n - at);
        order[at] = row;
        n++;
    }
    l->state->hidden = hidden;
}

/* Room a config.cfg line keeps for the setting's name and ": ", so the line
 * reads back whole: at least the longest name a layout is saved under,
 * "context hidden now playing", plus two */
#define NAME_ROOM 32

/* A key that does not fit is not written, and the line is left as it was */
static bool append(char *buf, int buf_len, int *len, const char *key,
                   bool hidden)
{
    int need = snprintf(buf + *len, buf_len - *len, "%s%s%s",
                        *len ? ", " : "", hidden ? "!" : "", key);

    if (*len + need >= buf_len)
    {
        buf[*len] = '\0';
        return false;
    }
    *len += need;
    return true;
}

char *layout_format(const struct menu_layout *l, char *buf, int buf_len)
{
    uint64_t def = default_hidden(l);
    int len = 0;

    buf[0] = '\0';
    /* Kept text fits already: it was read from a line, or formatted here */
    if (l->count == 0)
    {
        if (l->pending)
            strmemccpy(buf, l->pending, buf_len);
        return buf;
    }
    buf_len -= NAME_ROOM;
    if (moved(l))
    {
        bool fits = true;

        for (int i = 0; i < l->count && fits; i++)
        {
            int row = l->state->order[i];

            fits = append(buf, buf_len, &len, l->rows[row].key,
                          layout_hidden(l, row));
        }
        if (fits)
            return buf;
        /* Too long for a line: keep what is shown and hidden, and let the
         * order fall back to the default rather than cut it short */
        len = 0;
        buf[0] = '\0';
    }
    for (int row = 0; row < l->count; row++)
    {
        bool hidden = layout_hidden(l, row);

        if (hidden != (bool)((def >> row) & 1)
            && !append(buf, buf_len, &len, l->rows[row].key, hidden))
            break;
    }
    return buf;
}

/* ---- a menu built from a file ------------------------------------------ */

/* The kept text, copied out: parsing writes into what it reads */
static char bind_text[SETTINGS_MAX_LINE];

void layout_bind(struct menu_layout *l, const struct layout_row *rows,
                 int count)
{
    bool kept = l->pending && l->pending[0];

    if (kept)
        strmemccpy(bind_text, l->pending, sizeof bind_text);
    l->rows = rows;
    l->count = count;
    layout_reset(l);
    if (kept)
        layout_parse(l, bind_text);
}

void layout_unbind(struct menu_layout *l)
{
    if (l->count > 0 && l->pending)
        layout_format(l, l->pending, l->pending_size);
    l->count = 0;
    l->rows = NULL;
}

/* ---- moving a row ------------------------------------------------------ */

/* The carry is one at a time, whichever list it is in. A menu keeps its
 * title meanwhile: a theme can choose how a list's rows look by its title. */
static const struct menu_layout *carry;
static struct layout_state carry_was;
static int carry_row, carry_pos, carry_from;

const struct menu_layout *layout_carried(void)
{
    return carry;
}

int layout_carry_row(void)
{
    return carry_row;
}

static int position_of(const struct menu_layout *l, int row)
{
    for (int i = 0; i < l->count; i++)
        if (l->state->order[i] == row)
            return i;
    return 0;
}

static void carry_start(const struct menu_layout *l, int row, int pos)
{
    carry = l;
    carry_was = *l->state;
    carry_row = row;
    carry_pos = carry_from = pos;
}

/* A move's end says so: nothing else on a menu shows it was going on */
void layout_carry_said(struct gui_synclist *lists, bool kept)
{
    gui_synclist_draw(lists);
    splash(HZ / 2, kept ? ID2P(LANG_MOVED) : ID2P(LANG_CANCEL));
}

static void carry_end(bool keep)
{
    if (!keep)
        *carry->state = carry_was;
    else if (memcmp(&carry_was, carry->state, sizeof carry_was))
        settings_save();
    carry = NULL;
}

/* A hold menu, as a context menu: a theme draws the rows of the list it
 * opens over by that list's activity, icons and all */
static int hold_menu(const struct menu_item_ex *menu)
{
    int ret;

    push_current_activity(ACTIVITY_CONTEXTMENU);
    ret = do_menu(menu, NULL, NULL, false);
    if (get_current_activity() == ACTIVITY_CONTEXTMENU)
        pop_current_activity();
    return ret;
}

/* A choice from a menu of the last of a list of strings, numbered as the
 * whole list counts them; a negative return passes through */
static int choose(const struct menu_item_ex *menu, int first)
{
    int ret = hold_menu(menu);

    return ret >= 0 ? ret + first : ret;
}

int layout_hold(const struct menu_layout *l, int row, int pos,
                struct gui_synclist *lists, int more_lang)
{
    /* Titled by the row, as the main menu's is */
    static char name[64];
    static struct menu_callback_with_desc title = {
        NULL, NULL, Icon_NOICON,
    };
    const char *strings[3], *text = NULL;
    int choices[3], n = 0, ret;
    struct menu_item_ex menu;

    if (lists->callback_get_item_name)
        text = lists->callback_get_item_name(pos, lists->data, name,
                                             sizeof name);
    if (text && text != name)
        strmemccpy(name, text, sizeof name);
    title.desc = text && *text ? (unsigned char *)name
                               : ID2P(LANG_ONPLAY_MENU_TITLE);
    if (l->may_move)
    {
        strings[n] = ID2P(LANG_MOVE);
        choices[n++] = LAYOUT_HOLD_MOVE;
    }
    if (may_hide(l, row))
    {
        strings[n] = ID2P(LANG_HIDE);
        choices[n++] = LAYOUT_HOLD_HIDDEN;
    }
    if (more_lang >= 0)
    {
        strings[n] = ID2P(more_lang);
        choices[n++] = LAYOUT_HOLD_MORE;
    }
    if (n == 0)
        return LAYOUT_HOLD_NONE;

    menu.flags = MT_RETURN_ID | MENU_HAS_DESC | MENU_ITEM_COUNT(n);
    menu.strings = strings;
    menu.callback_and_desc = &title;
    ret = hold_menu(&menu);

    if (ret == MENU_ATTACHED_USB)
        return LAYOUT_HOLD_USB;
    if (ret == GO_TO_ROOT)
        return LAYOUT_HOLD_ROOT;
    if (ret < 0 || ret >= n)
        return LAYOUT_HOLD_NONE;
    if (choices[ret] == LAYOUT_HOLD_MOVE)
        carry_start(l, row, pos);
    else if (choices[ret] == LAYOUT_HOLD_HIDDEN)
    {
        layout_set_hidden(l, row, true);
        settings_save();
    }
    return choices[ret];
}

void layout_carry_begin(const struct menu_layout *l, int row, int pos)
{
    carry_start(l, row, pos);
}

/* ---- static menus laid out by a layout --------------------------------- */

extern const struct menu_item_ex info_menu, moods_menu, journeys_menu;
extern const struct menu_layout system_layout, moods_layout, journeys_layout;

static const struct {
    const struct menu_item_ex *menu;
    const struct menu_layout *layout;
} laid_out[] = {
    { &info_menu,     &system_layout },
    { &moods_menu,    &moods_layout },
    { &journeys_menu, &journeys_layout },
};

const struct menu_layout *menu_layout_of(const struct menu_item_ex *menu)
{
    for (size_t i = 0; i < ARRAYLEN(laid_out); i++)
        if (laid_out[i].menu == menu)
            return laid_out[i].layout;
    return NULL;
}

int layout_carry_action(int action, struct gui_synclist *lists,
                        int (*row_at)(int pos), void (*rebuild)(void))
{
    int sel = gui_synclist_get_sel_pos(lists);

    /* A system event -- a charger, a dock -- is not the user's: the carry
     * goes on, unless USB takes the screen away */
    if (action & SYS_EVENT)
    {
        if (action == SYS_USB_CONNECTED)
        {
            carry_end(false);
            rebuild();
        }
        return action;
    }
    if (action == ACTION_STD_OK)
    {
        carry_end(true);
        rebuild();
        layout_carry_said(lists, true);
        return ACTION_REDRAW;
    }
    /* The list has already moved the cursor: one step onto a row of the
     * layout takes the carried row past it; a wrap or a step onto anything
     * else puts the cursor back */
    if (sel != carry_pos)
    {
        int past = (sel == carry_pos + 1 || sel == carry_pos - 1)
                 ? row_at(sel) : -1;

        if (past >= 0)
        {
            layout_move(carry, position_of(carry, carry_row),
                        position_of(carry, past));
            carry_pos = sel;
            rebuild();
        }
        else
            gui_synclist_select_item(lists, carry_pos);
        return ACTION_REDRAW;
    }
    switch (action)
    {
        case ACTION_NONE:
        case ACTION_UNKNOWN:
        case ACTION_REDRAW:
            return action;
        case ACTION_STD_PREV:
        case ACTION_STD_PREVREPEAT:
        case ACTION_STD_NEXT:
        case ACTION_STD_NEXTREPEAT:
        /* The hold that opened the menu can still be repeating */
        case ACTION_STD_CONTEXT:
            return ACTION_REDRAW;
    }
    /* Anything else puts the row back where it was; CANCEL and MENU only
     * that, the rest then go on as usual */
    carry_end(false);
    rebuild();
    gui_synclist_select_item(lists, carry_from);
    layout_carry_said(lists, false);
    if (action == ACTION_STD_CANCEL || action == ACTION_STD_MENU)
        return ACTION_REDRAW;
    return action;
}

/* ---- the editor -------------------------------------------------------- */

static const struct menu_layout *ed;
static const char *ed_title;
static const char *(*ed_row_name)(int row);
static bool (*ed_row_offered)(int row);
/* The rows listed, in order: the layout's, less those not offered */
static unsigned char ed_rows[LAYOUT_MAX_ROWS];
static int ed_count;

static const char *ed_get_name(int selected_item, void *data,
                               char *buffer, size_t buffer_len)
{
    int row = ed_rows[selected_item];
    const char *name = ed->rows[row].lang_id >= 0
                     ? (const char *)str(ed->rows[row].lang_id)
                     : ed_row_name(row);

    (void)data;
    /* The state reads on the row itself: an icon for "off" leaves a blank
     * cell that looks like a missing icon rather than a choice */
    snprintf(buffer, buffer_len, "%s: %s", name,
             layout_hidden(ed, row) ? str(LANG_OFF) : str(LANG_ON));
    return buffer;
}

static enum themable_icons ed_get_icon(int selected_item, void *data)
{
    (void)data;
    return carry == ed && selected_item == carry_pos ? Icon_Moving
                                                     : Icon_Config;
}

static int ed_row_at(int pos)
{
    return pos < ed_count ? ed_rows[pos] : -1;
}

static void ed_rebuild(void)
{
    ed_count = 0;
    for (int pos = 0; pos < ed->count; pos++)
    {
        int row = layout_row_at(ed, pos);

        if (!ed_row_offered || ed_row_offered(row))
            ed_rows[ed_count++] = row;
    }
}

static int ed_action(int action, struct gui_synclist *lists)
{
    int sel = gui_synclist_get_sel_pos(lists);

    /* While a row is carried the title says so, as Main Menu's does: a
     * theme need not draw the marker icon */
    if (carry == ed)
    {
        action = layout_carry_action(action, lists, ed_row_at, ed_rebuild);
        if (carry != ed)
            gui_synclist_set_title(lists, ed_title, Icon_NOICON);
        return action;
    }
    if (action == ACTION_STD_OK && sel >= 0 && sel < ed_count)
    {
        int row = ed_rows[sel];

        layout_set_hidden(ed, row, !layout_hidden(ed, row));
        if (global_settings.talk_menu)
            talk_id(layout_hidden(ed, row) ? LANG_OFF : LANG_ON, false);
        /* Stay in the list: the screen is a series of toggles */
        return ACTION_REDRAW;
    }
    if (action == ACTION_STD_CONTEXT)
    {
        MENUITEM_STRINGLIST(move_reset, ID2P(LANG_ONPLAY_MENU_TITLE), NULL,
                            ID2P(LANG_MOVE), ID2P(LANG_RESET_LAYOUT));
        MENUITEM_STRINGLIST(reset_only, ID2P(LANG_ONPLAY_MENU_TITLE), NULL,
                            ID2P(LANG_RESET_LAYOUT));
        int ret = ed->may_move ? choose(&move_reset, 0)
                               : choose(&reset_only, 1);

        /* Out the way MENU goes, so the caller unwinds to the root */
        if (ret == MENU_ATTACHED_USB)
            return ACTION_STD_MENU;
        if (ret == 0 && sel >= 0 && sel < ed_count)
        {
            gui_synclist_set_title(lists, str(LANG_MOVING_TITLE),
                                   Icon_NOICON);
            carry_start(ed, ed_rows[sel], sel);
            return ACTION_REDRAW;
        }
        if (ret == 1 && yesno_pop_confirm(ID2P(LANG_RESET_LAYOUT)))
        {
            layout_reset(ed);
            ed_rebuild();
        }
        gui_synclist_set_title(lists, lists->title, lists->title_icon);
        return ACTION_REDRAW;
    }
    return action;
}

int layout_editor(const struct menu_layout *l, const char *title,
                  const char *(*row_name)(int row),
                  bool (*row_offered)(int row))
{
    struct simplelist_info info;
    struct layout_state was = *l->state;
    bool to_root;

    ed = l;
    ed_title = title;
    ed_row_name = row_name;
    ed_row_offered = row_offered;
    ed_rebuild();
    simplelist_info_init(&info, (char *)title, ed_count, NULL);
    info.get_name = ed_get_name;
    info.get_icon = ed_get_icon;
    info.action_callback = ed_action;

    to_root = simplelist_show_list(&info);

    if (memcmp(&was, l->state, sizeof was))
        settings_save();
    ed = NULL;
    return to_root ? MENU_ATTACHED_USB : 0;
}
