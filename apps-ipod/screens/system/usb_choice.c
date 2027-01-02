/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The card of ways to connect over USB, over whatever is on screen. When
 * Connected's Ask raises it at the cable's insertion, with the player off
 * the bus until it is answered: the cursor starts on the way answered last
 * time, and left alone the card takes it after CHOICE_WAIT; Menu charges,
 * not remembered as an answer. Its last row, a USB DAC, is never the one
 * remembered. A video or a game holds it until it ends. Change Connection
 * opens the same card on the connection as it is, with the USB DAC's row
 * turning it on or off; it chooses nothing by itself. An answer is for the
 * insertion it was asked about. Any choice card open holds the question
 * too, since the card's state is one static copy.
 *
 * Parts: the rows, the card, the USB DAC, Ask, Change Connection.
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "kernel.h"
#include "usb.h"
#include "lang.h"
#include "settings/settings.h"
#include "widgets/choice_card.h"
#include "widgets/splash.h"
#include "backlight.h"
#include "button.h"
#include "usb_log.h"
#include "input/action.h"
#ifdef IPOD_ACCESSORY_PROTOCOL
#include "iap.h"
#endif
#include "screens/system/usb_choice.h"

#define CHOICE_WAIT     (10 * HZ)
/* The USB DAC row's choice, past every USB_CHOICE_* */
#define CHOICE_DAC      100

/* ---- The rows ----------------------------------------------------------- */

struct row {
    int lang;
    int choice;     /* USB_CHOICE_*, or CHOICE_DAC */
};

static const struct row all_rows[] = {
#ifdef USB_ENABLE_IAP
    { LANG_PLAY_FROM_CAR_OR_DOCK,   USB_CHOICE_CAR },
#endif
    { LANG_USB_MODE_MASS_STORAGE,   USB_CHOICE_DISK },
#ifdef USB_ENABLE_AUDIO
    { LANG_USB_MODE_SOUND_CARD,     USB_CHOICE_SOUND_CARD },
#endif
#ifdef USB_ENABLE_NCM
    { LANG_USB_MODE_NETWORK,        USB_CHOICE_NETWORK },
#endif
    { LANG_USB_MODE_DRIVE_ONLY,     USB_CHOICE_DRIVE },
    { LANG_USB_MODE_CHARGE,         USB_CHOICE_CHARGE },
};

#ifdef HAVE_USB_HOST_AUDIO
static struct row dac_row = { LANG_USB_DAC_WPS_ON, CHOICE_DAC };
#endif

/* ---- The card ----------------------------------------------------------- */

struct ask {
    const struct row *rows[ARRAYLEN(all_rows) + 1];
    int count;
    int cursor;
    bool timed;     /* Ask's: the cursor's row is taken after CHOICE_WAIT */
    int insertion;  /* Ask's: the insertion it asks about */
    long until;
    bool left_alone;
};

static const char *row_name(int item, void *data, char *buf, int len)
{
    struct ask *a = data;

    (void)buf;
    (void)len;
    return str(a->rows[item]->lang);
}

/* A turn of the wheel starts the wait again */
static void row_moved(int item, void *data)
{
    struct ask *a = data;

    a->cursor = item;
    a->until = current_tick + CHOICE_WAIT;
}

/* The heading stays as it is: a card that changed size as it counted down
 * would leave its old edge on the screen. Ask's card closes with its cable
 * gone, with nothing left to answer, and for a newer insertion, a cable's
 * bounce among them, whose own card follows. */
static bool card_tick(void *data)
{
    struct ask *a = data;

    if(!a->timed)
        return false;
    if(!usb_inserted() || usb_insertion_now() != a->insertion)
        return true;
    if(TIME_AFTER(current_tick, a->until)) {
        a->left_alone = true;
        return true;
    }
    return false;
}

/* The connection rows, the cursor on `current` */
static void add_rows(struct ask *a, int current)
{
    for(unsigned i = 0; i < ARRAYLEN(all_rows); i++) {
        /* a car is offered nothing to play with Accessory Protocol off */
        if(all_rows[i].choice == USB_CHOICE_CAR && !global_settings.iap_enabled)
            continue;
        if(all_rows[i].choice == current)
            a->cursor = a->count;
        a->rows[a->count++] = &all_rows[i];
    }
}

/* The choice made, or -1 for none */
static int run_card(struct ask *a, int title)
{
    static const struct choice_card_ops ops = {
        .name = row_name,
        .moved = row_moved,
        .tick = card_tick,
    };
    int sel;

    a->until = current_tick + CHOICE_WAIT;
    a->left_alone = false;
    /* The first turn of the wheel only lights a dark screen */
    backlight_on();
    action_forget_buttons();
    sel = choice_card_run(str(title), a->count, a->cursor, false, false,
                          &ops, a);
    /* Over a screen that is not a list the card leaves its pixels, until
     * that screen draws itself whole */
    button_queue_post(BUTTON_REDRAW, 0);
    if(sel == CHOICE_CANCEL && a->left_alone)
        sel = a->cursor;
    return sel >= 0 ? a->rows[sel]->choice : -1;
}

