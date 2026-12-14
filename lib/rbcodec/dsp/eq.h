/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2006-2007 Thom Johansen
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
#ifndef _EQ_H
#define _EQ_H

/* => support from 3 to 32 bands */
#define EQ_NUM_BANDS 10
/* Filters the DSP can run at once: the settings' bands and, past them,
 * room for a headphone correction played alongside. At most 32. */
#define EQ_DSP_SLOTS 20

enum eq_filter_type
{
    EQ_FILTER_LOW_SHELF = 0,
    EQ_FILTER_PEAK,
    EQ_FILTER_HIGH_SHELF,
};

struct eq_band_setting
{
    enum eq_filter_type type;
    int cutoff; /* Hz */
    int q;
    int gain;   /* +/- dB */
};

/** DSP interface **/
void dsp_set_eq_precut(int precut);
void dsp_set_eq_coefs(int band, const struct eq_band_setting *setting);
void dsp_eq_enable(bool enable);
/* The first EQ_NUM_BANDS slots on the left channel alone and the rest on
   the right, or all on both */
void dsp_set_eq_split(bool on);
/* Whether a mono source should be widened to two channels for the EQ: true
   while split */
bool dsp_eq_widens_mono(void);
/* Light Rounding: bands above about 1 kHz drop the bits below each sum
   rather than carrying them to the next sample */
void dsp_set_eq_light_rounding(bool light);

#endif /* _EQ_H */
