/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to usb_choice.c.
 ****************************************************************************/

#ifndef USB_CHOICE_H
#define USB_CHOICE_H

/* SYS_USB_COMPUTER or SYS_USB_CAR, from default_event_handler: asks what
 * the connection becomes, or makes In a Car's choice. UI thread. */
void usb_choice_event(long event);

#endif
