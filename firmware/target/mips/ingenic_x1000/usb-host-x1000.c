/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

/* The X1000's half of the USB host probe (usb.h). The DesignWare driver
 * starts the controller as a host; this puts the PHY in host mode and, when
 * nothing else powers the port, makes the board's port dual-role and
 * switches 5 V onto it, so a bus-powered DAC runs from the player. 5 V
 * already there is a charger's, through a splitter, and is left to it. The
 * PHY settings are Linux's for the Ingenic PHY in host mode, with the ID pin
 * overridden to an A-device, since the port controller raises it only once
 * it has taken the source role. */

#include "system.h"
#include "kernel.h"
#include "usb.h"
#include "usb_drv.h"
#include "usb_log.h"
#include "gpio-ingenic.h"
#include "x1000/cpm.h"
#include "usb-host-x1000.h"

/* How long the port's 5 V may take to fall once switched off */
#define VBUS_FALL_TICKS HZ

static bool vbus_on;

bool usb_host_vbus_on(void)
{
    return vbus_on;
}

void usb_host_probe_enable(bool on)
{
    if (on)
    {
        if (!gpio_get_level(GPIO_USB_DETECT))
        {
            x1000_usb_port_host(true);
            gpio_set_level(GPIO_USB_DRVVBUS, 1);
            vbus_on = true;
            usb_log(USB_LOG_HOST_MODE, 1, USB_LOG_HOST_VBUS_ON, 0, 0);
        }
        usb_drv_host_start();
        jz_writef(CPM_USBRDT, IDDIG_EN(1), IDDIG_REG(0));
        jz_writef(CPM_USBPCR, USB_MODE(1), VBUSVLDEXT(0), VBUSVLDEXTSEL(0),
                  OTG_DISABLE(0));
        return;
    }

    /* The device side's PHY settings come back with its next clock start */
    usb_drv_host_stop();
    if (!vbus_on)
        return;
    gpio_set_level(GPIO_USB_DRVVBUS, 0);
    x1000_usb_port_host(false);
    /* The cable is read again next, and the charger's status meanwhile:
     * the player's own 5 V is hidden from both until it has fallen */
    long start = current_tick;
    while (gpio_get_level(GPIO_USB_DETECT) &&
           TIME_BEFORE(current_tick, start + VBUS_FALL_TICKS))
        sleep(1);
    usb_log(USB_LOG_HOST_MODE, 0,
            gpio_get_level(GPIO_USB_DETECT) ? USB_LOG_HOST_VBUS_STAYED
                                            : USB_LOG_HOST_VBUS_FELL,
            (current_tick - start) * (1000 / HZ), 0);
    vbus_on = false;
}
