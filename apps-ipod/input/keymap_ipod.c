/***************************************************************************
 * Original code from RockBox
 * was: apps/keymaps/keymap-ipod.c
 * Copyright (C) 2006 Jonathan Gordon
 * GNU General Public License (version 2+)
 *
 * The iPod keymap: which button sequence produces which action in each
 * context, written in the button roles of input/pad.h. The only keymap this
 * fork builds: the HiFi Walker H2 shares it, adding the BUTTON_VOL_UP rows.
 ****************************************************************************/

/* Button Code Definitions for ipod target */

#include "config.h"
#include "action.h"
#include "button.h"
#include "settings/settings.h"
#include "input/pad.h"

/*
 * The format of the list is as follows
 * { Action Code,   Button code,    Prereq button code }
 * if there's no need to check the previous button's value, use BUTTON_NONE
 * Insert LAST_ITEM_IN_LIST at the end of each mapping
 */

/* CONTEXT_CUSTOM's used in this file...

CONTEXT_CUSTOM|CONTEXT_TREE = the standard list/tree defines (without directions)


*/

static const struct button_mapping button_context_standard[]  = {
    { ACTION_STD_PREV,          BUTTON_SCROLL_BACK,                 BUTTON_NONE },
    { ACTION_STD_PREVREPEAT,    BUTTON_SCROLL_BACK|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_STD_NEXT,          BUTTON_SCROLL_FWD,                  BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT,    BUTTON_SCROLL_FWD|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_STD_CANCEL,        BUTTON_LEFT,                        BUTTON_NONE },
    { ACTION_STD_OK,            BUTTON_RIGHT,                       BUTTON_NONE },
    { ACTION_STD_OK,            PAD_OK|BUTTON_REL,           PAD_OK },
#if CONFIG_KEYPAD == EROSQ_PAD
    /* The H2's Menu opens the options for what is highlighted on every
     * screen, and held the Quick Screen. The centre held goes to Now
     * Playing, and Back held to the main menu. Each acts once a hold: later
     * repeats carry a REPEAT prebutton and match nothing. */
    { ACTION_STD_MENU,          PAD_BACK|BUTTON_REL,         PAD_BACK },
    { ACTION_STD_MENU,          PAD_BACK|BUTTON_REPEAT,      PAD_BACK },
    { ACTION_TREE_WPS,          PAD_OK|BUTTON_REPEAT,        PAD_OK },
    { ACTION_STD_CONTEXT,       PAD_PLAY|BUTTON_REL,         PAD_PLAY },
    { ACTION_STD_QUICKSCREEN,   PAD_PLAY|BUTTON_REPEAT,      PAD_PLAY },
#else
    { ACTION_STD_MENU,          PAD_BACK|BUTTON_REL,             PAD_BACK },
    { ACTION_STD_QUICKSCREEN,   PAD_BACK|BUTTON_REPEAT,          PAD_BACK },
    { ACTION_STD_CONTEXT,       PAD_OK|BUTTON_REPEAT,        PAD_OK },
    /* A tap of PLAY goes to the playing screen, as it already does in the file
     * browser and the WPS. Lists had it free -- "back" here is LEFT and MENU,
     * not PLAY -- and a list that cannot act on it ignores it. */
    { ACTION_TREE_WPS,          PAD_PLAY|BUTTON_REL,             PAD_PLAY },
    /* Held PLAY does nothing, and must still be claimed here so it does not
     * fall through as a cascade: an entry that drops out of the list while the
     * button is still down lets the next repeat reach the browser as stop, and
     * the release arrive as the jump above. Claiming it also moves last_button
     * on, so the release does not match the tap entry. */
    { ACTION_NONE,              PAD_PLAY|BUTTON_REPEAT,          BUTTON_NONE },
#endif /* CONFIG_KEYPAD */

    LAST_ITEM_IN_LIST
}; /* button_context_standard */

/* The standard table as the Menu Button setting's Back has it, served for
 * CONTEXT_STD: a tap of MENU goes back a level instead of to the main menu.
 * Only the button changes -- an ACTION_STD_MENU a screen raises itself, for
 * a USB attach or a held Left, still goes to the main menu. */
#define CONTEXT_STD_TABLE (CONTEXT_CUSTOM|CONTEXT_STD)
static const struct button_mapping button_context_menu_back[]  = {
    { ACTION_STD_CANCEL,        PAD_BACK|BUTTON_REL,             PAD_BACK },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD_TABLE)
}; /* button_context_menu_back */

/* A list in selecting mode. A tap of SELECT ticks a row; held, it belongs to a
 * run (list_select.c reads it from button_status() as the wheel turns), so
 * the context menu it would open is claimed here, and a release after the
 * wheel turned is no tap -- its previous button is the scroll. PLAY opens the
 * menu for the ticked rows, and MENU leaves. Scrolling is the list's. */
