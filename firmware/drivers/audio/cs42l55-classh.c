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
 * The CS42L55's class H headphone supply. Adaptive moves the amplifier
 * between its two rails as the signal needs; full keeps it on the higher
 * one, which costs battery. The chip switches rails itself in adaptive
 * mode, so a change is made at once.
 *
 ****************************************************************************/

#include "system.h"
#include "cscodec.h"
#include "audiohw.h"

static bool supply_full;
static bool powered;        /* audiohw_postinit() has run */

static int supply_bits(void)
{
    return supply_full ? CLSHCTL_ADPTPWR_FULL : CLSHCTL_ADPTPWR_SIGNAL;
}

int cs42l55_hp_supply(void)
{
    powered = true;
    return supply_bits();
}

void cs42l55_set_hp_supply_full(bool full)
{
    supply_full = full;
    if (powered)
        cscodec_write(CLSHCTL, (cscodec_read(CLSHCTL) & ~CLSHCTL_ADPTPWR_MASK)
                               | supply_bits());
}
