/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video viewer's entry point: what the h264_player plugin's
 * plugin_start() did, for a player linked into the core.
 *
 * The player borrows the codec thread for the sound track, so it takes the
 * codec slot as a sound scan does (track_decode.c): held first, so a dock
 * cannot start playback in between, then playback stopped and its codec
 * unloaded, so the next track loads its codec again. Its buffer is the
 * audio buffer, pinned: the decoder and the codec hold raw pointers into
 * it. A pinned block blocks the compaction a USB connect needs, so a USB
 * insertion makes the player leave and free it, and play on if no host
 * speaks; some memory is left free throughout.
 *
 * Parts: the backlight, the USB hook, the .mp4 probe, the entry point.
 ****************************************************************************/
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "backlight.h"
#include "button.h"
#include "core_alloc.h"
#include "splash.h"
#include "lang.h"
#include "metadata.h"
#include "metadata_parsers.h"
#include "file.h"
#include "events.h"
#include "audio.h"
#include "appevents.h"
#include "settings/settings.h"
#include "draw/viewport.h"
#include "system/activity.h"
#include "system/app_util.h"
#include "audio/codec_thread.h"
#include "audio/track_decode.h"
#include "playlist/playlist.h"
#include "root_menu.h"
#include "video_playback.h"
#include "video_viewer.h"
#include "video_osd.h"
#include "system/bg_task.h"
#include "screens/system/usb_choice.h"
#include "usb.h"
#ifdef USB_ENABLE_AUDIO
#include "usbstack/usb_audio.h"
#endif
#include "idle_sleep.h"
#include "misc.h"

/* Left free beside the pinned buffer for whatever allocates meanwhile */
#define VV_HEADROOM (1024 * 1024)
/* A host that has not spoken this long after the insertion is a charger */
#define VV_HOST_WAIT (2 * HZ)

static volatile bool vv_usb_pending;
static long vv_usb_tick;
/* SYS_USB_CONNECTED taken and owed its answer, with its number */
static bool vv_usb_owed;
static intptr_t vv_usb_seq;
/* SYS_POWEROFF or SYS_REBOOT taken, handed on once the video has left */
static long vv_owed_event;

void backlight_ignore_timeout(void)
{
    if (global_settings.backlight_timeout > 0)
        backlight_set_timeout(0);
#if CONFIG_CHARGING
    if (global_settings.backlight_timeout_plugged > 0)
        backlight_set_timeout_plugged(0);
#endif
}

void backlight_use_settings(void)
{
    backlight_set_timeout(global_settings.backlight_timeout);
#if CONFIG_CHARGING
    backlight_set_timeout_plugged(global_settings.backlight_timeout_plugged);
#endif
}

void error_splashf(int ticks, const char *fmt, ...)
{
    char msg[64];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    splashf(ticks, ID2P(LANG_ERROR_FORMATSTR), msg);
}

/* On the USB thread, before the exclusive-storage request */
static void vv_usb_inserted(unsigned short id, void *event_data)
{
    (void)id; (void)event_data;
    vv_usb_tick = current_tick;
    vv_usb_pending = true;
}

bool video_viewer_usb_pending(void)
{
    return vv_usb_pending || vv_usb_owed;
}

void video_viewer_usb_connected(intptr_t seq)
{
    vv_usb_owed = true;
    vv_usb_seq = seq;
}

void video_viewer_owe_event(long event)
{
    vv_owed_event = event;
}

bool video_viewer_event_owed(void)
{
    return vv_owed_event != 0;
}

void video_viewer_clear_buttons(void)
{
    long button;

    /* a posted BUTTON_NONE is not the end of the queue */
    while (!button_queue_empty())
    {
        button = button_get(false);
        if (button == SYS_USB_CONNECTED)
            video_viewer_usb_connected(button_get_data());
        else if (button == SYS_POWEROFF || button == SYS_REBOOT)
            video_viewer_owe_event(button);
        else if (IS_SYSEVENT(button))
            default_event_handler(button);
    }
}

/* After the buffer went for an insertion: whether a host that may take the
 * disk spoke within VV_HOST_WAIT. Else it was a charger, a host that wants
 * no storage (a dock, a car, Charge Only) or the cable is gone again. A
 * host counts as wanting the disk until it settles, which it has the same
 * time to do. */
static bool vv_host_spoke(void)
{
    long until = vv_usb_tick + VV_HOST_WAIT;

    while (usb_inserted() &&
           (!usb_host_is_present() || usb_host_wants_storage())
           && TIME_BEFORE(current_tick, until))
        sleep(HZ/20);
    return usb_inserted() && usb_host_wants_storage();
}

