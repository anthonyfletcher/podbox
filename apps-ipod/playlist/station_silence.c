/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Stations skip empty air: a track whose music has ended but whose file goes
 * on -- the silence a CD rip keeps before a hidden track -- is played out to
 * its end at once, so the station moves to the next track.
 *
 * A tick task samples the level going out. Once a track has been heard, a
 * stretch of SILENT_SECS below SILENT_PEAK with more than LEFT_MS still to
 * come is empty air, and the track is sought to its end. That is a track
 * ending, not a skip: no click, the station does not refuse the track, and a
 * crossfade fades into the next as at any other end. Silence before any
 * sound, a quiet intro, is never taken for it.
 ****************************************************************************/

#include <stdbool.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "audio.h"
#include "metadata.h"
#include "pcm.h"
#include "pcm_mixer.h"
#include "system/appevents.h"
#include "system/volume.h"
#include "playlist/stations.h"
#include "playlist/station_silence.h"

/* A peak below this is silence: -60 dBFS in the file. A rip's tail is
 * digital zero or dither, far below; music held under it this long is not
 * music. */
#define SILENT_PEAK    33
#define SILENT_SECS    10
/* Nearer the end than this, the track's own gap is left to play out */
#define LEFT_MS        30000
#define SAMPLE_TICKS   (HZ / 4)
#define SILENT_SAMPLES (SILENT_SECS * HZ / SAMPLE_TICKS)

static volatile bool watching;     /* a station's track is playing */
/* The engine's own entry for the track playing: its elapsed and length are
 * read here unlocked, as audio_current_track() would lock */
static struct mp3entry *playing;
static bool heard;                 /* sound since the track began */
static int quiet_n;                /* samples in the quiet run */
static int countdown;

/* SILENT_PEAK as the mixer sees it. The level is read after the DSP, so
 * Loudness's and Hearing Correction's cuts lower it; left out, a quiet
 * passage played softly would read as silence. */
static unsigned long silent_peak(void)
{
    /* -0 to -5 dB in 256ths; each 6 dB more halves it */
    static const unsigned short step[6] = { 256, 228, 203, 181, 162, 144 };
    int db = MIN((volume_dsp_cut() + 5) / 10, 60);
    unsigned long peak = SILENT_PEAK * step[db % 6] >> (db / 6) >> 8;

    return MAX(peak, 1);
}

static void silence_tick(void)
{
    static struct pcm_peaks peaks;
    unsigned long peak;

    if (!watching || --countdown > 0)
        return;
    countdown = SAMPLE_TICKS;

    if (audio_status() != AUDIO_STATUS_PLAY
        || mixer_channel_status(PCM_MIXER_CHAN_PLAYBACK) != CHANNEL_PLAYING)
    {
        quiet_n = 0;
        return;
    }

    mixer_channel_calculate_peaks(PCM_MIXER_CHAN_PLAYBACK, &peaks);
    peak = MAX(peaks.left, peaks.right);
    if (peak >= silent_peak())
    {
        heard = true;
        quiet_n = 0;
        return;
    }
    if (!heard || ++quiet_n < SILENT_SAMPLES)
        return;

    /* a playlist started meanwhile, not the station's, is not sought */
    if (stations_playing() >= 0
        && playing->length > playing->elapsed + LEFT_MS)
        audio_ff_rewind(playing->length);
    /* Once a track: the next track change watches again */
    watching = false;
}

static void track_changed(unsigned short id, void *data)
{
    (void)id;
    watching = false;
    playing = ((struct track_event *)data)->id3;
    heard = false;
    quiet_n = 0;
    watching = stations_playing() >= 0;
}

/* The seek is to a time, so it must not be posted behind a skip, or it
 * lands on the track skipped to. audio_skip() sends this before posting. */
static void track_skipped(unsigned short id, void *data)
{
    (void)id;
    (void)data;
    station_silence_stop();
}

void station_silence_stop(void)
{
    watching = false;
}

void station_silence_init(void)
{
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, track_changed);
    add_event(PLAYBACK_EVENT_TRACK_SKIP, track_skipped);
    tick_add_task(silence_tick);
}
