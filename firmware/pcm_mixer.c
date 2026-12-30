/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2011 by Michael Sevakis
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
#include "config.h"
#include "system.h"
#include "general.h"
#include "kernel.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "pcm_mixer.h"
#include "events.h"
#include "pcm_sampr.h"
#include "dac_standby.h"

/* Channels use standard-style PCM callback interface but a latency of one
   frame by double-buffering is introduced in order to facilitate mixing and
   keep the hardware fed. There must be sufficient time to perform operations
   before the last samples are sent to the codec and so things are done in
   parallel (as much as possible) with sending-out data. */

static unsigned int mix_frame_size = MIX_FRAME_SAMPLES*4;

/* Define this to nonzero to add a marker pulse at each frame start */
#define FRAME_BOUNDARY_MARKERS 0

/* Descriptor for each channel */
struct mixer_channel
{
    const void *start;                      /* Buffer pointer */
    size_t size;                            /* Bytes remaining */
    size_t last_size;                       /* Size of consumed data in prev. cycle */
    const struct mixer_play_cbs* play_cbs;  /* Registered callbacks */
    enum channel_status status;             /* Playback status */
    uint32_t amplitude;                     /* Amp. factor: 0x0000 = mute, 0x10000 = unity */
    uint32_t written_amp;                   /* What the last samples were written with */
    const struct mixer_buffer_cbs* buf_cbs; /* Callback for new buffer */
};

#if (defined(HW_HAVE_192) || defined(HW_HAVE_176))
#define FRAME_SIZE_MULT  4
#elif (defined(HW_HAVE_96) || defined(HW_HAVE_88))
#define FRAME_SIZE_MULT  2
#else
#define FRAME_SIZE_MULT  1
#endif

#define MAX_MIX_FRAME_SAMPLES  (MIX_FRAME_SAMPLES * FRAME_SIZE_MULT)

/* Because of the double-buffering, playback is always from here, otherwise a
   mechanism for the channel callbacks not to free buffers too early would be
   needed (if we _really_ want it and it's worth it, we _can_ do that ;-) ) */
static uint32_t downmix_buf[2][MAX_MIX_FRAME_SAMPLES] DOWNMIX_BUF_IBSS MEM_ALIGN_ATTR;
static int downmix_index = 0;   /* Which downmix_buf? */
static size_t next_size = 0;    /* Size of buffer to play next time */

/* Descriptors for all available channels */
static struct mixer_channel channels[PCM_MIXER_NUM_CHANNELS] IBSS_ATTR;

/* Packed pointer array of all playing (active) channels in "channels" array */
static struct mixer_channel * active_channels[PCM_MIXER_NUM_CHANNELS+1] IBSS_ATTR;

/* Number of silence frames to play after all data has played */
static unsigned int idle_counter = 0;

/* DSD to a DAC: the sink and rate the playback channel's samples are DSD
 * for, passthrough_rate 0 for none. See mixer_set_passthrough(). */
static enum pcm_sink_ids passthrough_sink;
static unsigned long passthrough_rate;
/* Whether the frame prepared last holds DSD */
static bool frame_dsd;
#define DSD_SILENCE 0x69

#ifdef CONFIG_SAMPR_TYPES
#define SAMPR_NUM(sampr) (sampr & ~SAMPR_TYPE_MASK)
#else
#define SAMPR_NUM(sampr) (sampr)
#endif

static inline unsigned int max_idle_frames(void)
{
    return SAMPR_NUM(pcm_get_frequency()) * 3 / (mix_frame_size / 4);
}

/** Mixing routines, CPU optmized **/
#include "asm/pcm-mixer.c"

/* A change of amplitude from one sample to the next is a step in the signal,
   heard as a click unless it's silent, and a fade would be a row of those. So
   the change is spread over the samples being written. Out of line and not
   in IRAM: it runs only while an amplitude changes, and the 5G's IRAM has no
   room for it, inlined into the callback or not. */
