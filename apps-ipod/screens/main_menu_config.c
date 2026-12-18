/***************************************************************************
 * Original code from RockBox
 * was: apps/plugins/main_menu_config.c
 * Copyright (C) 2014 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * Lets the user reorder and hide main menu entries, persisting the
 * arrangement.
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

static struct menu_table *menu_table;
static int menu_item_count;

#define MAX_ITEM_NAME 64
/* Must scale with TAGNAVI_MAIN_MENU_SLOTS, never be a fixed number:
 * root_menu.c's menu_table[] holds its fixed entries plus one slot per
 * tagnavi.config root-menu row (see root_menu.h). Its fixed part is 19 entries
 * and grows whenever a root entry is added, so the constant carries headroom;
 * load_from_cfg() stops at MAX_ITEMS rather than overrun menu_items[]. */
#define MAX_ITEMS (24 + TAGNAVI_MAIN_MENU_SLOTS)

/* The "key, !key, key, ..." config string, an item that is turned off written
 * where it stands with a '!' before it. 14 bytes an item is an average, not a
 * bound: keys run to 15 characters ("artistportraits", "currentplaylist"),
 * and every item turned off takes 433 bytes of the 616. A string that does
 * not fit is cut short, here and in root_menu_write_to_cfg() alike, and the
 * items past the cut load as turned off. */
#define CFG_STR_SIZE (MAX_ITEMS * 14)

_Static_assert(CFG_STR_SIZE + sizeof("root menu order: ") <= SETTINGS_MAX_LINE,
               "the main menu's order line must fit a config.cfg line");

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
};

static struct items menu_items[MAX_ITEMS];
/* Each option's key in the config string, which for a Music row is its name
 * rather than menu_table's slot number */
static char option_keys[MAX_ITEMS][MAX_ITEM_NAME];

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

static void load_from_cfg(void)
{
    char config_str[CFG_STR_SIZE];
    char *token, *save;
    int done = 0;
    int i = 0;
    bool found = false;

    config_str[0] = '\0';
    root_menu_write_to_cfg(NULL, config_str, sizeof(config_str));

    /* Split at commas alone: a Music row's name can hold a space */
    token = strtok_r(config_str, ",", &save);

    while (token)
    {
        char *end;
        bool off;

        while (*token == ' ')
            token++;
        for (end = token + strlen(token); end > token && end[-1] == ' '; end--)
            ;
        *end = '\0';
        /* Turned off, but kept in its place */
        off = token[0] == '!';
        if (off)
            token++;
        for (i = 0, found = false; i < menu_item_count; i++)
        {
            found = strcmp(token, option_keys[i]) == 0;
            if (found) break;
        }
        for (int j = 0; found && j < done; j++)
            found = strcmp(token, menu_items[j].string) != 0;
        if (found && done < MAX_ITEMS)
        {
            menu_items[done].name = item_name(i, &menu_items[done]);
            strcpy(menu_items[done].string, token);
            menu_items[done].enabled = !off;
            done++;
        }
        token = strtok_r(NULL, ",", &save);
    }

    if (done < menu_item_count)
    {
        for (i = 0; i < menu_item_count && done < MAX_ITEMS; i++)
        {
            found = false;
            for (int j = 0; !found && j < done; j++)
            {
                found = strcmp(option_keys[i], menu_items[j].string) == 0;
            }

            if (!found)
            {
                menu_items[done].name = item_name(i, &menu_items[done]);
                strcpy(menu_items[done].string, option_keys[i]);
                menu_items[done].enabled = false;
                done++;
            }
        }
    }
}

static void load_options(void)
{
    menu_table = root_menu_get_options(&menu_item_count);
    if (menu_item_count > MAX_ITEMS)
        menu_item_count = MAX_ITEMS;
    for (int i = 0; i < menu_item_count; i++)
    {
        char name[MAX_ITEM_NAME];

        strmemccpy(option_keys[i],
                   root_menu_option_key(&menu_table[i], name, sizeof(name)),
                   sizeof(option_keys[i]));
    }
    load_from_cfg();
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
        talk_id(menu_items[selected_item].enabled ? LANG_ON : LANG_OFF, true);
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
                && strcmp(option_keys[j], menu_items[i].string) == 0)
                return i;
        }
    }
    return -1;
}

bool main_menu_item_hideable(const struct menu_item_ex *item)
{
    int n;

    load_options();
    n = find_item(item);
    return n >= 0 && !item_is_locked(n);
}

void main_menu_hide_item(const struct menu_item_ex *item)
{
    int n;

    load_options();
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

    load_options();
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

int main_menu_config(void)
{
    struct gui_synclist list;
    bool done = false;
    bool changed = false;
    int action, cur_sel;
    int ret = 0;

    load_options();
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
    gui_synclist_set_nb_items(&list, menu_item_count);
    gui_synclist_set_title(&list, str(LANG_MAIN_MENU_SETTINGS), Icon_NOICON);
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
                if (sel != moving_item)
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
                        changed = true;
                    moving_item = moving_from = -1;
                    layout_carry_said(&list, true);
                    gui_synclist_speak_item(&list);
                    break;
                }
                if (item_is_locked(cur_sel))
                {
                    splash(HZ, ID2P(LANG_FAILED));
                    break;
                }
                menu_items[cur_sel].enabled = !menu_items[cur_sel].enabled;
                if (global_settings.talk_menu)
                    talk_id(menu_items[cur_sel].enabled ? LANG_ON : LANG_OFF,
                            false);
                changed = true;
                break;
            case ACTION_STD_CONTEXT:
            {
                int choice;

                if (moving_item >= 0) /* OK drops, CANCEL puts back */
                    break;

                MENUITEM_STRINGLIST(menu, ID2P(LANG_ONPLAY_MENU_TITLE), NULL,
                                    ID2P(LANG_MOVE), ID2P(LANG_RESET_LAYOUT));
                choice = do_menu(&menu, NULL, NULL, false);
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
                        if (yesno_pop_confirm(ID2P(LANG_RESET_LAYOUT)))
                        {
                            root_menu_set_default(&global_settings.root_menu_customized, NULL);
                            load_from_cfg();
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
                    layout_carry_said(&list, false);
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
            /* The title says a row is carried: a theme need not draw the
             * marker icon */
            gui_synclist_set_title(&list, moving_item >= 0 ?
                                   str(LANG_MOVING_TITLE) :
                                   str(LANG_MAIN_MENU_SETTINGS),
                                   Icon_NOICON);
            gui_synclist_draw(&list);
        }
    }

    if (changed)
    {
        save_to_cfg();
        global_settings.root_menu_customized = true;
        settings_save();
    }

    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, false);

    return ret;
}
