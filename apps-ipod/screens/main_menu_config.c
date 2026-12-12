/***************************************************************************
 * Original code from RockBox
 * was: apps/plugins/main_menu_config.c
 * Copyright (C) 2014 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Lets the user reorder and hide the root menu's entries, and reorder the
 * Settings tree's, each persisting under its own cfg key.
 ****************************************************************************/


#include <stdio.h>
#include "string-extra.h"
#include "config.h"
#include "lang.h"
#include "kernel.h"
#include "input/action.h"
#include "settings/settings.h"
#include "widgets/menu.h"
#include "system/shutdown.h"
#include "speech/talk.h"
#include "widgets/yesno.h"
#include "widgets/splash.h"
#include "draw/screen_access.h"
#include "draw/viewport.h"
#include "widgets/list.h"
#include "root_menu.h"
#include "screens/settings/exported_settings.h"
#include "settings/menu_order.h"

/* main_menu.c: the Settings tree's rows, and the live order behind them. */
extern const struct menu_item_ex main_menu_;
extern struct menu_order settings_menu_order;

static struct menu_table *menu_table;
static int menu_item_count;

#define MAX_ITEM_NAME 64
/* Must scale with TAGNAVI_MAIN_MENU_SLOTS, never be a fixed number:
 * root_menu.c's menu_table[] holds its fixed entries plus one slot per
 * tagnavi.config root-menu row (see root_menu.h). Its fixed part is 19 entries
 * and grows whenever a root entry is added, so the constant carries headroom;
 * load_from_cfg() stops at MAX_ITEMS rather than overrun menu_items[]. */
#define ROOT_MAX_ITEMS (24 + TAGNAVI_MAIN_MENU_SLOTS)
/* The Settings tree's rows are listed after the root's, with headroom: the
 * tree has 9 rows today. */
#define SETTINGS_MAX_ITEMS 12
#define MAX_ITEMS (ROOT_MAX_ITEMS + SETTINGS_MAX_ITEMS)

/* The "key, !key, key, ..." config string, an item that is turned off written
 * where it stands with a '!' before it. 14 bytes an item is an average, not a
 * bound: keys run to 15 characters ("artistportraits", "currentplaylist"),
 * and every item turned off takes 433 bytes of the 616. A string that does
 * not fit is cut short, here and in root_menu_write_to_cfg() alike, and the
 * items past the cut load as turned off. The Settings tree's order line is
 * written with the same budget. */
#define CFG_STR_SIZE (ROOT_MAX_ITEMS * 14)

_Static_assert(CFG_STR_SIZE + sizeof("root menu order: ") <= SETTINGS_MAX_LINE,
               "the main menu's order line must fit a config.cfg line");
_Static_assert(CFG_STR_SIZE + sizeof("settings menu order: ")
               <= SETTINGS_MAX_LINE,
               "the Settings tree's order line must fit a config.cfg line");

struct items
{
    unsigned char *name;
    /* Backing buffer for dynamic-name items (e.g. root_menu.c's tagnavi
     * entries, MENU_DYNAMIC_DESC) -- unlike MENU_HAS_DESC's static, always
     * P2STR-resolvable 'desc' pointer, a dynamic name only exists once its
     * list_get_name() callback actually runs, so it has to be resolved into
     * a real buffer up front (see item_name()) rather than deferred. */
    char dyn_name[MAX_ITEM_NAME];
    char string[MAX_ITEM_NAME];
    bool enabled;
    /* A row of the Settings tree, listed after the root's: it toggles and
     * moves like a root row, under its own order and hide keys. */
    bool settings_row;
};

static struct items menu_items[MAX_ITEMS];
/* Rows in the list, and the slot the Settings tree's rows start at. */
static int list_item_count;
static int settings_start;
static int settings_item_count;

/* Which order the screen edits: the root menu's rows, or the Settings tree's.
 * Each scope lists only its own rows and writes only its own cfg key. */
enum config_scope
{
    CONFIG_ROOT,
    CONFIG_SETTINGS,
};

