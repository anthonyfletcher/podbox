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
#ifndef VINYL_H
#define VINYL_H

#include <stdbool.h>

enum
{
    VINYL_NOISE_OFF = 0,
    VINYL_NOISE_LIGHT,
    VINYL_NOISE_MEDIUM,
    VINYL_NOISE_HEAVY,
};

void dsp_vinyl_enable(bool on);
void dsp_vinyl_set_noise(int level);
void dsp_vinyl_set_wow(bool on);

#endif /* VINYL_H */
