/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Spectrum analyser bars for the skin. Runs a Goertzel filter bank over
 * recent PCM samples and exposes per-bar levels.
 ****************************************************************************/

/* Lightweight real-time spectrum band levels for the WPS %Sb tag.
 *
 * Modeled on apps/recorder/peakmeter.c's data flow (peek the live mixer
 * buffer, keep smoothed state, let the skin engine poll it), but computes
 * a handful of discrete frequency-band magnitudes via the Goertzel
 * algorithm instead of a single overall peak. Deliberately not a full FFT
 * (see apps/plugins/fft/fft.c, which needs a worker thread and CPU boost
 * to stay off the UI thread at 1024+-point transforms): Goertzel cost
 * scales with block size x band count, not transform size, so a handful
 * of bands stays cheap enough to run continuously on the UI thread the
 * same way peakmeter already does.
 */

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "config.h"
#include "kernel.h"
#include "pcm.h"
#include "pcm_mixer.h"
#include "fixedpoint.h"
#include "spectrum_meter.h"

/* Samples per channel analysed per update, and the longer window the two
 * lowest bands are read over. A window shorter than one cycle of the
 * frequency it is tuned to does not measure that frequency at all -- it
 * follows the fragment's envelope and rises on anything loud. One cycle of
 * 60Hz is 735 samples, so the bass bands need 1024 (23ms, 43Hz resolution)
 * where 400Hz and up are comfortable inside 256: at 256 a 150Hz tone drives
 * the 60Hz band to two thirds of its own band's deflection, at 1024 to a
 * tenth of that. */
#define SPECTRUM_BLOCK_SIZE 256
#define SPECTRUM_LOW_BLOCK  1024

/* How many entries of the band table below take the long window. */
#define SPECTRUM_LOW_BANDS  2

/* Band center frequencies, log-spaced ~60Hz-12kHz (bass to treble).
 * bar_to_band() picks evenly-spaced entries from this table when fewer
 * than SPECTRUM_MAX_BANDS bars are requested. The first SPECTRUM_LOW_BANDS
 * of them are the ones too low to resolve in a single block. */
const int spectrum_band_freq_hz[SPECTRUM_MAX_BANDS] =
{
    60, 150, 400, 1000, 2500, 4000, 7000, 12000
};

/* Each band's gain in Q8: sqrt(freq / 500Hz), doubled for the long-window
 * bands. A band reads one Goertzel bin, as wide in Hz at 12kHz as at 60Hz,
 * while music spreads its energy evenly per octave, so +3dB an octave levels
 * pink noise across the bars; a bin a quarter as wide holds half the
 * amplitude. Recompute it with the table above. */
static const short band_gain_q8[SPECTRUM_MAX_BANDS] =
{
    177, 280, 229, 362, 572, 724, 958, 1254
};

/* Smoothed 0-100 level per band, held apart for each channel (0 = left,
 * 1 = right). Both banks always run: a stereo display reads them apart,
 * and the mono one averages them. */
static int spectrum_level[2][SPECTRUM_MAX_BANDS];

/* One Goertzel coefficient per band, and the rate they were built for. */
static long band_coeff[SPECTRUM_MAX_BANDS];
static int  coeff_rate;

/* Instant attack, exponential release (divide the gap by 2^shift each
 * update) -- mirrors typical VU meter ballistics. */
#define SPECTRUM_RELEASE_SHIFT 3

/* The peak cap each band carries: its recent maximum, held for a moment and
 * then released downward, gathering speed the longer it falls.
 *
 * Kept in Q4 rather than whole levels because the fall is paced by the tick,
 * a hundred a second, and most of it is a fraction of a level per tick. In
 * whole levels the slowest fall the arithmetic can express is one a tick,
 * which crosses the full scale in a second flat and reads as a drop rather
 * than a float. Whole levels come back out at the getters. */
#define SPECTRUM_PEAK_HOLD      (HZ / 2)  /* ticks held at a new maximum */
#define SPECTRUM_PEAK_ACCEL     1         /* Q4 added to the fall each tick */
#define SPECTRUM_PEAK_FALL_MAX  16        /* Q4 a tick, about a level */

static int spectrum_peak[2][SPECTRUM_MAX_BANDS];      /* Q4 level */
static int spectrum_peak_hold[2][SPECTRUM_MAX_BANDS]; /* ticks left to hold */
static int spectrum_peak_fall[2][SPECTRUM_MAX_BANDS]; /* Q4 a tick */