/* Move mode, modelled on the playlist viewer's: an item is picked up from the
 * context menu, carried by scrolling, and dropped with OK or put back with
 * CANCEL. moving_item is the row the carried item currently occupies,
 * moving_from where it was picked up; both -1 when no move is in progress. */
static int moving_item = -1;
static int moving_from = -1;


static const char * menu_get_name(int selected_item, void * data,
                                   char * buffer, size_t buffer_len)
{
    (void)data;
    unsigned char *p = menu_items[selected_item].name;
    int id = P2ID(p);

    /* Both cast: str() yields "unsigned char *", and mixing the two pointer
     * types in one conditional makes the result "void *", which %s cannot be
     * given. */
    const char *label = (id != -1) ? (const char *)str(id) : (const char *)p;

    snprintf(buffer, buffer_len, "%s: %s", label,
             menu_items[selected_item].enabled ?
             str(LANG_ON) : str(LANG_OFF));

    return buffer;
}

static enum themable_icons menu_get_icon(int selected_item, void * data)
{
    (void)data;

    if (selected_item == moving_item)
        return Icon_Moving;

    /* Every row, enabled or not: a blank cell reads as a missing icon, not as
     * "off". The state is in the row text, which menu_get_name() ends with
     * ": On" / ": Off". */
    return Icon_Config;
}

/* 'dest' is the menu_items[] slot this name is being resolved for -- needed
 * because a MENU_DYNAMIC_DESC item's name doesn't exist as a static pointer
 * anywhere; some callbacks (see list_get_name's own declared return type)
 * render into the buffer they're handed and return that same pointer back,
 * but others -- e.g. root_menu.c's get_wps_item_name(), which just returns
 * ID2P(LANG_NOW_PLAYING)/ID2P(LANG_RESUME_PLAYBACK) directly -- never touch
 * the buffer at all and only communicate via the return value. Trap: using
 * dest->dyn_name and discarding the return value matches only the first kind
 * of callback, and reads back whatever that slot already held -- zero bytes,
 * i.e. an empty string, the first time. Capture and use the return value, as
 * apps/menu.c's own get_menu_item_name() does. */
static unsigned char *item_name(int n, struct items *dest)
{
    const struct menu_item_ex *item = menu_table[n].item;

    if (item->flags & MENU_DYNAMIC_DESC)
    {
        const struct menu_get_name_and_icon *dyn = item->menu_get_name_and_icon;
        return (unsigned char *)dyn->list_get_name(0, dyn->list_get_name_data,
                           dest->dyn_name, sizeof(dest->dyn_name));
    }

    if (item->flags & MENU_HAS_DESC)
        return item->callback_and_desc->desc;

    if (strcmp("wps", menu_table[n].string) == 0)
        return ID2P(LANG_RESUME_PLAYBACK);

    return (unsigned char *)menu_table[n].string;
}

/* The name of one Settings-tree row, resolved as menu.c resolves a row: a
 * dynamic row renders into 'dest', a setting asks its settings entry, and a
 * plain row carries its description. */
static unsigned char *settings_row_name(const struct menu_item_ex *item,
                                        struct items *dest)
{
    int type = item->flags & MENU_TYPE_MASK;

    if (item->flags & MENU_DYNAMIC_DESC)
    {
        const struct menu_get_name_and_icon *dyn = item->menu_get_name_and_icon;

        return (unsigned char *)dyn->list_get_name(0, dyn->list_get_name_data,
                                  dest->dyn_name, sizeof(dest->dyn_name));
    }
    if (type == MT_SETTING || type == MT_SETTING_W_TEXT)
    {
        const struct settings_list *setting = find_setting(item->variable);

        if (setting)
            return (unsigned char *)str(setting->lang_id);
    }
    if (item->flags & MENU_HAS_DESC)
        return item->callback_and_desc->desc;
    return (unsigned char *)"";
}

