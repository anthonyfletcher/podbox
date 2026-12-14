/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Signal Path: the playing track's way from its source to the output, drawn
 * as a line with a node for each stage that changes the sound. The wheel
 * travels along it; the music flows along it as a small waveform.
 *
 * Every stage is read from state the playback chain already keeps: the DSP's
 * stages, the pre-gain, the output stage's dither, the mixer's rate and the
 * sink. Two things are measured, the playback level and the time each DSP
 * stage takes (dsp_cost.h), its share of the CPU shown on its card and its
 * ring; neither runs while the screen is closed.
 *
 * The line is drawn in the accent up to the first stage that changes the
 * samples, and thin and faint after it, so a bit-perfect path is accent end
 * to end. Volume on the built-in socket is the audio chip's, after the
 * samples, so it does not end it; neither does the volume of a USB DAC that
 * has its own control, nor a dock's or car's. With Dithering off the output
 * stage does not look at the low bits, so then it cannot be told: the line
 * after the source is dashed.
 *
 * The screen is info_cards.c's, with a card for each stage; this file
 * builds the path and draws what is its own: the line's weight and the
 * music flowing along it. The icons are two small RB12 files beside the
 * binary (apps-ipod/fonts/).
 *
 * Parts, in order:
 *   - the stages: what each node is, building the path, and each one's
 *     share of the CPU
 *   - the line, the music on it
 *   - the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "rbpaths.h"
#include "lcd.h"
#include "lang.h"
#include "audio.h"
#include "metadata.h"
#include "usb.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "pcm_mixer.h"
#ifdef IPOD_ACCESSORY_PROTOCOL
/* Ahead of the DSP's headers, which quiet the DEBUGF it brings */
#include "iap/iap-core.h"   /* iap_docked */
#endif
#include "dsp_core.h"
#include "dsp_proc_entry.h"
#include "dsp_misc.h"
#include "pga.h"
#include "dsp_cost.h"
#include "resample_halfband.h"
#include "room.h"                   /* ROOM_OFF */
#include "valve.h"                  /* VALVE_OFF */
#include "screens/settings/hearing_fit.h"  /* HEARING_* */
#include "settings/settings.h"
#include "screens/settings/eq_correction.h"
#include "screens/settings/hearing_correction.h"
#ifdef HAVE_USB_HOST_AUDIO
#include "usb_host_audio.h"
#endif
#ifdef USB_ENABLE_AUDIO
#include "usbstack/usb_audio.h"
#endif
#ifdef HAVE_BLUETOOTH
#include "bluetooth/bt.h"
#endif
#include "info_cards.h"
#include "signal_path.h"

/** the stages **/

/* Glyph order in the icon files, from 0x21 */
enum icon
{
    IC_FILE, IC_USB, IC_REPLAYGAIN, IC_LOWER, IC_RATE, IC_CROSSFEED,
    IC_ROOM, IC_EQ, IC_LOUDNESS, IC_PBE, IC_AFR, IC_SURROUND, IC_CHANNELS,
    IC_COMPRESSOR, IC_DITHER, IC_TONE, IC_HEADPHONES, IC_LINE_OUT,
    IC_SILENT, IC_VINYL, IC_VALVE, IC_BLUETOOTH, IC_HEARING,
    IC_COUNT
};

#define MAX_STAGES 20
#define DETAIL_LEN INFO_DETAIL_LEN

struct path
{
    struct info_card stage[MAX_STAGES];
    bool alters[MAX_STAGES];    /* changes the samples: bit-perfect ends here */
    signed char slot[MAX_STAGES];   /* its dsp_cost.h slot, or -1 */
    int count;
    int boundary;               /* the first stage that alters, or count */
    bool idle;                  /* nothing playing */
    bool unknown;               /* Dithering off: the low bits are unchecked */
    bool sound_card;            /* a computer plays through the player */
};

static void khz(char *buf, size_t size, unsigned long hz)
{
    if (hz % 1000)
        snprintf(buf, size, "%lu.%lu kHz", hz / 1000, hz % 1000 / 100);
    else
        snprintf(buf, size, "%lu kHz", hz / 1000);
}

