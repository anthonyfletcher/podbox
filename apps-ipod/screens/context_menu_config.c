/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Appearance > Menus > Context Menus: which rows each kind of context menu
 * shows, one screen per kind.
 *
 * Hide for every kind, and rows move in every kind's editor: Now Playing's
 * through its own order, the other kinds' through their m6 descriptors.
 * Which rows a kind has, their
 * order and how a hidden row is saved are context_menu.c's; this screen
 * turns the bits on and off. A row can also be hidden from the menu itself,
 * with a long press on it -- this is where it comes back.
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "lang.h"
#include "kernel.h"
#include "settings/settings.h"
#include "input/action.h"
#include "draw/viewport.h"
#include "widgets/list.h"
#include "widgets/menu.h"
#include "widgets/yesno.h"
#include "screens/context_menu.h"
#include "settings/menu_order.h"
#include "root_menu.h"          /* MENU_ATTACHED_USB */
#include "system/shutdown.h"    /* default_event_handler */
#include "context_menu_config.h"
#include "speech/talk.h"

/* context_menu.c: the Now Playing menu's live row order, and the move this
 * editor commits to it. */
int wps_context_menu_order_labels(const short **labels);
void wps_context_menu_order_move(int from, int to);

/* The kind the open screen edits */
static int edit_kind;
static const short *edit_rows;
static int edit_count;

/* Display position -> default row index for the open editor. Hide bits
 * key by default index, so drawing and toggling resolve through this
 * table. Now Playing rows with no live top-level label (the More submenu
 * rows, the other notes row) keep their slots; the labelled rows take
 * the live order among the slots they occupy. */
static unsigned char edit_mapping[MENU_ORDER_ROWS_MAX];

static int edit_default_index(int sel)
{
    if (sel < 0 || sel >= edit_count || sel >= MENU_ORDER_ROWS_MAX)
        return sel;
    return edit_mapping[sel];
}

static void build_edit_mapping(void)
{
    int pos;

    for (pos = 0; pos < edit_count && pos < MENU_ORDER_ROWS_MAX; pos++)
        edit_mapping[pos] = (unsigned char)pos;

    if (edit_kind == CONTEXT_KIND_NOW_PLAYING)
    {
        const short *labels;
        unsigned char matched[MENU_ORDER_ROWS_MAX];
        int count, matched_count = 0, i, j, cursor = 0;

        count = wps_context_menu_order_labels(&labels);
        if (!labels || count <= 0)
            return;
        for (i = 0; i < count; i++)
        {
            int dflt = -1;

            for (j = 0; j < edit_count; j++)
                if (edit_rows[j] == labels[i])
                {
                    dflt = j;
                    break;
                }
            if (dflt < 0 || dflt >= MENU_ORDER_ROWS_MAX
                || matched_count >= MENU_ORDER_ROWS_MAX)
                continue;
            for (j = 0; j < matched_count; j++)
                if (matched[j] == (unsigned char)dflt)
                    break;
            if (j == matched_count)
                matched[matched_count++] = (unsigned char)dflt;
        }
        for (pos = 0; pos < edit_count && pos < MENU_ORDER_ROWS_MAX; pos++)
        {
            for (j = 0; j < matched_count; j++)
                if (matched[j] == (unsigned char)pos)
                    break;
            if (j < matched_count)
                edit_mapping[pos] = matched[cursor++];
        }
        return;
    }

    {
        struct menu_order *desc = context_menu_kind_order(edit_kind);

        if (!desc || (int)desc->count != edit_count)
            return;
        for (pos = 0; pos < edit_count && pos < MENU_ORDER_ROWS_MAX; pos++)
        {
            int dflt = menu_order_default_index(desc, (unsigned)pos);

            if (dflt >= edit_count)
            {
                for (pos = 0; pos < edit_count && pos < MENU_ORDER_ROWS_MAX; pos++)
                    edit_mapping[pos] = (unsigned char)pos;
                return;
            }
            edit_mapping[pos] = (unsigned char)dflt;
        }
    }
}