static void load_from_cfg(enum config_scope scope)
{
    char config_str[CFG_STR_SIZE];
    char *token, *save;
    int done = 0;
    int i = 0;
    bool found = false;

    if (scope == CONFIG_ROOT)
    {
        config_str[0] = '\0';
        root_menu_write_to_cfg(NULL, config_str, sizeof(config_str));

        token = strtok_r(config_str, ", ", &save);

        while (token)
        {
            /* Turned off, but kept in its place */
            bool off = token[0] == '!';

            if (off)
                token++;
            for (i = 0, found = false; i < menu_item_count; i++)
            {
                found = strcmp(token, menu_table[i].string) == 0;
                if (found) break;
            }
            for (int j = 0; found && j < done; j++)
                found = strcmp(token, menu_items[j].string) != 0;
            if (found && done < MAX_ITEMS)
            {
                menu_items[done].name = item_name(i, &menu_items[done]);
                strcpy(menu_items[done].string, token);
                menu_items[done].enabled = !off;
                menu_items[done].settings_row = false;
                done++;
            }
            token = strtok_r(NULL, ", ", &save);
        }

        if (done < menu_item_count)
        {
            for (i = 0; i < menu_item_count && done < MAX_ITEMS; i++)
            {
                found = false;
                for (int j = 0; !found && j < done; j++)
                {
                    found = strcmp(menu_table[i].string,
                                   menu_items[j].string) == 0;
                }

                if (!found)
                {
                    menu_items[done].name = item_name(i, &menu_items[done]);
                    strcpy(menu_items[done].string, menu_table[i].string);
                    menu_items[done].enabled = false;
                    menu_items[done].settings_row = false;
                    done++;
                }
            }
        }
    }

    /* The Settings tree's rows, in their live order, and only in the Settings
     * scope: the root editor lists the root menu's rows alone. The source is
     * the settings-key table through main_menu__ itself -- never the
     * mode-filtered do_menu list -- so every row is listed whatever the
     * Settings Mode, with its hide flag as its On/Off state. */
    settings_start = done;
    settings_item_count = 0;
    if (scope == CONFIG_SETTINGS)
    {
        for (i = 0; i < settings_menu_order.count && done < MAX_ITEMS; i++)
        {
            unsigned char dflt_idx = settings_menu_order.order[i];

            menu_items[done].name = settings_row_name(main_menu_.submenus[i],
                                                      &menu_items[done]);
            strlcpy(menu_items[done].string,
                    settings_menu_order.keys[dflt_idx],
                    MAX_ITEM_NAME);
            menu_items[done].enabled = !settings_tree_row_hidden(dflt_idx);
            menu_items[done].settings_row = true;
            settings_item_count++;
            done++;
        }
    }
    list_item_count = done;
}

static void save_to_cfg(void)
{
    char out[CFG_STR_SIZE];
    int i, j = 0;

    out[0] = '\0';
    /* snprintf() returns what it would have written, so j passes the end
     * on truncation, and sizeof(out) - j would then wrap */
    for (i = 0; i < menu_item_count && j < (int)sizeof(out); i++)
    {
        j += snprintf(&out[j], sizeof(out) - j, "%s%s, ",
                      menu_items[i].enabled ? "" : "!", menu_items[i].string);
    }

    root_menu_load_from_cfg(&global_settings.root_menu_customized, out);
}

/* Persist the Settings tree's edited order the way main_menu_place_item()
 * does: apply it through the seam, mark the setting, save. */
static void save_settings_to_cfg(void)
{
    const struct settings_list *setting =
        find_setting_by_cfgname("settings menu order");
    char out[CFG_STR_SIZE];
    int i, j = 0;

    out[0] = '\0';
    /* snprintf() returns what it would have written, so j passes the end
     * on truncation, and sizeof(out) - j would then wrap */
    for (i = 0; i < settings_item_count && j < (int)sizeof(out); i++)
    {
        j += snprintf(&out[j], sizeof(out) - j, "%s%s",
                      i ? ", " : "", menu_items[settings_start + i].string);
    }

    settings_menu_order_load_from_cfg(setting ? setting->setting : NULL, out);

    /* The hide set, in the same buffer: the load above consumed the order
     * string. A row switched off is named by its key; none hidden writes
     * the empty value, which parses back to no row hidden. */
    {
        const struct settings_list *hidden_setting =
            find_setting_by_cfgname("settings hidden rows");
        int n = 0;

        out[0] = '\0';
        j = 0;
        for (i = 0; i < settings_item_count && j < (int)sizeof(out); i++)
        {
            if (menu_items[settings_start + i].enabled)
                continue;
            j += snprintf(&out[j], sizeof(out) - j, "%s%s", n ? ", " : "",
                          menu_items[settings_start + i].string);
            n++;
        }

        settings_hidden_rows_load_from_cfg(
            hidden_setting ? hidden_setting->setting : NULL, out);
    }
}

