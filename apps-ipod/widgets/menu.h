/***************************************************************************
 * Original code from RockBox
 * was: apps/menu.h
 * Copyright (C) 2002 Robert E. Hak
 * GNU General Public License (version 2+)
 *
 * The menu item type and the MENUITEM_* macros every menu is declared
 * with, plus do_menu().
 ****************************************************************************/

#ifndef __MENU_H__
#define __MENU_H__

#include <stdbool.h>
#include "draw/icon.h"
#include "draw/icon_bitmaps.h"
#include "root_menu.h" /* needed for MENU_* return codes */
#include "settings/settings_list.h"
#include "list.h"


enum menu_item_type {
    MT_MENU = 0,
    MT_SETTING,
    MT_SETTING_W_TEXT, /* same as setting, but uses different
                          text for the setting title,
                          ID2P() or "literal" for the str param */
    MT_FUNCTION_CALL, /* call a function from the menus */
    MT_FUNCTION_CALL_W_PARAM, /* call a function from the menus */
    MT_RETURN_ID, /* returns the position of the selected item (starting at 0)*/
    MT_RETURN_VALUE, /* returns a value associated with an item */
};
#define MENU_TYPE_MASK 0xF /* MT_* type */

struct menu_func_param {
    union {
        int (*function_w_param)(void* param); /* intptr_t instead of void*
                                                    for 64bit systems */
        int (*function)(void);
    };
    void *param; /* passed to function_w_param */
};

struct menu_func {
    int (*function)(void);
};

/* these next two are mutually exclusive */
#define MENU_HAS_DESC   0x10
#define MENU_DYNAMIC_DESC 0x20 /* the name of this menu item is set by the  \
                                  list_get_name callback */

#define MENU_EXITAFTERTHISMENU 0x40 /* do_menu() will exiting out of any    \
                                       menu item with this flag set */

/* Flags for MT_FUNCTION_CALL */
#define MENU_FUNC_USEPARAM 0x80
#define MENU_FUNC_CHECK_RETVAL 0x100

/* Hidden unless Settings Mode is Everything.
 *
 * A setting does not need this -- settings_tags.c already says which are
 * advanced, and the menu loop reads it. This is for the rows that have no
 * settings_list entry to tag: submenus and MENUITEM_FUNCTION actions. */
#define MENU_ADVANCED 0x200

/* MT_SETTING_W_TEXT only: the text is the row's own name as well as the
 * setting screen's title -- shown, spoken and searched as the row. The
 * setting keeps its own name everywhere else (Quick Screen, %Sx, .cfg). */
#define MENU_SETTING_LABEL 0x400

/* Shown only while Settings Mode is Standard: a flat copy of a row that
 * Everything shows inside a submenu, so Standard has no submenu of one row.
 * The settings walk skips it, so each setting keeps one path. */
#define MENU_STANDARD_ONLY 0x800

#define MENU_COUNT_MASK 0xFFF
#define MENU_COUNT_SHIFT 12
#define MENU_ITEM_COUNT(c) ((c&MENU_COUNT_MASK)<<MENU_COUNT_SHIFT)
#define MENU_GET_COUNT(flags) ((flags>>MENU_COUNT_SHIFT)&MENU_COUNT_MASK)

struct menu_item_ex {
    unsigned int flags; /* above defines */
    union {
        const struct menu_item_ex **submenus; /* used with MT_MENU */
        void *variable; /* used with MT_SETTING,
                           must be in the settings_list.c list */
        const struct menu_func *function; /* MT_FUNCTION_* */
        const struct menu_func_param *function_param; /* MT_FUNCTION_*_W_PARAM */
        const char **strings; /* used with MT_RETURN_ID */
        int value; /* MT_RETURN_VALUE */
    };
    union {
        /* For settings */
        int (*menu_callback)(int action, const struct menu_item_ex *this_item,
                             struct gui_synclist *this_list);
        /* For everything else, except if the text is dynamic */
        const struct menu_callback_with_desc {
            int (*menu_callback)(int action,
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list);
            unsigned char *desc; /* string or ID */
            int icon_id; /* from icons_6x8 in icons.h */
        } *callback_and_desc;
        /* For when the item text is dynamic */
        const struct menu_get_name_and_icon {
            int (*menu_callback)(int action, 
                                 const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list);
            char *(*list_get_name)(int selected_item, void * data,
                                   char *buffer, size_t buffer_len);
            int (*list_speak_item)(int selected_item, void * data);
            void *list_get_name_data;
            int icon_id;
        } *menu_get_name_and_icon;
    };
};

typedef int (*menu_callback_type)(int action,
                                  const struct menu_item_ex *this_item,
                                  struct gui_synclist *this_list);
void do_setting_from_menu(const struct menu_item_ex *temp,
                          struct viewport parent[NB_SCREENS]);

/* As above, plus the ENTER/EXIT callback pair the menu loop would have fired.
 * For opening a setting found some other way than by standing on its row --
 * without it, a setting whose effect lives in its menu callback changes value
 * and does nothing. See the definition. */
void do_setting_from_menu_standalone(const struct menu_item_ex *item,
                                     struct viewport parent[NB_SCREENS]);

