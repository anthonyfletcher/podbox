/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * video_h264_play() for the 5G, whose BCM2722 shows the pictures itself
 * (video_bcm.c). #included at the end of video_playback.c: the file, its
 * tables, the audio, the controls and the resume point are the 6G
 * player's own code, and only the loop differs. The 6G decodes each
 * sample and shows it when the audio clock gets there; here the back end
 * is told the audio clock every tick and does both itself. Menu leaves the
 * video, as on the 6G.
 *
 * The bar is the 6G's strip (video_osd.c), which the image shows over
 * the picture.
 *
 * Parts: the dark while the chip starts and stops, the sample source, the
 * bar, the entry point.
 ****************************************************************************/
#include "video_bcm.h"
#include "backlight-target.h"   /* the LED, at once, without its fade */

/* The panel shows white while the chip starts or stops its program cold,
 * so then the backlight's LED is off until the first picture is up, or two
 * seconds on, and from just before the end. A warm start or end leaves the
 * screen lit as it was. Asleep it stays off: the backlight thread has put
 * it out and would not again. */
static bool led_dark;
static long led_dark_until;

static void video_bcm_dark(bool dark)
{
    if (dark == led_dark)
        return;
    led_dark = dark;
    led_dark_until = current_tick + 2 * HZ;
    if (dark)
        _backlight_led_off();
#ifdef HAVE_IDLE_SLEEP
    else if (!idle_sleep_asleep())
#else
    else
#endif
        _backlight_led_on();
}

/* Times a video's chip may be started again after it stopped or hung */
#define VIDEO_BCM_RECOVERIES 3

struct video_bcm_ctx
{
    struct mp4v_demux_res *demux;
    struct mp4v_sample_cursor cursor;
    struct video_read_cache *cache;
    int fd;
    uint32_t at;                /* timing is for sample at */
    struct video_timing timing;
};

static int video_bcm_sample(void *ctx, uint32_t i, uint32_t *offset,
                            uint32_t *size, int64_t *pts_us, bool *key)
{
    struct video_bcm_ctx *c = ctx;
    const struct mp4v_demux_res *d = c->demux;

    if (i >= d->num_samples ||
        mp4v_get_sample_cached(d, &c->cursor, i, offset, size) < 0)
        return -1;
    /* in order nearly always: a step, else a walk from the start. at is
     * UINT32_MAX before the first sample, whose time is no step. */
    if (c->at != UINT32_MAX && i == c->at + 1)
        video_timing_advance(d, &c->timing);
    else if (i != c->at)
        video_timing_for_sample(d, i, &c->timing);
    c->at = i;
    *pts_us = d->timescale ? (int64_t)d->start_ms * 1000 +
              (int64_t)(c->timing.ticks * 1000000u / d->timescale) : 0;
    *key = mp4v_is_keyframe(d, i);
    return 0;
}

static const uint8_t *video_bcm_read(void *ctx, uint32_t offset,
                                     uint32_t size)
{
    struct video_bcm_ctx *c = ctx;

    return video_read_packet(c->cache, c->fd, offset, size);
}


/* The bar up to date over the picture, or taken away once it times out.
 * It is sent again when it changes, or on 'redraw'; after
 * video_bcm_osd_forget() it is sent whatever. */
static struct video_osd_shown osd_bcm;

static void video_bcm_osd_forget(void)
{
    osd_bcm.shown = false;
}

static void video_bcm_osd(bool visible, bool redraw, uint32_t clock_ms,
                          uint32_t duration_ms)
{
    if (!visible)
    {
        if (osd_bcm.shown)
            video_bcm_overlay(NULL, 0, 0);
        osd_bcm.shown = false;
        return;
    }
    if (!video_osd_stale(&osd_bcm, clock_ms) && !redraw)
        return;
    video_bcm_overlay(video_osd_strip(clock_ms, duration_ms),
                      SCREEN_H - video_osd_rows(), video_osd_rows());
}

