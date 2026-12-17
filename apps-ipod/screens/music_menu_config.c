/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Appearance > Menus > Edit Menus > Edit Music Menu: which of Music's rows
 * are shown, and in what order. The rows are tagnavi.config's, the layout
 * screens/browse/browser_db.c's, the screen settings/menu_layout.c's.
 ****************************************************************************/

#include "config.h"
#include "screens/browse/browser_db.h"
#include "music_menu_config.h"

int music_menu_config(void)
{
    return browser_db_layout_editor((void *)0);
}