/* Rough perceptual (log-like) compression range: ln(raw magnitude) below
 * SPECTRUM_LOG_MIN maps to level 0, above SPECTRUM_LOG_MAX maps to level
 * 100. Now that spectrum_goertzel_at() normalizes back to an amplitude-
 * comparable scale (0-32767ish), these are calibrated against that range:
 * ln(50)=~4 (near-silent noise floor) and ln(20000)=~10 (a hot but not
 * necessarily full-scale signal reaches 100, giving some headroom rather
 * than requiring literal 0dBFS). Starting-point constants pending
 * on-device tuning by ear/eye. */
#define SPECTRUM_LOG_MIN (4L << 16)
#define SPECTRUM_LOG_MAX (10L << 16)

/* The filter coefficient 2*cos(2*pi*freq_hz/samplerate) in Q29.
 *
 * Split out from the filter below because it costs more than the samples do:
 * a 64-bit divide and a 31-iteration CORDIC, about a thousand cycles on the
 * 5G's ARM7TDMI, against ten a sample. It depends only on the frequency and
 * the rate, so a caller with a fixed set of bands builds its table once when
 * the rate changes and hands the answer to spectrum_goertzel_at().
 *
 * The precision is load-bearing, so resist simplifying it back to a
 * coarser angle: cos() flattens out near 0 Hz, so a small error in the
 * coefficient is a large error in the frequency it actually tunes to.
 * At 60Hz a Q14 coefficient steps in jumps of ~40Hz, and fp14_cos()'s
 * whole degrees are worse still -- 1 degree is 122Hz here, which puts
 * the two lowest bands on the same coefficient and draws them identically.
 * Q29 rather than more because it is the highest that keeps 2*cos inside
 * 32 bits, so both operands of the inner multiply stay the width they
 * were at Q14 and only the product needs 64. */
long spectrum_goertzel_coeff(int freq_hz, int samplerate)
{
    unsigned long phase = (unsigned long)
                          (((uint64_t)freq_hz << 32) / samplerate);
    long cos_s31;

    /* fp_sincos() returns cos in s0.31, i.e. 2*cos already in Q30. */
    fp_sincos(phase, &cos_s31);

    return cos_s31 >> 1;
}

/* Goertzel magnitude at a precomputed coefficient, within 'count' samples
 * taken every 'stride' entries of 'samples'. The stride is what lets one
 * channel of an interleaved stereo buffer be filtered where it lies, with
 * no de-interleaving copy. */
int ICODE_ATTR spectrum_goertzel_at(const int16_t *samples, int count,
                                    int stride, long coeff_q29)
{
    long q1 = 0, q2 = 0;
    long long mag_sq;
    int i;

    for (i = 0; i < count; i++)
    {
        long q0 = (long)(((long long)coeff_q29 * q1) >> 29) - q2
                + samples[i * stride];
        q2 = q1;
        q1 = q0;
    }

    /* Q1/Q2 grow proportional to (count/2 * amplitude) for a tone at the
     * target frequency -- e.g. at count=256 a full-scale (32767) signal
     * pushes them to roughly 128x that. Divide that gain back out here, or
     * mag_sq saturates the clamp below at a small fraction of full scale and
     * every bar pegs at maximum instead of tracking loudness. */
    q1 /= (count / 2);
    q2 /= (count / 2);

    mag_sq = (long long)q1 * q1 + (long long)q2 * q2
           - (((long long)coeff_q29 * q1) >> 29) * q2;
    if (mag_sq < 0)
        mag_sq = 0; /* rounding can occasionally push this slightly negative */
    if (mag_sq > 0x7fffffffLL)
        mag_sq = 0x7fffffffLL;

    return (int)fp_sqrt((long)mag_sq, 0);
}

/* Maps a raw Goertzel magnitude to a 0-100 display level with a rough
 * log-like compression, so quiet passages still show visible movement
 * instead of just the loudest band lighting up. */
int spectrum_scale_to_level(int raw)
{
    long logval;
    int level;

    if (raw <= 0)
        return 0;
    /* raw can reach ~46000 for a loud on-frequency signal (see
     * spectrum_goertzel_at's mag_sq clamp); "raw << 16" must stay inside
     * signed 32-bit range for fp16_log's Q16 input. */
    if (raw > 32767)
        raw = 32767;

    logval = fp16_log(raw << 16);
    if (logval <= SPECTRUM_LOG_MIN)
        return 0;
    if (logval >= SPECTRUM_LOG_MAX)
        return 100;

    level = (int)(((logval - SPECTRUM_LOG_MIN) * 100)
                  / (SPECTRUM_LOG_MAX - SPECTRUM_LOG_MIN));
    return level;
}

