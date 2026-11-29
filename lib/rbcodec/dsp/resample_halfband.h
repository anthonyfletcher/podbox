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
#ifndef RESAMPLE_HALFBAND_H
#define RESAMPLE_HALFBAND_H

#include <stdbool.h>
#include <stdint.h>

struct dsp_buffer;

/* Whether the audio DSP's resampler, at phase step delta (s15.16), is a
 * 2:1 or 4:1 decimation that the half-band filters take over from the
 * Hermite. Resets their history either way; any other DSP is left alone
 * and answered false. */
bool halfband_select(unsigned int dsp_id, uint32_t delta);

/* Whether halfband_select() last chose the half-band filters */
bool halfband_active(unsigned int dsp_id);

/* Forget the history, as at a seek */
void halfband_flush(void);

/* Decimate src into dst, which has dst->bufcount samples of room per
 * channel; dst->remcount is set to what was written. Returns the input
 * samples consumed. */
int halfband_process(struct dsp_buffer *src, struct dsp_buffer *dst);

#endif /* RESAMPLE_HALFBAND_H */
