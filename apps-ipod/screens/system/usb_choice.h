/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to usb_choice.c.
 ****************************************************************************/

#ifndef USB_CHOICE_H
#define USB_CHOICE_H

#include <stdbool.h>
#include "config.h"

/* SYS_USB_COMPUTER or SYS_USB_CAR, from default_event_handler: asks what
 * the connection becomes, or makes In a Car's choice. UI thread. */
void usb_choice_event(long event);

/* A screen that must not stop for a card, a video or a game, holds the
 * question while it runs; released, a question held comes back to the
 * next screen, while the cable is still in. UI thread. */
#if defined(HAVE_USB_POWER) && \
    (defined(USB_ENABLE_NCM) || defined(USB_ENABLE_IAP))
void usb_choice_hold(bool hold);
#else
static inline void usb_choice_hold(bool hold)
{
    (void)hold;
}
#endif

#endif
