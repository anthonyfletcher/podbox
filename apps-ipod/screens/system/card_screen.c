/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The card the player runs from has been taken out: a message box holds the
 * UI until it is back, as the USB screen does for a USB session. Playback
 * stops, the library and the directory cache let go of the card, and the
 * fonts close their files. Once the card is mounted again the theme,
 * settings and playlist come back, the track that was playing is loaded
 * paused where it stopped, so its art is back and a press carries on, the
 * firmware file is compared, and the library is updated, since the card
 * may have been changed elsewhere.
 *
 * The message is drawn with glyphs already in the font cache: the card that
 * holds the font files is gone.
 *
 * Parts, in order:
 *   - whether the screen is up, and whether the card is back
 *   - the screen: letting the card go, waiting, and coming back
 ****************************************************************************/

#include <stdbool.h>
#include "config.h"
#include "kernel.h"
#include "button.h"
#include "storage.h"
#include "mv.h"
#include "font.h"
#include "lang.h"
#include "audio.h"
#include "metadata.h"
#include "card_screen.h"
#include "draw/viewport.h"
#include "draw/transition.h"
#include "skin/skin_engine.h"   /* skin_inhibit_flush, skin_flush_dirty */
#include "playlist/playlist.h"
#include "settings/settings.h"
#include "system/shutdown.h"
#include "widgets/splash.h"
#include "screens/browse/browser.h" /* browser_flush, browser_card_returned */

static bool showing;

bool card_screen_showing(void)
{
    return showing;
}

/* Mounted again, not only seen in the slot */
static bool card_back(void)
{
    return storage_present(0) && volume_present(0);
}

void card_screen_run(void)
{
    if (showing)
        return;
    showing = true;

    /* Where playback was, to load it again paused */
    bool was_playing = audio_status() & AUDIO_STATUS_PLAY;
    struct mp3entry *id3 = was_playing ? audio_current_track() : NULL;
    int index = playlist_get_current()->index;
    unsigned long elapsed = id3 ? id3->elapsed : 0;
    unsigned long offset = id3 ? id3->offset : 0;

    transition_cancel();
    audio_stop();
    browser_flush();
    font_disable_all();

    FOR_NB_SCREENS(i)
    {
        screens[i].set_viewport(NULL);
        screens[i].scroll_stop();
        screens[i].backlight_on();
        viewportmanager_theme_enable(i, false, NULL);
    }
    splashf(0, "%s\n%s", str(LANG_CARD_REMOVED), str(LANG_CARD_PUT_BACK));

    while (!card_back())
    {
        long event = button_get_w_tmo(HZ / 2);

        /* Power off, and a USB session's acknowledgement, still go through;
         * a card event is this screen's own */
        if (IS_SYSEVENT(event) && event != SYS_HOTSWAP_INSERTED
            && event != SYS_HOTSWAP_EXTRACTED && event != SYS_FS_CHANGED)
            default_event_handler(event);
    }

    skin_inhibit_flush(true);
    font_enable_all();
    settings_apply(true);
    if (playlist_resume() >= 0 && was_playing && index < playlist_amount())
    {
        playlist_start(index, elapsed, offset);
        audio_pause();
    }
    FOR_NB_SCREENS(i)
    {
        screens[i].backlight_on();
        viewportmanager_theme_undo(i, false);
    }
    skin_inhibit_flush(false);
    skin_flush_dirty();

    showing = false;
    check_bootfile(true);
    browser_card_returned();
}