/* Ask for the next menu opened to put `item` at the top of the list, scrolling
 * anything above it away. Consumed once. For a menu that deliberately opens
 * past its own first row; see the definition. */
void menu_set_pending_top_item(int item);

/* The row `menu` was last left on, under Remember List Positions. False when
 * the setting is off or the menu has not been opened since power-on. */
bool menu_recall(const struct menu_item_ex *menu, int *selected);

/* For a static menu laid out by a layout whose own callback takes the hold:
 * the row (index in its submenus) the cursor is on, and a word that it has
 * turned one off, so the list is built again */
int menu_selected_row(struct gui_synclist *lists);
void menu_rows_changed(void);

/* Rows its owner lets be hidden from a context menu -- a menu flagged
 * MENU_EXITAFTERTHISMENU, and no other. Installed while the owner's menu is
 * up, NULL otherwise. A hidden row is left out of the list; a row that can be
 * hidden offers Hide This Row on a long press. */
struct menu_row_hiding {
    bool (*hidden)(const struct menu_item_ex *row);
    bool (*hideable)(const struct menu_item_ex *row);
    void (*hide)(const struct menu_item_ex *row);
};
void menu_set_row_hiding(const struct menu_row_hiding *hiding);
/* For the same menus: whether the row just run, not a submenu, has finished
 * the menu, asked once after it runs. Installed like the hiding; NULL closes
 * the menu after every such row. */
void menu_set_row_finished(bool (*finished)(void));
/* The root menu, next shown, carries 'item': scrolling moves it, OK drops it
 * and calls dropped(item) to keep the order, and BACK puts it back */
void menu_carry(const struct menu_item_ex *item,
                void (*dropped)(const struct menu_item_ex *item));
void do_setting_screen(const struct settings_list *setting, const char * title,
                        struct viewport parent[NB_SCREENS]);

/* 
   int do_menu(const struct menu_item_ex *menu, int *start_selected)
    
   Return value - usually one of the GO_TO_* values from root_menu.h,
   however, some of the following defines can cause this to 
   return a different value.
   
   *menu - The menu to run, can be a pointer to a MAKE_MENU() variable,
            MENUITEM_STRINGLIST() or MENUITEM_RETURNVALUE() variable.
            
   *start_selected - the item to select when the menu is first run.
                     When do_menu() returns, this will be set to the 
                     index of the selected item at the time of the exit.
                     This is always set, even if the menu was cancelled.
                     If NULL it is ignored and the firs item starts selected
*/
int do_menu(const struct menu_item_ex *menu, int *start_selected,
            struct viewport parent[NB_SCREENS], bool hide_theme);

/* In all the following macros the argument names are as follows:
    - name: The name for the variable (so it can be used in a MAKE_MENU()
    - str:  the string to display for this menu item. use ID2P() for LANG_* id's
    - callback: The callback function to call for this menu item.
*/

/*  Use this to put a setting into a menu.
    The setting must appear in settings_list.c.
    If the setting is not configured properly, the menu will display "Not Done yet!"
    When the user selects this item the setting select screen will load,
    when that screen exits the user wll be back in the menu */
#define MENUITEM_SETTING(name,var,callback)                  \
    static const struct menu_item_ex name =                  \
        {MT_SETTING, {.variable = (void*)var},{callback}};

/*  As above, but reachable from another file, so one setting can be listed in
    two branches of the tree as the *same* item. That is the safe kind of
    cross-listing: one item means one callback, where a second
    MENUITEM_SETTING for the same variable can quietly carry a different one --
    the trap basic_settings.c documents. Declare it in exported_settings.h. */
#define MENUITEM_SETTING_EXPORTED(name,var,callback)          \
    const struct menu_item_ex name =                          \
        {MT_SETTING, {.variable = (void*)var},{callback}};

/*  Use this for settings which have a differnt title in their
    setting screen than in the menu (e.g scroll options */
