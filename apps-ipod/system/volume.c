/***************************************************************************
 * Original code from RockBox
 * was: apps/misc.c (volume and replaygain)
 * Copyright (C) 2002 by Daniel Stenberg
 * GNU General Public License (version 2+)
 *
 * Volume control: the perceptual and direct adjustment modes, the
 * normalised-volume mapping, replaygain mode selection and sound-value
 * formatting.
 ****************************************************************************/

#include <stdlib.h>
#include <stdio.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "sound.h"
#include "audio.h"
#include "lang.h"
#include "metadata.h"
#include "fixedpoint.h"
#include "debug.h"
#include "kernel.h"
#include "settings/settings.h"
#include "speech/talk.h"
#include "iap-usb.h"
#ifdef IPOD_ACCESSORY_PROTOCOL
#include "iap.h"
#endif
#include "loudness.h"
#include "valve.h"
#include "output_sound.h"
#include "volume.h"
#include "screens/settings/hearing_correction.h"

int volume_limit_default(void)
{
    return sound_max(SOUND_VOLUME) < 0 ? sound_max(SOUND_VOLUME) : 0;
}

int volume_ceiling(void)
{
    int max = sound_max(SOUND_VOLUME);

    return global_settings.volume_limit < max ? global_settings.volume_limit
                                              : max;
}

static int volume_in_range(void)
{
    const int min_vol = sound_min(SOUND_VOLUME);
    const int max_vol = sound_max(SOUND_VOLUME);
    int volume = global_status.volume;
    if (volume < min_vol)
        volume = min_vol;
    if (volume > max_vol)
        volume = max_vol;
    if (volume > global_settings.volume_limit)
        volume = global_settings.volume_limit;
    return volume;
}

/* Loudness Compensation follows the headphones' volume, in whole dB on both
 * codecs, whichever way it is set: sound.c asks at every change. An
 * external output plays at a level this volume does not set, so there it
 * is off. It counts down from the reference or Maximum Volume Limit,
 * whichever is lower, so the cut made up never lifts the analog volume past
 * the limit. */
static bool loudness_on;
static int loudness_reference;

static int loudness_follow(int volume)
{
    int under = 0;

    if (loudness_on
#ifdef HAVE_OUTPUT_SOUND
        && output_sound_playing() == OUTPUT_TO_HEADPHONES
#endif
       )
        under = MIN(loudness_reference, volume_ceiling()) - volume;
    return dsp_loudness_set(under);
}

/* Valve Drive With Volume: the Valve Amp's curve as its preset at 12 dB
 * under the ceiling and above, each 6 dB lower halving its second
 * harmonic. The volume is in whole dB, as for Loudness. Elsewhere than the
 * headphones the volume does not set the level, so there it is Fixed. */
#define VALVE_DRIVE_UNDER 12
static int valve_drive_mode;

static void valve_follow(int volume)
{
    long g = 65536;

    if (valve_drive_mode == VALVE_DRIVE_VOLUME
#ifdef HAVE_OUTPUT_SOUND
        && output_sound_playing() == OUTPUT_TO_HEADPHONES
#endif
       )
    {
        int under = volume_ceiling() - VALVE_DRIVE_UNDER - volume;
        if (under > 0)
            g = fp_factor(-((long)under << 16), 16);
    }
    dsp_valve_set_drive(g);
}

/* Hearing Correction's precut, made up by the analog volume as far as the
 * ceiling leaves room after Loudness's, so that switching it on leaves the
 * music where it was and only the boosts above it. As for Loudness, only on
 * the headphones. */
static int hearing_follow(int volume, int cut)
{
#ifdef HAVE_OUTPUT_SOUND
    if (output_sound_playing() != OUTPUT_TO_HEADPHONES)
        return 0;
#endif
    return MAX(0, MIN(hearing_precut(), (volume_ceiling() - volume) * 10 - cut));
}

/* The stages that follow the volume, through sound.c's one hook */
static int dsp_cut;

static int volume_follow(int volume)
{
    int cut;

    valve_follow(volume);
    cut = loudness_follow(volume);
    dsp_cut = cut + hearing_follow(volume, cut);
    return dsp_cut;
}

int volume_dsp_cut(void)
{
    return dsp_cut;
}

/* While the hearing test holds the codec's volume, the stages that follow
 * the volume wait: the test sets its own and calls loudness_update() as it
 * lets go */
static bool volume_held;

void volume_hold(bool held)
{
    volume_held = held;
}