static struct info_card *add(struct path *p, int icon, bool alters,
                             const char *name)
{
    int i = p->count < MAX_STAGES ? p->count++ : MAX_STAGES - 1;
    struct info_card *s = &p->stage[i];

    p->alters[i] = alters;
    p->slot[i] = -1;
    s->icon = icon;
    s->name = name;
    s->gauge = -1;
    s->gauge_base = 0;
    s->detail[0][0] = s->detail[1][0] = '\0';
    return s;
}

/* The DSP stage the card just added runs as, for its cost: the first card
 * of a stage only, as the pre-gain serves both ReplayGain and lowering */
static void runs_as(struct path *p, int slot)
{
    for (int i = 0; i < p->count - 1; i++)
        if (p->slot[i] == slot)
            return;
    p->slot[p->count - 1] = slot;
}

static bool sound_card_playing(void)
{
#ifdef USB_ENABLE_AUDIO
    return usb_audio_get_active() && usb_audio_get_playing();
#else
    return false;
#endif
}

/* Enabled, and not skipped for the output that is playing */
static bool in_path(struct dsp_config *dsp, enum dsp_proc_ids id)
{
    return dsp_proc_enabled(dsp, id) &&
           !(dsp_proc_bypassed(dsp) & BIT_N(id));
}

static const int crossfeed_names[] = {
    LANG_OFF, LANG_CROSSFEED_MEIER, LANG_CROSSFEED_CUSTOM,
    LANG_CROSSFEED_VIRTUAL
};
static const int room_names[] = {
    LANG_OFF, LANG_ROOM_SMALL, LANG_ROOM_MEDIUM, LANG_ROOM_LARGE
};
static const int vinyl_noise_names[] = {
    LANG_OFF, LANG_VINYL_NOISE_LIGHT, LANG_VINYL_NOISE_MEDIUM,
    LANG_VINYL_NOISE_HEAVY
};
static const int valve_names[] = {
    LANG_OFF, LANG_VALVE_SUBTLE, LANG_VALVE_WARM, LANG_VALVE_HOT
};
static const int valve_sag_names[] = {
    LANG_OFF, LANG_VINYL_NOISE_LIGHT, LANG_VINYL_NOISE_HEAVY
};
static const int channel_names[] = {
    LANG_CHANNEL_STEREO, LANG_CHANNEL_MONO, LANG_CHANNEL_CUSTOM,
    LANG_CHANNEL_LEFT, LANG_CHANNEL_RIGHT, LANG_CHANNEL_KARAOKE,
    LANG_CHANNEL_SWAP
};
static const int gain_names[] = {
    LANG_TRACK_GAIN, LANG_ALBUM_GAIN, LANG_SHUFFLE_GAIN
};

static const char *choice(const int *ids, int count, int value)
{
    return value >= 0 && value < count ? (const char *)str(ids[value]) : "";
}

/* The source: the file, the computer, or nothing */
static void add_source(struct path *p, unsigned long *rate)
{
    struct mp3entry *id3 = audio_current_track();
    struct info_card *s;
    char hz[16];

    if (p->sound_card)
    {
#ifdef USB_ENABLE_AUDIO
        *rate = usb_audio_get_playback_sampling_frequency();
#endif
        s = add(p, IC_USB, false, str(LANG_SIGNAL_PATH_COMPUTER));
        khz(hz, sizeof hz, *rate);
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_OVER_USB_16),
                 hz);
    }
    else if ((audio_status() & AUDIO_STATUS_PLAY) && id3)
    {
        *rate = id3->frequency;
        s = add(p, IC_FILE, false, str(LANG_SIGNAL_PATH_SOURCE));
        khz(hz, sizeof hz, *rate);
        snprintf(s->detail[0], DETAIL_LEN, "%s, %s",
                 audio_formats[id3->codectype].label, hz);
    }
    else
    {
        p->idle = true;
        s = add(p, IC_SILENT, false, str(LANG_SIGNAL_PATH_IDLE));
        strlcpy(s->detail[0], str(LANG_SIGNAL_PATH_START), DETAIL_LEN);
    }
}

/* Everything between the source and the output that alters the samples,
 * in the order the chain applies it */