/* Move one band toward `level`: the bar attacks instantly and releases
 * exponentially, the cap above it holds at each new maximum and then falls
 * faster the longer it has been falling. */
static void advance_band(int channel, int band, int level)
{
    int *peak = &spectrum_peak[channel][band];
    int shown_q4;

    if (level > spectrum_level[channel][band])
        spectrum_level[channel][band] = level; /* instant attack */
    else if (spectrum_level[channel][band] > level)
    {
        /* >> SPECTRUM_RELEASE_SHIFT truncates to 0 once the remaining
         * gap drops below 8, which would otherwise freeze the level a
         * few points short of the true (quieter) target forever.
         * Guarantee at least 1 unit of decay per update so it always
         * reaches the target. */
        int decay = (spectrum_level[channel][band] - level)
                    >> SPECTRUM_RELEASE_SHIFT;
        if (decay < 1)
            decay = 1;
        spectrum_level[channel][band] -= decay;
    }

    /* The cap chases the level the bar is *drawn* at, not the raw target it
     * is heading for. During a release those differ, and measuring against
     * the target would let the cap sink inside the bar it marks. */
    shown_q4 = spectrum_level[channel][band] << 4;

    if (shown_q4 >= *peak)
    {
        *peak = shown_q4;
        spectrum_peak_hold[channel][band] = SPECTRUM_PEAK_HOLD;
        spectrum_peak_fall[channel][band] = 0;
    }
    else if (spectrum_peak_hold[channel][band] > 0)
        spectrum_peak_hold[channel][band]--;
    else
    {
        int *fall = &spectrum_peak_fall[channel][band];

        if (*fall < SPECTRUM_PEAK_FALL_MAX)
            *fall += SPECTRUM_PEAK_ACCEL;
        *peak -= *fall;
        if (*peak < shown_q4)
            *peak = shown_q4;
    }
}

#ifdef USB_ENABLE_AUDIO
/* The USB sound card's audio, kept as it plays. Its buffers are one USB
 * packet each, a millisecond, far shorter than a block, so the mixer hands
 * each to this ring as it starts it -- in the PCM interrupt -- and a peek
 * reads the latest block out of it. */
static int16_t usb_tap[SPECTRUM_LOW_BLOCK * 2];
static int16_t usb_block[SPECTRUM_LOW_BLOCK * 2];
static volatile unsigned long usb_tap_frames;   /* written, in all */

static void usb_tap_buffer(const void *start, size_t size)
{
    const int16_t *src = start;
    unsigned long w = usb_tap_frames;

    for (size_t n = size / 4; n > 0; n--, w++)
    {
        int16_t *dst = &usb_tap[(w % SPECTRUM_LOW_BLOCK) * 2];
        dst[0] = *src++;
        dst[1] = *src++;
    }
    usb_tap_frames = w;
}

/* The latest frames the sound card played, oldest first, or NULL */
static const int16_t *usb_tap_peek(int *count)
{
    static const struct mixer_buffer_cbs cbs = { usb_tap_buffer, NULL };
    static bool hooked;
    static unsigned long last;

    if (!hooked)
    {
        mixer_channel_set_buffer_hook(PCM_MIXER_CHAN_USBAUDIO, &cbs);
        hooked = true;
    }
    if (mixer_channel_status(PCM_MIXER_CHAN_USBAUDIO) != CHANNEL_PLAYING)
        return NULL;

    unsigned long w = usb_tap_frames;
    if (w == last)
        return NULL;            /* nothing new since the last peek */
    last = w;

    int n = w < SPECTRUM_LOW_BLOCK ? (int)w : SPECTRUM_LOW_BLOCK;
    unsigned long r = w - n;
    for (int i = 0; i < n; i++, r++)
        memcpy(&usb_block[i * 2], &usb_tap[(r % SPECTRUM_LOW_BLOCK) * 2],
               2 * sizeof(int16_t));
    *count = n;
    return usb_block;
}
#endif /* USB_ENABLE_AUDIO */

