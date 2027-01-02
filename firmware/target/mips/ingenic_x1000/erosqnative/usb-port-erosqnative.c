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

/* The H2's USB-C port controller, a TCS1421, set by CFG1:CFG0: 00 a sink,
 * as the bootloader and the device side leave it; 10 a dual-role port that
 * prefers the source role, which a DAC needs. hw4 brings out CFG0 too, and
 * power-erosqnative.c holds it low; hw1-3 bring out CFG1 alone. */

#include "system.h"
#include "gpio-ingenic.h"
#include "usb-host-x1000.h"

void x1000_usb_port_host(bool on)
{
    gpio_set_level(GPIO_TCS1421_CFG1, on);
}
