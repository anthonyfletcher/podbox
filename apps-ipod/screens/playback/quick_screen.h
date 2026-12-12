/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/quickscreen.h
 * Copyright (C) 2005 by Kevin Ferrare
 * GNU General Public License (version 2+)
 *
 * Interface to quickscreen.c.
 ****************************************************************************/
#include "button.h"
#include "config.h"


#ifndef _QUICK_SCREEN_H_
#define _QUICK_SCREEN_H_

#include "draw/screen_access.h"

struct settings_list;

enum quickscreen_item {
    QUICKSCREEN_TOP = 0,
    QUICKSCREEN_LEFT,
    QUICKSCREEN_RIGHT,
    QUICKSCREEN_BOTTOM,
    QUICKSCREEN_ITEM_COUNT,
};

enum quickscreen_return {
    QUICKSCREEN_OK = 0,
    QUICKSCREEN_IN_USB = 0x1,
    QUICKSCREEN_GOTO_SHORTCUTS_MENU = 0x2,
    QUICKSCREEN_CHANGED = 0x4,
};

/* The button that works a side, for a theme to label it. NONE where the
 * sides are the click wheel's own edges. */
enum quickscreen_button {
    QS_BUTTON_NONE,
    QS_BUTTON_BACK,
    QS_BUTTON_MENU,
    QS_BUTTON_PREVIOUS,
    QS_BUTTON_NEXT,
};
enum quickscreen_button quickscreen_side_button(enum quickscreen_item side);

extern int quick_screen_quick(int button_enter);
bool is_setting_quickscreenable(const struct settings_list *setting);

#endif /*_GUI_QUICK_SCREEN_H_*/
