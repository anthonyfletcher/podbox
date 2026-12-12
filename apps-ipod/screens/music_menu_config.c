/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Turns rows of the Music menu on and off, the way main_menu_config.c does for
 * the main menu -- so that hiding one does not mean editing tagnavi.config.
 *
 * That file still owns which rows exist; this screen says which of them are
 * drawn and, in the order it lists them, the order they are drawn in. The
 * order is saved by key beside the hide mask, never by rewriting that file:
 * a row is named by its built-in id or its label, so editing the file keeps
 * each row's saved place, and Load Default puts parse order back without
 * touching the toggles.
 *
 * A row is remembered by its position in the root menu, which only means
 * anything for the row set it was chosen against -- so the choice is stored
 * with a signature of that set (see browser_db.h). Edit tagnavi.config and
 * every row comes back, rather than the wrong ones going missing.
 ****************************************************************************/

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "kernel.h"
#include "lang.h"
#include "settings/settings.h"
#include "settings/menu_order.h"
#include "input/action.h"
#include "draw/viewport.h"
#include "draw/screen_access.h"
#include "widgets/list.h"
#include "widgets/menu.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "system/shutdown.h"
#include "browse/browser_db.h"
#include "root_menu.h"          /* MENU_ATTACHED_USB */
#include "music_menu_config.h"
#include "speech/talk.h"

/* One row per bit of the mask; the rest cannot be hidden and so are not
 * listed. Comfortably more than the shipped menu's sixteen rows. */
#define MAX_ROWS 31

struct music_row {
    int index;                    /* position in tagnavi.config's root menu */
    const unsigned char *name;
    bool shown;
};

static struct music_row rows[MAX_ROWS];

static int row_count;

/* Move mode, modelled on main_menu_config.c: a row is grabbed in this
 * list, carried by scrolling, and dropped with OK or put back with
 * CANCEL/MENU. moving_item is the row the carried row currently occupies,
 * moving_from where it was picked up; both -1 when no move is in progress. */
static int moving_item = -1;
static int moving_from = -1;

/* The "music menu order" callbacks (contract section 2), in the root
 * menu's four shapes over browser_db's runtime descriptor: built over the
 * parsed rows' keys, applied on load, serialised on write, and restored to
 * parse order by a default. The descriptor's order is what load_root()
 * draws, so a load here is the boot apply. */
void music_menu_order_load_from_cfg(void *setting, char *value)
{
    menu_order_load(browser_db_music_menu_order(), value);
    if (setting)
        *(bool *)setting = true;
}

char *music_menu_order_write_to_cfg(void *setting, char *buf, int buf_len)
{
    (void)setting;
    return menu_order_write(browser_db_music_menu_order(), buf, buf_len);
}

bool music_menu_order_is_changed(void *setting, void *defaultval)
{
    (void)setting;
    (void)defaultval;
    return menu_order_is_changed(browser_db_music_menu_order());
}

void music_menu_order_set_default(void *setting, void *defaultval)
{
    (void)defaultval;
    menu_order_set_default(browser_db_music_menu_order());
    if (setting)
        *(bool *)setting = false;
}

static const char *row_get_name(int selected_item, void *data,
                                char *buffer, size_t buffer_len)
{
    (void)data;

    if (selected_item < 0 || selected_item >= row_count)
    {
        buffer[0] = '\0';
        return buffer;
    }

    /* The state reads on the row itself, as the main menu's own screen does:
     * an icon for "off" leaves a blank cell that looks like a missing icon
     * rather than like a choice. */
    snprintf(buffer, buffer_len, "%s: %s",
             P2STR(rows[selected_item].name),
             rows[selected_item].shown ? str(LANG_ON) : str(LANG_OFF));

    return buffer;
}

static enum themable_icons row_get_icon(int selected_item, void *data)
{
    (void)data;

    if (selected_item == moving_item)
        return Icon_Moving;

    return Icon_Config;
}

/* The editor's rows in their display order: the order browser_db lists
 * them in, which is the saved order filtered to the rows this screen can
 * offer. A row hidden by the mask is still listed, Off. */
static void load_rows(void)
{
    int n;

    row_count = 0;
    for (n = 0; n < browser_db_root_row_count() && row_count < MAX_ROWS; n++)
    {
        int index;
        const unsigned char *name;

        if (!browser_db_get_root_row(n, &index, &name))
            break;

        rows[row_count].index = index;
        rows[row_count].name = name;
        rows[row_count].shown = !browser_db_root_row_is_hidden(index);
        row_count++;
    }
}

/* Put the editor's order into the descriptor, in the slots its rows hold
 * there: rows this screen does not list -- undrawable, or past its cap --
 * keep their places. Called before settings_save(), which writes the order
 * line only when the descriptor differs from parse order. */
static void apply_editor_order(void)
{
    struct menu_order *desc = browser_db_music_menu_order();
    unsigned char new_order[MENU_ORDER_ROWS_MAX];
    int p, e = 0;

    if (desc->count == 0 || desc->count > MENU_ORDER_ROWS_MAX)
        return;

    memcpy(new_order, desc->order, desc->count);
    for (p = 0; p < desc->count; p++)
    {
        int parse_index = desc->order[p];
        int r;

        for (r = 0; r < row_count; r++)
            if (rows[r].index == parse_index)
                break;
        if (r < row_count && e < row_count)
            new_order[p] = (unsigned char)rows[e++].index;
    }
    memcpy(desc->order, new_order, desc->count);
}