#define AMP_RAMP_BYTES (16*4)

static void NO_INLINE write_samples_ramp(void *out, const void *src,
                                         int32_t from, int32_t to, size_t size)
{
    int steps = size / AMP_RAMP_BYTES;

    if (steps > 1)
    {
        const int32_t delta = (to - from) / steps;

        while (--steps > 0)
        {
            from += delta;
            write_samples(out, src, from, AMP_RAMP_BYTES);
            out += AMP_RAMP_BYTES;
            src += AMP_RAMP_BYTES;
            size -= AMP_RAMP_BYTES;
        }
    }

    write_samples(out, src, to, size);
}

/** Private generic routines **/

static void channel_stopped(struct mixer_channel *chan);
static inline void chan_call_buffer_hook(struct mixer_channel *chan);

/* Moves chan on by up to size bytes, writing them to out at unity unless
   out is NULL; the bytes taken. A channel that runs dry is stopped. */
static size_t passthrough_take(struct mixer_channel *chan, void *out,
                               size_t size)
{
    size_t taken = 0;

    while (taken < size)
    {
        size_t n;

        chan->start += chan->last_size;
        chan->size -= chan->last_size;
        chan->last_size = 0;
        if (chan->size == 0)
        {
            if (chan->play_cbs && chan->play_cbs->get_more)
            {
                chan->play_cbs->get_more(&chan->start, &chan->size);
                ALIGN_AUDIOBUF(chan->start, chan->size);
            }
            if (!(chan->start && chan->size))
            {
                channel_stopped(chan);
                break;
            }
            chan_call_buffer_hook(chan);
        }
        n = MIN(chan->size, size - taken);
        if (out)
            write_samples(out + taken, chan->start, MIX_AMP_UNITY, n);
        chan->last_size = n;
        chan->written_amp = chan->amplitude;
        taken += n;
    }
    return taken;
}

/* DSD to a DAC, out of line and not in IRAM like the ramp above. While the
   playback channel carries DSD for the sink playing, or plays at all with
   passthrough set, this fills the frame instead of the mix: the playback
   channel alone, at unity, or as zeros where the sink or rate are no longer
   the ones it was for. The other channels are used up unheard at the same
   pace, so a voice prompt still ends -- nothing is mixed with DSD, nor sent
   as DSD in its place. Padding is DSD silence. False, having done nothing,
   otherwise. */
static bool NO_INLINE passthrough_fill(void *mixptr)
{
    struct mixer_channel *chan = &channels[PCM_MIXER_CHAN_PLAYBACK];
    const bool dsd = mixer_passthrough_on();
    size_t n = 0;

    if (!dsd && chan->status != CHANNEL_PLAYING)
        return false;
    for (struct mixer_channel **p = active_channels; *p; )
    {
        struct mixer_channel *c = *p;

        if (c != chan)
            passthrough_take(c, NULL, mix_frame_size);
        if (*p == c)                    /* still active: not stopped above */
            p++;
    }

    if (chan->status == CHANNEL_PLAYING)
    {
        n = passthrough_take(chan, mixptr, mix_frame_size);
        if (!dsd)
            memset(mixptr, 0, n);
        frame_dsd = dsd;
        next_size = n;
    }

    if (n < mix_frame_size && idle_counter++ < max_idle_frames())
    {
        if (idle_counter <= 3)
        {
            memset(mixptr + n, dsd ? DSD_SILENCE : 0, mix_frame_size - n);
            frame_dsd = dsd;
        }
        next_size = mix_frame_size;
    }
    return true;
}

/* Mark channel active to mix its data */
static void mixer_activate_channel(struct mixer_channel *chan)
{
    void **elem = find_array_ptr((void **)active_channels, chan);

    if (!*elem)
    {
        idle_counter = 0;
        *elem = chan;
    }
}

/* Stop channel from mixing */
static void mixer_deactivate_channel(struct mixer_channel *chan)
{
    remove_array_ptr((void **)active_channels, chan);
}