/* An MP4 with no video, such as AAC music, plays as audio */
static int vv_play_as_audio(const char *file)
{
    if (!warn_on_pl_erase())
        return GO_TO_PREVIOUS;
    if (playlist_create(NULL, NULL) < 0 ||
        playlist_insert_track(NULL, file, PLAYLIST_INSERT_LAST,
                              false, true) < 0)
    {
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR), "Cannot play file");
        return GO_TO_PREVIOUS;
    }
    playlist_start(0, 0, 0);
    return GO_TO_WPS;
}

/* One play of the file. `again` is set when a charger, not a host, made it
 * leave: the video goes on from its resume point. */
static int vv_play(const char *file, bool *again)
{
    struct viewport vp;
    size_t size;
    int handle, result;

#ifdef USB_ENABLE_AUDIO
    /* The mixer is the video's until it has put the rate back; a stream
     * the computer has already started keeps it */
    usb_audio_set_local_owner(true);
    if (usb_audio_get_active() && usb_audio_get_playing())
    {
        usb_audio_set_local_owner(false);
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR),
                "The computer is playing through the Sound Card");
        return GO_TO_PREVIOUS;
    }
#endif

    /* Over the screen it was chosen from, before the activity and the
     * theme change, which leave an empty page to be drawn over; it stays
     * until the video's first picture replaces it */
    splash(0, "Loading video...");

    track_decode_hold_slot(true);
    if (audio_status() != 0)
        audio_stop();
    if (codec_loaded() != AFMT_UNKNOWN)
        codec_unload();

    /* before the buffer takes the memory a font loads into */
    video_osd_open();
    handle = core_alloc_maximum(&size, &buflib_ops_locked);
    if (handle <= 0 || size <= 2 * VV_HEADROOM)
    {
        if (handle > 0)
            core_free(handle);
        video_osd_close();
        track_decode_hold_slot(false);
#ifdef USB_ENABLE_AUDIO
        usb_audio_set_local_owner(false);
#endif
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR), "Not enough memory");
        return GO_TO_PREVIOUS;
    }
    size -= VV_HEADROOM;
    core_shrink(handle, core_get_data(handle), size);

    vv_usb_pending = false;
    vv_usb_owed = false;
    vv_owed_event = 0;
    add_event(SYS_EVENT_USB_INSERTED, vv_usb_inserted);
    push_current_activity(ACTIVITY_PLUGIN);
    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);

    /* The library's background passes wait: they take the disk and the
     * processor in turns long enough to make a picture late. The Sleep
     * Timer's end sleeps rather than powering off: the video pauses, and
     * leaves at its resume point. */
    bg_task_halt(0);
#ifdef HAVE_IDLE_SLEEP
    idle_sleep_set_quiet_sound(true);
#endif
    usb_choice_hold(true);
    result = video_h264_play(file, core_get_data(handle), size);
    usb_choice_hold(false);
#ifdef HAVE_IDLE_SLEEP
    idle_sleep_set_quiet_sound(false);
#endif
#ifdef USB_ENABLE_AUDIO
    usb_audio_set_local_owner(false);
#endif
    bg_task_resume();

    remove_event(SYS_EVENT_USB_INSERTED, vv_usb_inserted);
    video_viewer_clear_buttons();
    core_free(handle);
    video_osd_close();
    track_decode_hold_slot(false);
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    pop_current_activity();

    /* default_event_handler() answers with the number of the last event
     * taken, so the connect goes back in the queue with its own */
    if (vv_usb_owed)
    {
        button_queue_post(SYS_USB_CONNECTED, vv_usb_seq);
        if (vv_owed_event)
            button_queue_post(vv_owed_event, 0);
        return GO_TO_ROOT;
    }
    /* back here only if the shutdown was cancelled */
    if (vv_owed_event)
    {
        default_event_handler(vv_owed_event);
        return GO_TO_PREVIOUS;
    }
    if (result == 2)
    {
        if (!vv_host_spoke())
            *again = true;
        return GO_TO_ROOT;
    }
    if (result == 3)
        return vv_play_as_audio(file);
    return GO_TO_PREVIOUS;
}

bool video_viewer_takes(const char *file)
{
    const char *dot = strrchr(file, '.');
    struct mp3entry *id3;
    bool video = false;
    int handle, fd;

    if (dot == NULL || strcasecmp(dot, ".mp4") != 0)
        return false;
    /* an mp3entry is too large for the main stack */
    handle = core_alloc_ex(sizeof(*id3), &buflib_ops_locked);
    if (handle <= 0)
        return false;
    id3 = core_get_data(handle);
    wipe_mp3entry(id3);
    fd = open(file, O_RDONLY);
    if (fd >= 0)
    {
        get_mp4_metadata(fd, id3);
        video = id3->has_video;
        close(fd);
    }
    core_free(handle);
    return video;
}

int video_viewer(const char *file)
{
    bool again;
    int ret;

    if (file == NULL || file[0] == '\0')
        return GO_TO_PREVIOUS;
    do
    {
        again = false;
        ret = vv_play(file, &again);
    } while (again);
    return ret;
}
