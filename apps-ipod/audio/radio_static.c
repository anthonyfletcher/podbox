/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The tuner's static: noise between stations, on the mixer's beep channel,
 * so it plays while the music is paused and passes none of the DSP.
 *
 * Made in the mixer's callback, an interrupt: a linear congruential source,
 * softened by a one-pole low-pass so it hisses like a radio rather than
 * fizzing, with an occasional crackle. The level glides to where the tuner
 * sets it over about 50 ms, so the needle moving never clicks. The channel
 * runs only while the level is above 0: a silent one would still count as
 * sound playing, which keeps the codec up and the player from sleeping.
 *
 * The Clicker's click is mixed in here while the static runs: a beep of its
 * own would take the channel, and the static would restart from silence
 * after each one.
 ****************************************************************************/

#include "config.h"
#include "system.h"
#include "pcm.h"
#include "pcm_mixer.h"
#include "fixedpoint.h"
#ifdef HAVE_CS42L55
#include "audiohw.h"
#endif
#include "radio_static.h"
#ifdef HAVE_IDLE_SLEEP
#include "idle_sleep.h"
#endif

#define FRAMES      256
#define FULL        6000          /* the loudest it gets, out of 32767 */

static int16_t frames[FRAMES * 2] __attribute__((aligned(4)));
static uint32_t seed = 22222;
static int lp;                    /* the low-pass's state */
static int level;                 /* now, out of 32767 */
static volatile int target;
static int glide;                 /* per frame */
static volatile bool stopping;
static bool open;                 /* between radio_static_start() and _stop() */
static bool ours;                 /* the channel is the static's */

/* The click being mixed in: a square wave, set under pcm_play_lock() */
static uint32_t click_phase, click_step;
static int click_amp, click_count;

static void get_more(const void **start, size_t *size)
{
    int16_t *d = frames;
    int n = FRAMES;

    if (stopping && level == 0 && click_count <= 0)
    {
        ours = false;
        *start = NULL;
        *size = 0;
        return;
    }
    while (n-- > 0)
    {
        int want = stopping ? 0 : target;
        int v;

        if (level < want)
            level = MIN(level + glide, want);
        else if (level > want)
            level = MAX(level - glide, want);

        seed = seed * 1664525u + 1013904223u;
        v = (int16_t)(seed >> 16);
        /* A crackle about every few hundred milliseconds */
        if ((seed & 0x3fff) == 0)
            v *= 4;
        lp += (v - lp) >> 2;
        v = (MAX(-32767, MIN(32767, lp)) * level) >> 15;
        if (click_count > 0)
        {
            click_count--;
            click_phase += click_step;
            v += (click_phase & 0x80000000u) ? -click_amp : click_amp;
            v = MAX(-32767, MIN(32767, v));
        }
        d[0] = d[1] = (int16_t)v;
        d += 2;
    }
    *start = frames;
    *size = sizeof frames;
}

static void channel_start(void)
{
    static struct mixer_play_cbs cbs = { .get_more = get_more };
    const void *start;
    size_t size;
    bool playing;

    /* Still fading out, it glides back up from where it is: a restart from
     * 0 would click */
    pcm_play_lock();
    playing = ours
              && mixer_channel_status(PCM_MIXER_CHAN_BEEP) != CHANNEL_STOPPED
              && (!stopping || level > 0);
    if (playing)
        stopping = false;
    pcm_play_unlock();
    if (playing)
        return;
    mixer_channel_stop(PCM_MIXER_CHAN_BEEP);
    glide = MAX(1, FULL / (int)(mixer_get_frequency() / 20));
    level = 0;
    stopping = false;
    click_count = 0;
    ours = true;
    get_more(&start, &size);
    mixer_channel_set_amplitude(PCM_MIXER_CHAN_BEEP, MIX_AMP_UNITY);
    mixer_channel_play_data(PCM_MIXER_CHAN_BEEP, &cbs, start, size);
#ifdef HAVE_CS42L55
    /* As beep_play(): the codec is powered down while playback is stopped,
     * and comes up only with MCLK running, so after the channel starts */
    if (mixer_channel_status(PCM_MIXER_CHAN_PLAYBACK) == CHANNEL_STOPPED)
        audiohw_idle_powerup();
#endif
}

/* fades out, and stops at 0 */
static void channel_stop(void)
{
    if (mixer_channel_status(PCM_MIXER_CHAN_BEEP) != CHANNEL_STOPPED)
        stopping = true;
}

void radio_static_start(void)
{
    open = true;
#ifdef HAVE_IDLE_SLEEP
    /* the tuner fades it out once asleep */
    idle_sleep_set_quiet_sound(true);
#endif
    if (target > 0)
        channel_start();
}

void radio_static_level(int permille)
{
    target = FULL * MAX(0, MIN(permille, 1000)) / 1000;
    if (!open)
        return;
    if (target == 0)
        channel_stop();
    else if (stopping
             || mixer_channel_status(PCM_MIXER_CHAN_BEEP) == CHANNEL_STOPPED)
        channel_start();
}

bool radio_static_beep(unsigned int frequency, unsigned int duration,
                       unsigned int amplitude)
{
    uint32_t fs = mixer_get_frequency();
    bool mixed;

    pcm_play_lock();
    mixed = ours
            && mixer_channel_status(PCM_MIXER_CHAN_BEEP) != CHANNEL_STOPPED;
    if (mixed)
    {
        click_phase = 0;
        click_step = fp_div(frequency, fs, 32);
        click_amp = MIN(amplitude, INT16_MAX);
        click_count = frequency ? (int)(fs / 1000 * duration) : 0;
    }
    pcm_play_unlock();
    return mixed;
}

void radio_static_stop(void)
{
    open = false;
#ifdef HAVE_IDLE_SLEEP
    idle_sleep_set_quiet_sound(false);
#endif
    channel_stop();
}