/* Deactivate channel and change it to stopped state */
static void channel_stopped(struct mixer_channel *chan)
{
    mixer_deactivate_channel(chan);
    chan->size = 0;
    chan->start = NULL;
    chan->status = CHANNEL_STOPPED;
}

/* Main PCM callback - sends the current prepared frame to play */
static void mixer_pcm_callback(const void **addr, size_t *size)
{
    /* A frame mixed as DSD before a sink switch goes out as silence on the
     * new sink */
    if (UNLIKELY(frame_dsd) && pcm_current_sink() != passthrough_sink)
        memset(downmix_buf[downmix_index], 0, next_size);
    *addr = downmix_buf[downmix_index];
    *size = next_size;
}

static inline void chan_call_buffer_hook(struct mixer_channel *chan)
{
    if (UNLIKELY(chan->buf_cbs && chan->buf_cbs->next_buffer))
        chan->buf_cbs->next_buffer(chan->start, chan->size);
}

/* Buffering callback - calls sub-callbacks and mixes the data for next
   buffer to be sent from mixer_pcm_callback() */
static enum pcm_dma_status MIXER_CALLBACK_ICODE
mixer_buffer_callback(enum pcm_dma_status status)
{
    if (status != PCM_DMAST_STARTED)
        return status;

    downmix_index ^= 1; /* Next buffer */

    void *mixptr = downmix_buf[downmix_index];
    size_t mixsize = mix_frame_size;
    struct mixer_channel **chan_p;

    next_size = 0;
    frame_dsd = false;

    if (UNLIKELY(passthrough_rate) && passthrough_fill(mixptr))
        goto frame_done;

    /* "Loop" back here if one round wasn't enough to fill a frame */
fill_frame:
    chan_p = active_channels;

    while (*chan_p)
    {
        /* Find the active channel with the least data remaining and call any
           callbacks for channels that ran out - stopping whichever report
           "no more" */
        struct mixer_channel *chan = *chan_p;
        chan->start += chan->last_size;
        chan->size -= chan->last_size;

        if (chan->size == 0)
        {
            if (chan->play_cbs && chan->play_cbs->get_more)
            {
                chan->play_cbs->get_more(&chan->start, &chan->size);
                ALIGN_AUDIOBUF(chan->start, chan->size);
            }

            if (!(chan->start && chan->size))
            {
                /* Channel is stopping */
                channel_stopped(chan);
                continue;
            }

            chan_call_buffer_hook(chan);
        }

        /* Channel will play for at least part of this frame */

        /* Channel with least amount of data remaining determines the downmix
           size */
        if (chan->size < mixsize)
            mixsize = chan->size;

        chan_p++;
    }

    /* Add all still-active channels to the downmix */
    chan_p = active_channels;

    if (LIKELY(*chan_p))
    {
        struct mixer_channel *chan = *chan_p++;
        /* The last channel's amplitude, read once: a fade can change it
         * between reads, and written_amp must be what was written */
        unsigned int amp;

        if (LIKELY(!*chan_p))
        {
            amp = chan->amplitude;
            if (LIKELY(amp == chan->written_amp))
            {
                write_samples(mixptr, chan->start, amp, mixsize);
            }
            else
            {
                write_samples_ramp(mixptr, chan->start, chan->written_amp,
                                   amp, mixsize);
            }
        }
        else
        {
            const void *src0, *src1;
            unsigned int amp0, amp1;

            /* Mix first two channels with each other as the downmix */
            src0 = chan->start;
            amp0 = chan->amplitude;
            chan->written_amp = amp0;
            chan->last_size = mixsize;

            chan = *chan_p++;
            src1 = chan->start;
            amp1 = chan->amplitude;

            while (1)
            {
                mix_samples(mixptr, src0, amp0, src1, amp1, mixsize);

                if (!*chan_p)
                    break;

                /* More channels to mix - mix each with existing downmix */
                chan->written_amp = amp1;
                chan->last_size = mixsize;
                chan = *chan_p++;
                src0 = mixptr;
                amp0 = MIX_AMP_UNITY;
                src1 = chan->start;
                amp1 = chan->amplitude;
            }
            amp = amp1;
        }

        chan->written_amp = amp;
        chan->last_size = mixsize;
        next_size += mixsize;

        if (next_size < mix_frame_size)
        {
            /* There is still space remaining in this frame */
            mixptr += mixsize;
            mixsize = mix_frame_size - next_size;
            goto fill_frame;
        }
    }
    else if (idle_counter++ < max_idle_frames())
    {
        /* Pad incomplete frames with silence */
        if (idle_counter <= 3)
            memset(mixptr, 0, mix_frame_size - next_size);

        next_size = mix_frame_size;
    }
    /* else silence period ran out - go to sleep */

frame_done:
#if FRAME_BOUNDARY_MARKERS != 0
    if (next_size)
        *downmix_buf[downmix_index] = downmix_index ? 0x7fff7fff : 0x80008000;
#endif

    /* Certain SoC's have to do cleanup */
    mixer_buffer_callback_exit();

    return PCM_DMAST_OK;
}