#define MENUITEM_SETTING_W_TEXT(name, var, str, callback )              \
    static const struct menu_callback_with_desc name##__ =              \
                {callback,str, Icon_NOICON};                            \
    static const struct menu_item_ex name =                             \
        {MT_SETTING_W_TEXT|MENU_HAS_DESC, {.variable = (void*)var },    \
            {.callback_and_desc = & name##__}};

/*  As above, with str also the row's name in the menu (MENU_SETTING_LABEL),
    for a row whose submenu already says what the setting's name spells out */
#define MENUITEM_SETTING_W_LABEL(name, var, str, callback )             \
    static const struct menu_callback_with_desc name##__ =              \
                {callback,str, Icon_NOICON};                            \
    static const struct menu_item_ex name =                             \
        {MT_SETTING_W_TEXT|MENU_HAS_DESC|MENU_SETTING_LABEL,            \
            {.variable = (void*)var },                                  \
            {.callback_and_desc = & name##__}};

/*  Use this To create a list of Strings (or ID2P()'s )
    When the user enters this list and selects one, the menu will exit
    and do_menu() will return value the index of the chosen item.
    if the user cancels, GO_TO_PREVIOUS will be returned */
#define MENUITEM_STRINGLIST(name, str, callback, ... )                  \
    static const char *name##_[] = {__VA_ARGS__};                       \
    static const struct menu_callback_with_desc name##__ =              \
            {callback,str, Icon_NOICON};                                \
    static const struct menu_item_ex name =                             \
        {MT_RETURN_ID|MENU_HAS_DESC|                                    \
         MENU_ITEM_COUNT(sizeof( name##_)/sizeof(*name##_)),            \
            { .strings = name##_},{.callback_and_desc = & name##__}};

            
/* causes do_menu() to return a value associated with the item */
#define MENUITEM_RETURNVALUE(name, str, val, cb, icon)                      \
     static const struct menu_callback_with_desc name##_ = {cb,str,icon};   \
     static const struct menu_item_ex name   =                              \
         { MT_RETURN_VALUE|MENU_HAS_DESC, { .value = val},                  \
         {.callback_and_desc = & name##_}};
         
/* same as above, except the item name is dynamic */
#define MENUITEM_RETURNVALUE_DYNTEXT(name, val, cb, text_callback,          \
                                     voice_callback, text_cb_data, icon)    \
     static const struct menu_get_name_and_icon name##_                     \
         = {cb,text_callback,voice_callback,text_cb_data,icon};             \
     static const struct menu_item_ex name   =                              \
        { MT_RETURN_VALUE|MENU_DYNAMIC_DESC, { .value = val},               \
        {.menu_get_name_and_icon = & name##_}};
        
/*  Use this to put a function call expecting no arguments into the menu.
    When the user selects this item the function will be run,
    if MENU_FUNC_CHECK_RETVAL is set, the return value
    will be checked, returning 1 will exit do_menu(); */
#define MENUITEM_FUNCTION(name, flags, str, func, callback, icon)              \
    static const struct menu_callback_with_desc name##_ = {callback,str,icon}; \
    static const struct menu_func name##__ = {(void*)func};                    \
    /* should be const, but recording_settings wont let us do that */          \
    const struct menu_item_ex name   =                                         \
        { MT_FUNCTION_CALL|MENU_HAS_DESC|flags,                                \
         { .function = & name##__}, {.callback_and_desc = & name##_}};

/* As above, except the text is dynamic */
#define MENUITEM_FUNCTION_DYNTEXT(name, flags, func,                        \
                                  text_callback, voice_callback,            \
                                  text_cb_data, callback, icon)             \
    static const struct menu_get_name_and_icon name##_                      \
        = {callback,text_callback,voice_callback,text_cb_data,icon};        \
    static const struct menu_func name##__ = {(void*)func};                 \
    const struct menu_item_ex name   =                                      \
        { MT_FUNCTION_CALL|MENU_DYNAMIC_DESC|flags,                         \
         { .function = & name##__}, {.menu_get_name_and_icon = & name##_}};

/*  Use this to put a function call into the menu.
    When the user selects this item the function will be run,
    if MENU_FUNC_CHECK_RETVAL is set, the return value
    will be checked, returning 1 will exit do_menu();
    param will be passed to the function */
#define MENUITEM_FUNCTION_W_PARAM(name, flags, str, func, param,               \
                              callback, icon)                                  \
    static const struct menu_callback_with_desc name##_ = {callback,str,icon}; \
    static const struct menu_func_param name##__ = {{(void*)func}, param};     \
    /* should be const, but recording_settings wont let us do that */          \
    const struct menu_item_ex name   =                                         \
        { MT_FUNCTION_CALL_W_PARAM|MENU_HAS_DESC|MENU_FUNC_USEPARAM|flags,     \
         { .function_param = & name##__}, {.callback_and_desc = & name##_}};

/* As above, except the text is dynamic */
#define MENUITEM_FUNCTION_DYNTEXT_W_PARAM(name, flags, func, param,         \
                                  text_callback, voice_callback,            \
                                  text_cb_data, callback, icon)             \
    static const struct menu_get_name_and_icon name##_                      \
        = {callback,text_callback,voice_callback,text_cb_data,icon};        \
    static const struct menu_func_param name##__ = {{(void*)func}, param};  \
    const struct menu_item_ex name   =                                      \
        { MT_FUNCTION_CALL_W_PARAM|MENU_DYNAMIC_DESC|flags,                 \
         { .function_param = & name##__}, {.menu_get_name_and_icon = & name##_}};

/*  Use this to actually create a menu. the ... argument is a list of pointers 
    to any of the above macro'd variables. 
    (It can also have other menus in the list.) */
#define MAKE_MENU( name, str, callback, icon, ... )                            \
    static const struct menu_item_ex *name##_[]  = {__VA_ARGS__};              \
    static const struct menu_callback_with_desc name##__ = {callback,str,icon};\
    const struct menu_item_ex name =                                           \
        {MT_MENU|MENU_HAS_DESC|                                                \
         MENU_ITEM_COUNT(sizeof( name##_)/sizeof(*name##_)),                   \
            { (void*)name##_},{.callback_and_desc = & name##__}};
            

#endif /* End __MENU_H__ */
