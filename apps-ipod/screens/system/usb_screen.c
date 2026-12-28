/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/usb_screen.c
 * Copyright (C) 2002 Björn Stenberg
 * GNU General Public License (version 2+)
 *
 * The USB connection screen shown while the device is mounted: the theme's
 * "usb image" with the message under it, or without one a plain message box
 * over whatever was on screen; plus HID keypad handling, and the wheel as
 * volume while the player is a sound card, with a meter in the message
 * showing it.
 *
 * The skin never draws this screen. See usb_screen_fix_viewports().
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <limits.h>
#include "kernel.h"
#include "input/action.h"
#include "font.h"
#include "lang.h"
#include "usb.h"
#include "usb_core.h"
#include "input/usb_keymaps.h"
#include "settings/settings.h"
#include "led.h"
#include "system/appevents.h"
#include "usb_screen.h"
#include "draw/viewport.h"
#include "draw/progress_bar.h"
#include "draw/transition.h"
#include "skin/skin_engine.h"   /* skin_inhibit_flush, skin_flush_dirty */
#include "playlist/playlist.h"
#include "system/activity.h"
#include "system/shutdown.h"
#include "widgets/splash.h"
#include "system/volume.h"      /* adjust_volume */
#include "sound.h"              /* sound_min, sound_max */
#include "system/app_util.h"    /* core_load_bmp */
#include "system/debug_log.h"
#include "core_alloc.h"
#include "skin/skin_albumart_color.h" /* dynamic_colors_screen */
#include "viewers/text_viewer/text_viewer.h" /* text_viewer_places_changed */
#include "screens/shortcuts.h"  /* shortcuts_file_changed */
#include "database/sound_index.h" /* sound_index_file_changed */

int usb_keypad_mode;
static bool usb_hid;

/* The theme's image, loaded with the theme because the disk is the host's
 * for the whole session. Movable: its address is fetched at each draw, never
 * kept. */
static int usb_image = CLB_ALOC_ERR;
static struct bitmap usb_image_bm;

void usb_screen_image_init(void)
{
    const char *file = global_settings.usb_image_file;
    ssize_t size;

    usb_image = core_free(usb_image);
    if (!file[0] || file[0] == '-')
        return;
    usb_image = core_load_bmp(file, &usb_image_bm, FORMAT_MONO, &size, NULL);
    if (usb_image <= 0)
        debug_log(DEBUG_LOG_SKIN, "usb image %s: cannot load", file);
    else if (usb_image_bm.width > LCD_WIDTH
             || usb_image_bm.height > LCD_HEIGHT)
    {
        debug_log(DEBUG_LOG_SKIN, "usb image %s: larger than the screen",
                  file);
        usb_image = core_free(usb_image);
    }
}

#ifdef USB_ENABLE_AUDIO
/* While the computer has the sound card's stream open, a meter at the foot
 * of the message shows the volume, empty while it is muted. Polled from the
 * event loop, so a change made on the computer shows within half a second. */
#define VOLUME_NONE  INT_MIN        /* no meter */
static int volume_shown = VOLUME_NONE;

/* Where usb_image_draw() put the meter, so a step redraws it alone */
static struct { int x, y, w, h; } meter_rect[NB_SCREENS];

/* The meter under the image's lines, its ground filled first so a lower
 * level clears what a higher one drew */
static void image_meter_draw(struct screen *screen)
{
    const int min = sound_min(SOUND_VOLUME);
    const int s = screen->screen_type;
    struct viewport vp, *last;
    struct screen_palette pal;

    vp.buffer = NULL;
    vp.flags  = VP_DEFAULT_FLAGS;
    viewport_set_fullscreen(&vp, s);
    last = screen->set_viewport(&vp);

    dynamic_colors_screen(&pal);
    screen->set_drawmode(DRMODE_SOLID);
    screen->set_foreground(pal.bg);
    screen->fillrect(meter_rect[s].x, meter_rect[s].y,
                     meter_rect[s].w, meter_rect[s].h);
    screen->set_foreground(pal.fg);
    screen->set_background(pal.bg);
    progress_bar_draw(screen, meter_rect[s].x, meter_rect[s].y,
                      meter_rect[s].w, meter_rect[s].h, volume_shown - min,
                      volume_ceiling() - min,
                      global_settings.progress_bar_radius);
    screen->update_viewport_rect(meter_rect[s].x, meter_rect[s].y,
                                 meter_rect[s].w, meter_rect[s].h);
    screen->set_viewport(last);
}

