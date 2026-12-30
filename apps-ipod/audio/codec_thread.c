/***************************************************************************
 * Original code from RockBox
 * was: apps/codec_thread.c
 * Copyright (C) 2005-2007 Miika Pekkarinen
 * Copyright (C) 2007-2008 Nicolas Pennequin
 * Copyright (C) 2011      Michael Sevakis
 * GNU General Public License (version 2+)
 *
 * The codec thread: loads a codec, runs its decode loop, and handles the
 * callbacks it makes back into the core.
 *
 * Control is inverted here, which is the thing to understand first. The core
 * does not pull samples from the codec; it calls the codec's run_proc(), which
 * does not return until the track is finished, and the codec pulls what it
 * needs by calling back through the ci table (codecs.c) -- ci.read_filebuf for
 * input, ci.pcmbuf_insert for output. Everything under "Codec API callbacks"
 * is therefore running on this thread, inside that call, on the codec's stack.
 *
 * Variables carry a (C,A-) style tag naming the threads that touch them; the
 * legend is below the logf macros.
 *
 * Parts, in order:
 *   - state, the thread's queue and stack, and the load-request struct
 *   - codec filename lookup and other small external helpers
 *   - the ci callbacks the running codec calls into (seek, read, insert)
 *   - the thread itself: load, run, unload, and its message loop
 *   - the interface the audio thread uses to drive all of the above
 ****************************************************************************/

#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "codecs.h"
#include "codec_thread.h"
#include "pcmbuf.h"
#include "audio_thread.h"
#include "playback.h"
#include "buffering.h"
#include "dsp_core.h"
#include "dsp_sample_io.h"
#include "metadata.h"
#include "pcm.h"
#include "pcm_mixer.h"
#include "audio/codec_cop.h"
#include "audio/dsd_out.h"
#include "system/debug_log.h"
#include "settings/settings.h"
#include "playlist/playlist.h"

/* Define LOGF_ENABLE to enable logf output in this file */
/*#define LOGF_ENABLE*/
#include "logf.h"

/* macros to enable logf for queues
   logging on SYS_TIMEOUT can be disabled */

#ifdef PLAYBACK_LOGQUEUES
#define LOGFQUEUE logf
#else
#define LOGFQUEUE(...)
#endif

#ifdef PLAYBACK_LOGQUEUES_SYS_TIMEOUT
#define LOGFQUEUE_SYS_TIMEOUT logf
#else
#define LOGFQUEUE_SYS_TIMEOUT(...)
#endif

/* Variables are commented with the threads that use them:
 * A=audio, C=codec
 * - = reads only
 *
 * Unless otherwise noted, the extern variables are located
 * in playback.c.
 */

/* Q_LOAD_CODEC parameter data */
struct codec_load_info
{
    int hid;    /* audio handle id (specify < 0 to use afmt) */
    int afmt;   /* codec specification (AFMT_*) */
};


/** Main state control **/

static int codec_type = AFMT_UNKNOWN; /* Codec type (C,A-) */

/* Private interfaces to main playback control */
extern void audio_codec_update_elapsed(unsigned long elapsed);
extern void audio_codec_update_offset(size_t offset);
extern void audio_codec_complete(int status);
extern void audio_codec_seek_complete(void);
extern struct codec_api ci; /* from codecs.c */

/* Codec thread */
static unsigned int codec_thread_id; /* For modifying thread priority later */
static struct event_queue codec_queue SHAREDBSS_ATTR;
static struct queue_sender_list codec_queue_sender_list SHAREDBSS_ATTR;

static long codec_stack[(DEFAULT_STACK_SIZE + 0x2000)/sizeof(long)] IBSS_ATTR;
static const char codec_thread_name[] = "codec";

static void unload_codec(void);

/* Messages are only ever sent one at a time to the codec from the audio
   thread. This is important for correct operation unless playback is
   stopped. */

/* static routines */
static void codec_queue_ack(intptr_t ackme)
{
    queue_reply(&codec_queue, ackme);
}

