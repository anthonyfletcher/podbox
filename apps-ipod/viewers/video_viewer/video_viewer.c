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
 * insertion makes the player leave and free it, and some memory is left
 * free throughout.
 *
 * Parts: the backlight, the USB hook, the entry point.
 ****************************************************************************/
#include <stdarg.h>
#include <stdio.h>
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

/* Left free beside the pinned buffer for whatever allocates meanwhile */
#define VV_HEADROOM (1024 * 1024)

static volatile bool vv_usb_pending;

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
    vv_usb_pending = true;
}

bool video_viewer_usb_pending(void)
{
    return vv_usb_pending;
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

int video_viewer(const char *file)
{
    struct viewport vp;
    size_t size;
    int handle, result;

    if (file == NULL || file[0] == '\0')
        return GO_TO_PREVIOUS;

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
        splashf(HZ * 2, ID2P(LANG_ERROR_FORMATSTR), "Not enough memory");
        return GO_TO_PREVIOUS;
    }
    size -= VV_HEADROOM;
    core_shrink(handle, core_get_data(handle), size);

    vv_usb_pending = false;
    add_event(SYS_EVENT_USB_INSERTED, vv_usb_inserted);
    push_current_activity(ACTIVITY_PLUGIN);
    viewportmanager_theme_enable(SCREEN_MAIN, false, &vp);

    /* The library's background passes wait: they take the disk and the
     * processor in turns long enough to make a picture late */
    bg_task_halt(0);
    result = video_h264_play(file, core_get_data(handle), size);
    bg_task_resume();

    remove_event(SYS_EVENT_USB_INSERTED, vv_usb_inserted);
    button_clear_queue();
    core_free(handle);
    video_osd_close();
    track_decode_hold_slot(false);
    viewportmanager_theme_undo(SCREEN_MAIN, false);
    pop_current_activity();

    if (result == 2)
        return GO_TO_ROOT;
    if (result == 3)
        return vv_play_as_audio(file);
    return GO_TO_PREVIOUS;
}
