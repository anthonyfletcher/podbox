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
 *   - the editor
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "lang.h"
#include "misc.h"               /* skip_whitespace */
#include "settings/settings.h"
#include "input/action.h"
#include "widgets/list.h"
#include "widgets/menu.h"
#include "widgets/yesno.h"
#include "root_menu.h"          /* MENU_ATTACHED_USB */
#include "speech/talk.h"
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
    return l->state->hidden == default_hidden(l) && !moved(l);
}

bool layout_hidden(const struct menu_layout *l, int row)
{
    return (l->state->hidden >> row) & 1;
}

void layout_set_hidden(const struct menu_layout *l, int row, bool hidden)
{
    if (hidden && !(l->rows[row].flags & LAYOUT_KEEP))
        l->state->hidden |= 1ull << row;
    else
        l->state->hidden &= ~(1ull << row);
}

int layout_row_at(const struct menu_layout *l, int position)
{
    return l->state->order[position];
}

void layout_move(const struct menu_layout *l, int from, int to)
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

static bool append(char *buf, int buf_len, int *len, const char *key,
                   bool hidden)
{
    int need = snprintf(NULL, 0, "%s%s%s", *len ? ", " : "",
                        hidden ? "!" : "", key);

    if (*len + need >= buf_len)
        return false;
    *len += snprintf(buf + *len, buf_len - *len, "%s%s%s",
                     *len ? ", " : "", hidden ? "!" : "", key);
    return true;
}

char *layout_format(const struct menu_layout *l, char *buf, int buf_len)
{
    uint64_t def = default_hidden(l);
    int len = 0;

    buf[0] = '\0';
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

/* ---- the editor -------------------------------------------------------- */

static const struct menu_layout *ed;
static const char *(*ed_row_name)(int row);

static const char *ed_get_name(int selected_item, void *data,
                               char *buffer, size_t buffer_len)
{
    int row = layout_row_at(ed, selected_item);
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
    (void)selected_item;
    (void)data;
    return Icon_Config;
}

static int ed_action(int action, struct gui_synclist *lists)
{
    int sel = gui_synclist_get_sel_pos(lists);

    if (action == ACTION_STD_OK && sel >= 0 && sel < ed->count)
    {
        int row = layout_row_at(ed, sel);

        layout_set_hidden(ed, row, !layout_hidden(ed, row));
        if (global_settings.talk_menu)
            talk_id(layout_hidden(ed, row) ? LANG_OFF : LANG_ON, false);
        /* Stay in the list: the screen is a series of toggles */
        return ACTION_REDRAW;
    }
    if (action == ACTION_STD_CONTEXT)
    {
        MENUITEM_STRINGLIST(menu, ID2P(LANG_ONPLAY_MENU_TITLE), NULL,
                            ID2P(LANG_RESET_LAYOUT));
        int ret = do_menu(&menu, NULL, NULL, false);

        /* Out the way MENU goes, so the caller unwinds to the root */
        if (ret == MENU_ATTACHED_USB)
            return ACTION_STD_MENU;
        if (ret == 0 && yesno_pop_confirm(ID2P(LANG_RESET_LAYOUT)))
            layout_reset(ed);
        gui_synclist_set_title(lists, lists->title, lists->title_icon);
        return ACTION_REDRAW;
    }
    return action;
}

int layout_editor(const struct menu_layout *l, const char *title,
                  const char *(*row_name)(int row))
{
    struct simplelist_info info;
    struct layout_state was = *l->state;
    bool to_root;

    ed = l;
    ed_row_name = row_name;
    simplelist_info_init(&info, (char *)title, l->count, NULL);
    info.get_name = ed_get_name;
    info.get_icon = ed_get_icon;
    info.action_callback = ed_action;

    to_root = simplelist_show_list(&info);

    if (memcmp(&was, l->state, sizeof was))
        settings_save();
    ed = NULL;
    return to_root ? MENU_ATTACHED_USB : 0;
}