static intptr_t codec_queue_send(long id, intptr_t data)
{
#ifdef HAVE_CODEC_COP
    /* A run on the COP is hosted here, by this thread waiting for it */
    codec_cop_kick();
#endif
    return queue_send(&codec_queue, id, data);
}

/* Poll the state of the codec queue. Returns < 0 if the message is urgent
   and any state should exit, > 0 if it's a run message (and it was
   scrubbed), 0 if message was ignored. */
static int codec_check_queue__have_msg(void)
{
    struct queue_event ev;

    queue_peek(&codec_queue, &ev);

    /* Seek, pause or stop? Just peek and return if so. Codec
       must handle the command after returing. Inserts will not
       be allowed until it complies. */
    switch (ev.id)
    {
    case Q_CODEC_SEEK:
        LOGFQUEUE("codec - Q_CODEC_SEEK %ld", ev.id);
        return -1;
    case Q_CODEC_PAUSE:
        LOGFQUEUE("codec - Q_CODEC_PAUSE %ld", ev.id);
        return -1;
    case Q_CODEC_STOP:
        LOGFQUEUE("codec - Q_CODEC_STOP %ld", ev.id);
        return -1;
    }

    /* This is in error in this context unless it's "go, go, go!" */
    queue_wait(&codec_queue, &ev);

    if (ev.id == Q_CODEC_RUN)
    {
        logf("codec < Q_CODEC_RUN: already running!");
        codec_queue_ack(Q_CODEC_RUN);
        return 1;
    }

    /* Ignore it */
    logf("codec < bad req %ld (%s)", ev.id, __func__);
    codec_queue_ack(Q_NULL);
    return 0;
}

/* Does the audio format type equal CODEC_TYPE_ENCODER?
   Always false in this DAP-only build (no recording). */
static inline bool type_is_encoder(int afmt)
{
    (void)afmt;
    return false;
}

/** Miscellaneous external functions **/
const char * get_codec_filename(int cod_spec)
{
    const char *fname;

    /* Always decoder */
    if ((unsigned)cod_spec >= AFMT_NUM_CODECS)
        cod_spec = AFMT_UNKNOWN;
    fname = audio_formats[cod_spec].codec_root_fn;
    logf("Codec: %d - %s",  cod_spec, fname ? fname : "<unknown>");

    return fname;
}

/* Borrow the codec thread and return the ID */
void codec_thread_do_callback(void (*fn)(void), unsigned int *id)
{
    /* Set id before telling thread to call something; it may be
     * needed before this function returns. */
    if (id != NULL)
        *id = codec_thread_id;

    /* Codec thread will signal just before entering callback */
    LOGFQUEUE("codec >| Q_CODEC_DO_CALLBACK");
    codec_queue_send(Q_CODEC_DO_CALLBACK, (intptr_t)fn);
}


/** Codec API callbacks **/

#define CODEC_INSERT_STEP 1024

/* The track running goes to a DAC as DSD (dsd_out.c): its frames are
 * 16-bit interleaved DSD bits, which no stage of the DSP may touch */
static bool codec_dsd;

static void codec_insert_dsd(const int16_t *src, int count)
{
    while (count > 0 && (LIKELY(queue_empty(&codec_queue)) ||
                         codec_check_queue__have_msg() >= 0))
    {
        int n = CODEC_INSERT_STEP;
        int16_t *dst = pcmbuf_request_buffer(&n);

        if (dst == NULL)
        {
            cancel_cpu_boost();
            queue_wait_w_tmo(&codec_queue, NULL, HZ/20);
            continue;
        }
        n = MIN(n, MIN(count, CODEC_INSERT_STEP));
        memcpy(dst, src, n * 4);
        pcmbuf_write_complete(n, ci.id3->elapsed, ci.id3->offset);
        src += n * 2;
        count -= n;
        yield();
    }
}

