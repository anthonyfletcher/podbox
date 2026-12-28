/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to hid_probe.c.
 ****************************************************************************/

#ifndef HID_PROBE_H
#define HID_PROBE_H

#include <stdbool.h>

/* The HID interfaces of the device on the host port: their descriptors
 * into usb.log, then their input reports read and logged as they change */
bool hid_probe_screen(void);

#endif /* HID_PROBE_H */
