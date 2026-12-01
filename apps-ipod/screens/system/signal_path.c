/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Signal Path: the playing track's way from the file to the output, in
 * plain words, and whether it gets there bit for bit.
 *
 * Every line is read from state the playback chain already keeps: the DSP's
 * stages, the pre-gain, the output stage's dither, the mixer's rate and the
 * sink. Nothing is measured, and nothing runs while the screen is closed.
 *
 * Bit-perfect means the decoded samples reach the output's DAC unchanged.
 * Volume on the built-in socket is the audio chip's, after the samples, so
 * it does not count against it; neither does the volume of a USB DAC that
 * has its own control, nor a dock's or car's. With Dithering off the output
 * stage does not look at the low bits, so then it cannot be told.
 *
 * Parts: the rate and sink words; the list of changes, in chain order; the
 * screen.
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lang.h"
#include "audio.h"
#include "metadata.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "pcm_mixer.h"
#include "dsp_core.h"
#include "dsp_proc_entry.h"
#include "dsp_misc.h"
#include "pga.h"
#include "resample_halfband.h"
#include "room.h"                   /* ROOM_OFF */
#include "settings/settings.h"
#include "widgets/list.h"
#include "input/action.h"
#ifdef HAVE_USB_HOST_AUDIO
#include "usb_host_audio.h"
#endif
#ifdef IPOD_ACCESSORY_PROTOCOL
#include "iap/iap-core.h"   /* iap_docked */
#endif
#include "signal_path.h"

#define MAX_CHANGES 16

struct path
{
    const char *change[MAX_CHANGES];
    int changes;
    char rate[40];          /* the conversion line, when there is one */
    char samples[40];       /* the volume in the samples, when it is */
    const char *volume;
    bool unknown;           /* Dithering off: the low bits are not checked */
};

static void khz(char *buf, size_t size, unsigned long hz)
{
    if (hz % 1000)
        snprintf(buf, size, "%lu.%lu kHz", hz / 1000, hz % 1000 / 100);
    else
        snprintf(buf, size, "%lu kHz", hz / 1000);
}

static const char *sink_words(void)
{
    switch (pcm_current_sink())
    {
#ifdef USB_ENABLE_IAP
    case PCM_SINK_IAP:
        return "dock or car";
#endif
#ifdef HAVE_USB_HOST_AUDIO
    case PCM_SINK_USB_HOST:
        return "USB DAC";
#endif
    default:
#ifdef IPOD_ACCESSORY_PROTOCOL
        /* A serial dock takes the built-in output's line out */
        if (iap_docked())
            return "dock, line out";
#endif
        return "headphones";
    }
}

static void add(struct path *p, const char *what)
{
    if (p->changes < MAX_CHANGES)
        p->change[p->changes++] = what;
}

/* Where the volume is applied, and whether that changes the samples */
static void volume_words(struct path *p)
{
    switch (pcm_current_sink())
    {
#ifdef USB_ENABLE_IAP
    case PCM_SINK_IAP:
        p->volume = "Volume: on the dock or car";
        return;
#endif
#ifdef HAVE_USB_HOST_AUDIO
    case PCM_SINK_USB_HOST:
    {
        const struct usb_host_audio_status *a = usb_host_audio_get_status();
        p->volume = a->dac_volume ? "Volume: in the DAC"
                                  : "Volume: in the samples";
        if (a->sample_cb != 0)
        {
            snprintf(p->samples, sizeof p->samples,
                     "Volume, %d dB in the samples", a->sample_cb / 10);
            add(p, p->samples);
        }
        return;
    }
#endif
    default:
        p->volume = "Volume: in the audio chip";
        return;
    }
}

/* Enabled, and not skipped for the output that is playing */
static bool in_path(struct dsp_config *dsp, enum dsp_proc_ids id)
{
    return dsp_proc_enabled(dsp, id) &&
           !(dsp_proc_bypassed(dsp) & BIT_N(id));
}

/* Everything between the decoder and the output that alters the samples,
 * in the order the chain applies it */