static void volume_bar_update(void);
#endif

static int handle_usb_events(void)
{

    /* Don't return until we get SYS_USB_DISCONNECTED or SYS_TIMEOUT */
    while(1)
    {
        int button;
        if (usb_hid)
        {
            button = get_hid_usb_action();

            /* On mode change, we need to refresh the screen */
            if (button == ACTION_USB_HID_MODE_SWITCH_NEXT ||
                    button == ACTION_USB_HID_MODE_SWITCH_PREV)
            {
                break;
            }
        }
        else
        {
            button = button_get_w_tmo(HZ/2);
            /* hid emits the event in get_action */
            send_event(GUI_EVENT_ACTIONUPDATE, NULL);
        }

        switch(button)
        {
            case SYS_USB_DISCONNECTED:
                return 1;
            case SYS_CHARGER_DISCONNECTED:
                reset_runtime();
                break;
            case SYS_TIMEOUT:
                break;
#ifdef USB_ENABLE_AUDIO
            /* The player is the computer's sound card: the wheel sets the
             * codec's volume, as the host's own volume requests do; while
             * the host has it muted, the volume unmuting brings back. */
            case BUTTON_SCROLL_FWD:
            case BUTTON_SCROLL_FWD|BUTTON_REPEAT:
            case BUTTON_SCROLL_BACK:
            case BUTTON_SCROLL_BACK|BUTTON_REPEAT:
                if (!usb_audio_get_active())
                    break;
                if (usb_audio_get_muted())
                    usb_audio_set_unmute_volume(volume_stepped(
                        usb_audio_get_unmute_volume(),
                        (button & BUTTON_SCROLL_FWD) ? 1 : -1));
                else
                    adjust_volume((button & BUTTON_SCROLL_FWD) ? 1 : -1);
                break;
#endif
        }
#ifdef USB_ENABLE_AUDIO
        volume_bar_update();
#endif

    }

    return 0;
}

static void usb_screen_fix_viewports(struct screen *screen,
                                     struct viewport *parent)
{
    /* No theme for the whole USB session: full screen, no SBS, no backdrop, and
     * no skin update at any point. The message below is plain fill and text
     * drawing, which is all this screen does.
     *
     * Themes cannot draw the USB screen here, deliberately: the connect window
     * is the wrong place to spend CPU. Cooperative scheduling means a long
     * non-yielding stretch
     * starves the USB thread whatever its priority, and the host has
     * SET_ADDRESS outstanding -- when it gives up, the port wedges and only a
     * physical unplug clears it. Treat any work added between here and
     * usb_acknowledge() as USB-critical, and note that threads owing a
     * SYS_USB_CONNECTED ack delay the handover the same way. */
    viewportmanager_theme_enable(screen->screen_type, false, parent);

    if (usb_hid)
    {
        /* Every mode's name is drawn after the fonts close, so its glyphs
         * are cached now */
        int i = 0, langid;
        while ((langid = keypad_mode_name_get(i++)) >= 0)
            font_getstringsize(str(langid), NULL, NULL, parent->font);
    }
}

/* With USB HID on, the keypad mode's name, the message's third line */
static const char *usb_mode_name(void)
{
    int langid = usb_hid ? keypad_mode_name_get(usb_keypad_mode) : -1;
    return langid >= 0 ? str(langid) : NULL;
}

/* The image centred on a screen filled with the background, the message's
 * lines under it, and its dark pixels in the foreground: both colours as the
 * dynamic colours give them. The whole screen is sent, where a splash sends
 * only its box. */
