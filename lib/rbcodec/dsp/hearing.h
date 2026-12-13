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
#ifndef HEARING_H
#define HEARING_H

#include <stdbool.h>
#include "eq.h"

/* Filters each ear may have */
#define HEARING_DSP_FILTERS 6

/* Both ears' filters (Q and gain in tenths, as the EQ's bands) and the
 * precut, in tenths of a dB, that keeps their largest boost from clipping.
 * No filters in either ear takes the stage out of the chain. */
void dsp_hearing_set(const struct eq_band_setting *left, int nleft,
                     const struct eq_band_setting *right, int nright,
                     int precut);

/* Whether a mono source should be widened to two channels at the DSP's
 * input, so that each ear can be corrected; read as each track sets its
 * channel format. */
bool dsp_hearing_widens_mono(void);

#endif /* HEARING_H */