static void codec_pcmbuf_insert_callback(
        const void *ch1, const void *ch2, int count)
{
    struct dsp_buffer src;

    if (codec_dsd)
    {
        codec_insert_dsd(ch1, count);
        return;
    }

    src.remcount  = count;
    src.pin[0]    = ch1;
    src.pin[1]    = ch2;
    src.proc_mask = 0;

    while (LIKELY(queue_empty(&codec_queue)) ||
           codec_check_queue__have_msg() >= 0)
    {
        struct dsp_buffer dst;
        dst.remcount = 0;
        /* At most CODEC_INSERT_STEP frames a pass, with a yield between
         * passes: a whole decoded frame through the DSP at once can hold the
         * processor for tens of milliseconds, and threads here switch only
         * where one yields. */
        dst.bufcount = CODEC_INSERT_STEP;

        if ((dst.p16out = pcmbuf_request_buffer(&dst.bufcount)) == NULL)
        {
            cancel_cpu_boost();

            /* It may be awhile before space is available but we want
               "instant" response to any message */
            queue_wait_w_tmo(&codec_queue, NULL, HZ/20);
        }
        else
        {
            /* The request hands back all the contiguous space there is. */
            if (dst.bufcount > CODEC_INSERT_STEP)
                dst.bufcount = CODEC_INSERT_STEP;

            dsp_process(ci.dsp, &src, &dst, true);

            if (dst.remcount > 0)
            {
                pcmbuf_write_complete(dst.remcount, ci.id3->elapsed,
                                      ci.id3->offset);
                yield();
            }
            else if (src.remcount <= 0)
            {
                return; /* No input remains and DSP purged */
            }
        }
    }
}

/* helper function, not a callback */
static bool codec_advance_buffer_counters(size_t amount)
{
    if (bufadvance(ci.audio_hid, amount) < 0)
    {
        bufseek(ci.audio_hid, ci.filesize);
        ci.curpos = ci.filesize;
        return false;
    }

    ci.curpos += amount;
    return true;
}

/* copy up-to size bytes into ptr and return the actual size copied */
static size_t codec_filebuf_callback(void *ptr, size_t size)
{
    /* bufread() takes a size of 0 as "the rest of the file" */
    if (size == 0)
        return 0;

    ssize_t copy_n = bufread(ci.audio_hid, size, ptr);

    /* Nothing requested OR nothing left */
    if (copy_n <= 0)
        return 0;

    /* Update read and other position pointers */
    codec_advance_buffer_counters(copy_n);

    /* Return the actual amount of data copied to the buffer */
    return copy_n;
}

static void * codec_request_buffer_callback(size_t *realsize, size_t reqsize)
{
    size_t copy_n = reqsize;
    ssize_t ret;
    void *ptr;

    ret = bufgetdata(ci.audio_hid, reqsize, &ptr);
    if (ret >= 0)
        copy_n = MIN((size_t)ret, reqsize);
    else
        copy_n = 0;

    if (copy_n == 0)
        ptr = NULL;

    *realsize = copy_n;
    return ptr;
}

static void codec_advance_buffer_callback(size_t amount)
{
    if (!codec_advance_buffer_counters(amount))
        return;

    audio_codec_update_offset(ci.curpos);
}

static bool codec_seek_buffer_callback(size_t newpos)
{
    logf("codec_seek_buffer_callback");

    int ret = bufseek(ci.audio_hid, newpos);
    if (ret == 0)
    {
        ci.curpos = newpos;
        return true;
    }

    return false;
}

static void codec_seek_complete_callback(void)
{
    logf("seek_complete");

    /* Clear DSP */
    dsp_configure(ci.dsp, DSP_FLUSH, 0);

    /* Sync position */
    audio_codec_update_offset(ci.curpos);

    /* Post notification to audio thread */
    audio_codec_seek_complete();

    /* Wait for urgent or go message */
    do
    {
        queue_wait(&codec_queue, NULL);
    }
    while (codec_check_queue__have_msg() == 0);
}

/* The codec's samples as it last said: a run on the COP passes them on as
   they are */
static int codec_stereo_mode = STEREO_NONINTERLEAVED;
static int codec_depth = NATIVE_DEPTH;

static void codec_configure_callback(int setting, intptr_t value)
{
    if (setting == DSP_SET_STEREO_MODE)
        codec_stereo_mode = value;
    else if (setting == DSP_SET_SAMPLE_DEPTH)
        codec_depth = value;
    dsp_configure(ci.dsp, setting, value);
}