/* Move mode, modelled on the main menu editor: a row is grabbed in
 * this list, carried by scrolling -- edit_mapping itself carries, so
 * the row shown is always the row carried -- and dropped with OK,
 * committed at the drop, or put back with CANCEL/MENU. moving_item is
 * the display position the carried row currently occupies, moving_from
 * where it was picked up; both -1 when no move is in progress. */
static int moving_item = -1;
static int moving_from = -1;

/* The Now Playing grab, captured before the carry starts: the live
 * labels, the matched default rows in live order, and the grabbed
 * row's position in the live order (-1 when the grabbed row has no
 * live label -- an unlabelled slot row, which the live order does not
 * carry and which rebuilds into its own slot on the drop). */
static short grab_labels[MENU_ORDER_ROWS_MAX];
static int grab_label_count;
static unsigned char grab_matched[MENU_ORDER_ROWS_MAX];
static int grab_matched_count;
static int grab_default = -1;
static int grab_live_from = -1;

static void edit_carry(int from, int to)
{
    while (from < to)
    {
        unsigned char row = edit_mapping[from];

        edit_mapping[from] = edit_mapping[from + 1];
        edit_mapping[from + 1] = row;
        from++;
    }
    while (from > to)
    {
        unsigned char row = edit_mapping[from];

        edit_mapping[from] = edit_mapping[from - 1];
        edit_mapping[from - 1] = row;
        from--;
    }
}

/* The carried row is the selected one; the title says so */
static void moving_title(struct gui_synclist *lists)
{
    gui_synclist_set_title(lists, moving_item >= 0 ?
                           str(LANG_MOVING_TITLE) :
                           str(context_menu_kind_label(edit_kind)),
                           lists->title_icon);
}

static int grab_live_index(int dflt)
{
    int i;

    for (i = 0; i < grab_label_count; i++)
        if (grab_labels[i] == edit_rows[dflt])
            return i;
    return -1;
}

/* Capture the live order the Now Playing grab starts from, in the
 * build_edit_mapping Now Playing branch's own terms: the labels that
 * match an editor row, in live order, each taken once. */
static void now_playing_grab_capture(int grabbed_default)
{
    const short *labels;
    int count, i, j;

    grab_default = grabbed_default;
    grab_matched_count = 0;
    grab_label_count = 0;
    grab_live_from = -1;

    count = wps_context_menu_order_labels(&labels);
    if (!labels || count <= 0)
        return;
    if (count > MENU_ORDER_ROWS_MAX)
        count = MENU_ORDER_ROWS_MAX;
    grab_label_count = count;
    memcpy(grab_labels, labels, count * sizeof(grab_labels[0]));

    for (i = 0; i < count; i++)
    {
        int dflt = -1;

        for (j = 0; j < edit_count; j++)
            if (edit_rows[j] == labels[i])
            {
                dflt = j;
                break;
            }
        if (dflt < 0 || dflt >= MENU_ORDER_ROWS_MAX
            || grab_matched_count >= MENU_ORDER_ROWS_MAX)
            continue;
        for (j = 0; j < grab_matched_count; j++)
            if (grab_matched[j] == (unsigned char)dflt)
                break;
        if (j == grab_matched_count)
            grab_matched[grab_matched_count++] = (unsigned char)dflt;
    }
    grab_live_from = grab_live_index(grabbed_default);
}

/* Now Playing drop: the final display order's labelled subsequence is
 * the new live order. Commit it as the one live relocation it is --
 * the grabbed row from its live position to just before its successor
 * in the final order, or just after its predecessor when it lands
 * last -- through wps_context_menu_order_move, which applies and
 * saves. The rebuild after the drop puts the unlabelled slots back in
 * their exact positions, as build_edit_mapping built them. */
