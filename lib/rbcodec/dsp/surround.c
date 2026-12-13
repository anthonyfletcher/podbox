/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2014 by Chiwen Chang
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
#include "surround.h"
#include "config.h"
#include "fixedpoint.h"
#include "settings.h"
#include "dsp_proc_entry.h"
#include "surround_frames.h"
#include <string.h>

static int surround_balance = 0;
static bool surround_side_only = false;
static int surround_mix = 100;
static int surround_delay_ms = 0;
/*1 sample ~ 11ns */
#define DLY_1US  90900
#define DLY_5MS  ((DLY_1US * 5)/1000) /*(454)*/
/* No longer needed but kept for reference */
/*#define DLY_8MS  727*/
/*#define DLY_10MS 909*/
/*#define DLY_15MS 1363*/
#define DLY_30MS ((DLY_1US * 30)/1000) /*(2727)*/
#define MIN_DLY DLY_5MS
#define MAX_DLY DLY_30MS

#define B0_DLY  (MAX_DLY/8 + 1)
#define B2_DLY  (MAX_DLY   + 1)
#define BB_DLY  (MAX_DLY/4 + 1)
#define HH_DLY  (MAX_DLY/2 + 1)
#define CL_DLY  B2_DLY

/*voice from 300hz - 3400hz ?*/
static int32_t tcoef1,tcoef2,bcoef,hcoef;

static int dly_size = MAX_DLY;
static int cutoff_l = 320;
static int cutoff_h = 3400;

#define SURROUND_BUFSIZE ((B0_DLY + B2_DLY + BB_DLY + HH_DLY + CL_DLY)*sizeof (int32_t))

/* Static, not core_alloc(): an allocation while music plays stops it and
   rebuffers the track, which switching Surround on would do every time */
static int32_t surround_buffer[SURROUND_BUFSIZE / sizeof (int32_t)];

static struct surround_run run =
{
    .ring = { surround_buffer,
              surround_buffer + 2*B2_DLY,
              surround_buffer + 2*B2_DLY + B0_DLY,
              surround_buffer + 2*B2_DLY + B0_DLY + BB_DLY },
};

static void dsp_surround_flush(void)
{
    memset(surround_buffer, 0, SURROUND_BUFSIZE);
}

static void surround_update_filter(unsigned int fout)
{
    tcoef1 = fp_div(cutoff_l, fout, 31);
    tcoef2 = fp_div(cutoff_h, fout, 31);
    bcoef  = fp_div(cutoff_l / 2, fout, 31);
    hcoef  = fp_div(cutoff_h * 2, fout, 31);
}

void dsp_surround_set_balance(int var)
{
    surround_balance = var;
}

void dsp_surround_side_only(bool var)
{
    surround_side_only = var;
}

void dsp_surround_mix(int var)
{
    surround_mix = var;
}

void dsp_surround_set_cutoff(int frq_l, int frq_h)
{
    if (cutoff_l == frq_l && cutoff_h == frq_h)
        return; /* No settings change */

    cutoff_l = frq_l;/*fx2*/
    cutoff_h = frq_h;/*fx1*/

    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    if (!dsp_proc_enabled(dsp, DSP_PROC_SURROUND))
        return;

    surround_update_filter(dsp_get_output_frequency(dsp));
}

static void surround_set_delay(int surround_delay_ms)
{
    dsp_surround_flush();

    dly_size =  ((DLY_1US * surround_delay_ms) /1000);

    if (dly_size < MIN_DLY)
        dly_size = MIN_DLY;
    else if (dly_size > MAX_DLY)
        dly_size = MAX_DLY;
}

void dsp_surround_enable(int delay_ms)
{
    if (delay_ms == surround_delay_ms)
        return; /* No setting change */

    surround_delay_ms = delay_ms;

    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    bool was_enabled = dsp_proc_enabled(dsp, DSP_PROC_SURROUND);
    bool now_enabled = delay_ms > 0;

    if (now_enabled)
        surround_set_delay(delay_ms);

    if (was_enabled == now_enabled)
        return; /* No change in enabled status */

    /* If changing status, enable or disable it; if already enabled push
       additional DSP_PROC_INIT messages with value = 1 to force-update the
       filters */
    dsp_proc_enable(dsp, DSP_PROC_SURROUND, now_enabled);
}

static void surround_process(struct dsp_proc_entry *this,
                               struct dsp_buffer **buf_p)
{

    struct dsp_buffer *buf = *buf_p;

    run.coef[0] = tcoef1;
    run.coef[1] = tcoef2;
    run.coef[2] = bcoef;
    run.coef[3] = hcoef;
    run.balance = surround_balance;
    run.mix = surround_mix;
    run.side_only = surround_side_only;
    run.len[SURROUND_PAIRS] = dly_size;
    run.len[SURROUND_B0] = dly_size/8;
    run.len[SURROUND_BB] = dly_size/4;
    run.len[SURROUND_HH] = dly_size/2;
    surround_frames(&run, buf->p32[0], buf->p32[1], buf->remcount);
    (void)this;
}

/* Handle format changes and verify the format compatibility */
static intptr_t surround_new_format(struct dsp_proc_entry *this,
                                    struct dsp_config *dsp,
                                    struct sample_format *format)
{
    DSP_PRINT_FORMAT(DSP_PROC_SURROUND, *format);

    /* Stereo mode only */
    bool was_active = dsp_proc_active(dsp, DSP_PROC_SURROUND);
    bool now_active = format->num_channels > 1
                      && dsp_get_stereo_mode(dsp) != STEREO_MONO;
    dsp_proc_activate(dsp, DSP_PROC_SURROUND, now_active);

    if (now_active)
    {
        if (!was_active)
            dsp_surround_flush(); /* Going online */

        return PROC_NEW_FORMAT_OK;
    }

    /* Can't do this. Sleep until next change. */
    DEBUGF("  DSP_PROC_SURROUND- deactivated\n");
    return PROC_NEW_FORMAT_DEACTIVATED;

    (void)this;
}

/* DSP message hook */
static intptr_t surround_configure(struct dsp_proc_entry *this,
                                     struct dsp_config *dsp,
                                     unsigned int setting,
                                     intptr_t value)
{
    intptr_t retval = 0;

    switch (setting)
    {
    case DSP_PROC_INIT:
        /* Coming online; was disabled */
        this->process = surround_process;

        dsp_surround_flush();

        /* Wouldn't have been getting frequency updates */
        surround_update_filter(dsp_get_output_frequency(dsp));
        break;

    case DSP_FLUSH:
        /* Discontinuity; clear filters */
        dsp_surround_flush();
        break;

    case DSP_SET_OUT_FREQUENCY:
        /* New output frequency */
        surround_update_filter(value);
        break;

    case DSP_PROC_NEW_FORMAT:
        /* Source buffer format is changing (also sent when first enabled) */
        retval = surround_new_format(this, dsp, (struct sample_format *)value);
        break;
    }

    return retval;
}

/* Database entry */
DSP_PROC_DB_ENTRY(
    SURROUND,
    surround_configure);
