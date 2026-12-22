/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Walking the settings menu tree. See settings_walk.h for why a screen over
 * settings walks the menus rather than settings[].
 ****************************************************************************/

#include <stdbool.h>
#include "config.h"
#include "system.h"
#include "lang.h"
#include "settings/settings.h"
#include "widgets/menu.h"
#include "settings_walk.h"

/* The full settings tree, as the root Settings entry opens it. */
extern const struct menu_item_ex main_menu_;
/* Power is on the main menu's System screen, and its Sleep Timer screen holds
 * settings, so it is walked after the tree as if it hung from a System. */
extern const struct menu_item_ex system_power_menu;

/* Second copies of an Appearance screen, shown again beside the settings they
 * style. The walk skips them so each setting has one path, the one under
 * Appearance: Changed Settings lists it once and Search names its screen. */
extern const struct menu_item_ex wps_appearance_link, carousel_appearance_link,
                                 music_appearance_menu;
static const struct menu_item_ex * const second_copies[] = {
    &wps_appearance_link, &carousel_appearance_link, &music_appearance_menu,
};

static bool is_second_copy(const struct menu_item_ex *menu)
{
    for (unsigned i = 0; i < ARRAYLEN(second_copies); i++)
        if (second_copies[i] == menu)
            return true;
    return false;
}

/* The tree is about five deep. The guard is against a menu that ends up
 * containing itself, which would otherwise recurse until the stack gives out. */
#define MAX_DEPTH 12

const char *settings_walk_menu_label(const struct menu_item_ex *menu)
{
    if (menu->flags & MENU_HAS_DESC)
        return P2STR(menu->callback_and_desc->desc);
    return "";
}

const char *settings_walk_item_label(const struct menu_item_ex *item,
                                     const struct settings_list *setting)
{
    if (item->flags & MENU_SETTING_LABEL)
        return P2STR(item->callback_and_desc->desc);
    return str(setting->lang_id);
}

static bool walk(const struct menu_item_ex *menu, const char *parent,
                 settings_walk_fn visit, settings_walk_menu_fn visit_menu,
                 void *ctx, int depth)
{
    int count = MENU_GET_COUNT(menu->flags);

    if (depth > MAX_DEPTH)
        return true;

    for (int i = 0; i < count; i++)
    {
        const struct menu_item_ex *item = menu->submenus[i];
        int type;

        if (!item || (item->flags & MENU_STANDARD_ONLY))
            continue;

        type = item->flags & MENU_TYPE_MASK;

        if (type == MT_MENU)
        {
            if (is_second_copy(item))
                continue;

            if (visit_menu && !visit_menu(item, parent, ctx))
                return false;
            /* Only MT_MENU carries submenus. A string list keeps its item
             * count in the same bits but holds strings in the union, so
             * recursing into one would walk whatever those pointers happen
             * to be. */
            if (!walk(item, settings_walk_menu_label(item), visit, visit_menu,
                      ctx, depth + 1))
                return false;
        }
        else if (visit
                 && (type == MT_SETTING || type == MT_SETTING_W_TEXT))
        {
            const struct settings_list *setting = find_setting(item->variable);

            /* No name to show means no row worth offering. */
            if (!setting || setting->lang_id == -1)
                continue;

            if (!visit(item, setting, parent, ctx))
                return false;
        }
    }

    return true;
}

static void walk_all(settings_walk_fn visit, settings_walk_menu_fn visit_menu,
                     void *ctx)
{
    if (!walk(&main_menu_, settings_walk_menu_label(&main_menu_), visit,
              visit_menu, ctx, 0))
        return;
    if (visit_menu && !visit_menu(&system_power_menu, str(LANG_SYSTEM), ctx))
        return;
    walk(&system_power_menu, settings_walk_menu_label(&system_power_menu),
         visit, visit_menu, ctx, 1);
}

void settings_walk(settings_walk_fn visit, void *ctx)
{
    walk_all(visit, NULL, ctx);
}

void settings_walk_menus(settings_walk_menu_fn visit, void *ctx)
{
    walk_all(NULL, visit, ctx);
}