/* Start PCM driver if it's not currently playing */
static void mixer_start_pcm(void)
{
    if (pcm_is_playing())
    {
        /* Still playing out the idle frames? */
        if (next_size != 0)
            return;

        /* The idle period has run out: the frame queued next is the empty
           one that stops playback, so a channel started now would never be
           heard. Stop now and start again below. */
        pcm_play_stop_int();
    }

#if defined(HAVE_RECORDING)
    if (pcm_is_recording())
        return;
#endif

    /* Prepare initial frames and set up the double buffer */
    mixer_buffer_callback(PCM_DMAST_STARTED);

    /* Save the previous call's output */
    void *start = downmix_buf[downmix_index];

    mixer_buffer_callback(PCM_DMAST_STARTED);

    pcm_play_data(mixer_pcm_callback, mixer_buffer_callback,
                  start, mix_frame_size);
}

/* Notify users of samplerate change */
static  void mixer_handle_sampr_change(unsigned int sampr)
{
    int i = 0;
    struct mixer_channel* chan;
    while ((chan = active_channels[i]))
    {
        bool stop_channel = true;
        /* Notify upstreams */
        if (chan->play_cbs)
        {
            if (chan->play_cbs->sampr_changed)
            {
                chan->play_cbs->sampr_changed(sampr);
            }
            if (chan->play_cbs->get_more)
            {
                /* Remake buffer */
                const void *start = NULL;
                size_t size;
                chan->play_cbs->get_more(&start, &size);
                if (start && size) {
                    chan->start = start;
                    chan->size = size;
                    chan->last_size = 0;

                    stop_channel = false;
                    ++i;
                }
            }
        }

        if (stop_channel)
        {
            channel_stopped(chan);
        }
        /* Notify buffer monitor */
        else if (chan->buf_cbs)
        {
            if (chan->buf_cbs->sampr_changed)
            {
                chan->buf_cbs->sampr_changed(sampr);
            }
        }
    }

    /* A paused channel is not active, but it resumes making audio for the
     * rate it last heard of: tell it too, or it plays at the wrong speed */
    for (i = 0; i < PCM_MIXER_NUM_CHANNELS; i++)
    {
        chan = &channels[i];
        if (chan->status == CHANNEL_PAUSED && chan->play_cbs &&
            chan->play_cbs->sampr_changed)
            chan->play_cbs->sampr_changed(sampr);
    }

    /* Work out how much space we really need, within downmix_buf: a sink
     * can offer rates the target's own output does not */
    if (sampr > SAMPR_96)
        mix_frame_size = 4;
    else if (sampr > SAMPR_48)
        mix_frame_size = 2;
    else
        mix_frame_size = 1;
    mix_frame_size = MIN(mix_frame_size, FRAME_SIZE_MULT);

    mix_frame_size *= MIX_FRAME_SAMPLES * 4;
}

