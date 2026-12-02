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
 * The WM8758's reference while it plays. VMID, the mid-rail the outputs
 * swing about, is held by a divider; Rockbox plays on the 500 kOhm one the
 * datasheet gives for low-power standby, and 100 kOhm is the one it gives
 * for normal operation. Both hold the same voltage, so a change is made at
 * once rather than at the next boot.
 *
 ****************************************************************************/

#include "system.h"
#include "wmcodec.h"
#include "audiohw.h"

static bool vmid_normal;
static bool powered;        /* audiohw_postinit() has run */

static int vmid_bits(void)
{
    return vmid_normal ? PWRMGMT1_VMIDSEL_100K : PWRMGMT1_VMIDSEL_500K;
}

int wm8758_playback_vmid(void)
{
    powered = true;
    return vmid_bits();
}

void wm8758_set_vmid_normal(bool normal)
{
    vmid_normal = normal;
    if (powered)
        wm8758_pwr_write(PWRMGMT1, PWRMGMT1_PLLEN | PWRMGMT1_BIASEN
                                 | PWRMGMT1_BUFIOEN | vmid_bits());
}