static void save_rows(void)
{
    int hidden = 0;
    int i;

    for (i = 0; i < row_count; i++)
    {
        if (!rows[i].shown && rows[i].index < MAX_ROWS)
            hidden |= 1 << rows[i].index;
    }

    /* Written together: the mask is meaningless without the signature that
     * says which row set it describes. */
    global_settings.music_menu_hidden = hidden;
    global_settings.music_menu_sig = browser_db_root_row_signature();
    apply_editor_order();
    settings_save();
}

bool music_menu_hide_row(int index)
{
    int hidden = 0;

    if (index < 0 || index >= MAX_ROWS)
        return false;

    /* The mask only stands for the row set it was chosen against */
    if (global_settings.music_menu_sig == browser_db_root_row_signature())
        hidden = global_settings.music_menu_hidden;

    global_settings.music_menu_hidden = hidden | (1 << index);
    global_settings.music_menu_sig = browser_db_root_row_signature();
    settings_save();
    return true;
}

/* Load Default Configuration: parse order back. Order only -- the toggles
 * this visit made stay as they are. */
static void music_load_default(void)
{
    int saved_index[MAX_ROWS];
    bool saved_shown[MAX_ROWS];
    int saved_count = row_count;
    int i, j;

    if (!yesno_pop_confirm(ID2P(LANG_LOAD_DEFAULT_CONFIGURATION)))
        return;

    for (i = 0; i < saved_count; i++)
    {
        saved_index[i] = rows[i].index;
        saved_shown[i] = rows[i].shown;
    }

    music_menu_order_set_default(&global_settings.music_menu_order_customized,
                                 NULL);
    load_rows();

    for (i = 0; i < row_count; i++)
        for (j = 0; j < saved_count; j++)
            if (rows[i].index == saved_index[j])
                rows[i].shown = saved_shown[j];
}

/* Move, as in the other editors: the rows in their current order, a row
 * picked up from this screen, carried by scrolling and dropped with OK, or
 * put back with CANCEL/MENU. It reorders rows[] only, each row keeping the
 * parse index it carries, so save_rows() still keys the hide mask by parse
 * index; save_rows() writes the order on the way out, with the hide mask. */
static void move_row(int from, int to)
{
    while (from < to)
    {
        struct music_row row = rows[from];

        rows[from] = rows[from + 1];
        rows[from + 1] = row;
        from++;
    }
    while (from > to)
    {
        struct music_row row = rows[from];

        rows[from] = rows[from - 1];
        rows[from - 1] = row;
        from--;
    }
}

/* The carried row is the selected one; the title says so */
static void moving_title(struct gui_synclist *lists)
{
    gui_synclist_set_title(lists, moving_item >= 0 ?
                           str(LANG_MOVING_TITLE) : str(LANG_MUSIC_BROWSER),
                           lists->title_icon);
}

/* The editor's row menu: Move a row, or restore the Music menu's own
 * default order. */
MENUITEM_STRINGLIST(music_config_menu, ID2P(LANG_MUSIC_BROWSER), NULL,
                    ID2P(LANG_MOVE),
                    ID2P(LANG_LOAD_DEFAULT_CONFIGURATION));

static int row_action_callback(int action, struct gui_synclist *lists)
{
    int sel = gui_synclist_get_sel_pos(lists);

    if (moving_item >= 0)
    {
        /* System events go on to the list: USB takes the screen, and the
         * exit save writes the rows as they stand. */
        if (IS_SYSEVENT(action))
            return action;

        /* The list has already moved the cursor for whatever was pressed
         * by the time this sees it, so the carried row follows the cursor,
         * as in the main menu editor. */
        if (sel != moving_item)
        {
            move_row(moving_item, sel);
            moving_item = sel;
            return ACTION_REDRAW;
        }

        switch (action)
        {
            case ACTION_STD_OK:
                /* Drop it here: final in the working order */
                moving_item = moving_from = -1;
                moving_title(lists);
                gui_synclist_speak_item(lists);
                return ACTION_REDRAW;
            case ACTION_STD_CANCEL:
            case ACTION_STD_MENU:
                /* Put it back where it was picked up, and stay here */
                move_row(moving_item, moving_from);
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

    if (action == ACTION_STD_OK)
    {
        if (sel >= 0 && sel < row_count)
        {
            rows[sel].shown = !rows[sel].shown;
            if (global_settings.talk_menu)
                talk_id(rows[sel].shown ? LANG_ON : LANG_OFF, false);
        }

        /* Stay in the list: this screen is a series of toggles, and leaving on
         * the first one would make turning two rows off a trip each. */
        return ACTION_REDRAW;
    }
    if (action == ACTION_STD_CONTEXT)
    {
        int ret;

        if (sel < 0 || sel >= row_count)
            return action;

        ret = do_menu(&music_config_menu, NULL, NULL, false);
        if (ret == MENU_ATTACHED_USB)
            return ACTION_STD_MENU;
        if (ret == 0)
        {
            moving_item = moving_from = sel;
            gui_synclist_speak_item(lists);
        }
        else if (ret == 1)
            music_load_default();

        moving_title(lists);
        return ACTION_REDRAW;
    }
    return action;
}

int music_menu_config(void)
{
    struct simplelist_info info;
    bool to_root;

    load_rows();
    moving_item = moving_from = -1;

    if (row_count == 0)
    {
        /* No database, or a tagnavi.config that parsed into nothing. */
        splash(HZ * 2, ID2P(LANG_TAGCACHE_BUSY));
        return 0;
    }

    simplelist_info_init(&info, str(LANG_MUSIC_BROWSER), row_count, NULL);
    info.get_name = row_get_name;
    info.get_icon = row_get_icon;
    info.action_callback = row_action_callback;

    to_root = simplelist_show_list(&info);

    save_rows();
    return to_root ? MENU_ATTACHED_USB : 0;
}