static long codec_get_command_callback(intptr_t *param)
{
    yield();

    if (LIKELY(queue_empty(&codec_queue)))
        return CODEC_ACTION_NULL; /* As you were */

    /* Process the message - return requested action and data (if any should
       be expected) */
    while (1)
    {
        long action = CODEC_ACTION_NULL;
        struct queue_event ev;

        queue_peek(&codec_queue, &ev); /* Find out what it is */

        intptr_t id = ev.id;

        switch (id)
        {
        case Q_NULL:
            LOGFQUEUE("codec < Q_NULL");
            break;

        case Q_CODEC_RUN:   /* Already running */
            LOGFQUEUE("codec < Q_CODEC_RUN");
            break;

        case Q_CODEC_PAUSE: /* Stay here and wait */
            LOGFQUEUE("codec < Q_CODEC_PAUSE");
            queue_wait(&codec_queue, &ev);  /* Remove message */
            codec_queue_ack(Q_CODEC_PAUSE);
            queue_wait(&codec_queue, NULL); /* Wait for next (no remove) */
            continue;

        case Q_CODEC_SEEK:  /* Audio wants codec to seek */
            LOGFQUEUE("codec < Q_CODEC_SEEK %ld", ev.data);
            *param = ev.data;
            action = CODEC_ACTION_SEEK_TIME;
            trigger_cpu_boost();
            break;

        case Q_CODEC_STOP:  /* Must only return 0 in main loop */
            LOGFQUEUE("codec < Q_CODEC_STOP: %ld", ev.data);
            {
                dsp_configure(ci.dsp, DSP_FLUSH, 0); /* Discontinuity */
            }

            return CODEC_ACTION_HALT; /* Leave in queue */

        default:            /* This is in error in this context. */
            logf("codec bad req %ld (%s)", ev.id, __func__);
            id = Q_NULL;
        }

        queue_wait(&codec_queue, &ev); /* Actually remove it */
        codec_queue_ack(id);
        return action;
    }
}

static bool codec_loop_track_callback(void)
{
    return playlist_repeat_mode() == REPEAT_ONE;
}

void codec_strip_filesize_callback(off_t size)
{
    if (bufstripsize(ci.audio_hid, size) >= 0)
        ci.filesize = size;
}

/** Codec thread **/

/* Handle Q_CODEC_LOAD */
static void load_codec(const struct codec_load_info *ev_data)
{
    int status = CODEC_ERROR;
    /* Save a local copy so we can let the audio thread go ASAP */
    struct codec_load_info data = *ev_data;
    bool const encoder = type_is_encoder(data.afmt);

    if (codec_type != AFMT_UNKNOWN)
    {
        /* Must have unloaded it first */
        logf("a codec is already loaded");
        if (data.hid >= 0)
            bufclose(data.hid);
        return;
    }

    trigger_cpu_boost();

    if (!encoder)
    {
        /* Do this now because codec may set some things up at load time */
        dsp_configure(ci.dsp, DSP_RESET, 0);
        codec_stereo_mode = STEREO_NONINTERLEAVED;
        codec_depth = NATIVE_DEPTH;
    }

#if defined(HAVE_CODEC_BUFFERING)
    if (data.hid >= 0)
    {
        /* First try buffer load */
        status = codec_load_buf(data.hid, &ci);
        bufclose(data.hid);
    }
#endif /* HAVE_CODEC_BUFFERING */

    if (status < 0)
    {
        /* Either not a valid handle or the buffer method failed */
        const char *codec_fn = get_codec_filename(data.afmt);
        if (codec_fn)
            status = codec_load_file(codec_fn, &ci);
    }

    /* Types must agree */
    if (status >= 0 && encoder == !!codec_get_enc_callback())
    {
        codec_type = data.afmt;
        codec_queue_ack(Q_CODEC_LOAD);
        return;
    }

    /* Failed - get rid of it */
    unload_codec();
}

#ifdef HAVE_CODEC_COP
static bool codec_msg_waiting(void)
{
    return !queue_empty(&codec_queue);
}

