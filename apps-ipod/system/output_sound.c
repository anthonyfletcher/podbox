/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Sound settings per output: USB DAC Sound, Dock and Car Sound and
 * Bluetooth Sound choose
 * whether the listening settings -- what shapes the sound for the speaker
 * or headphones at the end of the chain -- reach that output as the
 * headphones have them, as a set of its own, or not at all. The track's
 * own levels (ReplayGain, crossfade) apply to every output alike.
 *
 * Off skips the listening stages in the DSP and the EQ's precut, leaving
 * every value alone. Own swaps the output's set into global_settings while
 * it plays, so every screen, hotkey and profile edits the set that is
 * heard; config.cfg is written from the headphones' copy meanwhile
 * (output_sound_headphones_value), and the output's set goes to its own
 * file when playback leaves it. An Edit screen swaps a set in the same
 * way, for as long as it is open, whatever is playing.
 *
 * The firmware announces a switch to an external output after it, and a
 * switch back before it; the work is done on the UI thread, since it can
 * read and write files.
 *
 * Parts, in order:
 *   - the listening settings, and copying them
 *   - which output is playing
 *   - Off
 *   - Own, and following the output
 ****************************************************************************/

#include <stdint.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "events.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "dsp_core.h"
#include "dsp_proc_entry.h"
#include "pga.h"
#include "rbpaths.h"
#include "settings/settings.h"
#include "volume.h"
#include "output_sound.h"

/** the listening settings, and copying them **/

/* Every setting an output's own set holds. Adding a listening setting to
 * Sound Settings means adding it here, or each output plays the
 * headphones' value of it. */
#define LISTENING(X) \
    X(bass) X(treble) X(balance) X(bass_cutoff) X(treble_cutoff) \
    X(channel_config) X(stereo_width) \
    X(crossfeed) X(crossfeed_direct_gain) X(crossfeed_cross_gain) \
    X(crossfeed_hf_attenuation) X(crossfeed_hf_cutoff) X(crossfeed_angle) \
    X(room) X(room_level) X(room_tail) X(loudness) X(loudness_reference) \
    X(eq_enabled) X(eq_precut) X(eq_auto_headroom) X(eq_band_settings) \
    X(eq_correction) \
    X(surround_enabled) X(surround_balance) X(surround_fx1) \
    X(surround_fx2) X(surround_method2) X(surround_mix) \
    X(afr_enabled) X(pbe) X(pbe_precut) X(compressor_settings) \
    X(compressor_strength) X(vinyl) X(vinyl_noise) X(vinyl_wow)     X(valve_amp) X(valve_sag) X(valve_drive)

struct listening
{
#define FIELD(f) __typeof__(global_settings.f) f;
    LISTENING(FIELD)
#undef FIELD
};

static void take(struct listening *l)
{
#define TAKE(f) memcpy(&l->f, &global_settings.f, sizeof l->f);
    LISTENING(TAKE)
#undef TAKE
}

static void put(const struct listening *l)
{
#define PUT(f) memcpy(&global_settings.f, &l->f, sizeof l->f);
    LISTENING(PUT)
#undef PUT
}

static void give(const struct listening *l)
{
    put(l);
    sound_settings_apply();
    settings_apply_listening();
}

/* Where the setting stored at var lives in l, or NULL */
static const void *in_set(const struct listening *l, const void *var)
{
    const char *v = var;

#define FIND(f) \
    if (v >= (const char *)&global_settings.f && \
        v < (const char *)&global_settings.f + sizeof global_settings.f) \
        return (const char *)&l->f + (v - (const char *)&global_settings.f);
    LISTENING(FIND)
#undef FIND
    return NULL;
}

/** which output is playing **/

/* A sink whose going the firmware has announced, the switch not yet made */
static volatile int going = -1;

static enum output_sound_to output_of(int sink)
{
    switch (sink)
    {
#ifdef HAVE_USB_HOST_AUDIO
    case PCM_SINK_USB_HOST:
        return OUTPUT_TO_USB_DAC;
#endif
#ifdef USB_ENABLE_IAP
    case PCM_SINK_IAP:
        return OUTPUT_TO_DOCK;
#endif
#ifdef HAVE_BLUETOOTH
    case PCM_SINK_BLUETOOTH:
        return OUTPUT_TO_BLUETOOTH;
#endif
    default:
        return OUTPUT_TO_HEADPHONES;
    }
}

static enum output_sound_to pretend = OUTPUT_TO_HEADPHONES;

enum output_sound_to output_sound_playing(void)
{
    int sink = pcm_current_sink();

    if (pretend != OUTPUT_TO_HEADPHONES)
        return pretend;
    return sink == going ? OUTPUT_TO_HEADPHONES : output_of(sink);
}

/* Through the UI thread's queue, as a real switch arrives */
void output_sound_pretend(enum output_sound_to to)
{
    pretend = to;
    queue_broadcast(SYS_OUTPUT_CHANGED, 0);
}

enum output_sound_to output_sound_pretending(void)
{
    return pretend;
}

int output_sound_choice(enum output_sound_to to)
{
    switch (to)
    {
#ifdef HAVE_OUTPUT_SOUND_DAC
    case OUTPUT_TO_USB_DAC:
        return global_settings.usb_dac_sound;
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
    case OUTPUT_TO_DOCK:
        return global_settings.dock_sound;
#endif
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
    case OUTPUT_TO_BLUETOOTH:
        return global_settings.bluetooth_sound;
#endif
    default:
        return OUTPUT_SOUND_SAME;
    }
}

/** Off **/

