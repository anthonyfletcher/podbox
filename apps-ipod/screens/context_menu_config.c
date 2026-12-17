/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Appearance > Menus > Edit Menus > Context Menus: which rows each kind of
 * context menu shows, one screen per kind.
 *
 * Hide-only. The rows are context_menu.c's, the screen settings/menu_layout.c's.
 * A row can also be hidden from the menu itself, by holding Select on it --
 * this is where it comes back.
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "lang.h"
#include "settings/menu_layout.h"
#include "screens/context_menu.h"
#include "context_menu_config.h"

int context_menu_config(void *param)
{
    int kind = (intptr_t)param;

    return layout_editor(context_menu_kind_layout(kind),
                         str(context_menu_kind_label(kind)), NULL, NULL);
}