int video_h264_play(const char *filepath, void *buffer, size_t buffer_size)
{
    static struct mp4v_demux_res demux;
    static uint32_t probe_video_sample[1];
    static uint32_t probe_video_chunk[1];
    static uint32_t probe_video_sync[1];
    static struct video_bcm_ctx ctx;
    static struct video_bcm_source src =
    {
        .ctx = &ctx, .sample = video_bcm_sample, .read = video_bcm_read,
    };
    struct video_pool pool;
    struct video_timing timing;
    struct video_read_cache input_cache = {0};
    unsigned background = lcd_get_background();
    struct mp4v_stsc_entry *video_stsc;
    uint32_t *video_samples, *video_chunks, *video_sync;
    struct mp4v_stts_entry *video_stts;
    uint8_t *audio_prefix = NULL, *read_buffer, *bcm_buffer;
    void *audio_codec_workspace, *pcm_buffer;
    size_t audio_codec_workspace_size, bcm_size;
    int video_fd = -1, parsed, result = -1;
    uint32_t duration_ms, sample = 0, clock_ms = 0;
    long start_tick, pause_started = 0, overlay_until, audio_hold_until;
    int recoveries = 0;
    bool paused = false, was_paused, cpu_boosted = false;
    bool have_audio = false, audio_master = false, bcm_open = false;
    bool overlay_started = false;
    enum video_input_action action = VIDEO_INPUT_NONE;
    const char *why;

    if (filepath == NULL || filepath[0] == '\0' || buffer == NULL ||
        buffer_size == 0)
        return -1;

    buffer_size -= video_log_begin(filepath, buffer, buffer_size);
    cpu_boost(true);
    cpu_boosted = true;
    backlight_ignore_timeout();
    /* With the image on the panel the LCD driver reports the display off,
     * so button.c would take every press for a wake-up and drop it */
    set_backlight_filter_keypress(false);
    if (!video_display_wake())
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR), "LCD did not wake");
        goto cleanup;
    }
    memset(&demux, 0, sizeof(demux));
    if (mp4v_demux_open(filepath, &demux,
                        probe_video_sample, 1,
                        probe_video_chunk, 1, NULL, 0,
                        probe_video_sync, 1,
                        NULL, 0, NULL, 0) < 0)
    {
        if (demux.file_size == 0)
            splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    "Cannot read video file");
        else if (demux.fail_box == 0 && !demux.matroska && !demux.avi)
            result = 3; /* the caller plays it as audio */
        else
        {
            splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                    "No supported video track");
            result = 0;
        }
        goto cleanup;
    }
    if (!video_format_supported(&demux, &why))
    {
        splashf(HZ * 3, ID2P(LANG_ERROR_FORMATSTR), why);
        result = 0;
        goto cleanup;
    }
    if (!video_tables_sane(&demux))
    {
        splashf(HZ * 3, ID2P(LANG_ERROR_FORMATSTR),
                "Movie tables exceed safe limit");
        result = 0;
        goto cleanup;
    }

    pool.cursor = buffer;
    pool.end = (uint8_t *)buffer + buffer_size;
    video_samples = video_pool_take(
        &pool, demux.num_samples * sizeof(*video_samples), 32);
    video_chunks = video_pool_take(
        &pool, demux.num_stco * sizeof(*video_chunks), 32);
    video_stsc = video_pool_take(
        &pool, demux.num_stsc * sizeof(*video_stsc), 32);
    video_sync = demux.num_stss > 0 ? video_pool_take(
        &pool, demux.num_stss * sizeof(*video_sync), 32) : NULL;
    video_stts = video_pool_take(
        &pool, demux.num_stts * sizeof(*video_stts), 32);
    read_buffer = video_pool_take(&pool, VIDEO_READ_BUFFER, 32);
    /* every sample a key when the track has no sync table */
    bcm_size = video_bcm_buf_size(demux.num_stss > 0 ? demux.num_stss :
                                  demux.num_samples);
    bcm_buffer = video_pool_take(&pool, bcm_size, 32);
    audio_codec_workspace_size = demux.audio_num_samples > 0 ?
        video_audio_workspace_size(&demux) : 0;
    audio_codec_workspace = audio_codec_workspace_size > 0 ?
        video_pool_take(&pool, audio_codec_workspace_size,
                        CACHEALIGN_SIZE) : NULL;
    pcm_buffer = audio_codec_workspace_size > 0 ?
        video_pool_take(&pool, VIDEO_PCM_BUFFER, CACHEALIGN_SIZE) : NULL;
    if (demux.audio_prefix_size > 0)
        audio_prefix = video_pool_take(&pool, demux.audio_prefix_size, 32);
    if (video_samples == NULL || video_chunks == NULL ||
        video_stsc == NULL || video_stts == NULL ||
        (demux.num_stss > 0 && video_sync == NULL) ||
        read_buffer == NULL || bcm_buffer == NULL ||
        (demux.audio_prefix_size > 0 && audio_prefix == NULL) ||
        (demux.audio_num_samples > 0 &&
         (audio_codec_workspace == NULL || pcm_buffer == NULL)))
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                "Not enough video memory");
        goto cleanup;
    }
    if (demux.matroska)
        parsed = mkv_demux_open(filepath, &demux,
                                video_samples, demux.num_samples,
                                video_chunks, demux.num_stco,
                                video_stsc, demux.num_stsc,
                                video_sync, demux.num_stss,
                                video_stts, demux.num_stts,
                                audio_prefix, demux.audio_prefix_size);
    else
        parsed = mp4v_demux_open(filepath, &demux,
                                 video_samples, demux.num_samples,
                                 video_chunks, demux.num_stco,
                                 video_stsc, demux.num_stsc,
                                 video_sync, demux.num_stss,
                                 video_stts, demux.num_stts,
                                 audio_prefix, demux.audio_prefix_size);
    if (parsed < 0 ||
        !video_tables_sane(&demux) || !video_stsc_sane(&demux))
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                "MP4 table parse failed");
        goto cleanup;
    }
    duration_ms = video_duration_ms(&demux);
    video_log_size(demux.width, demux.height);
    sample = video_resume_load(filepath, demux.num_samples);
    while (sample > 0 && !mp4v_is_keyframe(&demux, sample))
        sample--;
    video_timing_for_sample(&demux, sample, &timing);

    video_fd = open(filepath, O_RDONLY);
    if (video_fd < 0)
        goto cleanup;
    input_cache.buffer = read_buffer;
    input_cache.capacity = VIDEO_READ_BUFFER;
    input_cache.file_size = demux.file_size;
    memset(&ctx, 0, sizeof(ctx));
    ctx.demux = &demux;
    ctx.cache = &input_cache;
    ctx.fd = video_fd;
    ctx.at = UINT32_MAX;

    /* black until the first picture, which a warm start keeps showing */
    lcd_set_background(LCD_BLACK);
    lcd_clear_display();
    lcd_update();
    lcd_set_background(background);
    if (video_bcm_open(&src, &demux, demux.num_samples, bcm_buffer,
                       bcm_size, &why) < 0)
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR), why);
        goto cleanup;
    }
    bcm_open = true;
    if (!video_bcm_started_warm())
        video_bcm_dark(true);

    pcmbuf_fade(false, true);
    sound_set(SOUND_VOLUME, global_status.volume);
    clock_ms = video_pts_ms(&demux, &timing);
    if (!demux.audio_unsupported &&
        (demux.audio_frame_samples > 0 || demux.audio_table ||
         (demux.audio_format == MAKEFOURCC('m', 'p', '4', 'a') &&
          demux.audio_codecdata_len > 0)) &&
        video_audio_init(filepath, &demux, audio_codec_workspace,
                         audio_codec_workspace_size, pcm_buffer,
                         VIDEO_PCM_BUFFER) == 0)
    {
        have_audio = audio_master = true;
        video_audio_play();
        if (clock_ms > 0)
            video_audio_seek(clock_ms);
        if (video_audio_failed())
        {
            video_audio_stop();
            have_audio = audio_master = false;
        }
    }
    video_wait_audio(have_audio);
    start_tick = current_tick - (long)((uint64_t)clock_ms * HZ / 1000u);
    overlay_until = 0;
    video_bcm_osd_forget();
    video_bcm_start((int64_t)clock_ms * 1000);
    audio_hold_until = current_tick + HZ;
    video_viewer_clear_buttons();

    while (action == VIDEO_INPUT_NONE)
    {
        bool redraw, more;
        uint32_t t0;

        was_paused = paused;
        action = video_input(&paused, &start_tick, &pause_started,
                             have_audio, &cpu_boosted, &overlay_until,
                             &redraw);
        if (led_dark && (video_bcm_shown()
                         || !TIME_BEFORE(current_tick, led_dark_until)))
            video_bcm_dark(false);
        /* the bar comes up with the first picture, as on the Classic */
        if (!overlay_started && (video_bcm_shown() ||
                                 !TIME_BEFORE(current_tick, audio_hold_until)))
        {
            overlay_started = true;
            overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
        }
        if (paused != was_paused)
            video_bcm_pause(paused);
        if (action == VIDEO_INPUT_SEEK_BACK ||
            action == VIDEO_INPUT_SEEK_FORWARD)
        {
            int64_t target = (int64_t)clock_ms +
                (action == VIDEO_INPUT_SEEK_BACK ? -10000 : 10000);

            if (target < 0)
                target = 0;
            if ((uint64_t)target >= duration_ms && duration_ms > 0)
                target = duration_ms - 1;
            if (have_audio)
            {
                video_audio_seek((uint32_t)target);
                audio_master = true;
            }
            start_tick = current_tick - (long)(target * HZ / 1000);
            clock_ms = (uint32_t)target;
            video_bcm_seek(target * 1000);
            overlay_until = current_tick + VIDEO_OSD_SHOW_TICKS;
            action = VIDEO_INPUT_NONE;
        }
        if (action != VIDEO_INPUT_NONE)
            break;

        /* The audio is the clock, and starts once the chip shows the first
         * picture (or a second on): started before it, the pictures the
         * chip was still reading for are late, and skipped */
        if (have_audio && video_audio_ready() &&
            (video_bcm_shown() || !TIME_BEFORE(current_tick,
                                               audio_hold_until)))
        {
            video_pcm_set_limit_ms(UINT32_MAX);
            video_pcm_release();
        }
        clock_ms = audio_master ? video_pcm_get_clock_ms() :
            paused ? clock_ms :
            (uint32_t)((current_tick - start_tick) * 1000 / HZ);
        if (audio_master &&
            (video_audio_failed() ||
             (!video_audio_is_active() && video_pcm_empty())))
        {
            audio_master = false;
            start_tick = current_tick -
                (long)((uint64_t)clock_ms * HZ / 1000u);
        }
        video_log_second(clock_ms);
        t0 = USEC_TIMER;
        video_bcm_osd(overlay_started &&
                      (paused || TIME_BEFORE(current_tick, overlay_until)),
                      redraw, clock_ms, duration_ms);
        video_log_max(VIDEO_LOG_DRAW, (USEC_TIMER - t0) / 1000);
        t0 = USEC_TIMER;
        more = video_bcm_tick((int64_t)clock_ms * 1000);
        video_log_max(VIDEO_LOG_IO, (USEC_TIMER - t0) / 1000);
        if (!more)
        {
            /* a chip that stopped or hung starts again where the audio
             * is, a few times a video */
            if (video_bcm_failed())
            {
                if (recoveries < VIDEO_BCM_RECOVERIES)
                    video_bcm_dark(true);
                if (++recoveries > VIDEO_BCM_RECOVERIES ||
                    video_bcm_recover((int64_t)clock_ms * 1000) < 0)
                {
                    video_bcm_dark(false);
                    splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                            "Video decoder stopped");
                    /* keeps the resume point, as the other errors do */
                    goto cleanup;
                }
                video_bcm_osd_forget();
                continue;
            }
            /* the last picture is up: on to the audio's end */
            if (!audio_master && clock_ms >= duration_ms)
                break;
        }
        t0 = USEC_TIMER;
        sleep(1);
        video_log_max(VIDEO_LOG_WAIT, (USEC_TIMER - t0) / 1000);
    }
    sample = video_sample_for_ms(&demux, clock_ms, &timing);
    result = action == VIDEO_INPUT_USB ? 2 :
        (action == VIDEO_INPUT_EXIT ? 1 : 0);
    if (result == 0)
        video_resume_clear(filepath);
    else
        video_resume_save(filepath, sample, demux.num_samples);
    video_marks_left(filepath, demux.num_samples ?
                     (uint64_t)sample * 1000 / demux.num_samples : 0,
                     result == 0);

cleanup:
    if (have_audio)
        video_audio_stop();
    if (bcm_open)
    {
        char summary[96];

        video_bcm_summary(summary, sizeof(summary));
        video_log_end(summary);
        if (!video_bcm_ends_warm())
            video_bcm_dark(true);
        /* What takes the panel back shows the framebuffer: black, not what
         * was there before the video, a dialog over the list */
        lcd_set_background(LCD_BLACK);
        lcd_clear_display();
        lcd_set_background(background);
        video_bcm_close();
    }
    else
        video_log_end(NULL);
    if (video_fd >= 0)
        close(video_fd);
    pcmbuf_fade(false, false);
    backlight_use_settings();
    if (!global_settings.bl_selective_actions)
        set_backlight_filter_keypress(global_settings.bl_filter_first_keypress);
    lcd_set_background(LCD_BLACK);
    lcd_clear_display();
    lcd_update();
    lcd_set_background(background);
    video_bcm_dark(false);
    if (cpu_boosted)
        cpu_boost(false);
    return result;
}