void loudness_update(void)
{
    if (volume_held)
        return;
    sound_set_dsp_gain_fn(volume_follow);
    sound_set_volume(volume_in_range());
}

void valve_set_drive(int mode)
{
    valve_drive_mode = mode;
    loudness_update();
}

void loudness_enable(bool on)
{
    loudness_on = on;
    loudness_update();
}

void loudness_set_reference(int reference)
{
    loudness_reference = reference;
    loudness_update();
}

/* check range, set volume and save settings */
void setvol(void)
{
    int volume = volume_in_range();

    sound_set_volume(volume);
#ifdef IPOD_ACCESSORY_PROTOCOL
    iap_volume_set();
#endif
    iap_on_volume(volume);
    global_status.last_volume_change = current_tick;
    /* soon after the wheel stops, as a setting is, so a reset keeps it; a
       sleeping disk still waits for its idle */
    settings_save();
}

static short norm_tab[MAX_NORM_VOLUME_STEPS+2];
static int norm_tab_num_steps;
static int norm_tab_max;
static int norm_tab_size;

/* The perceptual steps, spread up to the limit so that none is dead */
static void update_norm_tab(void)
{
    const int lim = global_settings.volume_adjust_norm_steps;
    const int max = volume_ceiling();
    if (lim == norm_tab_num_steps && max == norm_tab_max)
        return;
    norm_tab_num_steps = lim;
    norm_tab_max = max;

    const int min = sound_min(SOUND_VOLUME);
    const int step = sound_steps(SOUND_VOLUME);

    /* Ensure the table contains the minimum volume */
    norm_tab[0] = min;
    norm_tab_size = 1;

    for (int i = 1; i < lim - 1; ++i)
    {
        int vol = from_normalized_volume(i, min, max, lim);
        int rem = vol % step;

        vol -= rem;
        if (abs(rem) > step/2)
            vol += rem < 0 ? -step : step;

        /* Add volume step, ignoring any duplicate entries that may
         * occur due to rounding */
        if (vol != norm_tab[norm_tab_size-1])
            norm_tab[norm_tab_size++] = vol;
    }

    /* Ensure the table contains the maximum volume */
    if (norm_tab[norm_tab_size-1] != max)
        norm_tab[norm_tab_size++] = max;
}

void set_normalized_volume(int vol)
{
    update_norm_tab();

    if (vol < 0)
        vol = 0;
    if (vol >= norm_tab_size)
        vol = norm_tab_size - 1;

    global_status.volume = norm_tab[vol];
}

int get_normalized_volume(void)
{
    update_norm_tab();

    int a = 0, b = norm_tab_size - 1;
    while (a != b)
    {
        int i = (a + b + 1) / 2;
        if (global_status.volume < norm_tab[i])
            b = i - 1;
        else
            a = i;
    }

    return a;
}

/* global_status.volume moved by steps in mode; setvol() puts it in range */
static void adjust_volume_mode(int steps, enum volume_adjust_mode mode)
{
    switch (mode)
    {
    case VOLUME_ADJUST_PERCEPTUAL:
        set_normalized_volume(get_normalized_volume() + steps);
        break;
    case VOLUME_ADJUST_DIRECT:
    default:
        global_status.volume += steps * sound_steps(SOUND_VOLUME);
        break;
    }
}

void adjust_volume(int steps)
{
    adjust_volume_ex(steps, global_settings.volume_adjust_mode);
}

void adjust_volume_ex(int steps, enum volume_adjust_mode mode)
{
    adjust_volume_mode(steps, mode);
    setvol();
}

/* vol moved by steps in the owner's adjust mode and kept within the
 * codec's range, without setting it */
int volume_stepped(int vol, int steps)
{
    int live = global_status.volume;
    global_status.volume = vol;
    adjust_volume_mode(steps, global_settings.volume_adjust_mode);
    int out = global_status.volume;
    global_status.volume = live;
    if (out < sound_min(SOUND_VOLUME))
        out = sound_min(SOUND_VOLUME);
    if (out > sound_max(SOUND_VOLUME))
        out = sound_max(SOUND_VOLUME);
    return out;
}

/* Return the ReplayGain mode adjusted by other relevant settings */
static int replaygain_setting_mode(int type)
{
    switch (type)
    {
    case REPLAYGAIN_SHUFFLE:
        type = global_settings.playlist_shuffle ?
            REPLAYGAIN_TRACK : REPLAYGAIN_ALBUM;
    case REPLAYGAIN_ALBUM:
    case REPLAYGAIN_TRACK:
    case REPLAYGAIN_OFF:
    default:
        break;
    }

    return type;
}