static void add_changes(struct path *p, unsigned long rate)
{
    struct dsp_config *dsp = dsp_get_config(CODEC_IDX_AUDIO);
    struct info_card *s;
    char from[16], to[16];

    if (pga_gain_enabled(PGA_REPLAYGAIN))
    {
        s = add(p, IC_REPLAYGAIN, true, str(LANG_REPLAYGAIN));
        runs_as(p, DSP_PROC_PGA);
        strlcpy(s->detail[0], choice(gain_names, ARRAYLEN(gain_names),
                global_settings.replaygain_settings.type), DETAIL_LEN);
    }
    if (pga_gain_enabled(PGA_EQ_PRECUT))
    {
        strlcpy(add(p, IC_LOWER, true,
                    str(LANG_SIGNAL_PATH_LOWERED))->detail[0],
                str(LANG_SIGNAL_PATH_FOR_EQ), DETAIL_LEN);
        runs_as(p, DSP_PROC_PGA);
    }
    if (pga_gain_enabled(PGA_TONE_PRECUT))
    {
        strlcpy(add(p, IC_LOWER, true,
                    str(LANG_SIGNAL_PATH_LOWERED))->detail[0],
                str(LANG_SIGNAL_PATH_FOR_TONE), DETAIL_LEN);
        runs_as(p, DSP_PROC_PGA);
    }

    if (dsp_proc_active(dsp, DSP_PROC_RESAMPLE))
    {
        s = add(p, IC_RATE, true, str(LANG_SIGNAL_PATH_RATE));
        runs_as(p, DSP_PROC_RESAMPLE);
        khz(from, sizeof from, rate);
        khz(to, sizeof to, mixer_get_frequency());
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_RATE_TO),
                 from, to);
        if (halfband_active(CODEC_IDX_AUDIO))
            strlcpy(s->detail[1], str(LANG_SIGNAL_PATH_FILTERED), DETAIL_LEN);
    }

    /* Vinyl stays active once used, passing the sound through when off */
    if (global_settings.vinyl &&
        !(dsp_proc_bypassed(dsp) & BIT_N(DSP_PROC_VINYL)))
    {
        s = add(p, IC_VINYL, true, str(LANG_VINYL));
        runs_as(p, DSP_PROC_VINYL);
        snprintf(s->detail[0], DETAIL_LEN, "%s: %s", str(LANG_VINYL_NOISE),
                 choice(vinyl_noise_names, ARRAYLEN(vinyl_noise_names),
                        global_settings.vinyl_noise));
        if (global_settings.vinyl_wow)
            strlcpy(s->detail[1], str(LANG_VINYL_WOW), DETAIL_LEN);
    }
    if (in_path(dsp, DSP_PROC_CROSSFEED))
    {
        strlcpy(add(p, IC_CROSSFEED, true, str(LANG_CROSSFEED))->detail[0],
                choice(crossfeed_names, ARRAYLEN(crossfeed_names),
                       global_settings.crossfeed), DETAIL_LEN);
        runs_as(p, DSP_PROC_CROSSFEED);
    }
    /* Room stays active once used, passing the sound through when Off */
    if (global_settings.room != ROOM_OFF &&
        !(dsp_proc_bypassed(dsp) & BIT_N(DSP_PROC_ROOM)))
    {
        strlcpy(add(p, IC_ROOM, true, str(LANG_ROOM))->detail[0],
                choice(room_names, ARRAYLEN(room_names),
                       global_settings.room), DETAIL_LEN);
        runs_as(p, DSP_PROC_ROOM);
    }
    if (in_path(dsp, DSP_PROC_EQUALIZER))
    {
        /* With a correction, what it is and how many filters run: a fit
         * of it and the owner's bands is ten at most */
        s = add(p, IC_EQ, true, str(LANG_EQUALIZER));
        runs_as(p, DSP_PROC_EQUALIZER);
        if (eq_correction_name(s->detail[0], DETAIL_LEN))
            snprintf(s->detail[1], DETAIL_LEN, str(LANG_EQ_FILTERS_RUNNING),
                     eq_correction_running());
    }
    if (in_path(dsp, DSP_PROC_LOUDNESS))
    {
        add(p, IC_LOUDNESS, true, str(LANG_LOUDNESS));
        runs_as(p, DSP_PROC_LOUDNESS);
    }
    if (in_path(dsp, DSP_PROC_PBE))
    {
        add(p, IC_PBE, true, str(LANG_PBE));
        runs_as(p, DSP_PROC_PBE);
    }
    if (in_path(dsp, DSP_PROC_AFR))
    {
        add(p, IC_AFR, true, str(LANG_AFR));
        runs_as(p, DSP_PROC_AFR);
    }
    if (in_path(dsp, DSP_PROC_SURROUND))
    {
        add(p, IC_SURROUND, true, str(LANG_SURROUND));
        runs_as(p, DSP_PROC_SURROUND);
    }
    if (in_path(dsp, DSP_PROC_CHANNEL_MODE))
    {
        if (global_settings.channel_config == SOUND_CHAN_CUSTOM)
            snprintf(add(p, IC_CHANNELS, true,
                         str(LANG_STEREO_WIDTH))->detail[0],
                     DETAIL_LEN, "%d%%", global_settings.stereo_width);
        else
            strlcpy(add(p, IC_CHANNELS, true,
                        str(LANG_CHANNEL_CONFIGURATION))->detail[0],
                    choice(channel_names, ARRAYLEN(channel_names),
                           global_settings.channel_config), DETAIL_LEN);
        runs_as(p, DSP_PROC_CHANNEL_MODE);
    }
    /* Valve Amp stays active once used, passing the sound through when off */
    if (global_settings.valve_amp != VALVE_OFF &&
        !(dsp_proc_bypassed(dsp) & BIT_N(DSP_PROC_VALVE)))
    {
        s = add(p, IC_VALVE, true, str(LANG_VALVE_AMP));
        runs_as(p, DSP_PROC_VALVE);
        /* one line, leaving the second for the CPU share */
        const char *preset = choice(valve_names, ARRAYLEN(valve_names),
                                    global_settings.valve_amp);
        if (global_settings.valve_sag != VALVE_SAG_OFF)
            snprintf(s->detail[0], DETAIL_LEN, "%s, %s: %s", preset,
                     str(LANG_VALVE_SAG),
                     choice(valve_sag_names, ARRAYLEN(valve_sag_names),
                            global_settings.valve_sag));
        else
            strlcpy(s->detail[0], preset, DETAIL_LEN);
    }
    /* Folded into the EQ's fit per ear, it costs nothing of its own */
    bool folded = hearing_resting() && in_path(dsp, DSP_PROC_EQUALIZER);
    if (in_path(dsp, DSP_PROC_HEARING) || folded)
    {
        s = add(p, IC_HEARING, true, str(LANG_HEARING_CORRECTION));
        strlcpy(s->detail[0],
                str(global_settings.hearing_correction == HEARING_LIGHT ?
                        LANG_HEARING_LIGHT :
                    global_settings.hearing_correction == HEARING_STRONG ?
                        LANG_HEARING_STRONG : LANG_HEARING_MEDIUM),
                DETAIL_LEN);
        if (folded)
            strlcpy(s->detail[1], str(LANG_HEARING_IN_EQ), DETAIL_LEN);
        else
            runs_as(p, DSP_PROC_HEARING);
    }
    if (in_path(dsp, DSP_PROC_COMPRESSOR))
    {
        add(p, IC_COMPRESSOR, true, str(LANG_COMPRESSOR));
        runs_as(p, DSP_PROC_COMPRESSOR);
    }

    /* Whether the last block was dithered: paused, no block is, so the
     * answer from the last time one was is kept */
    static bool dithered;
    if (!(audio_status() & AUDIO_STATUS_PAUSE) || p->sound_card)
        dithered = dsp_dither_active();
    if (dithered)
    {
        strlcpy(add(p, IC_DITHER, true,
                    str(LANG_SIGNAL_PATH_DITHER))->detail[0],
                str(LANG_SIGNAL_PATH_ROUNDED), DETAIL_LEN);
        runs_as(p, DSP_COST_OUTPUT);
    }