/* A stop is the next message: a run that failed needs no retry then */
static bool codec_stop_waiting(void)
{
    struct queue_event ev;
    return queue_peek(&codec_queue, &ev) && ev.id == Q_CODEC_STOP;
}

/* The codec's run on the COP, if it takes it: CODEC_COP_NOT_RUN if it is to
   run here, on the CPU */
static int run_codec_on_cop(void)
{
    struct codec_cop_result res;
    const off_t start = ci.curpos;
    const unsigned long elapsed = ci.id3->elapsed;
    const size_t offset = ci.id3->offset;
    const char *label = audio_formats[codec_type].label;
    int status;

    if (!codec_cop_wanted(codec_type))
        return CODEC_COP_NOT_RUN;

    debug_log(DEBUG_LOG_PLAYBACK, "cop: %s from %ld, %s", label, (long)start,
              ci.id3->path);
    status = codec_cop_run(&ci, codec_stereo_mode, codec_depth,
                           codec_msg_waiting, &res);

    /* An error once it has read the whole file is how some codecs end
       (Speex, Musepack); so is one in the stream's last second, before a tag
       or junk the codec does not read, after sound. Either is the track's
       end here, as on the CPU. */
    const bool at_end = res.at_end ||
        (res.made_pcm && ci.id3->length &&
         ci.id3->elapsed + 1000 >= ci.id3->length);

    /* After sound began, the CPU takes a run over where it stopped only for
       FLAC (by offset) and ALAC (by elapsed), FLAC's largest frames being
       the known failure on the COP alone. Any other codec's error after
       sound is its own and ends the track there, as it would on the CPU. */
    const bool resumes = codec_type == AFMT_FLAC ||
                         codec_type == AFMT_MP4_ALAC;

    if (status == CODEC_COP_NOT_RUN)
    {
        debug_log(DEBUG_LOG_PLAYBACK, "codec: %s on the CPU: %s", label,
                  res.why);
        return status;
    }

    debug_log(DEBUG_LOG_PLAYBACK, "cop: %s ended %d%s%s%s, stack %lu", label,
              status, res.made_pcm ? ", sound" : "",
              res.commanded ? ", commanded" : "",
              res.at_end ? ", at the end" : "",
              (unsigned long)res.stack_used);

    /* Stopped by the watchdog: the CPU plays it from where the COP had got
       to, by the elapsed time and offset a codec resumes from, or from the
       start if it gave no sound */
    if (res.stalled && !codec_stop_waiting())
    {
        if (!res.made_pcm)
        {
            ci.id3->elapsed = elapsed;
            ci.id3->offset = offset;
        }
        debug_log_sync(DEBUG_LOG_PLAYBACK, "codec: %s stalled on the COP; "
                       "the CPU takes it at %lu ms", label,
                       ci.id3->elapsed);
        codec_seek_buffer_callback(start);
        return CODEC_COP_NOT_RUN;
    }

    if (status == CODEC_ERROR && !at_end &&
        (resumes || !(res.made_pcm || res.commanded)) &&
        (!codec_msg_waiting() ||
         /* a seek waiting that restarted it (seek_codec()), taken by the run
            here at its first get_command */
         (!res.made_pcm && !res.commanded && !codec_stop_waiting())))
    {
        /* Failed there, as when its heap was short with the COP's part of
           the buffer taken: again on the CPU, from the start if nothing came
           of it yet, else from where it had got to */
        if (!res.made_pcm && !res.commanded)
        {
            ci.id3->elapsed = elapsed;
            ci.id3->offset = offset;
        }
        debug_log(DEBUG_LOG_PLAYBACK, "codec: %s failed on the COP %s; "
                  "the CPU takes it", label,
                  res.made_pcm ? "after sound" : "before sound");
        codec_seek_buffer_callback(start);
        return CODEC_COP_NOT_RUN;
    }

    if (status == CODEC_ERROR && !at_end && (res.made_pcm || res.commanded)
        && !codec_msg_waiting())
        debug_log(DEBUG_LOG_PLAYBACK, "codec: %s ended on an error on the "
                  "COP after sound", label);

    return status;
}
#endif /* HAVE_CODEC_COP */

