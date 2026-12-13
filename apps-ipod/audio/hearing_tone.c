/***************************************************************************
 * GNU General Public License (version 2+)
 * The hearing test's tones: a sine in one channel, the other silent, on
 * the mixer's beep channel, so they pass neither the DSP nor its
 * corrections. Every beep rises and falls over 30 ms on a raised cosine: a
 * beep that started at full level would click, and a click is heard well
 * below the tone's own threshold.
 * The frames are made in the mixer's callback, an interrupt, from a sine
 * table built once with fixed point; the table is read with linear
 * interpolation, which puts the distortion far below the quietest tone.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "pcm.h"
#include "pcm_mixer.h"
#ifdef HAVE_CS42L55
#include "audiohw.h"
#endif
#include "fixedpoint.h"
#include "hearing_tone.h"

#define TABLE_BITS  10
#define TABLE_SIZE  (1 << TABLE_BITS)
#define FRAMES      256

#define BEEP_MS     250
#define GAP_MS      250
#define PAUSE_MS    1000
#define BEEPS       3
#define RAMP_MS     30

static int16_t sine[TABLE_SIZE + 1];        /* one turn, s0.15 */
static bool table_made;
static int16_t frames[FRAMES * 2] __attribute__((aligned(4)));

static uint32_t phase, step;
static int amp;                 /* out of 32767 */
static int ear;
static int pos;                 /* in the cycle, frames */
static int beep_len, gap_len, cycle_len, ramp_len;
static uint32_t ramp_step;      /* a quarter turn over ramp_len frames */
static volatile bool stopping;
static int fade;                /* frames left of the stop's fade */

static void make_table(void)
{
    long c;

    for (int i = 0; i <= TABLE_SIZE; i++)
        /* fp_sincos takes a whole turn as 2^32 and gives s0.31 */
        sine[i] = fp_sincos((unsigned long)i << (32 - TABLE_BITS), &c) >> 16;
    table_made = true;
}

/* sin of a phase that is a whole turn at 2^32, s0.15 */
static inline int sine_at(uint32_t p)
{
    int i = p >> (32 - TABLE_BITS);
    int f = (p >> (16 - TABLE_BITS)) & 0xffff;
    return sine[i] + (((sine[i + 1] - sine[i]) * f) >> 16);
}

/* The rise over n of ramp_len frames, s0.15: sin^2 of a quarter turn */
static inline int rise(int n)
{
    int s = sine_at(n * ramp_step);
    return (s * s) >> 15;
}

/* The envelope at cycle position p, s0.15 */
static int envelope(int p)
{
    int k = p / (beep_len + gap_len);
    int in;

    if (k >= BEEPS)
        return 0;
    in = p - k * (beep_len + gap_len);
    if (in >= beep_len)
        return 0;
    if (in < ramp_len)
        return rise(in);
    if (in > beep_len - ramp_len)
        return rise(beep_len - in);
    return 32767;
}

static void get_more(const void **start, size_t *size)
{
    int16_t *d = frames;
    int n = FRAMES;

    if (stopping && fade <= 0)
    {
        *start = NULL;
        *size = 0;
        return;
    }
    while (n-- > 0)
    {
        int e = envelope(pos);
        if (stopping)
        {
            int f = fade > 0 ? rise(fade) : 0;
            if (f < e)
                e = f;
            if (fade > 0)
                fade--;
        }
        int v = (((sine_at(phase) * e) >> 15) * amp) >> 15;
        phase += step;
        if (++pos >= cycle_len)
            pos = 0;
        d[ear] = v;
        d[ear ^ 1] = 0;
        d += 2;
    }
    *start = frames;
    *size = sizeof frames;
}

void hearing_tone_start(int hz, int which_ear, int amplitude)
{
    uint32_t fs = mixer_get_frequency();
    const void *start;
    size_t size;
    static struct mixer_play_cbs cbs = { .get_more = get_more };

    mixer_channel_stop(PCM_MIXER_CHAN_BEEP);
    if (!table_made)
        make_table();

    phase = 0;
    step = fp_div(hz, fs, 32);
    amp = MAX(0, MIN(amplitude, 32767));
    ear = which_ear ? 1 : 0;
    pos = 0;
    beep_len = fs * BEEP_MS / 1000;
    gap_len = fs * GAP_MS / 1000;
    ramp_len = fs * RAMP_MS / 1000;
    ramp_step = (1u << 30) / ramp_len;
    cycle_len = BEEPS * (beep_len + gap_len) + fs * PAUSE_MS / 1000;
    fade = 0;
    stopping = false;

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

void hearing_tone_stop(void)
{
    if (mixer_channel_status(PCM_MIXER_CHAN_BEEP) == CHANNEL_STOPPED)
        return;
    fade = ramp_len;
    stopping = true;
}

bool hearing_tone_silent(void)
{
    return mixer_channel_status(PCM_MIXER_CHAN_BEEP) == CHANNEL_STOPPED;
}