#ifdef HAVE_USB_HOST_AUDIO
    if (pcm_current_sink() == PCM_SINK_USB_HOST)
    {
        const struct usb_host_audio_status *a = usb_host_audio_get_status();
        if (a->sample_cb != 0)
            snprintf(add(p, IC_LOWER, true, str(LANG_VOLUME))->detail[0],
                     DETAIL_LEN, str(LANG_SIGNAL_PATH_DB_IN_SAMPLES),
                     a->sample_cb / 10);
    }
#endif

    /* The tone controls are the codec's own, so they reach only the
     * built-in socket */
    if (pcm_current_sink() == PCM_SINK_BUILTIN &&
        (global_settings.bass != 0 || global_settings.treble != 0))
        strlcpy(add(p, IC_TONE, true, str(LANG_SIGNAL_PATH_TONE))->detail[0],
                str(LANG_SIGNAL_PATH_IN_CHIP), DETAIL_LEN);
}

/* The output, and where its volume is applied */
static void add_output(struct path *p)
{
    struct info_card *s;
    char hz[16];

    khz(hz, sizeof hz, mixer_get_frequency());
    switch (pcm_current_sink())
    {
#ifdef USB_ENABLE_IAP
    case PCM_SINK_IAP:
        s = add(p, IC_USB, false, str(LANG_SIGNAL_PATH_DOCK_OR_CAR));
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_OVER_USB), hz);
        strlcpy(s->detail[1], str(LANG_SIGNAL_PATH_VOL_DOCK), DETAIL_LEN);
        return;