static void collect(struct path *p)
{
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    char to[16];

    if (pga_gain_enabled(PGA_REPLAYGAIN))
        add(p, str(LANG_REPLAYGAIN));
    if (pga_gain_enabled(PGA_EQ_PRECUT))
        add(p, "Level lowered for the Equalizer");
    if (pga_gain_enabled(PGA_TONE_PRECUT))
        add(p, "Level lowered for Bass and Treble");

    if (dsp_proc_active(dsp, DSP_PROC_RESAMPLE))
    {
        khz(to, sizeof to, mixer_get_frequency());
        snprintf(p->rate, sizeof p->rate,
                 halfband_active(CODEC_IDX_AUDIO) ?
                     "Rate lowered to %s, filtered" : "Rate changed to %s",
                 to);
        add(p, p->rate);
    }

    if (in_path(dsp, DSP_PROC_CROSSFEED))
        add(p, str(LANG_CROSSFEED));
    /* Room stays active once used, passing the sound through when Off */
    if (global_settings.room != ROOM_OFF &&
        !(dsp_proc_bypassed(dsp) & BIT_N(DSP_PROC_ROOM)))
        add(p, str(LANG_ROOM));
    if (in_path(dsp, DSP_PROC_EQUALIZER))
        add(p, str(LANG_EQUALIZER));
    if (in_path(dsp, DSP_PROC_LOUDNESS))
        add(p, str(LANG_LOUDNESS));
    if (in_path(dsp, DSP_PROC_PBE))
        add(p, str(LANG_PBE));
    if (in_path(dsp, DSP_PROC_AFR))
        add(p, str(LANG_AFR));
    if (in_path(dsp, DSP_PROC_SURROUND))
        add(p, str(LANG_SURROUND));
    if (in_path(dsp, DSP_PROC_CHANNEL_MODE))
        add(p, global_settings.channel_config == SOUND_CHAN_CUSTOM ?
               str(LANG_STEREO_WIDTH) : str(LANG_CHANNEL_CONFIGURATION));
    if (in_path(dsp, DSP_PROC_COMPRESSOR))
        add(p, str(LANG_COMPRESSOR));

    if (dsp_dither_active())
        add(p, "Rounded to 16 bits, with dither");
    else if (dsp_dither_mode() == DITHER_OFF)
        p->unknown = true;

    /* The tone controls are the codec's own, so they reach only the
     * built-in socket */
    if (pcm_current_sink() == PCM_SINK_BUILTIN &&
        (global_settings.bass != 0 || global_settings.treble != 0))
        add(p, "Bass and Treble, in the chip");

    volume_words(p);
}

static int signal_path_callback(int action, struct gui_synclist *lists)
{
    struct mp3entry *id3 = audio_current_track();
    struct path p = { .changes = 0 };
    char hz[16];

    (void)lists;
    simplelist_reset_lines();

    if (!(audio_status() & AUDIO_STATUS_PLAY) || !id3)
    {
        simplelist_addline("Nothing is playing");
        simplelist_addline("Start a track to see its path");
    }
    else
    {
        collect(&p);

        khz(hz, sizeof hz, id3->frequency);
        simplelist_addline("Playing: %s at %s",
                           audio_formats[id3->codectype].label, hz);
        khz(hz, sizeof hz, mixer_get_frequency());
        simplelist_addline("Out: %s, %s, 16-bit", sink_words(), hz);

        if (p.changes)
            simplelist_addline("Bit-perfect: No");
        else if (p.unknown)
            simplelist_addline("Bit-perfect: cannot tell");
        else
            simplelist_addline("Bit-perfect: Yes");

        if (p.changes)
        {
            simplelist_addline("Changing the sound:");
            for (int i = 0; i < p.changes; i++)
                simplelist_addline("  %s", p.change[i]);
        }
        else if (p.unknown)
            simplelist_addline("Set Dithering to Auto to find out");
        else
            simplelist_addline("Reaches the %s unchanged",
                               pcm_current_sink() == PCM_SINK_BUILTIN ?
                               "audio chip" : sink_words());

        simplelist_addline("%s", p.volume);
    }

    if (action == ACTION_NONE)
        return ACTION_REDRAW;
    return action;
}

bool signal_path_screen(void)
{
    struct simplelist_info info;

    simplelist_info_init(&info, str(LANG_SIGNAL_PATH), 0, NULL);
    info.action_callback = signal_path_callback;
    info.scroll_all = true;
    /* A track change or a setting changed elsewhere shows within a second */
    info.timeout = HZ;
    return simplelist_show_list(&info);
}