static void swap_items(int a, int b)
{
    unsigned char *name;
    char temp[MAX_ITEM_NAME];
    bool enabled;

    name = menu_items[a].name;
    strcpy(temp, menu_items[a].string);
    enabled = menu_items[a].enabled;
    menu_items[a].name = menu_items[b].name;
    strcpy(menu_items[a].string,
            menu_items[b].string);
    menu_items[a].enabled = menu_items[b].enabled;
    menu_items[b].name = name;
    strcpy(menu_items[b].string, temp);
    menu_items[b].enabled = enabled;
}

/* Built out of swap_items() rather than a memmove of the structs: a dynamic
 * name (MENU_DYNAMIC_DESC) points into its own slot's dyn_name buffer, so
 * relocating the struct would leave 'name' pointing at the wrong slot.
 * Swapping only the three carried fields leaves those buffers where they are
 * and the pointers still valid. */
static void move_item(int from, int to)
{
    while (from < to)
    {
        swap_items(from, from + 1);
        from++;
    }
    while (from > to)
    {
        swap_items(from, from - 1);
        from--;
    }
}

/* Settings cannot be turned off: it is the only way back into this screen.
 * The WPS item can, even while playing -- the Play button still reaches the
 * WPS. */
static bool item_is_locked(int n)
{
    return strcmp(menu_items[n].string, "settings") == 0;
}

static int menu_speak_item(int selected_item, void *data)
{
    (void) data;
    int id = P2ID(menu_items[selected_item].name);

    if (id != -1)
    {
        talk_number(selected_item + 1, false);
        talk_id(id, true);
        talk_id(menu_items[selected_item].enabled ? LANG_ON : LANG_OFF,
                true);
    }

    if (selected_item == moving_item)
        talk_ids(true, VOICE_PAUSE, LANG_MOVE);

    return 0;
}

/* The row of this screen that is the main menu's 'item', or -1 */
static int find_item(const struct menu_item_ex *item)
{
    for (int i = 0; i < menu_item_count; i++)
    {
        for (int j = 0; j < menu_item_count; j++)
        {
            if (menu_table[j].item == item
                && strcmp(menu_table[j].string, menu_items[i].string) == 0)
                return i;
        }
    }
    return -1;
}

bool main_menu_item_hideable(const struct menu_item_ex *item)
{
    int n;

    menu_table = root_menu_get_options(&menu_item_count);
    load_from_cfg(CONFIG_ROOT);
    n = find_item(item);
    return n >= 0 && !item_is_locked(n);
}

void main_menu_hide_item(const struct menu_item_ex *item)
{
    int n;

    menu_table = root_menu_get_options(&menu_item_count);
    load_from_cfg(CONFIG_ROOT);
    n = find_item(item);
    if (n < 0 || item_is_locked(n))
        return;

    menu_items[n].enabled = false;
    save_to_cfg();
    global_settings.root_menu_customized = true;
    settings_save();
}

void main_menu_place_item(const struct menu_item_ex *item,
                          const struct menu_item_ex *after)
{
    int n, to = 0;

    menu_table = root_menu_get_options(&menu_item_count);
    load_from_cfg(CONFIG_ROOT);
    n = find_item(item);
    if (n < 0)
        return;
    if (after)
    {
        int m = find_item(after);

        if (m < 0)
            return;
        to = m < n ? m + 1 : m;
    }
    move_item(n, to);
    save_to_cfg();
    global_settings.root_menu_customized = true;
    settings_save();
}