static void choose(int choice, int insertion)
{
    if(global_status.usb_last_choice != choice) {
        global_status.usb_last_choice = choice;
        status_save(false);
    }
    usb_choose(choice, insertion);
}

/* ---- The USB DAC -------------------------------------------------------- */

#ifdef HAVE_USB_HOST_AUDIO
/* Turn On searches for up to about five seconds, with a device on the port;
 * the splash for a DAC found comes from the broadcast that playback moved. */
int usb_dac_switch(void)
{
    long end;

    if(usb_dac_playing()) {
        usb_set_dac_active(false);
        return 0;
    }
    /* The player cannot host a DAC with a computer or a dock on the cable */
    if(usb_host_is_present()
#ifdef IPOD_ACCESSORY_PROTOCOL
       || iap_accessory_present()
#endif
      ) {
        splash(HZ*2, ID2P(LANG_USB_DAC_HOST_PRESENT));
        return 0;
    }
    usb_set_dac_active(true);
    splash(0, ID2P(LANG_WAIT));
    end = current_tick + 6*HZ;
    while(usb_dac_searching() && TIME_BEFORE(current_tick, end))
        sleep(HZ/10);
    if(!usb_dac_playing())
        splash(HZ*2, ID2P(LANG_USB_DAC_NOT_FOUND));
    return 0;
}
#endif

/* ---- Ask ---------------------------------------------------------------- */

static bool asking;

static void ask(int insertion)
{
    static struct ask a;
    int choice;

    if(asking)
        return;
    asking = true;
    a.count = 0;
    a.cursor = 0;
    a.timed = true;
    a.insertion = insertion;
    add_rows(&a, global_status.usb_last_choice);
#ifdef HAVE_USB_HOST_AUDIO
    /* Off the bus until answered, the cable is free for a DAC; one with a
     * serial accessory on the dock connector is refused */
#ifdef IPOD_ACCESSORY_PROTOCOL
    if(!iap_accessory_present())
#endif
    {
        dac_row.lang = LANG_USB_DAC_WPS_ON;
        a.rows[a.count++] = &dac_row;
    }
#endif
    usb_log(USB_LOG_NCM, USB_LOG_NCM_ASK, 1, 0, 0);
    choice = run_card(&a, LANG_CONNECTED_OVER_USB);
    asking = false;
    usb_log(USB_LOG_NCM, USB_LOG_NCM_ASK, 2, a.left_alone, choice);
    if(usb_insertion_now() != insertion)
        return;
#ifdef HAVE_USB_HOST_AUDIO
    if(choice == CHOICE_DAC) {
        usb_dac_switch();
        return;
    }
#endif
    /* Closed with no choice, the player charges, not remembered as one */
    if(choice >= 0)
        choose(choice, insertion);
    else
        usb_choose(USB_CHOICE_CHARGE, insertion);
}

static int held;        /* holds open: a card inside a video nests */
static int owed = -1;   /* the insertion a held card is for */

void usb_choice_hold(bool hold)
{
    held += hold ? 1 : -1;
    if(held == 0 && owed >= 0) {
        if(usb_inserted())
            button_queue_post(SYS_USB_ASK, owed);
        owed = -1;
    }
}

void usb_choice_event(long event, intptr_t data)
{
    (void)event;
    if(held) {
        owed = data;
        return;
    }
    ask(data);
}

/* ---- Change Connection -------------------------------------------------- */

bool usb_change_available(void)
{
    int choice, insertion;

    return usb_connection_now(&choice, &insertion)
#ifdef HAVE_USB_HOST_AUDIO
           || usb_dac_playing() || !usb_host_is_present()
#endif
           ;
}

int usb_change_connection(void)
{
    static struct ask a;
    int current = -1, insertion = 0, choice;
    bool connected = usb_connection_now(&current, &insertion);

    if(asking)
        return 0;
    asking = true;
    a.count = 0;
    a.cursor = 0;
    a.timed = false;
    if(connected)
        add_rows(&a, current);
#ifdef HAVE_USB_HOST_AUDIO
    /* Hosting a DAC is for a cable with no computer or dock on it */
    if(usb_dac_playing() || !usb_host_is_present()) {
        dac_row.lang = usb_dac_playing() ? LANG_USB_DAC_WPS_OFF
                                         : LANG_USB_DAC_WPS_ON;
        a.rows[a.count++] = &dac_row;
    }
#endif
    choice = a.count ? run_card(&a, LANG_CHANGE_CONNECTION) : -1;
    asking = false;
#ifdef HAVE_USB_HOST_AUDIO
    if(choice == CHOICE_DAC) {
        usb_dac_switch();
        return 0;
    }
#endif
    if(connected && choice >= 0 && choice != current)
        choose(choice, insertion);
    return 0;
}