static void usb_image_draw(struct screen *screen)
{
    const char *lines[] = { str(LANG_USB_CONNECTED),
                            str(LANG_USB_EJECT_BEFORE_DISCONNECT),
                            usb_mode_name() };
    unsigned nlines = lines[2] ? 3 : 2;
    struct viewport vp, *last;
    struct screen_palette pal;
    int w, h, y, text_w = 0, meter_h = 0;

    /* Trap: viewport_set_fullscreen() reads buffer before setting it */
    vp.buffer = NULL;                   /* the default framebuffer */
    vp.flags  = VP_DEFAULT_FLAGS;
    viewport_set_fullscreen(&vp, screen->screen_type);
    last = screen->set_viewport(&vp);
    h = font_get(vp.font)->height;
#ifdef USB_ENABLE_AUDIO
    if (volume_shown != VOLUME_NONE)
        meter_h = h / 2 + h;        /* a meter a line high, half a line down */
#endif

    dynamic_colors_screen(&pal);
    screen->set_drawmode(DRMODE_SOLID);
    screen->set_foreground(pal.bg);
    screen->fillrect(0, 0, vp.width, vp.height);
    screen->set_foreground(pal.fg);
    screen->set_drawmode(DRMODE_FG);

    y = MAX(0, (vp.height - usb_image_bm.height - h / 2 - (int)nlines * h
                - meter_h) / 2);
    screen->mono_bitmap(core_get_data(usb_image),
                        (vp.width - usb_image_bm.width) / 2, y,
                        usb_image_bm.width, usb_image_bm.height);
    y += usb_image_bm.height + h / 2;
    for (unsigned i = 0; i < nlines; i++, y += h)
    {
        font_getstringsize(lines[i], &w, NULL, vp.font);
        screen->putsxy((vp.width - w) / 2, y, lines[i]);
        text_w = MAX(text_w, w);
    }
#ifdef USB_ENABLE_AUDIO
    if (meter_h)
    {
        /* as wide as the widest line */
        const int s = screen->screen_type;
        meter_rect[s].x = (vp.width - text_w) / 2;
        meter_rect[s].y = y + h / 2;
        meter_rect[s].w = text_w;
        meter_rect[s].h = h;
        image_meter_draw(screen);
    }
#endif

    screen->set_drawmode(DRMODE_SOLID);
    screen->update();
    screen->set_viewport(last);
}

/* The screen filled with the background, then sent whole once the box is on
 * it. Trap: the box alone over the screen it came from shows a band of
 * cleared ground round it -- the theme is off, so the framebuffer no longer
 * holds what the LCD still shows. */
static void usb_ground(bool send)
{
    FOR_NB_SCREENS(i)
    {
        struct screen *screen = &screens[i];
        struct viewport vp, *last;
        struct screen_palette pal;

        vp.buffer = NULL;
        vp.flags  = VP_DEFAULT_FLAGS;
        viewport_set_fullscreen(&vp, screen->screen_type);
        last = screen->set_viewport(&vp);
        if (send)
            screen->update();
        else
        {
            dynamic_colors_screen(&pal);
            screen->set_drawmode(DRMODE_SOLID);
            screen->set_foreground(pal.bg);
            screen->fillrect(0, 0, vp.width, vp.height);
        }
        screen->set_viewport(last);
    }
}

/* The message's box, with the volume meter at its foot while there is one.
 * Drawn over itself, it sends only the box. */
static void usb_message(void)
{
    int current = 0, total = 0;

#ifdef USB_ENABLE_AUDIO
    if (volume_shown != VOLUME_NONE)
    {
        const int min = sound_min(SOUND_VOLUME);
        current = volume_shown - min;
        total = volume_ceiling() - min;
    }
#endif
    if (usb_mode_name())
        splash_meter(current, total, "%s\n%s\n%s", str(LANG_USB_CONNECTED),
                     str(LANG_USB_EJECT_BEFORE_DISCONNECT), usb_mode_name());
    else
        splash_meter(current, total, "%s\n%s", str(LANG_USB_CONNECTED),
                     str(LANG_USB_EJECT_BEFORE_DISCONNECT));
}

/* Without an image, the message in a centred box, the same one every other
 * modal in the UI uses, on the background.
 *
 * Plain fill, bitmap and text drawing, never the skin engine or the disk, so
 * this is safe to repeat after the storage handover. */
static void usb_screens_draw(void)
{
    FOR_NB_SCREENS(i)
        screens[i].backlight_on();

    if (usb_image > 0)
        FOR_NB_SCREENS(i)
            usb_image_draw(&screens[i]);
    else
    {
        usb_ground(false);
        usb_message();
        usb_ground(true);
    }
}