#endif
#ifdef HAVE_USB_HOST_AUDIO
    case PCM_SINK_USB_HOST:
        s = add(p, IC_USB, false, str(LANG_SIGNAL_PATH_USB_DAC));
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_16_BIT), hz);
        strlcpy(s->detail[1], str(usb_host_audio_get_status()->dac_volume ?
                                  LANG_SIGNAL_PATH_VOL_DAC :
                                  LANG_SIGNAL_PATH_VOL_SAMPLES), DETAIL_LEN);
        return;
#endif
#ifdef HAVE_BLUETOOTH
    case PCM_SINK_BLUETOOTH:
        s = add(p, IC_BLUETOOTH, false, str(LANG_SIGNAL_PATH_BLUETOOTH));
        snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_CODEC_RATE),
                 bt_codec_name(), hz);
        strlcpy(s->detail[1], str(bt_volume_on_device() ?
                                  LANG_SIGNAL_PATH_VOL_BLUETOOTH :
                                  LANG_SIGNAL_PATH_VOL_SAMPLES), DETAIL_LEN);
        return;
#endif
    default:
        break;
    }

#ifdef IPOD_ACCESSORY_PROTOCOL
    /* A serial dock takes the built-in output's line out */
    if (iap_docked())
        s = add(p, IC_LINE_OUT, false, str(LANG_SIGNAL_PATH_DOCK_LINE_OUT));
    else
#endif
        s = add(p, IC_HEADPHONES, false, str(LANG_SIGNAL_PATH_HEADPHONES));

    if (p->idle)
    {
        strlcpy(s->detail[0], str(LANG_SIGNAL_PATH_VOL_CHIP), DETAIL_LEN);
        return;
    }
    snprintf(s->detail[0], DETAIL_LEN, str(LANG_SIGNAL_PATH_16_BIT), hz);
#ifdef USB_ENABLE_AUDIO
    if (p->sound_card && usb_audio_get_muted())
    {
        s->icon = IC_SILENT;
        strlcpy(s->detail[1], str(LANG_SIGNAL_PATH_MUTED), DETAIL_LEN);
        return;
    }
#endif
    strlcpy(s->detail[1], str(p->sound_card ? LANG_SIGNAL_PATH_VOL_COMPUTER
                                            : LANG_SIGNAL_PATH_VOL_CHIP),
            DETAIL_LEN);
}

/* Each stage's share of the CPU since the last sample, of 256, kept
 * between collects closer together than COST_MIN_USEC: Select collects at
 * once */
#define COST_MIN_USEC   250000

static struct
{
    bool sampled;
    unsigned long at, usec[DSP_COST_SLOTS];
    short share[DSP_COST_SLOTS];
} cost;

static void sample_costs(void)
{
    unsigned long now = dsp_cost_now(), span = now - cost.at;

    if (cost.sampled && span < COST_MIN_USEC)
        return;
    for (int i = 0; i < DSP_COST_SLOTS; i++)
    {
        unsigned long u = dsp_cost_usec(i);
        if (cost.sampled)
            cost.share[i] = (short)MIN(256ULL,
                (unsigned long long)(u - cost.usec[i]) * 256 / span);
        cost.usec[i] = u;
    }
    cost.at = now;
    cost.sampled = true;
}