/* Return the ReplayGain mode adjusted for display purposes */
int id3_get_replaygain_mode(const struct mp3entry *id3)
{
    if (!id3)
        return -1;

    int type = global_settings.replaygain_settings.type;
    type = replaygain_setting_mode(type);

    return (type != REPLAYGAIN_TRACK && id3->album_gain != 0) ?
        REPLAYGAIN_ALBUM : (id3->track_gain != 0 ? REPLAYGAIN_TRACK : -1);
}

/* Update DSP's replaygain from global settings */
void replaygain_update(void)
{
    struct replaygain_settings settings = global_settings.replaygain_settings;
    settings.type = replaygain_setting_mode(settings.type);
    dsp_replaygain_set_settings(&settings);
}

void format_sound_value_ex(char *buf, size_t buf_sz, int snd, int val, bool skin_token)
{
    int numdec = sound_numdecimals(snd);
    const char *unit = sound_unit(snd);
    int physval = sound_val2phys(snd, val);

    unsigned int factor = ipow(10, numdec);
    if (factor == 0)
    {
        DEBUGF("DIVISION BY ZERO: format_sound_value s:%d v:%d", snd, val);
        factor = 1;
    }
    unsigned int av = abs(physval);
    unsigned int i = av / factor;
    unsigned int d = av - i*factor;

    snprintf(buf, buf_sz, "%s%u%.*s%.*u%s%s", physval < 0 ? "-" : &" "[skin_token],
             i, numdec, ".", numdec, d, &" "[skin_token], skin_token ? "" : unit);
}

/* format a sound value as "-1.05 dB", or " 1.05 dB" */
void format_sound_value(char *buf, size_t buf_sz, int snd, int val)
{
    format_sound_value_ex(buf, buf_sz, snd, val, false);
}

/*
 * "The mapping is designed so that the position in the interval is proportional
 * to the volume as a human ear would perceive it (i.e., the position is the
 * cubic root of the linear sample multiplication factor).  For controls with
 * a small range (24 dB or less), the mapping is linear in the dB values so
 * that each step has the same size visually.  Only for controls without dB
 * information, a linear mapping of the hardware volume register values is used
 * (this is the same algorithm as used in the old alsamixer)."
 */

#define NVOL_FRACBITS 16
#define NVOL_UNITY    (1L << NVOL_FRACBITS)

#define nvol_div(x,y) fp_div((x), (y), NVOL_FRACBITS)
#define nvol_mul(x,y) fp_mul((x), (y), NVOL_FRACBITS)
#define nvol_exp10(x) fp_exp10((x), NVOL_FRACBITS)
#define nvol_log10(x) fp_log10((x), NVOL_FRACBITS)

static long get_nvol_factor(void)
{
    long factor = 600L << NVOL_FRACBITS;
    long numdecimals = sound_numdecimals(SOUND_VOLUME);

    if (numdecimals == 0)
        factor /= 10;

    /* nothing *actually* needs this, but: */
    while (numdecimals-- > 1)
        factor *= 10;

    return factor;
}

long to_normalized_volume(long vol, long min_vol, long max_vol, long max_norm)
{
    long norm, min_norm;
    long factor = get_nvol_factor();

    vol <<= NVOL_FRACBITS;
    min_vol <<= NVOL_FRACBITS;
    max_vol <<= NVOL_FRACBITS;
    max_norm <<= NVOL_FRACBITS;

    min_norm = nvol_exp10(nvol_div(min_vol - max_vol, factor));
    norm = nvol_exp10(nvol_div(vol - max_vol, factor));
    norm = nvol_div(norm - min_norm, NVOL_UNITY - min_norm);

    return nvol_mul(norm, max_norm) >> NVOL_FRACBITS;
}

long from_normalized_volume(long norm, long min_vol, long max_vol, long max_norm)
{
    long vol, min_norm;
    long factor = get_nvol_factor();

    norm <<= NVOL_FRACBITS;
    min_vol <<= NVOL_FRACBITS;
    max_vol <<= NVOL_FRACBITS;
    max_norm <<= NVOL_FRACBITS;

    vol = nvol_div(norm, max_norm);

    min_norm = nvol_exp10(nvol_div(min_vol - max_vol, factor));
    vol = nvol_mul(vol, NVOL_UNITY - min_norm) + min_norm;
    vol = nvol_mul(nvol_log10(vol), factor) + max_vol;

    return vol >> NVOL_FRACBITS;
}