/* The editor's context menu: Move, or restore this screen's own defaults. */
MENUITEM_STRINGLIST(root_config_menu, ID2P(LANG_MAIN_MENU_SETTINGS), NULL,
                    ID2P(LANG_MOVE),
                    ID2P(LANG_LOAD_DEFAULT_CONFIGURATION));
MENUITEM_STRINGLIST(settings_config_menu, ID2P(LANG_EDIT_SETTINGS_MENU), NULL,
                    ID2P(LANG_MOVE),
                    ID2P(LANG_LOAD_DEFAULT_CONFIGURATION));

/* One editor screen, in one scope. Both scopes' rows toggle On/Off and
 * move, each under its own keys. */
static int menu_config(enum config_scope scope)
{
    struct gui_synclist list;
    const struct menu_item_ex *context_menu;
    int title;
    bool done = false;
    bool changed = false;
    bool settings_changed = false;
    int action, cur_sel;
    int ret = 0;

    if (scope == CONFIG_SETTINGS)
    {
        menu_table = NULL;
        menu_item_count = 0;
        context_menu = &settings_config_menu;
        title = LANG_EDIT_SETTINGS_MENU;
    }
    else
    {
        menu_table = root_menu_get_options(&menu_item_count);
        context_menu = &root_config_menu;
        title = LANG_MAIN_MENU_SETTINGS;
    }
    load_from_cfg(scope);
    moving_item = moving_from = -1;

    /* This screen builds its own gui_synclist directly instead of going
     * through do_menu() (it needs custom OK-to-toggle and a move mode, which
     * don't fit do_menu()'s model), so it has to enable theme rendering
     * itself -- otherwise it draws with the bare, unthemed list style instead
     * of the theme's menu skin. */
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, true, NULL);

    gui_synclist_init(&list, menu_get_name, NULL, false, 1, NULL);
    /* The move marker is an icon, so this list shows them whatever Show Icons
     * says. Set on the list, never on the setting, which any settings flush
     * while the screen is up would write out. */
    list.show_icons = true;
    if (global_settings.talk_menu)
        gui_synclist_set_voice_callback(&list, menu_speak_item);
    gui_synclist_set_icon_callback(&list, menu_get_icon);
    gui_synclist_set_nb_items(&list, list_item_count);
    gui_synclist_set_title(&list, str(title), Icon_Menu_setting);
    gui_synclist_draw_settled(&list);
    gui_synclist_speak_item(&list);


    while (!done)
    {
        cur_sel = gui_synclist_get_sel_pos(&list);
        /* list_do_action (not a raw get_action) so the themed status bar's
         * per-render viewport re-init is flush-inhibited during input polling.
         * Without it those clears reach the display before the list repaints,
         * showing as constant flicker under a heavy SBS (the failsafe SBS,
         * which barely draws, doesn't trigger it). HZ so the status bar still
         * redraws while idle, matching option_select.c's settings lists. */
        if (list_do_action(CONTEXT_LIST, HZ, &list, &action))
        {
            /* The list has already drawn itself with the new selection, and
             * the carried item is drawn from moving_item -- so it has to
             * catch up here and force a second draw, exactly as the playlist
             * viewer does. */
            if (moving_item >= 0)
            {
                int sel = gui_synclist_get_sel_pos(&list);
                /* A carried row moves inside its own group only: the root
                 * menu's order and the Settings tree's are two orders. */
                if (sel != moving_item
                    && menu_items[sel].settings_row
                       == menu_items[moving_item].settings_row)
                {
                    move_item(moving_item, sel);
                    moving_item = sel;
                    gui_synclist_draw(&list);
                }
            }
            continue;
        }

        switch (action)
        {
            case ACTION_STD_OK:
                if (moving_item >= 0)
                {
                    /* Drop it here */
                    if (moving_item != moving_from)
                    {
                        if (menu_items[moving_item].settings_row)
                            settings_changed = true;
                        else
                            changed = true;
                    }
                    moving_item = moving_from = -1;
                    gui_synclist_speak_item(&list);
                    break;
                }
                /* A Settings-tree row toggles like a root row: its On/Off
                 * is the hide flag. Move stays in the context menu, as it
                 * is for the root rows. No tree row is locked: hiding
                 * "settingsmode" never hides this screen. */
                if (item_is_locked(cur_sel))
                {
                    splash(HZ, ID2P(LANG_FAILED));
                    break;
                }
                menu_items[cur_sel].enabled = !menu_items[cur_sel].enabled;
                if (global_settings.talk_menu)
                    talk_id(menu_items[cur_sel].enabled ? LANG_ON : LANG_OFF,
                            false);
                if (menu_items[cur_sel].settings_row)
                    settings_changed = true;
                else
                    changed = true;
                break;
            case ACTION_STD_CONTEXT:
            {
                int choice;

                if (moving_item >= 0) /* OK drops, CANCEL puts back */
                    break;

                choice = do_menu(context_menu, NULL, NULL, false);
                if (choice == MENU_ATTACHED_USB)
                {
                    ret = SYS_USB_CONNECTED;
                    done = true;
                    break;
                }
                switch (choice)
                {
                    case 0:
                        moving_item = moving_from = cur_sel;
                        gui_synclist_speak_item(&list);
                        break;
                    case 1:
                        if (yesno_pop_confirm(ID2P(LANG_LOAD_DEFAULT_CONFIGURATION)))
                        {
                            if (scope == CONFIG_SETTINGS)
                            {
                                const struct settings_list *setting =
                                    find_setting_by_cfgname(
                                        "settings menu order");
                                const struct settings_list *hidden_setting =
                                    find_setting_by_cfgname(
                                        "settings hidden rows");

                                settings_menu_order_set_default(
                                    setting ? setting->setting : NULL, NULL);
                                /* Load Default restores the default order
                                 * and clears the hide flags. */
                                settings_hidden_rows_set_default(
                                    hidden_setting ? hidden_setting->setting
                                                   : NULL, NULL);
                                settings_changed = true;
                            }
                            else
                            {
                                root_menu_set_default(
                                    &global_settings.root_menu_customized,
                                    NULL);
                                changed = true;
                            }
                            /* Saved on the way out, so the old order line
                             * does not come back on the next boot */
                            load_from_cfg(scope);
                        }
                        /* fall-through */
                    default:
                        gui_synclist_speak_item(&list);
                }
                break;
            }
            case ACTION_STD_CANCEL:
            case ACTION_STD_MENU:
                if (moving_item >= 0)
                {
                    /* Put it back where it was picked up, and stay here */
                    move_item(moving_item, moving_from);
                    moving_item = -1;
                    gui_synclist_select_item(&list, moving_from);
                    moving_from = -1;
                    gui_synclist_speak_item(&list);
                    break;
                }
                done = true;
                break;
            default:
                if (default_event_handler(action) == SYS_USB_CONNECTED)
                {
                    ret = SYS_USB_CONNECTED;
                    done = true;
                }
                continue;
        }

        if (!done)
        {
            /* The carried row is the selected one; the title says so */
            gui_synclist_set_title(&list, moving_item >= 0 ?
                                   str(LANG_MOVING_TITLE) : str(title),
                                   Icon_Menu_setting);
            gui_synclist_draw(&list);
        }
    }

    if (changed)
    {
        save_to_cfg();
        global_settings.root_menu_customized = true;
    }
    if (settings_changed)
        save_settings_to_cfg();
    if (changed || settings_changed)
        settings_save();

    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, false);

    return ret;
}

int main_menu_config(void)
{
    return menu_config(CONFIG_ROOT);
}

/* Settings -> Appearance -> Menus -> Edit Settings Menu: the Settings tree's
 * own order and hide flags, written under "settings menu order" and
 * "settings hidden rows". */
int settings_menu_config(void)
{
    return menu_config(CONFIG_SETTINGS);
}