/* On each stage's ring, and in the first of its detail lines left free */
static void show_costs(struct path *p)
{
    if (p->idle)
        return;
    bool first = !cost.sampled;
    sample_costs();
    if (first)
        return;
    for (int i = 0; i < p->count; i++)
    {
        struct info_card *s = &p->stage[i];
        int share = p->slot[i] >= 0 ? cost.share[(int)p->slot[i]] : -1;

        if (share < 0)
            continue;
        s->gauge = share;
        for (int j = 0; j < 2; j++)
            if (!s->detail[j][0])
            {
                snprintf(s->detail[j], DETAIL_LEN,
                         str(LANG_SIGNAL_PATH_CPU_SHARE),
                         (share * 100 + 128) / 256);
                break;
            }
    }
}

static void collect(struct path *p)
{
    unsigned long rate = 0;

    p->count = 0;
    p->idle = false;
    p->sound_card = sound_card_playing();

    add_source(p, &rate);
    if (!p->idle)
        add_changes(p, rate);
    add_output(p);

    p->boundary = p->count;
    for (int i = 0; i < p->count; i++)
        if (p->alters[i])
        {
            p->boundary = i;
            break;
        }
    p->unknown = !p->idle && p->boundary == p->count &&
                 dsp_dither_mode() == DITHER_OFF;
    show_costs(p);
}

/** the line, the music on it **/

#if LCD_HEIGHT >= 240
#define THICK       3           /* the line up to the first change */
#define BAR_STEP    4           /* the waveform's bars */
#define BAR_W       2
#define BAR_AMP     22
#define ICON_PATH   ROCKBOX_DIR "/fonts/33-signal-path.fnt"
#elif LCD_HEIGHT >= 176
#define THICK       3
#define BAR_STEP    3
#define BAR_W       2
#define BAR_AMP     16
#define ICON_PATH   ROCKBOX_DIR "/fonts/33-signal-path.fnt"
#else
#define THICK       2
#define BAR_STEP    2
#define BAR_W       1
#define BAR_AMP     11
#define ICON_PATH   ROCKBOX_DIR "/fonts/20-signal-path.fnt"
#endif
#define SLOTS       (LCD_WIDTH / BAR_STEP + 1)
#define FLOW_TICKS  (HZ / 20)           /* one bar slot per 50 ms */

static struct path path;
static unsigned char level[SLOTS];  /* the waveform, newest at the left */

/* Before the first stage that alters, on a path that can be told */
static bool untouched(int i)
{
    return !path.idle && !path.unknown && i < path.boundary;
}

static unsigned stage_colour(int i)
{
    return untouched(i) ? info_colours.accent : info_colours.faint;
}

/* Heavy up to the first stage that alters, thin after it; dashed when it
 * cannot be told */
static void overview_line(int x0, int x1)
{
    const struct path *p = &path;
    int n = p->count;
    int bx = n > 1 ? x0 + (x1 - x0) * MIN(p->boundary, n - 1) / (n - 1) : x0;

    if (p->idle || p->unknown)
    {
        lcd_set_foreground(info_colours.faint);
        info_cards_dashed(x0, x1, INFO_OV_Y, 3);
        return;
    }
    lcd_set_foreground(info_colours.accent);
    lcd_fillrect(x0, INFO_OV_Y - 1, (p->boundary >= n ? x1 : bx) - x0, 2);
    if (p->boundary < n)
    {
        lcd_set_foreground(info_colours.faint);
        lcd_hline(bx, x1, INFO_OV_Y);
    }
}