#define LISTENING_STAGES \
    (BIT_N(DSP_PROC_VINYL) | \
     BIT_N(DSP_PROC_CROSSFEED) | BIT_N(DSP_PROC_ROOM) | \
     BIT_N(DSP_PROC_EQUALIZER) | BIT_N(DSP_PROC_PBE) | BIT_N(DSP_PROC_AFR) | \
     BIT_N(DSP_PROC_SURROUND) | BIT_N(DSP_PROC_CHANNEL_MODE) |      BIT_N(DSP_PROC_VALVE) | \
     BIT_N(DSP_PROC_HEARING) | BIT_N(DSP_PROC_COMPRESSOR))

static void bypass(bool off)
{
    dsp_proc_bypass(dsp_get_config(CODEC_IDX_AUDIO),
                    off ? LISTENING_STAGES : 0);
    pga_bypass_gain(PGA_EQ_PRECUT, off);
}

/** Own, and following the output **/

enum { SET_USB_DAC, SET_DOCK, SET_BLUETOOTH, NUM_SETS };

static const char *const own_file[NUM_SETS] =
{
    ROCKBOX_DIR "/sound-usb-dac.cfg",
    ROCKBOX_DIR "/sound-dock.cfg",
    ROCKBOX_DIR "/sound-bluetooth.cfg",
};

static struct listening headphones;
static struct listening own[NUM_SETS];
static struct listening own_written[NUM_SETS];  /* as its file holds it */
static bool own_read[NUM_SETS];
static int live = -1;   /* the own set global_settings holds, or -1 */
static int editing = -1;    /* the own set an Edit screen has open, or -1 */

static int set_of(enum output_sound_to to)
{
    return to == OUTPUT_TO_USB_DAC ? SET_USB_DAC
         : to == OUTPUT_TO_BLUETOOTH ? SET_BLUETOOTH : SET_DOCK;
}

/* global_settings holds set i: keep it, and write it if it changed */
static void leave(int i)
{
    take(&own[i]);
    if (memcmp(&own[i], &own_written[i], sizeof own[i])
        && settings_write_listening(own_file[i]))
        own_written[i] = own[i];
}

/* Put set i in global_settings. The first time, its file is read over the
 * headphones' values, so a set never saved starts as theirs. */
static void enter(int i)
{
    if (!own_read[i])
    {
        own_read[i] = true;
        put(&headphones);
        settings_load_config(own_file[i], false);
        take(&own[i]);
        own_written[i] = own[i];
    }
    give(&own[i]);
}

static void follow(void)
{
    enum output_sound_to to = output_sound_playing();
    int choice = output_sound_choice(to);
    int want = editing >= 0 ? editing
             : choice == OUTPUT_SOUND_OWN ? set_of(to) : -1;

    if (going >= 0 && (int)pcm_current_sink() != going)
        going = -1;

    if (want != live)
    {
        if (live < 0)
            take(&headphones);
        else
            leave(live);
        if (want >= 0)
            enter(want);
        else
            give(&headphones);
        live = want;
    }
    /* An Edit screen is heard on whatever plays, so it can be judged */
    bypass(editing < 0 && choice == OUTPUT_SOUND_OFF);
    /* The codec's tone controls are not in an external output's path, and
       Loudness Compensation is off there */
    pga_bypass_gain(PGA_TONE_PRECUT, to != OUTPUT_TO_HEADPHONES);
    loudness_update();
}

void output_sound_edit_begin(enum output_sound_to to)
{
    editing = set_of(to);
    follow();
}

void output_sound_edit_end(void)
{
    editing = -1;
    follow();
}

const void *output_sound_headphones_value(const void *var)
{
    return live < 0 ? NULL : in_set(&headphones, var);
}

bool output_sound_is_listening(const void *var)
{
    return in_set(&headphones, var) != NULL;
}

void output_sound_changed(void)
{
    follow();
}

void output_sound_save(void)
{
    if (live >= 0)
        leave(live);
}

void output_sound_reset(void)
{
    if (live < 0)
        return;
    leave(live);
    put(&headphones);
    live = -1;
}

void output_sound_choice_set(int choice)
{
    (void)choice;
    follow();
}

#if defined(HAVE_USB_HOST_AUDIO) || defined(USB_ENABLE_IAP) || \
    defined(HAVE_BLUETOOTH)
/* The sender's thread. A going is sent before the switch, and names the
 * kind of output; the sink still playing is the one going if it is of that
 * kind -- a serial dock's going names an accessory while a DAC plays. */
static void output_event(unsigned short id, void *data)
{
    int sink = pcm_current_sink();

    if (id == SYS_EVENT_OUTPUT_GONE)
    {
        enum output_sound_to to = output_of(sink);
        intptr_t kind = to == OUTPUT_TO_USB_DAC ? OUTPUT_DAC
                      : to == OUTPUT_TO_BLUETOOTH ? OUTPUT_BLUETOOTH
                      : OUTPUT_ACCESSORY;
        if (sink != PCM_SINK_BUILTIN && kind == (intptr_t)data)
            going = sink;
    }
    else
        going = -1;
    queue_broadcast(SYS_OUTPUT_CHANGED, 0);
}
#endif

void output_sound_init(void)
{
#if defined(HAVE_USB_HOST_AUDIO) || defined(USB_ENABLE_IAP) || \
    defined(HAVE_BLUETOOTH)
    add_event(SYS_EVENT_OUTPUT_GONE, output_event);
    add_event(SYS_EVENT_OUTPUT_BACK, output_event);
#endif
}