/** Public interfaces **/

/* Start playback on a channel */
void mixer_channel_play_data(enum pcm_mixer_channel channel,
                             const struct mixer_play_cbs* cbs,
                             const void *start, size_t size)
{
    struct mixer_channel *chan = &channels[channel];

    /* every start of PCM comes here or to the resume below */
    dac_wake();

    ALIGN_AUDIOBUF(start, size);

    if (!(start && size) && cbs && cbs->get_more)
    {
        /* Initial buffer not passed - call the callback now */
        pcm_play_lock();
        mixer_deactivate_channel(chan); /* Protect chan struct if active;
                                           may also be same callback which
                                           must not be reentered */
        pcm_play_unlock(); /* Allow playback while doing callback */

        size = 0;
        cbs->get_more(&start, &size);
        ALIGN_AUDIOBUF(start, size);
    }

    pcm_play_lock();

    if (start && size)
    {
        /* We have data - start the channel */
        chan->status = CHANNEL_PLAYING;
        chan->start = start;
        chan->size = size;
        chan->last_size = 0;
        chan->play_cbs = cbs;
        chan->written_amp = chan->amplitude; /* Nothing to go on from */

        mixer_activate_channel(chan);
        chan_call_buffer_hook(chan);
        mixer_start_pcm();
    }
    else
    {
        /* Never had anything - stop it now */
        channel_stopped(chan);
    }

    pcm_play_unlock();
}

/* Pause or resume a channel (when started) */
void mixer_channel_play_pause(enum pcm_mixer_channel channel, bool play)
{
    struct mixer_channel *chan = &channels[channel];

    if (play)
        dac_wake();

    pcm_play_lock();

    if (play == (chan->status == CHANNEL_PAUSED) &&
        chan->status != CHANNEL_STOPPED)
    {
        if (play)
        {
            chan->status = CHANNEL_PLAYING;
            mixer_activate_channel(chan);
            mixer_start_pcm();
        }
        else
        {
            mixer_deactivate_channel(chan);
            chan->status = CHANNEL_PAUSED;
        }
    }

    pcm_play_unlock();
}

/* Stop playback on a channel */
void mixer_channel_stop(enum pcm_mixer_channel channel)
{
    struct mixer_channel *chan = &channels[channel];

    pcm_play_lock();
    channel_stopped(chan);
    pcm_play_unlock();
}

/* Switch playback sink */
bool mixer_switch_sink_quiet(enum pcm_sink_ids sink)
{
    if(pcm_current_sink() == sink)
        return true;

    if(!pcm_switch_sink(sink))
        return false;

    mixer_handle_sampr_change(SAMPR_NUM(pcm_get_frequency()));
    return true;
}

#if defined(USB_ENABLE_IAP) || defined(HAVE_USB_HOST_AUDIO) || \
    defined(HAVE_BLUETOOTH)
static intptr_t output_kind(enum pcm_sink_ids sink)
{
#ifdef HAVE_USB_HOST_AUDIO
    if(sink == PCM_SINK_USB_HOST)
        return OUTPUT_DAC;
#endif
#ifdef HAVE_BLUETOOTH
    if(sink == PCM_SINK_BLUETOOTH)
        return OUTPUT_BLUETOOTH;
#endif
    (void)sink;
    return OUTPUT_ACCESSORY;
}
#endif

/* GONE goes before the switch, so a pause can come before the sound reaches
 * the player's own output */