#ifdef USB_ENABLE_AUDIO
static void volume_bar_update(void)
{
    bool was_shown = volume_shown != VOLUME_NONE;
    int level = !usb_audio_get_active() ? VOLUME_NONE
              : usb_audio_get_muted()   ? sound_min(SOUND_VOLUME)
              : global_status.volume;

    if (level == volume_shown)
        return;
    volume_shown = level;

    if ((level != VOLUME_NONE) != was_shown)
        usb_screens_draw();     /* the message gains or loses a line */
    else if (usb_image > 0)
        FOR_NB_SCREENS(i)
            image_meter_draw(&screens[i]);
    else
        usb_message();
}
#endif

void gui_usb_screen_run(bool early_usb, intptr_t seqnum)
{

    struct viewport usb_screen_vps_ar[NB_SCREENS];

    /* Shown at once: nothing here waits in get_action() to slide to it */
    transition_cancel();
    push_current_activity(ACTIVITY_USBSCREEN);

    usb_hid = global_settings.usb_hid;
    usb_keypad_mode = global_settings.usb_keypad_mode;
#ifdef USB_ENABLE_AUDIO
    volume_shown = VOLUME_NONE;
#endif

    FOR_NB_SCREENS(i)
    {
        struct screen *screen = &screens[i];
        /* we might be coming from anywhere, and the originating screen
         * can't be practically expected to cleanup the UI because
         * we're invoked via default_event_handler(), therefore we make a
         * generic cleanup here */
        screen->set_viewport(NULL);
        screen->scroll_stop();
        usb_screen_fix_viewports(screen, &usb_screen_vps_ar[i]);
    }

    /* Draw the message once here -- before the fonts are closed and before the
     * mass-storage handoff -- so its glyphs get cached while the fonts are
     * still open and the app still owns storage. */
    usb_screens_draw();

    /* Then let the USB thread run. It is raised to PRIORITY_REALTIME the moment
     * a host is seen (usb.c, usb_set_host_present), but scheduling is
     * cooperative: priority only chooses among ready threads at a switch point,
     * so the full-screen flush above starves it for its whole duration -- with
     * SET_ADDRESS outstanding on the host.
     *
     * Trap: not before the scroll_stop() above. Until then the scrolling lines
     * of the screen we came from are still registered, and the scroll thread
     * paints them into the framebuffer off its own timer, on top of whatever is
     * there. */
    yield();

    if(!early_usb)
    {
        /* The font system leaves the .fnt fd's open, so we need for force close them all */
        font_disable_all();
    }

    usb_acknowledge(SYS_USB_CONNECTED_ACK, seqnum);

    while (1)
    {
        if (handle_usb_events())
            break;
        /* Reached only on a USB-HID keypad mode switch; repaint (the message's
         * glyphs are already cached from the pre-handoff draw above). */
        usb_screens_draw();
    }

    if (global_settings.usb_keypad_mode != usb_keypad_mode)
    {
        global_settings.usb_keypad_mode = usb_keypad_mode;
        settings_save();
    }


    /* One repaint on the way out, not a burst of them. Everything from here to
     * the flush below rebuilds the theme -- fonts reopened and reloaded,
     * settings re-applied, the theme stack popped -- and popping the stack
     * fires GUI_EVENT_ACTIONREDRAW, which would otherwise draw and transfer the
     * status bar on its own before the screen underneath has been redrawn.
     *
     * This holds off skin flushes only. playlist_resume() opens with its own
     * "Loading..." splash, which draws and flushes directly and still shows. */
    skin_inhibit_flush(true);

    text_viewer_places_changed();
    shortcuts_file_changed();
    sound_index_file_changed();
    if(!early_usb)
    {
        font_enable_all();
        /* Not pretty, reload all settings so fonts are loaded again correctly */
        settings_apply(true);
        /* Reload playlist */
        playlist_resume();
    }

    FOR_NB_SCREENS(i)
    {
        screens[i].backlight_on();
        viewportmanager_theme_undo(i, false);
    }

    skin_inhibit_flush(false);
    skin_flush_dirty();

    pop_current_activity();
}