/* Handle Q_CODEC_RUN */
static void run_codec(void)
{
    bool const encoder = type_is_encoder(codec_type);
    int status;

    if (codec_type == AFMT_UNKNOWN)
    {
        logf("no codec to run");
        return;
    }

    codec_queue_ack(Q_CODEC_RUN);

    trigger_cpu_boost();
    dsp_configure(ci.dsp, DSP_SET_OUT_FREQUENCY, pcmbuf_get_frequency());

    if (!encoder)
    {
        /* Decided again at each run, as the track's rate was chosen: the
           mixer then knows the samples are DSD before the first is made */
        unsigned long dsd = dsd_out_rate(ci.id3);

        codec_dsd = dsd && dsd == pcmbuf_get_frequency();
        ci.id3->dsd_bits = codec_dsd;
        mixer_set_passthrough(pcm_current_sink(), codec_dsd ? dsd : 0);

        /* This will be either the initial buffered offset or where it left off
           if it remained buffered and we're skipping back to it and it is best
           to have ci.curpos in sync with the handle's read position - it's the
           codec's responsibility to ensure it has the correct positions -
           playback is sorta dumb and only has a vague idea about what to
           buffer based upon what metadata has to say */
        ci.curpos = bufftell(ci.audio_hid);

        /* Pin the codec's audio data in place */
        buf_pin_handle(ci.audio_hid, true);
    }

#ifdef CPUFREQ_MID
    /* DSD to a DAC moves several times PCM's data at the lowest clock, and
       the codec's refills then hold up the UI; the middle clock carries it */
    bool const mid = !encoder && codec_dsd;
    if (mid)
        cpu_boost_mid(true);
#endif

#ifdef HAVE_CODEC_COP
    status = encoder ? CODEC_COP_NOT_RUN : run_codec_on_cop();
    if (status == CODEC_COP_NOT_RUN)
        status = codec_run_proc();
#else
    status = codec_run_proc();
#endif

#ifdef CPUFREQ_MID
    if (mid)
        cpu_boost_mid(false);
#endif

    if (!encoder)
    {
        /* Codec is done with it - let it move */
        buf_pin_handle(ci.audio_hid, false);

        /* Notify audio that we're done for better or worse - advise of the
           status */
        audio_codec_complete(status);
    }
}

/* Handle Q_CODEC_SEEK */
static void seek_codec(unsigned long time)
{
    if (codec_type == AFMT_UNKNOWN)
    {
        logf("no codec to seek");
        codec_queue_ack(Q_CODEC_SEEK);
        codec_seek_complete_callback();
        return;
    }

    /* Post it up one level */
    queue_post(&codec_queue, Q_CODEC_SEEK, time);
    codec_queue_ack(Q_CODEC_SEEK);

    /* Have to run it again */
    run_codec();
}

/* Handle Q_CODEC_UNLOAD */
static void unload_codec(void)
{
    /* Tell codec to clean up */
    codec_type = AFMT_UNKNOWN;
    codec_close();
}

/* Handle Q_CODEC_DO_CALLBACK */
static void do_callback(void (* callback)(void))
{
    codec_queue_ack(Q_CODEC_DO_CALLBACK);

    if (callback)
    {
        commit_discard_idcache();
        callback();
        commit_dcache();
    }
}

/* Codec thread function */
static void NORETURN_ATTR codec_thread(void)
{
    struct queue_event ev;

    while (1)
    {
        cancel_cpu_boost();

        queue_wait(&codec_queue, &ev);

        switch (ev.id)
        {
        case Q_CODEC_LOAD:
            LOGFQUEUE("codec < Q_CODEC_LOAD");
            load_codec((const struct codec_load_info *)ev.data);
            break;

        case Q_CODEC_RUN:
            LOGFQUEUE("codec < Q_CODEC_RUN");
            run_codec();
            break;

        case Q_CODEC_PAUSE:
            LOGFQUEUE("codec < Q_CODEC_PAUSE");
            break;

        case Q_CODEC_SEEK:
            LOGFQUEUE("codec < Q_CODEC_SEEK: %lu", (unsigned long)ev.data);
            seek_codec(ev.data);
            break;

        case Q_CODEC_UNLOAD:
            LOGFQUEUE("codec < Q_CODEC_UNLOAD");
            unload_codec();
            break;

        case Q_CODEC_DO_CALLBACK:
            LOGFQUEUE("codec < Q_CODEC_DO_CALLBACK");
            do_callback((void (*)(void))ev.data);
            break;

        default:
            LOGFQUEUE("codec < default : %ld", ev.id);
        }
    }
}