bool mixer_switch_sink(enum pcm_sink_ids sink)
{
#if defined(USB_ENABLE_IAP) || defined(HAVE_USB_HOST_AUDIO) || \
    defined(HAVE_BLUETOOTH)
    enum pcm_sink_ids old = pcm_current_sink();

    if(old == sink)
        return true;
    if(sink == PCM_SINK_BUILTIN)
        send_event(SYS_EVENT_OUTPUT_GONE, (void *)output_kind(old));
    if(!mixer_switch_sink_quiet(sink))
        return false;
    if(old == PCM_SINK_BUILTIN)
        send_event(SYS_EVENT_OUTPUT_BACK, (void *)output_kind(sink));
    return true;
#else
    return mixer_switch_sink_quiet(sink);
#endif
}

/* Set channel's amplitude factor */
void mixer_channel_set_amplitude(enum pcm_mixer_channel channel,
                                 unsigned int amplitude)
{
    channels[channel].amplitude = MIN(amplitude, MIX_AMP_UNITY);
}

/* Return channel's playback status */
enum channel_status mixer_channel_status(enum pcm_mixer_channel channel)
{
    return channels[channel].status;
}

/* Returns amount data remaining in channel before next callback */
size_t mixer_channel_get_bytes_waiting(enum pcm_mixer_channel channel)
{
    return channels[channel].size;
}

/* Return pointer to channel's playing audio data and the size remaining */
const void * mixer_channel_get_buffer(enum pcm_mixer_channel channel, int *count)
{
    struct mixer_channel *chan = &channels[channel];
    const void * buf = *(const void * volatile *)&chan->start;
    size_t size = *(size_t volatile *)&chan->size;
    const void * buf2 = *(const void * volatile *)&chan->start;

    /* Still same buffer? */
    if (buf == buf2)
    {
        *count = size >> 2;
        return buf;
    }
    /* else can't be sure buf and size are related */

    *count = 0;
    return NULL;
}

/* Calculate peak values for channel */
void mixer_channel_calculate_peaks(enum pcm_mixer_channel channel,
                                   struct pcm_peaks *peaks)
{
    int count;
    const void *addr = mixer_channel_get_buffer(channel, &count);

    pcm_do_peak_calculation(peaks,
                            channels[channel].status == CHANNEL_PLAYING,
                            addr, count);
}

/* Adjust channel pointer by a given offset to support movable buffers */
void mixer_adjust_channel_address(enum pcm_mixer_channel channel,
                                  off_t offset)
{
    pcm_play_lock();
    /* Makes no difference if it's stopped */
    channels[channel].start += offset;
    pcm_play_unlock();
}

/* Set a hook that is called upon getting a new source buffer for a channel */
void mixer_channel_set_buffer_hook(enum pcm_mixer_channel channel,
                                   const struct mixer_buffer_cbs* cbs)
{
    struct mixer_channel *chan = &channels[channel];

    pcm_play_lock();
    chan->buf_cbs = cbs;
    pcm_play_unlock();
}

/* Stop ALL channels and PCM and reset state */
void mixer_reset(void)
{
    pcm_play_stop();

    while (*active_channels)
        channel_stopped(*active_channels);

    idle_counter = 0;
}

/* Set output samplerate */
void mixer_set_frequency(unsigned int samplerate)
{
    if(pcm_get_frequency() == samplerate)
        return;

    pcm_play_stop();
    idle_counter = 0;
    /* DSD for the old rate is over; a DSD track at the new one sets it
     * again as its codec starts */
    passthrough_rate = 0;

    pcm_set_frequency(samplerate);
    mixer_handle_sampr_change(SAMPR_NUM(pcm_get_frequency()));
    if (pcm_is_initialized())
        pcm_apply_settings();
}

/* Get output samplerate */
unsigned int mixer_get_frequency(void)
{
    return pcm_get_frequency();
}

void mixer_set_passthrough(enum pcm_sink_ids sink, unsigned long rate)
{
    pcm_play_lock();
    passthrough_sink = sink;
    passthrough_rate = rate;
    pcm_play_unlock();
}

bool mixer_passthrough_on(void)
{
    return passthrough_rate && pcm_current_sink() == passthrough_sink &&
           pcm_get_frequency() == passthrough_rate;
}
