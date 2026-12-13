/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Screen Colour as the settings ask (lcd-colour.h does the converting).
 * Auto Night is Night between Night From and Night Until by the clock: a
 * timeout, registered only while the setting is Auto, checks once a minute
 * and wakes the UI thread, which moves the
 * warmth a step at a time, one whole screen sent each, so Night fades in
 * and out over up to a minute. With the screen off it changes at once, and
 * the panel takes it as it wakes.
 *
 * Parts: the hours; showing it; the minute check.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "events.h"
#include "button.h"
#include "lcd.h"
#include "lcd-colour.h"
#include "timefuncs.h"
#include "settings/settings.h"
#include "system/appevents.h"
#include "screen_colour.h"

/* A fade's step: 10 % of warmth, so 4400 K comes in over 18 s */
#define FADE_STEP_TICKS  (6*HZ)
#define CHECK_TICKS      (60*HZ)

/* Auto Night's warmth on the screen, 0 for none */
static int shown;
/* Set by the timeout, for the UI thread's next get_action() */
static volatile bool due;
static struct timeout tmo;

/*** the hours ***/
static bool in_night_hours(void)
{
    struct tm *tm = get_time();
    int from = global_settings.night_from;
    int until = global_settings.night_until;
    int now;

    if (!valid_time(tm))
        return false;
    now = tm->tm_hour * 60 + tm->tm_min;
    if (from <= until)
        return now >= from && now < until;
    return now >= from || now < until;
}

/*** showing it ***/
/* The framebuffer is as drawn: sent again, it goes out in the new mode.
 * From the main framebuffer, whatever viewport the screen has set; only
 * when the mode changed, as every settings_apply() comes through here. */
static void show(int mode, int warmth, bool send)
{
    unsigned int was = lcd_colour;

    lcd_set_colour_mode(mode, warmth);
    if (send && lcd_colour != was && lcd_active())
    {
        struct viewport *vp = lcd_set_viewport(NULL);
        lcd_update();
        lcd_set_viewport(vp);
    }
}

static void show_auto(bool send)
{
    show(shown ? LCD_COLOUR_NIGHT : LCD_COLOUR_NORMAL, shown, send);
}

static int tick_cb(struct timeout *t);

void screen_colour_apply(void)
{
    if (global_settings.screen_colour == SCREEN_COLOUR_AUTO)
    {
        shown = in_night_hours() ? global_settings.night_warmth : 0;
        show_auto(true);
        timeout_register(&tmo, tick_cb, CHECK_TICKS, 0);
    }
    else
    {
        timeout_cancel(&tmo);
        show(global_settings.screen_colour, global_settings.night_warmth,
             true);
    }
}

/*** the minute check ***/
static int tick_cb(struct timeout *t)
{
    (void)t;
    due = true;
    button_queue_post(BUTTON_NONE, 0);
    return CHECK_TICKS;
}

static void action_cb(unsigned short id, void *data)
{
    int target;

    (void)id;
    (void)data;
    if (!due)
        return;
    due = false;
    if (global_settings.screen_colour != SCREEN_COLOUR_AUTO)
        return;
    target = in_night_hours() ? global_settings.night_warmth : 0;
    if (target == shown)
        return;
    if (!lcd_active())
    {
        shown = target;
        show_auto(false);
        return;
    }
    shown += target > shown ? 10 : -10;
    show_auto(true);
    if (shown != target)
        timeout_register(&tmo, tick_cb, FADE_STEP_TICKS, 0);
}

void screen_colour_init(void)
{
    add_event(GUI_EVENT_ACTIONUPDATE, action_cb);
}