/** Miscellaneous external interfaces **/

/* Initialize playback's codec interface */
void INIT_ATTR codec_thread_init(void)
{
    /* Init API */
    ci.dsp              = dsp_get_config(CODEC_IDX_AUDIO);
    ci.codec_get_buffer = codec_get_buffer_callback;
    ci.pcmbuf_insert    = codec_pcmbuf_insert_callback;
    ci.set_elapsed      = audio_codec_update_elapsed;
    ci.read_filebuf     = codec_filebuf_callback;
    ci.request_buffer   = codec_request_buffer_callback;
    ci.advance_buffer   = codec_advance_buffer_callback;
    ci.seek_buffer      = codec_seek_buffer_callback;
    ci.seek_complete    = codec_seek_complete_callback;
    ci.set_offset       = audio_codec_update_offset;
    ci.configure        = codec_configure_callback;
    ci.get_command      = codec_get_command_callback;
    ci.loop_track       = codec_loop_track_callback;
    ci.strip_filesize = codec_strip_filesize_callback;

    /* Init threading */
    queue_init(&codec_queue, false);
    codec_thread_id = create_thread(
            codec_thread, codec_stack, sizeof(codec_stack), 0,
            codec_thread_name IF_PRIO(, PRIORITY_PLAYBACK)
            IF_COP(, CPU));
    queue_enable_queue_send(&codec_queue, &codec_queue_sender_list,
                            codec_thread_id);
}

/* Obtain codec thread's current priority */
int codec_thread_get_priority(void)
{
    return thread_get_priority(codec_thread_id);
}

/* Set the codec thread's priority and return the old value */
int codec_thread_set_priority(int priority)
{
    return thread_set_priority(codec_thread_id, priority);
}


/** Functions for audio thread use **/

bool codec_sends_dsd(void)
{
    return codec_dsd;
}

/* Load a decoder or encoder and set the format type */
bool codec_load(int hid, int cod_spec)
{
    struct codec_load_info parm = { hid, cod_spec };

    LOGFQUEUE("audio >| codec Q_CODEC_LOAD: %d, %d", hid, cod_spec);
    return codec_queue_send(Q_CODEC_LOAD, (intptr_t)&parm) != 0;
}

/* Begin decoding the current file */
void codec_go(void)
{
    LOGFQUEUE("audio >| codec Q_CODEC_RUN");
    codec_queue_send(Q_CODEC_RUN, 0);
}

/* Instruct the codec to seek to the specified time (should be properly
   paused or stopped first to avoid possible buffering deadlock) */
void codec_seek(long time)
{
    LOGFQUEUE("audio > codec Q_CODEC_SEEK: %ld", time);
    codec_queue_send(Q_CODEC_SEEK, time);
}

/* Pause the codec and make it wait for further instructions inside the
   command callback */
bool codec_pause(void)
{
    LOGFQUEUE("audio >| codec Q_CODEC_PAUSE");
    return codec_queue_send(Q_CODEC_PAUSE, 0) != Q_NULL;
}

/* Stop codec if running - codec stays resident if loaded */
void codec_stop(void)
{
    /* Wait until it's in the main loop */
    LOGFQUEUE("audio >| codec Q_CODEC_STOP: 0");
    while (codec_queue_send(Q_CODEC_STOP, 0) != Q_NULL);
}


/* Call the codec's exit routine and close all references */
void codec_unload(void)
{
    codec_stop();
    LOGFQUEUE("audio >| codec Q_CODEC_UNLOAD");
    codec_queue_send(Q_CODEC_UNLOAD, 0);
}

/* Return the afmt type of the loaded codec - sticks until calling
   codec_unload unless initial load failed */
int codec_loaded(void)
{
    return codec_type;
}