static const struct button_mapping button_context_list_select[]  = {
    { ACTION_LS_TOGGLE,         PAD_OK|BUTTON_REL,       PAD_OK },
    { ACTION_NONE,              PAD_OK|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_NONE,              PAD_OK|BUTTON_REL,       BUTTON_NONE },
    { ACTION_LS_MENU,           PAD_PLAY|BUTTON_REL,         PAD_PLAY },
    { ACTION_NONE,              PAD_PLAY|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_STD_CANCEL,        PAD_BACK|BUTTON_REL,         PAD_BACK },
    { ACTION_NONE,              PAD_BACK|BUTTON_REPEAT,      BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_list_select */

static const struct button_mapping button_context_tree[]  = {
#if CONFIG_KEYPAD != EROSQ_PAD
    { ACTION_TREE_WPS,          PAD_PLAY|BUTTON_REL,      PAD_PLAY },
    /* Held PLAY does nothing here either. This context serves the main menu as
     * well as the file browser, so stopping playback from it was reachable by
     * holding PLAY on almost any screen -- easy to do by accident, and it
     * discards the playing track's colours with it. Stop remains where it is
     * meant, held PLAY in the playing screen. */
    { ACTION_NONE,              PAD_PLAY|BUTTON_REPEAT,   PAD_PLAY },
    { ACTION_TREE_HOTKEY,       PAD_OK|PAD_PLAY,   BUTTON_NONE },
#endif

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST)
}; /* button_context_tree */

#ifdef BUTTON_VOL_UP
/* Volume buttons, in the contexts a list reads and nowhere else: a screen
 * that is not a list would get an action it does not handle */
static const struct button_mapping button_context_list[]  = {
    { ACTION_LIST_VOLUP,     BUTTON_VOL_UP,                 BUTTON_NONE },
    { ACTION_LIST_VOLUP,     BUTTON_VOL_UP|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_LIST_VOLDOWN,   BUTTON_VOL_DOWN,               BUTTON_NONE },
    { ACTION_LIST_VOLDOWN,   BUTTON_VOL_DOWN|BUTTON_REPEAT, BUTTON_NONE },
#if CONFIG_KEYPAD == EROSQ_PAD
    /* Prev and Next skip tracks, on the release. Pressed and held they are
     * claimed, so the standard back and select below never see them. */
    { ACTION_LIST_SKIPPREV,  BUTTON_LEFT|BUTTON_REL,        BUTTON_LEFT },
    { ACTION_LIST_SKIPNEXT,  BUTTON_RIGHT|BUTTON_REL,       BUTTON_RIGHT },
    { ACTION_NONE,           BUTTON_LEFT,                   BUTTON_NONE },
    { ACTION_NONE,           BUTTON_LEFT|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_NONE,           BUTTON_RIGHT,                  BUTTON_NONE },
    { ACTION_NONE,           BUTTON_RIGHT|BUTTON_REPEAT,    BUTTON_NONE },
#endif

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_list */
#endif

static const struct button_mapping button_context_tree_scroll_lr[]  = {
    { ACTION_NONE,              BUTTON_LEFT,                BUTTON_NONE },
    { ACTION_STD_CANCEL,        BUTTON_LEFT|BUTTON_REL,     BUTTON_LEFT },
    { ACTION_TREE_ROOT_INIT,    BUTTON_LEFT|BUTTON_REPEAT,  BUTTON_LEFT },
    { ACTION_TREE_PGLEFT,       BUTTON_LEFT|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_NONE,              BUTTON_RIGHT,               BUTTON_NONE },
    { ACTION_STD_OK,            BUTTON_RIGHT|BUTTON_REL,    BUTTON_RIGHT },
    { ACTION_TREE_PGRIGHT,      BUTTON_RIGHT|BUTTON_REPEAT, BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_TREE),
}; /* button_context_tree_scroll_lr */

static const struct button_mapping button_context_wps[]  = {
#if CONFIG_KEYPAD == EROSQ_PAD
    /* The H2's centre is marked Play, and its Menu button opens the track's
     * menu; Back leaves for the menus */
    { ACTION_WPS_PLAY,          PAD_OK|BUTTON_REL,           PAD_OK },
    { ACTION_WPS_STOP,          PAD_OK|BUTTON_REPEAT,        PAD_OK },
    { ACTION_WPS_CONTEXT,       PAD_PLAY|BUTTON_REL,         PAD_PLAY },
    { ACTION_WPS_QUICKSCREEN,   PAD_PLAY|BUTTON_REPEAT,      PAD_PLAY },
    { ACTION_WPS_MENU,          PAD_BACK|BUTTON_REL,         PAD_BACK },
    /* No two-button press on the H2: Back held is the Hotkey */
    { ACTION_WPS_HOTKEY,        PAD_BACK|BUTTON_REPEAT,      PAD_BACK },
#else
    { ACTION_WPS_PLAY,      PAD_PLAY|BUTTON_REL,         PAD_PLAY },
#ifdef HAVE_IDLE_SLEEP
    /* Stop acts as Play is let go: held on into the sleep, its release is
     * never posted (button.c), so the sleep stops nothing. Every other long
     * press acts at once and keeps the sleep from that press (wps.c). */
    { ACTION_WPS_LONG_PLAY, PAD_PLAY|BUTTON_REPEAT,      PAD_PLAY },
    { ACTION_NONE,          PAD_PLAY|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_WPS_STOP,      PAD_PLAY|BUTTON_REL,         PAD_PLAY|BUTTON_REPEAT },
#else
    { ACTION_WPS_STOP,      PAD_PLAY|BUTTON_REPEAT,      PAD_PLAY },
#endif
    { ACTION_WPS_BROWSE,    PAD_OK|BUTTON_REL,           PAD_OK },
    { ACTION_WPS_CONTEXT,   PAD_OK|BUTTON_REPEAT,        PAD_OK },
    { ACTION_WPS_MENU,          PAD_BACK|BUTTON_REL,         PAD_BACK },
    { ACTION_WPS_QUICKSCREEN,   PAD_BACK|BUTTON_REPEAT,      PAD_BACK },
#endif /* CONFIG_KEYPAD */
    { ACTION_WPS_SKIPPREV,  BUTTON_LEFT|BUTTON_REL,         BUTTON_LEFT },
    { ACTION_WPS_SEEKBACK,  BUTTON_LEFT|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,  BUTTON_LEFT|BUTTON_REL,         BUTTON_LEFT|BUTTON_REPEAT },
    { ACTION_WPS_SKIPNEXT,  BUTTON_RIGHT|BUTTON_REL,        BUTTON_RIGHT },
    { ACTION_WPS_SEEKFWD,   BUTTON_RIGHT|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,  BUTTON_RIGHT|BUTTON_REL,        BUTTON_RIGHT|BUTTON_REPEAT },
    { ACTION_WPS_VOLDOWN,   BUTTON_SCROLL_BACK,                 BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,   BUTTON_SCROLL_BACK|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_WPS_VOLUP,     BUTTON_SCROLL_FWD,                  BUTTON_NONE },
    { ACTION_WPS_VOLUP,     BUTTON_SCROLL_FWD|BUTTON_REPEAT,    BUTTON_NONE },
#ifdef BUTTON_VOL_UP
    { ACTION_WPS_VOLDOWN,   BUTTON_VOL_DOWN,                    BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,   BUTTON_VOL_DOWN|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_WPS_VOLUP,     BUTTON_VOL_UP,                      BUTTON_NONE },
    { ACTION_WPS_VOLUP,     BUTTON_VOL_UP|BUTTON_REPEAT,        BUTTON_NONE },
#endif
#if CONFIG_KEYPAD != EROSQ_PAD
    { ACTION_WPS_HOTKEY,        PAD_OK|PAD_PLAY,      BUTTON_NONE },
#endif

    LAST_ITEM_IN_LIST,
}; /* button_context_wps */

static const struct button_mapping button_context_settings[]  = {
    { ACTION_SETTINGS_INC,          BUTTON_SCROLL_FWD,         BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,    BUTTON_SCROLL_FWD|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_SETTINGS_DEC,          BUTTON_SCROLL_BACK,          BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,    BUTTON_SCROLL_BACK|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_STD_PREV,              BUTTON_LEFT,                  BUTTON_NONE },
    { ACTION_STD_PREVREPEAT,        BUTTON_LEFT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_STD_NEXT,              BUTTON_RIGHT,                BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT,        BUTTON_RIGHT|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_STD_OK,                PAD_OK|BUTTON_REL,    BUTTON_NONE },
    { ACTION_STD_CANCEL,            PAD_BACK|BUTTON_REL,      PAD_BACK },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_settings */

/* The EQ editor. Menu held opens its menu; Play tapped pauses as anywhere,
 * and held switches the EQ off until it is let go. No cascade, so a held Menu
 * does not reach the quickscreen from here. */
static const struct button_mapping button_context_settings_eq[]  = {
    { ACTION_SETTINGS_INC,          BUTTON_SCROLL_FWD,                BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,    BUTTON_SCROLL_FWD|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_SETTINGS_DEC,          BUTTON_SCROLL_BACK,               BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,    BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_STD_PREV,              BUTTON_LEFT,                      BUTTON_NONE },
    { ACTION_STD_PREVREPEAT,        BUTTON_LEFT|BUTTON_REPEAT,        BUTTON_NONE },
    { ACTION_STD_NEXT,              BUTTON_RIGHT,                     BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT,        BUTTON_RIGHT|BUTTON_REPEAT,       BUTTON_NONE },
    { ACTION_STD_OK,                PAD_OK|BUTTON_REL,         PAD_OK },
#if CONFIG_KEYPAD == EROSQ_PAD
    /* The H2's Menu opens the editor's menu, and held compares */
    { ACTION_STD_CONTEXT,           PAD_PLAY|BUTTON_REL,           PAD_PLAY },
#else
    { ACTION_WPS_PLAY,              PAD_PLAY|BUTTON_REL,           PAD_PLAY },
#endif
    { ACTION_EQ_COMPARE,            PAD_PLAY|BUTTON_REPEAT,        BUTTON_NONE },
    { ACTION_EQ_COMPARE_END,        PAD_PLAY|BUTTON_REL,           PAD_PLAY|BUTTON_REPEAT },
    { ACTION_STD_CANCEL,            PAD_BACK|BUTTON_REL,           PAD_BACK },
#if CONFIG_KEYPAD != EROSQ_PAD
    { ACTION_STD_CONTEXT,           PAD_BACK|BUTTON_REPEAT,        BUTTON_NONE },
#endif

    LAST_ITEM_IN_LIST
}; /* button_context_settings_eq */

/* The grid editors -- the time/date screen and the colour picker -- need four
 * directions plus a value control. The wheel keeps the value; left/right step
 * through the cells of a row; MENU and PLAY -- the top and bottom of the wheel
 * -- move between rows. That leaves MENU held as the only cancel, alongside the
 * Cancel button.
 *
 * One table for both: they are the same shape. Neither falls through to
 * CONTEXT_SETTINGS, which serves single-row screens and so has no up/down to
 * inherit. */
static const struct button_mapping button_context_settings_grid[]  = {
    { ACTION_SETTINGS_INC,          BUTTON_SCROLL_FWD,                BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,    BUTTON_SCROLL_FWD|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_SETTINGS_DEC,          BUTTON_SCROLL_BACK,               BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,    BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_STD_PREV,              BUTTON_LEFT,                      BUTTON_NONE },
    { ACTION_STD_NEXT,              BUTTON_RIGHT,                     BUTTON_NONE },
#if CONFIG_KEYPAD != EROSQ_PAD
    { ACTION_TIME_DOWN,             PAD_PLAY,                      BUTTON_NONE },
#endif
    { ACTION_TIME_UP,               PAD_BACK|BUTTON_REL,           PAD_BACK },
    { ACTION_STD_CANCEL,            PAD_BACK|BUTTON_REPEAT,        PAD_BACK },
    { ACTION_STD_OK,                PAD_OK|BUTTON_REL,         BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_settings_grid */

static const struct button_mapping button_context_yesno[]  = {
    { ACTION_YESNO_ACCEPT,          PAD_OK,                  BUTTON_NONE },
    /* Left/Right move the highlight between the Yes/No buttons (overriding
     * the standard cancel/ok); the scroll wheel does the same via the
     * CONTEXT_STD fallback (SCROLL_BACK/FWD -> STD_PREV/NEXT). */
    { ACTION_STD_PREV,              BUTTON_LEFT,                    BUTTON_NONE },
    { ACTION_STD_NEXT,              BUTTON_RIGHT,                   BUTTON_NONE },
#if CONFIG_KEYPAD != EROSQ_PAD
    { ACTION_STD_CANCEL,            PAD_PLAY,                    BUTTON_NONE },
#endif
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_yesno */

static const struct button_mapping button_context_bmark[]  = {
    { ACTION_BMS_DELETE,          PAD_BACK|BUTTON_REPEAT,       PAD_BACK },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST),
}; /* button_context_bmark */

static const struct button_mapping button_context_quickscreen[]  = {
    { ACTION_QS_TOP,        PAD_BACK,                    BUTTON_NONE },
    { ACTION_QS_TOP,        PAD_BACK|BUTTON_REPEAT,      BUTTON_NONE },
    /* Claimed, so Menu Button's Back does not close the screen on it */
    { ACTION_NONE,          PAD_BACK|BUTTON_REL,         BUTTON_NONE },
#if CONFIG_KEYPAD == EROSQ_PAD
    /* Held, the H2's Menu opens this screen: its repeats are claimed, or
     * they would carry on down the moment it opens */
    { ACTION_QS_DOWN,       PAD_PLAY|BUTTON_REL,         PAD_PLAY },
    { ACTION_NONE,          PAD_PLAY|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_NONE,          PAD_PLAY|BUTTON_REL,         BUTTON_NONE },
#else
    { ACTION_QS_DOWN,       PAD_PLAY,                    BUTTON_NONE },
    { ACTION_QS_DOWN,       PAD_PLAY|BUTTON_REPEAT,      BUTTON_NONE },
#endif
    { ACTION_QS_LEFT,       BUTTON_LEFT,                    BUTTON_NONE },
    { ACTION_QS_LEFT,       BUTTON_LEFT|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_QS_RIGHT,      BUTTON_RIGHT,                   BUTTON_NONE },
    { ACTION_QS_RIGHT,      BUTTON_RIGHT|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_STD_CANCEL,    PAD_OK|BUTTON_REL,       PAD_OK },
    { ACTION_QS_VOLDOWN,   BUTTON_SCROLL_BACK,                 BUTTON_NONE },
    { ACTION_QS_VOLDOWN,   BUTTON_SCROLL_BACK|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_QS_VOLUP,     BUTTON_SCROLL_FWD,                  BUTTON_NONE },
    { ACTION_QS_VOLUP,     BUTTON_SCROLL_FWD|BUTTON_REPEAT,    BUTTON_NONE },
#ifdef BUTTON_VOL_UP
    { ACTION_QS_VOLDOWN,   BUTTON_VOL_DOWN,                    BUTTON_NONE },
    { ACTION_QS_VOLDOWN,   BUTTON_VOL_DOWN|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_QS_VOLUP,     BUTTON_VOL_UP,                      BUTTON_NONE },
    { ACTION_QS_VOLUP,     BUTTON_VOL_UP|BUTTON_REPEAT,        BUTTON_NONE },
#endif

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_quickscreen */

static const struct button_mapping button_context_keyboard[]  = {
    /* Click-wheel text editor: wheel cycles the character under the caret,
     * a Left/Right tap moves the caret, and holding Left/Right backspaces /
     * deletes (auto-repeat). SELECT accepts, MENU cancels, and SELECT held
     * reads back the text -- once a hold, and its release accepts nothing. */
    { ACTION_KBD_UP,           BUTTON_SCROLL_BACK,                    BUTTON_NONE },
    { ACTION_KBD_UP,           BUTTON_SCROLL_BACK|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_KBD_DOWN,         BUTTON_SCROLL_FWD,                     BUTTON_NONE },
    { ACTION_KBD_DOWN,         BUTTON_SCROLL_FWD|BUTTON_REPEAT,       BUTTON_NONE },
    { ACTION_KBD_LEFT,         BUTTON_LEFT|BUTTON_REL,                BUTTON_LEFT },
    { ACTION_KBD_BACKSPACE,    BUTTON_LEFT|BUTTON_REPEAT,             BUTTON_NONE },
    { ACTION_KBD_RIGHT,        BUTTON_RIGHT|BUTTON_REL,               BUTTON_RIGHT },
    { ACTION_KBD_DELETE,       BUTTON_RIGHT|BUTTON_REPEAT,            BUTTON_NONE },
    { ACTION_KBD_SELECT,       PAD_OK|BUTTON_REL,              PAD_OK },
    { ACTION_KBD_SPEAK,        PAD_OK|BUTTON_REPEAT,           PAD_OK },
    { ACTION_KBD_DONE,         PAD_PLAY,                           BUTTON_NONE },
    { ACTION_KBD_ABORT,        PAD_BACK|BUTTON_REL,                PAD_BACK },
    LAST_ITEM_IN_LIST
}; /* button_context_keyboard */



static const struct button_mapping button_context_usb_hid[] = {
    { ACTION_USB_HID_MODE_SWITCH_NEXT, PAD_OK|BUTTON_RIGHT|BUTTON_REL,    PAD_OK|BUTTON_RIGHT },
    { ACTION_USB_HID_MODE_SWITCH_NEXT, PAD_OK|BUTTON_RIGHT|BUTTON_REPEAT, PAD_OK|BUTTON_RIGHT },
    { ACTION_USB_HID_MODE_SWITCH_PREV, PAD_OK|BUTTON_LEFT|BUTTON_REL,     PAD_OK|BUTTON_LEFT },
    { ACTION_USB_HID_MODE_SWITCH_PREV, PAD_OK|BUTTON_LEFT|BUTTON_REPEAT,  PAD_OK|BUTTON_LEFT },

    LAST_ITEM_IN_LIST
}; /* button_context_usb_hid */

static const struct button_mapping button_context_usb_hid_mode_multimedia[] = {
    { ACTION_USB_HID_MULTIMEDIA_VOLUME_DOWN,         BUTTON_SCROLL_BACK,               BUTTON_NONE },
    { ACTION_USB_HID_MULTIMEDIA_VOLUME_DOWN,         BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_USB_HID_MULTIMEDIA_VOLUME_UP,           BUTTON_SCROLL_FWD,                BUTTON_NONE },
    { ACTION_USB_HID_MULTIMEDIA_VOLUME_UP,           BUTTON_SCROLL_FWD|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_USB_HID_MULTIMEDIA_VOLUME_MUTE,         PAD_OK|BUTTON_REL,         PAD_OK },
    { ACTION_USB_HID_MULTIMEDIA_PLAYBACK_PLAY_PAUSE, PAD_PLAY|BUTTON_REL,           PAD_PLAY },
    { ACTION_USB_HID_MULTIMEDIA_PLAYBACK_STOP,       PAD_BACK|BUTTON_REL,           PAD_BACK },
    { ACTION_USB_HID_MULTIMEDIA_PLAYBACK_STOP,       PAD_PLAY|BUTTON_REPEAT,        PAD_PLAY },
    { ACTION_USB_HID_MULTIMEDIA_PLAYBACK_TRACK_PREV, BUTTON_LEFT|BUTTON_REL,           BUTTON_LEFT },
    { ACTION_USB_HID_MULTIMEDIA_PLAYBACK_TRACK_NEXT, BUTTON_RIGHT|BUTTON_REL,          BUTTON_RIGHT },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_USB_HID)
}; /* button_context_usb_hid_mode_multimedia */

static const struct button_mapping button_context_usb_hid_mode_presentation[] = {
    { ACTION_USB_HID_PRESENTATION_SLIDESHOW_START,   PAD_PLAY|BUTTON_REL,           PAD_PLAY },
    { ACTION_USB_HID_PRESENTATION_SLIDESHOW_LEAVE,   PAD_PLAY|BUTTON_REPEAT,        PAD_PLAY },
    { ACTION_USB_HID_PRESENTATION_SLIDE_PREV,        BUTTON_LEFT|BUTTON_REL,           BUTTON_LEFT },
    { ACTION_USB_HID_PRESENTATION_SLIDE_NEXT,        BUTTON_RIGHT|BUTTON_REL,          BUTTON_RIGHT },
    { ACTION_USB_HID_PRESENTATION_SLIDE_FIRST,       BUTTON_LEFT|BUTTON_REPEAT,        BUTTON_LEFT },
    { ACTION_USB_HID_PRESENTATION_SLIDE_LAST,        BUTTON_RIGHT|BUTTON_REPEAT,       BUTTON_RIGHT },
    { ACTION_USB_HID_PRESENTATION_SCREEN_BLACK,      PAD_BACK|BUTTON_REL,           PAD_BACK },
    { ACTION_USB_HID_PRESENTATION_SCREEN_WHITE,      PAD_BACK|BUTTON_REPEAT,        PAD_BACK },
    { ACTION_USB_HID_PRESENTATION_LINK_PREV,         BUTTON_SCROLL_BACK,               BUTTON_NONE },
    { ACTION_USB_HID_PRESENTATION_LINK_PREV,         BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_USB_HID_PRESENTATION_LINK_NEXT,         BUTTON_SCROLL_FWD,                BUTTON_NONE },
    { ACTION_USB_HID_PRESENTATION_LINK_NEXT,         BUTTON_SCROLL_FWD|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_USB_HID_PRESENTATION_MOUSE_CLICK,       PAD_OK|BUTTON_REL,         PAD_OK },
    { ACTION_USB_HID_PRESENTATION_MOUSE_OVER,        PAD_OK|BUTTON_REPEAT,      PAD_OK },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_USB_HID)
}; /* button_context_usb_hid_mode_presentation */

static const struct button_mapping button_context_usb_hid_mode_browser[] = {
    { ACTION_USB_HID_BROWSER_SCROLL_UP,        BUTTON_SCROLL_BACK,                      BUTTON_NONE },
    { ACTION_USB_HID_BROWSER_SCROLL_UP,        BUTTON_SCROLL_BACK|BUTTON_REPEAT,        BUTTON_NONE },
    { ACTION_USB_HID_BROWSER_SCROLL_DOWN,      BUTTON_SCROLL_FWD,                       BUTTON_NONE },
    { ACTION_USB_HID_BROWSER_SCROLL_DOWN,      BUTTON_SCROLL_FWD|BUTTON_REPEAT,         BUTTON_NONE },
    { ACTION_USB_HID_BROWSER_SCROLL_PAGE_UP,   PAD_PLAY|BUTTON_REL,                  PAD_PLAY },
    { ACTION_USB_HID_BROWSER_SCROLL_PAGE_DOWN, PAD_BACK|BUTTON_REL,                  PAD_BACK },
    { ACTION_USB_HID_BROWSER_ZOOM_IN,          PAD_PLAY|BUTTON_REPEAT,               PAD_PLAY },
    { ACTION_USB_HID_BROWSER_ZOOM_OUT,         PAD_BACK|BUTTON_REPEAT,               PAD_BACK },
    { ACTION_USB_HID_BROWSER_ZOOM_RESET,       PAD_PLAY|PAD_BACK|BUTTON_REPEAT,   PAD_PLAY|PAD_BACK },
    { ACTION_USB_HID_BROWSER_TAB_PREV,         BUTTON_LEFT|BUTTON_REL,                  BUTTON_LEFT },
    { ACTION_USB_HID_BROWSER_TAB_NEXT,         BUTTON_RIGHT|BUTTON_REL,                 BUTTON_RIGHT },
    { ACTION_USB_HID_BROWSER_TAB_CLOSE,        PAD_OK|PAD_BACK|BUTTON_REPEAT, PAD_OK|PAD_BACK },
    { ACTION_USB_HID_BROWSER_HISTORY_BACK,     BUTTON_LEFT|BUTTON_REPEAT,               BUTTON_LEFT },
    { ACTION_USB_HID_BROWSER_HISTORY_FORWARD,  BUTTON_RIGHT|BUTTON_REPEAT,              BUTTON_RIGHT },
    { ACTION_USB_HID_BROWSER_VIEW_FULL_SCREEN, PAD_OK|PAD_PLAY|BUTTON_REPEAT, PAD_OK|PAD_PLAY },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_USB_HID)
}; /* button_context_usb_hid_mode_browser */

static const struct button_mapping button_context_usb_hid_mode_mouse[] = {
    { ACTION_USB_HID_MOUSE_UP,                PAD_BACK,                              BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_UP_REP,            PAD_BACK|BUTTON_REPEAT,                BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_DOWN,              PAD_PLAY,                              BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_DOWN_REP,          PAD_PLAY|BUTTON_REPEAT,                BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_LEFT,              BUTTON_LEFT,                              BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_LEFT_REP,          BUTTON_LEFT|BUTTON_REPEAT,                BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_RIGHT,             BUTTON_RIGHT,                             BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_RIGHT_REP,         BUTTON_RIGHT|BUTTON_REPEAT,               BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_BUTTON_LEFT,       PAD_OK,                            BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_BUTTON_LEFT_REL,   PAD_OK|BUTTON_REL,                 BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_WHEEL_SCROLL_UP,   BUTTON_SCROLL_BACK,                       BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_WHEEL_SCROLL_UP,   BUTTON_SCROLL_BACK|BUTTON_REPEAT,         BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_WHEEL_SCROLL_DOWN, BUTTON_SCROLL_FWD,                        BUTTON_NONE },
    { ACTION_USB_HID_MOUSE_WHEEL_SCROLL_DOWN, BUTTON_SCROLL_FWD|BUTTON_REPEAT,          BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_USB_HID)
}; /* button_context_usb_hid_mode_mouse */

#if BUTTON_REMOTE != 0
/*****************************************************************************
 *    Remote control mappings
 *****************************************************************************/

static const struct button_mapping remote_button_context_standard[]  = {
    { ACTION_STD_PREV,          BUTTON_RC_UP,                 BUTTON_NONE },
    { ACTION_STD_PREVREPEAT,    BUTTON_RC_UP|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_STD_NEXT,          BUTTON_RC_DOWN,                  BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT,    BUTTON_RC_DOWN|BUTTON_REPEAT,    BUTTON_NONE },

    /* Left and right go back and open, as the wheel's own do */
    { ACTION_STD_CANCEL,    BUTTON_RC_LEFT,     BUTTON_NONE },
    { ACTION_STD_OK,        BUTTON_RC_RIGHT,    BUTTON_NONE },
    { ACTION_STD_CANCEL,    BUTTON_RC_STOP,     BUTTON_NONE },
    { ACTION_STD_OK,        BUTTON_RC_PLAY,     BUTTON_NONE },

    { ACTION_STD_MENU,          BUTTON_RC_MENU|BUTTON_REL,             BUTTON_RC_MENU },
    { ACTION_STD_QUICKSCREEN,   BUTTON_RC_MENU|BUTTON_REPEAT,          BUTTON_RC_MENU },
    { ACTION_STD_OK,            BUTTON_RC_SELECT|BUTTON_REL,           BUTTON_RC_SELECT },
    { ACTION_STD_CONTEXT,       BUTTON_RC_SELECT|BUTTON_REPEAT,        BUTTON_RC_SELECT },

    /* The album and playlist buttons are both labelled "page" */
    { ACTION_LISTTREE_PGUP,     BUTTON_RC_NEXT_ALBUM,                  BUTTON_NONE },
    { ACTION_LISTTREE_PGUP,     BUTTON_RC_NEXT_ALBUM|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_LISTTREE_PGDOWN,   BUTTON_RC_PREV_ALBUM,                  BUTTON_NONE },
    { ACTION_LISTTREE_PGDOWN,   BUTTON_RC_PREV_ALBUM|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_LISTTREE_PGUP,     BUTTON_RC_NEXT_PLAYLIST,               BUTTON_NONE },
    { ACTION_LISTTREE_PGUP,     BUTTON_RC_NEXT_PLAYLIST|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_LISTTREE_PGDOWN,   BUTTON_RC_PREV_PLAYLIST,               BUTTON_NONE },
    { ACTION_LISTTREE_PGDOWN,   BUTTON_RC_PREV_PLAYLIST|BUTTON_REPEAT, BUTTON_NONE },

    LAST_ITEM_IN_LIST
}; /* remote_button_context_standard */

static const struct button_mapping remote_button_context_wps[]  = {
    { ACTION_WPS_VOLDOWN,   BUTTON_RC_VOL_DOWN,               BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,   BUTTON_RC_VOL_DOWN|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_WPS_VOLUP,     BUTTON_RC_VOL_UP,                 BUTTON_NONE },
    { ACTION_WPS_VOLUP,     BUTTON_RC_VOL_UP|BUTTON_REPEAT,   BUTTON_NONE },
    /* RC_UP and RC_DOWN? */
    { ACTION_WPS_PLAY,      BUTTON_RC_PLAY|BUTTON_REL,    BUTTON_RC_PLAY },
    { ACTION_WPS_STOP,      BUTTON_RC_PLAY|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_WPS_SKIPNEXT,  BUTTON_RC_RIGHT|BUTTON_REL,   BUTTON_RC_RIGHT },
    { ACTION_WPS_SEEKFWD,   BUTTON_RC_RIGHT|BUTTON_REPEAT,BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,  BUTTON_RC_RIGHT|BUTTON_REL,   BUTTON_RC_RIGHT|BUTTON_REPEAT },
    { ACTION_WPS_SKIPPREV,  BUTTON_RC_LEFT|BUTTON_REL,    BUTTON_RC_LEFT },
    { ACTION_WPS_SEEKBACK,  BUTTON_RC_LEFT|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,  BUTTON_RC_LEFT|BUTTON_REL,    BUTTON_RC_LEFT|BUTTON_REPEAT },
    { ACTION_WPS_BROWSE,    BUTTON_RC_SELECT|BUTTON_REL,           BUTTON_RC_SELECT },
    { ACTION_WPS_CONTEXT,   BUTTON_RC_SELECT|BUTTON_REPEAT,        BUTTON_RC_SELECT },
    { ACTION_WPS_HOTKEY,    BUTTON_RC_SELECT|PAD_PLAY,          BUTTON_NONE },
    { ACTION_WPS_MENU,      BUTTON_RC_MENU|BUTTON_REL,             BUTTON_RC_MENU },
    { ACTION_WPS_QUICKSCREEN,   BUTTON_RC_MENU|BUTTON_REPEAT,      BUTTON_RC_MENU },
    { ACTION_WPS_NEXT_ALBUM,    BUTTON_RC_NEXT_ALBUM,              BUTTON_NONE },
    { ACTION_WPS_PREV_ALBUM,    BUTTON_RC_PREV_ALBUM,              BUTTON_NONE },
    /* Claimed, so they do not fall through to the list paging below */
    { ACTION_NONE,          BUTTON_RC_NEXT_ALBUM|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_NONE,          BUTTON_RC_PREV_ALBUM|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_NONE,          BUTTON_RC_NEXT_PLAYLIST,               BUTTON_NONE },
    { ACTION_NONE,          BUTTON_RC_NEXT_PLAYLIST|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_NONE,          BUTTON_RC_PREV_PLAYLIST,               BUTTON_NONE },
    { ACTION_NONE,          BUTTON_RC_PREV_PLAYLIST|BUTTON_REPEAT, BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* remote_button_context_wps */

/* A remote's volume buttons, in the contexts a list reads and nowhere else:
 * the standard context ends every remote context, so a screen that is not a
 * list would get an action it does not handle */
static const struct button_mapping remote_button_context_list[]  = {
    { ACTION_LIST_VOLUP,     BUTTON_RC_VOL_UP,                 BUTTON_NONE },
    { ACTION_LIST_VOLUP,     BUTTON_RC_VOL_UP|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_LIST_VOLDOWN,   BUTTON_RC_VOL_DOWN,               BUTTON_NONE },
    { ACTION_LIST_VOLDOWN,   BUTTON_RC_VOL_DOWN|BUTTON_REPEAT, BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* remote_button_context_list */

static const struct button_mapping remote_button_context_tree[]  = {
    { ACTION_TREE_WPS,          BUTTON_RC_PLAY|BUTTON_REL,    BUTTON_RC_PLAY },
    { ACTION_TREE_STOP,         BUTTON_RC_PLAY|BUTTON_REPEAT, BUTTON_RC_PLAY },
    { ACTION_TREE_HOTKEY,       BUTTON_RC_SELECT|PAD_PLAY,   BUTTON_NONE },

    /* the browser is a list too */
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST)
}; /* remote_button_context_tree */

static const struct button_mapping remote_button_context_quickscreen[]  = {
    { ACTION_QS_TOP,        BUTTON_RC_MENU,                    BUTTON_NONE },
    { ACTION_QS_TOP,        BUTTON_RC_MENU|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_QS_DOWN,       BUTTON_RC_PLAY,                    BUTTON_NONE },
    { ACTION_QS_DOWN,       BUTTON_RC_PLAY|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_QS_LEFT,       BUTTON_RC_LEFT,                    BUTTON_NONE },
    { ACTION_QS_LEFT,       BUTTON_RC_LEFT|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_QS_RIGHT,      BUTTON_RC_RIGHT,                   BUTTON_NONE },
    { ACTION_QS_RIGHT,      BUTTON_RC_RIGHT|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_STD_CANCEL,    BUTTON_RC_SELECT|BUTTON_REL,       BUTTON_RC_SELECT },
    { ACTION_QS_VOLDOWN,   BUTTON_RC_VOL_DOWN,                 BUTTON_NONE },
    { ACTION_QS_VOLDOWN,   BUTTON_RC_VOL_DOWN|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_QS_VOLUP,     BUTTON_RC_VOL_UP,                   BUTTON_NONE },
    { ACTION_QS_VOLUP,     BUTTON_RC_VOL_UP|BUTTON_REPEAT,     BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_quickscreen */


static const struct button_mapping remote_button_context_yesno[]  = {
    { ACTION_YESNO_ACCEPT,          BUTTON_RC_SELECT,                  BUTTON_NONE },
    { ACTION_STD_CANCEL,          BUTTON_RC_PLAY,                  BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_yesno */

static const struct button_mapping* get_context_mapping_remote( int context )
{
    context ^= CONTEXT_REMOTE;

    switch (context)
    {
        case CONTEXT_WPS:
            return remote_button_context_wps;
        case CONTEXT_TREE:
        case CONTEXT_MAINMENU:
        case CONTEXT_CUSTOM|CONTEXT_TREE:
            return remote_button_context_tree;
        case CONTEXT_LIST:
        case CONTEXT_BOOKMARKSCREEN:
            return remote_button_context_list;
        case CONTEXT_QUICKSCREEN:
            return remote_button_context_quickscreen;

        case CONTEXT_YESNOSCREEN:
            return remote_button_context_yesno;
        default:
            return remote_button_context_standard;
    }
}
#endif /* BUTTON_REMOTE != 0 */

/* get_context_mapping returns a pointer to one of the above defined arrays depending on the context */
const struct button_mapping* get_context_mapping(int context)
{
#if BUTTON_REMOTE != 0
    if (context&CONTEXT_REMOTE)
        return get_context_mapping_remote(context);
#endif

    switch (context)
    {
        case CONTEXT_STD:
#if CONFIG_KEYPAD == EROSQ_PAD
            /* The H2's Back button always goes back a level */
            return button_context_menu_back;
#else
            if (global_settings.menu_button)
                return button_context_menu_back;
            return button_context_standard;
#endif
        case CONTEXT_STD_TABLE:
            return button_context_standard;
        case CONTEXT_WPS:
            return button_context_wps;

        case CONTEXT_TREE:
        case CONTEXT_MAINMENU:
            if (global_settings.hold_lr_for_scroll_in_list)
                return button_context_tree_scroll_lr;
            /* else fall through to CUSTOM|CONTEXT_TREE */
        case CONTEXT_CUSTOM|CONTEXT_TREE:
            return button_context_tree;

        case CONTEXT_LIST:
#ifdef BUTTON_VOL_UP
            return button_context_list;
#else
            return get_context_mapping(CONTEXT_STD);
#endif

        case CONTEXT_LIST_SELECT:
            return button_context_list_select;

        case CONTEXT_SETTINGS_TIME:
        case CONTEXT_SETTINGS_COLOURCHOOSER:
            return button_context_settings_grid;

        case CONTEXT_SETTINGS_EQ:
            return button_context_settings_eq;
        case CONTEXT_SETTINGS:
        case CONTEXT_SETTINGS_RECTRIGGER:
            return button_context_settings;
        case CONTEXT_YESNOSCREEN:
            return button_context_yesno;
        case CONTEXT_BOOKMARKSCREEN:
            return button_context_bmark;
        case CONTEXT_QUICKSCREEN:
            return button_context_quickscreen;
        case CONTEXT_KEYBOARD:
        case CONTEXT_MORSE_INPUT:
            return button_context_keyboard;
        case CONTEXT_USB_HID:
            return button_context_usb_hid;
        case CONTEXT_USB_HID_MODE_MULTIMEDIA:
            return button_context_usb_hid_mode_multimedia;
        case CONTEXT_USB_HID_MODE_PRESENTATION:
            return button_context_usb_hid_mode_presentation;
        case CONTEXT_USB_HID_MODE_BROWSER:
            return button_context_usb_hid_mode_browser;
        case CONTEXT_USB_HID_MODE_MOUSE:
            return button_context_usb_hid_mode_mouse;
        default:
            return get_context_mapping(CONTEXT_STD);
    }
    return button_context_standard;
}
