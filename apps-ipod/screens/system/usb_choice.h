/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to usb_choice.c.
 ****************************************************************************/

#ifndef USB_CHOICE_H
#define USB_CHOICE_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

#if defined(HAVE_USB_POWER) && defined(HAVE_USBSTACK)
/* SYS_USB_ASK and its data, the insertion, from default_event_handler: asks
 * what the connection becomes. UI thread. */
void usb_choice_event(long event, intptr_t data);

/* A screen that must not stop for a card, a video, a game or another choice
 * card, holds the question while it runs; holds nest, and released, a
 * question held comes back to the next screen, while the cable is still in.
 * UI thread. */
void usb_choice_hold(bool hold);

/* Change Connection: the card on the connection as it is, with a USB DAC's
 * Turn On or Off; whether it has anything to show. UI thread. */
int usb_change_connection(void);
bool usb_change_available(void);

#ifdef HAVE_USB_HOST_AUDIO
/* Turn On USB DAC, or Off: searches for one, and says so if none answers */
int usb_dac_switch(void);
#endif
#else
static inline void usb_choice_hold(bool hold)
{
    (void)hold;
}
#endif

#endif