static void now_playing_commit_drop(void)
{
    unsigned char final_matched[MENU_ORDER_ROWS_MAX];
    int final_count = 0, pos, i, idx, to;

    if (grab_live_from < 0)
        return;
    for (pos = 0; pos < edit_count && pos < MENU_ORDER_ROWS_MAX; pos++)
    {
        for (i = 0; i < grab_matched_count; i++)
            if (grab_matched[i] == edit_mapping[pos])
                break;
        if (i == grab_matched_count
            || final_count >= MENU_ORDER_ROWS_MAX)
            continue;
        final_matched[final_count++] = edit_mapping[pos];
    }
    if (final_count == grab_matched_count
        && memcmp(final_matched, grab_matched,
                  final_count * sizeof(final_matched[0])) == 0)
        return;
    for (idx = 0; idx < final_count; idx++)
        if (final_matched[idx] == (unsigned char)grab_default)
            break;
    if (idx == final_count)
        return;
    if (idx + 1 < final_count)
    {
        int succ = grab_live_index(final_matched[idx + 1]);

        if (succ < 0)
            return;
        to = succ > grab_live_from ? succ - 1 : succ;
    }
    else
    {
        int pred;

        if (idx == 0)
            return;
        pred = grab_live_index(final_matched[idx - 1]);
        if (pred < 0)
            return;
        to = pred > grab_live_from ? pred : pred + 1;
    }
    if (to != grab_live_from && to >= 0)
        wps_context_menu_order_move(grab_live_from, to);
}

/* Now Playing's context menu: the main menu editor's two actions, plus the
 * hide list's own reset. The other kinds share the action menu below. */
MENUITEM_STRINGLIST(now_playing_menu, ID2P(LANG_NOW_PLAYING_MENU), NULL,
                    ID2P(LANG_MOVE),
                    ID2P(LANG_LOAD_DEFAULT_CONFIGURATION),
                    ID2P(LANG_SHOW_ALL_ROWS));
static bool row_shown(int n)
{
    return !(global_settings.context_hidden[edit_kind]
             & (1u << edit_default_index(n)));
}

static const char *row_get_name(int selected_item, void *data,
                                char *buffer, size_t buffer_len)
{
    (void)data;

    /* The state reads on the row itself, as on the main menu's own screen */
    snprintf(buffer, buffer_len, "%s: %s",
             str(edit_rows[edit_default_index(selected_item)]),
             row_shown(selected_item) ? str(LANG_ON) : str(LANG_OFF));
    return buffer;
}

static enum themable_icons row_get_icon(int selected_item, void *data)
{
    (void)data;

    if (selected_item == moving_item)
        return Icon_Moving;

    return Icon_Config;
}

/* Load Default Configuration: the menu's default order back, every row
 * back on, and saved. */
static void now_playing_default_order(void)
{
    bool *customized = &global_settings.wps_context_menu_order_customized;

    if (!yesno_pop_confirm(ID2P(LANG_LOAD_DEFAULT_CONFIGURATION)))
        return;
    wps_context_menu_order_set_default(customized, NULL);
    global_settings.context_hidden[edit_kind] = 0;
    settings_save();
}

/* The other kinds' row menu: Move, Load Default Configuration, and
 * -- in a kind editor -- Show All Rows. */
MENUITEM_STRINGLIST(kind_action_menu, ID2P(LANG_CONTEXT_MENUS), NULL,
                    ID2P(LANG_MOVE),
                    ID2P(LANG_LOAD_DEFAULT_CONFIGURATION),
                    ID2P(LANG_SHOW_ALL_ROWS));
static void kind_order_commit(int from, int to)
{
    context_menu_kind_order_move(edit_kind, from, to);
    settings_save();
}

/* Load Default Configuration in a kind editor: the kind's default order
 * back, every row back on, and saved. */
static void kind_default_order(void)
{
    if (!yesno_pop_confirm(ID2P(LANG_LOAD_DEFAULT_CONFIGURATION)))
        return;
    context_menu_kind_order_set_default(edit_kind);
    global_settings.context_hidden[edit_kind] = 0;
    settings_save();
}