/* The line as the overview's, and the music flowing along it */
static void timeline(int src, int out)
{
    const struct path *p = &path;
    int n = p->count;
    int bnd = p->boundary < n ? info_cards_x(p->boundary) : out + LCD_WIDTH;
#ifdef HAVE_LCD_SHADOW_GREY
    unsigned bar_on = info_colours.dim;
#else
    unsigned bar_on = info_colours.accent;
#endif

    if (p->idle || p->unknown)
    {
        lcd_set_foreground(info_colours.faint);
        info_cards_dashed(src, out, INFO_LINE_Y, LCD_HEIGHT >= 176 ? 6 : 3);
    }
    else
    {
        lcd_set_foreground(info_colours.accent);
        lcd_fillrect(src, INFO_LINE_Y - THICK / 2, MIN(bnd, out) - src,
                     THICK);
        if (p->boundary < n)
        {
            lcd_set_foreground(info_colours.faint);
            lcd_hline(bnd, out, INFO_LINE_Y);
        }
    }

    if (!p->idle)
        for (int k = 0; k < SLOTS; k++)
        {
            int x = k * BAR_STEP, a = MAX(1, level[k]);
            if (x < src || x > out)
                continue;
            lcd_set_foreground(x < bnd && !p->unknown ? bar_on
                                                      : info_colours.faint);
            lcd_fillrect(x, INFO_LINE_Y - a, BAR_W, 2 * a + 1);
        }
}

static struct
{
    long flow_at;               /* the last slot's time */
    int hi, lo;                 /* the music's recent loudest and quietest */
    bool boosted;
} mo;

/* The playback level as a bar's half-height. The bars span the music's
 * range over the last few seconds rather than full scale, so the beat shows
 * in music mastered loud; a steady tone is a low, flat band. */
static int sample_level(bool sound_card)
{
    struct pcm_peaks peaks = { 0, 0, 0, 0 };
    enum pcm_mixer_channel ch = PCM_MIXER_CHAN_PLAYBACK;
    int s, range;

#ifdef USB_ENABLE_AUDIO
    if (sound_card)
        ch = PCM_MIXER_CHAN_USBAUDIO;
#else
    (void)sound_card;
#endif
    mixer_channel_calculate_peaks(ch, &peaks);
    /* The square root, in sixteenths: 0 to 2896 */
    s = 16 * info_cards_isqrt(MIN(32767u, MAX(peaks.left, peaks.right)));

    /* Each edge jumps out to a new extreme and creeps back in about 1.6 s */
    if (!mo.hi)
        mo.lo = s;
    if (s > mo.hi)
        mo.hi = s;
    else
        mo.hi -= (mo.hi - s) / 32;
    if (s < mo.lo)
        mo.lo = s;
    else
        mo.lo += (s - mo.lo) / 32;

    if (s < 16 * 8)             /* below -54 dB: silence */
        return 0;
    range = MAX(mo.hi - mo.lo, 16 * 24);
    return BAR_AMP * (4 * range + 12 * (s - mo.lo)) / (16 * range);
}

/* Each pass: the music moves on a slot every FLOW_TICKS while it plays */
static int frame(void)
{
    long now = current_tick;
    bool flowing = path.sound_card ||
                   (!path.idle && !(audio_status() & AUDIO_STATUS_PAUSE));

    if (path.idle)
        memset(level, 0, sizeof level);

#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    /* Unboosted, the 6G draws at a quarter of its clock */
    if (flowing != mo.boosted)
    {
        cpu_boost(flowing);
        mo.boosted = flowing;
    }
#endif

    if (!flowing)
    {
        mo.flow_at = now;
        return 0;
    }
    /* After a pause or a stall, one slot rather than a burst */
    if (now - mo.flow_at > 4 * FLOW_TICKS)
        mo.flow_at = now - FLOW_TICKS;
    while (now - mo.flow_at >= FLOW_TICKS)
    {
        memmove(level + 1, level, SLOTS - 1);
        level[0] = sample_level(path.sound_card);
        mo.flow_at += FLOW_TICKS;
    }
    return FLOW_TICKS;
}

static void leave(void)
{
    dsp_cost_count(false);
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    if (mo.boosted)
        cpu_boost(false);
#endif
    mo.boosted = false;
}

/** the screen **/

static struct info_cards screen;

static void collect_cards(void)
{
    collect(&path);
    screen.count = path.count;
}

bool signal_path_screen(void)
{
    memset(level, 0, sizeof level);
    memset(&mo, 0, sizeof mo);
    mo.flow_at = current_tick;
    memset(&cost, 0, sizeof cost);
    dsp_cost_count(true);

    screen = (struct info_cards){
        .icon_file = ICON_PATH, .icon_count = IC_COUNT,
        .card = path.stage,
        .collect = collect_cards, .line = timeline,
        .overview = overview_line, .colour = stage_colour,
        .frame = frame, .leave = leave,
    };
    return info_cards_screen(&screen);
}
