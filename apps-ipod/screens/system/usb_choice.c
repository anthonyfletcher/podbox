/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What a connection becomes, asked once the player knows a computer or a car
 * is at the other end: a choice card over whatever is on screen. The player
 * is connected already, a computer as Auto connects it and a car as the
 * player, so nothing waits on the answer; a choice changes this connection
 * only; the setting answers for every one. The card lights the screen, and
 * closes by itself after CHOICE_WAIT, leaving the connection as it is. In a
 * Car set to a choice makes it without asking. A video or a game holds
 * the card until it ends.
 *
 * Parts: the card, the events.
 ****************************************************************************/

#include <stdbool.h>
#include "config.h"
#include "kernel.h"
#include "usb.h"
#include "lang.h"
#include "settings/settings.h"
#include "widgets/choice_card.h"
#include "backlight.h"
#include "button.h"
#include "usb_log.h"
#include "screens/system/usb_choice.h"
#ifdef USB_ENABLE_NCM
#include "net/web_ui.h"
#endif

#define CHOICE_WAIT     (10 * HZ)
#define CHOICES         3

/* ---- The card ----------------------------------------------------------- */

struct ask {
    const int *rows;
    long until;
};

static const char *row_name(int item, void *data, char *buf, int len)
{
    struct ask *a = data;

    (void)buf;
    (void)len;
    return str(a->rows[item]);
}

/* The heading stays as it is: a card that changed size as it counted down
 * would leave its old edge on the screen */
static bool card_tick(void *data)
{
    struct ask *a = data;

    return TIME_AFTER(current_tick, a->until);
}

/* The row chosen, or CHOICE_CANCEL for none */
static int ask(const int *rows, int title)
{
    static const struct choice_card_ops ops = {
        .name = row_name,
        .tick = card_tick,
    };
    static struct ask a;
    static bool asking;
    int sel;

    if(asking)
        return CHOICE_CANCEL;
    asking = true;
    a.rows = rows;
    a.until = current_tick + CHOICE_WAIT;
    /* The first turn of the wheel only lights a dark screen */
    backlight_on();
    sel = choice_card_run(str(title), CHOICES, 0, false, false, &ops, &a);
    asking = false;
    usb_log(USB_LOG_NCM, USB_LOG_NCM_ASK, 2, title == LANG_CONNECTED_TO_CAR, sel);
    return sel;
}

/* ---- The events --------------------------------------------------------- */

#ifdef USB_ENABLE_NCM
/* Network, as connected; the disk in its place; charging only */
static void computer(void)
{
    static const int rows[CHOICES] = {
        LANG_USB_MODE_NETWORK, LANG_USB_MODE_MASS_STORAGE, LANG_USB_MODE_CHARGE,
    };

    if(global_settings.usb_mode != USB_MODE_ASK)
        return;
    switch(ask(rows, LANG_NETWORK_CONNECTED)) {
        case 1:
            usb_choose(USB_CHOICE_DISK);
            break;
        case 2:
            usb_choose(USB_CHOICE_CHARGE);
            break;
        default:
            /* The network stays: what Network itself would have shown */
            web_ui_post(WEB_UI_SPLASH, NULL, NULL);
            break;
    }
}
#endif

#ifdef USB_ENABLE_IAP
/* In a Car's choice for this connection; Play from Car is how it is now */
static void car_apply(int choice)
{
    if(choice == CAR_CONNECT_DRIVE)
        usb_choose(USB_CHOICE_DRIVE);
    else if(choice == CAR_CONNECT_CHARGE)
        usb_choose(USB_CHOICE_CHARGE);
}

static void car(void)
{
    static const int rows[CHOICES] = {
        LANG_PLAY_FROM_CAR, LANG_USB_MODE_DRIVE_ONLY, LANG_USB_MODE_CHARGE,
    };
    static const int choice_of_row[CHOICES] = {
        CAR_CONNECT_PLAY, CAR_CONNECT_DRIVE, CAR_CONNECT_CHARGE,
    };
    int sel;

    if(global_settings.car_connect != CAR_CONNECT_ASK) {
        car_apply(global_settings.car_connect);
        return;
    }
    sel = ask(rows, LANG_CONNECTED_TO_CAR);
    if(sel >= 0)
        car_apply(choice_of_row[sel]);
}
#endif

static bool held;
static long owed;

/* Whether the event would show the card rather than act at once */
static bool asks(long event)
{
#ifdef USB_ENABLE_NCM
    if(event == SYS_USB_COMPUTER)
        return global_settings.usb_mode == USB_MODE_ASK;
#endif
#ifdef USB_ENABLE_IAP
    if(event == SYS_USB_CAR)
        return global_settings.car_connect == CAR_CONNECT_ASK;
#endif
    (void)event;
    return false;
}

void usb_choice_hold(bool hold)
{
    held = hold;
    if(!hold && owed) {
        if(usb_inserted())
            button_queue_post(owed, 0);
        owed = 0;
    }
}

void usb_choice_event(long event)
{
    usb_log(USB_LOG_NCM, USB_LOG_NCM_ASK, 1, event == SYS_USB_CAR, 0);
    if(held && asks(event)) {
        owed = event;
        return;
    }
#ifdef USB_ENABLE_NCM
    if(event == SYS_USB_COMPUTER)
        computer();
#endif
#ifdef USB_ENABLE_IAP
    if(event == SYS_USB_CAR)
        car();
#endif
    (void)event;
}
