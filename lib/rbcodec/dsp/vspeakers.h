/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Virtual Speakers: the crossfeed type that places the two channels on a
 * pair of speakers in front of the listener, from a fit to measured heads.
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
#ifndef VSPEAKERS_H
#define VSPEAKERS_H

#include <stdint.h>
#include <stdbool.h>

struct dsp_proc_entry;
struct dsp_buffer;
struct eq_band_setting;

/* Speaker Angle's choices */
enum
{
    VSPEAKERS_30 = 0,
    VSPEAKERS_45,
};

/* Crossfeed's delay ring, in samples of both channels, long enough for the
   far ear's delay at either angle */
#define VSPEAKERS_DELAY_LEN(fs) ((500*(fs) / 1000000 + 1)*2)

void dsp_set_crossfeed_angle(int angle);        /* VSPEAKERS_* */

/* The two peaks at the angle set, in the EQ's units, into out[2]; returns
   2. The EQ can play them for Virtual Speakers: they are the same on both
   channels, after the crossfeed. */
#define VSPEAKERS_PEAKS 2
int vspeakers_peaks(struct eq_band_setting *out);
/* Whether the EQ plays the peaks. While it does, Virtual Speakers leaves
   them out, and on a mono track, which it otherwise passes by, runs their
   inverse so the track sounds as it did. */
void dsp_vspeakers_peaks_in_eq(bool in_eq);
bool vspeakers_peaks_in_eq(void);

/* For crossfeed.c: writes its direct gain and shelf coefficients, sets up
   the peaks, and returns the far ear's delay in frames at fout */
int vspeakers_update(int32_t *gain, int32_t coefs[3], unsigned int fout);
/* crossfeed.c's: after the peaks move or the type changes, sets whether
   the stage runs on a mono track */
void crossfeed_reactivate(void);
void vspeakers_flush(void);
void vspeakers_process(struct dsp_proc_entry *this,
                       struct dsp_buffer **buf_p);

#endif /* VSPEAKERS_H */
