/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What the web server has the UI thread do: the changes that only it may
 * make, handed over as a system event every screen passes on.
 ****************************************************************************/
#ifndef NET_WEB_UI_H
#define NET_WEB_UI_H

#include <stdbool.h>
#include <stdint.h>
#include "kernel.h"

#define SYS_WEB_CALL MAKE_SYS_EVENT(SYS_EVENT_CLS_MISC, 41)

enum web_ui_call {
    WEB_UI_SPLASH,              /* the link is up */
    WEB_UI_SETTING,             /* name = value, then its callback */
    WEB_UI_SOUND_PROFILE,       /* name */
    WEB_UI_EQ_PRESET,           /* name */
    WEB_UI_POWER_OFF,
    WEB_UI_REBOOT,
};

/* On the stack's thread: asks the UI thread for `call`, with `name` and
 * `value` copied. False while the last one asked has not been done. */
bool web_ui_post(enum web_ui_call call, const char *name, const char *value);

/* On the UI thread, from default_event_handler(): does what was asked */
void web_ui_event(intptr_t call);

/* On the stack's thread, at link down: a call asked for and never done --
 * its event lost in a full queue -- no longer refuses the next session's */
void web_ui_forget(void);

#endif