static int row_action_callback(int action, struct gui_synclist *lists)
{
    int sel = gui_synclist_get_sel_pos(lists);
    int ret;

    if (moving_item >= 0)
    {
        /* System events go on to the list */
        if (IS_SYSEVENT(action))
            return action;

        /* The list has already moved the cursor for whatever was pressed
         * by the time this sees it, so the carried row follows the cursor,
         * as in the main menu editor. edit_mapping carries, so the row
         * at the cursor is the row that was grabbed. */
        if (sel != moving_item)
        {
            edit_carry(moving_item, sel);
            moving_item = sel;
            return ACTION_REDRAW;
        }

        switch (action)
        {
            case ACTION_STD_OK:
                /* Drop it here, and commit the one relocation it is:
                 * display positions are the descriptor's own positions
                 * for a kind, and the Now Playing drop translates its
                 * final labelled order into the live relocation. The
                 * rebuild draws the committed order. */
                if (moving_item != moving_from)
                {
                    if (edit_kind == CONTEXT_KIND_NOW_PLAYING)
                        now_playing_commit_drop();
                    else
                        kind_order_commit(moving_from, moving_item);
                }
                moving_item = moving_from = -1;
                build_edit_mapping();
                moving_title(lists);
                gui_synclist_speak_item(lists);
                return ACTION_REDRAW;
            case ACTION_STD_CANCEL:
            case ACTION_STD_MENU:
                /* Put it back where it was picked up, and stay here */
                edit_carry(moving_item, moving_from);
                moving_item = -1;
                gui_synclist_select_item(lists, moving_from);
                moving_from = -1;
                moving_title(lists);
                gui_synclist_speak_item(lists);
                return ACTION_REDRAW;
            default:
                /* Nothing else while a row is in hand: OK drops, CANCEL
                 * puts back */
                return ACTION_REDRAW;
        }
    }

    if (action == ACTION_STD_OK && sel >= 0 && sel < edit_count)
    {
        int dflt = edit_default_index(sel);

        global_settings.context_hidden[edit_kind] ^= 1u << dflt;
        if (global_settings.talk_menu)
            talk_id(global_settings.context_hidden[edit_kind] & (1u << dflt)
                    ? LANG_OFF : LANG_ON, false);
        /* Stay in the list: turning two rows back on is one visit */
        return ACTION_REDRAW;
    }
    if (action == ACTION_STD_CONTEXT)
    {
        if (edit_kind == CONTEXT_KIND_NOW_PLAYING)
        {
            ret = do_menu(&now_playing_menu, NULL, NULL, false);
            if (ret == MENU_ATTACHED_USB)
                return ACTION_STD_MENU;
            switch (ret)
            {
                case 0:
                    moving_item = moving_from = sel;
                    now_playing_grab_capture(edit_default_index(sel));
                    gui_synclist_speak_item(lists);
                    break;
                case 1:
                    now_playing_default_order();
                    break;
                case 2:
                    global_settings.context_hidden[edit_kind] = 0;
                    break;
            }
        }
        else
        {
            ret = do_menu(&kind_action_menu, NULL, NULL, false);

            /* Out the way MENU goes, so the caller unwinds to the root */
            if (ret == MENU_ATTACHED_USB)
                return ACTION_STD_MENU;
            switch (ret)
            {
                case 0:
                    moving_item = moving_from = sel;
                    gui_synclist_speak_item(lists);
                    break;
                case 1:
                    kind_default_order();
                    break;
                case 2:
                    global_settings.context_hidden[edit_kind] = 0;
                    break;
            }
        }
        build_edit_mapping();
        moving_title(lists);
        return ACTION_REDRAW;
    }
    return action;
}

int context_menu_config(void *param)
{
    struct simplelist_info info;
    uint32_t was;
    bool to_root;

    edit_kind = (intptr_t)param;
    edit_count = context_menu_kind_rows(edit_kind, &edit_rows);
    moving_item = moving_from = -1;
    build_edit_mapping();
    was = global_settings.context_hidden[edit_kind];

    simplelist_info_init(&info, str(context_menu_kind_label(edit_kind)),
                         edit_count, NULL);
    info.get_name = row_get_name;
    info.get_icon = row_get_icon;
    info.action_callback = row_action_callback;

    to_root = simplelist_show_list(&info);

    if (global_settings.context_hidden[edit_kind] != was)
        settings_save();
    return to_root ? MENU_ATTACHED_USB : 0;
}