void spectrum_meter_peek(void)
{
    int count;
    const int16_t *pcm = mixer_channel_get_buffer(PCM_MIXER_CHAN_PLAYBACK, &count);
    int samplerate = mixer_get_frequency();

#ifdef USB_ENABLE_AUDIO
    if (!pcm || count < SPECTRUM_BLOCK_SIZE)
    {
        const int16_t *usb = usb_tap_peek(&count);
        if (usb)
            pcm = usb;
    }
#endif
    int channel, band;
    bool low_ready;

    if (!pcm || count < SPECTRUM_BLOCK_SIZE || samplerate <= 0)
    {
        /* No audio to analyse: paused, stopped, or a tick with too little
         * fresh data. Fall toward silence at the release rate rather than
         * holding the last frame -- otherwise the bars stop dead at whatever
         * height the final block left them, and stay there. Playback resuming
         * is caught on the next tick by the instant attack, so a lull that
         * turns out to be momentary costs a unit or two of height. */
        for (channel = 0; channel < 2; channel++)
            for (band = 0; band < SPECTRUM_MAX_BANDS; band++)
                advance_band(channel, band, 0);
        return;
    }

    /* Both channels filter the same eight frequencies at the same rate, so
     * the coefficients are built once for the pair rather than per channel
     * inside the loop, where half of them would be a second identical set. */
    if (samplerate != coeff_rate)
    {
        for (band = 0; band < SPECTRUM_MAX_BANDS; band++)
            band_coeff[band] =
                spectrum_goertzel_coeff(spectrum_band_freq_hz[band],
                                        samplerate);
        coeff_rate = samplerate;
    }

    /* mixer_channel_get_buffer() hands back whatever is left of the chunk
     * being played, so 'count' differs every tick: a full chunk is 2048
     * frames and the peek lands at an arbitrary point inside it. The long
     * window is there about half the time, and the low bands hold their last
     * level on the ticks it is not. Reading them over a short window instead
     * is the envelope follower the long window exists to avoid, and
     * alternating between the two shows as jitter in the bars rather than as
     * anything in the music.
     *
     * Trap: retaining samples across peeks does not get round it. A peek
     * runs every tick while the play cursor advances 441 frames, so two
     * consecutive views are not adjacent audio -- stitching them leaves a
     * gap and a phase jump at every join, and no window length recovers a
     * frequency from that. */
    low_ready = (count >= SPECTRUM_LOW_BLOCK);

    /* 'count' is frames, so the buffer holds two interleaved int16 per frame
     * and channel N is every second sample starting at offset N. A mono
     * mixer would make this a 256-sample overread; the guard above counts on
     * mixer_channel_get_buffer() reporting stereo frames. */
    for (channel = 0; channel < 2; channel++)
    {
        for (band = 0; band < SPECTRUM_MAX_BANDS; band++)
        {
            int block = SPECTRUM_BLOCK_SIZE;
            int raw;

            if (band < SPECTRUM_LOW_BANDS)
            {
                if (!low_ready)
                    continue;
                block = SPECTRUM_LOW_BLOCK;
            }

            raw = spectrum_goertzel_at(pcm + channel, block, 2,
                                       band_coeff[band]);
            raw = (raw * band_gain_q8[band]) >> 8;

            advance_band(channel, band, spectrum_scale_to_level(raw));
        }
    }
}

/* Which band table entry display bar 'bar' of 'nbars' reads, or -1 when the
 * bar is out of range. Fewer bars than bands pick evenly-spaced entries. */
static int bar_to_band(int bar, int nbars)
{
    int band;

    if (nbars <= 0)
        return -1;
    if (nbars > SPECTRUM_MAX_BANDS)
        nbars = SPECTRUM_MAX_BANDS;
    if (bar < 0 || bar >= nbars)
        return -1;

    band = (bar * SPECTRUM_MAX_BANDS) / nbars;
    if (band >= SPECTRUM_MAX_BANDS)
        band = SPECTRUM_MAX_BANDS - 1;

    return band;
}

int spectrum_meter_get_bar(int bar, int nbars)
{
    int band = bar_to_band(bar, nbars);

    if (band < 0)
        return 0;

    return (spectrum_level[0][band] + spectrum_level[1][band]) / 2;
}

int spectrum_meter_get_bar_channel(int bar, int nbars, int channel)
{
    int band = bar_to_band(bar, nbars);

    if (band < 0 || channel < 0 || channel > 1)
        return 0;

    return spectrum_level[channel][band];
}

int spectrum_meter_get_peak(int bar, int nbars)
{
    int band = bar_to_band(bar, nbars);

    if (band < 0)
        return 0;

    /* Two Q4 banks averaged and brought back to whole levels in one step. */
    return (spectrum_peak[0][band] + spectrum_peak[1][band]) / 32;
}

int spectrum_meter_get_peak_channel(int bar, int nbars, int channel)
{
    int band = bar_to_band(bar, nbars);

    if (band < 0 || channel < 0 || channel > 1)
        return 0;

    return spectrum_peak[channel][band] >> 4;
}
