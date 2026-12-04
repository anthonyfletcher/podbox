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

/* The X1000's half of the USB host probe (usb.h): the DesignWare driver
 * clocks and starts the controller as a host itself. Untested on a player:
 * which way the port's role switch is set while the host runs is not
 * known yet. */

#include "usb.h"
#include "usb_drv.h"

void usb_host_probe_enable(bool on)
{
    if (on)
        usb_drv_host_start();
    else
        usb_drv_host_stop();
}
