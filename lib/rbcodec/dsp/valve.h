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
#ifndef VALVE_H
#define VALVE_H

enum
{
    VALVE_OFF = 0,
    VALVE_SUBTLE,
    VALVE_WARM,
    VALVE_HOT,
};

enum
{
    VALVE_SAG_OFF = 0,
    VALVE_SAG_LIGHT,
    VALVE_SAG_HEAVY,
};

enum
{
    VALVE_DRIVE_FIXED = 0,
    VALVE_DRIVE_VOLUME,
};

void dsp_valve_set_preset(int preset);
void dsp_valve_set_sag(int sag);

/* How hard the curve is driven against the preset, s15.16: 1.0 is the
 * preset as named; at most 1.0, at least 1/8 */
void dsp_valve_set_drive(long g);

#endif /* VALVE_H */
