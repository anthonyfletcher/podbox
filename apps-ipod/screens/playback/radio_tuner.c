/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Radio: the tuner, and the presets list for picking a station by name.
 *
 * The wheel moves a needle across the band. Between stations there is
 * static and the music is paused. Rested within REACH of a station for
 * TUNE_TICKS, the station comes in, joined live, mixed with the static by
 * how near the needle is; rested within a tenth of it for LOCK_TICKS, the
 * needle locks on and the station plays clear. Rested within AHEAD, the
 * station is started unheard, so it is already playing when it comes in,
 * and stopped again if the needle stays short of it: static alone is not
 * listening, and lets the player sleep. A fast turn starts nothing on the
 * way past. The mix is the playback channel's amplitude, so the volume
 * setting is never touched.
 * Previous and Next jump from station to station, Play pauses the station
 * and, pressed again or the needle moved, brings it back joined live; held
 * it stops. Menu leaves with the station still playing.
 * Select turns the wheel to the volume until it has rested VOLUME_TICKS, or
 * Select again; held, it opens the radio's menu, Stations first, or between
 * stations the presets themselves. Select and Play together run Now
 * Playing's action for them, where it suits a station.
 *
 * A theme's .fms draws it, reading the needle through radio_tuner_dial().
 * For a theme with none, the built-in tuner here draws it in the theme's UI
 * font and the screen's palette.
 *
 * Parts, in order:
 *   - state, colours and fonts
 *   - drawing: the theme's, and the built-in tuner
 *   - the presets list
 *   - the tuner, with its menu and Select + Play
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "font.h"
#include "audio.h"
#include "metadata.h"
#include "system/shutdown.h"
#include "lang.h"
#include "input/action.h"
#include "settings/settings.h"
#include "draw/viewport.h"
#include "draw/color.h"
#include "draw/grey_art.h"
#include "skin/skin_albumart_color.h"
#include "widgets/list.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "system/activity.h"
#include "system/app_util.h"
#include "system/appevents.h"
#include "skin/skin_engine.h"
#include "skin/wps_internals.h"
#include "skin/statusbar_skinned.h"
#include "pcm_mixer.h"
#include "audio/radio_static.h"
#ifdef HAVE_IDLE_SLEEP
#include "idle_sleep.h"
#endif
#include "audio/playback.h"
#include "audio/pcmbuf.h"
#include "playlist/playlist.h"
#include "playlist/stations.h"
#include "root_menu.h"
#include "wps.h"
#include "quick_screen.h"
#include "screens/shortcuts.h"
#include "screens/context_menu.h"
#include "system/volume.h"
#include "sound.h"
#include "radio_tuner.h"

#define TUNE_TICKS   (HZ / 4)
#define LOCK_TICKS   (HZ / 2)
/* How far either side of a station there is any of it, in tenths */
#define REACH        5
/* How near, in tenths, and how long rested, before a station is started
 * ahead of being heard */
#define AHEAD        15
#define AHEAD_TICKS  (HZ / 5)
/* How long rested short of it before it is stopped again */
#define AHEAD_HOLD   (HZ * 5)
/* How long the wheel stays on the volume after its last turn */
#define VOLUME_TICKS (HZ * 3)

#define VGAP(n)      ((n) * LCD_HEIGHT / 240)
#define HGAP(n)      ((n) * LCD_WIDTH / 320)
#define EDGE         HGAP(12)

/** State, colours and fonts **/

static struct
{
    int freq;                   /* the needle, tenths of a MHz */
    int locked;                 /* the preset it has locked on, or -1 */
    int tuned;                  /* the preset heard, locked or not, or -1 */
    int ahead;                  /* the preset started unheard, or -1 */
    int refused;                /* not to be tried again until it moves */
    bool paused;                /* Play paused the station heard */
    bool volume;                /* the wheel turns the volume */
    long moved;                 /* tick the needle last moved */
    bool asked;                 /* the erase warning has been answered */
    bool open;
    bool had_station;           /* a station has played under the tuner */
    struct gui_wps *skin;       /* the theme's .fms, or NULL */

    int font_ui, font_bold, ui_h;
    unsigned fg, bg, dim, accent, grid;
} t;

/* Where the needle was last left, for the next time Radio opens */
static int last_freq;

static void load_look(void)
{
    struct screen_palette p;

    t.font_ui = screens[SCREEN_MAIN].getuifont();
    t.font_bold = font_get_ui_bold();
    if (t.font_bold < 0)
        t.font_bold = t.font_ui;
    t.ui_h = font_get(t.font_ui)->height;

    dynamic_colors_screen(&p);
    t.fg = p.fg;
    t.bg = p.bg;
    t.dim = p.dim;
    t.accent = p.accent;
    t.grid = color_blend(t.bg, t.fg, 40);
#ifdef HAVE_LCD_SHADOW_GREY
    t.bg = grey_exact(t.bg);
    t.fg = grey_exact_apart(t.fg, t.bg);
    t.accent = t.fg;
    t.dim = grey_exact_apart(t.dim, t.bg);
    t.grid = t.dim;
#endif
}

/** Drawing: the theme's, and the built-in tuner **/

static int text_width(int font, const char *s)
{
    int w;

    lcd_setfont(font);
    lcd_getstringsize(s, &w, NULL);
    return w;
}

static void text(int font, int x, int y, unsigned colour, const char *s)
{
    lcd_setfont(font);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(colour);
    lcd_putsxy(x, y, s);
    lcd_set_drawmode(DRMODE_SOLID);
}

/* The band's x for a frequency */
static int band_x(int freq)
{
    int w = LCD_WIDTH - 2 * EDGE;

    return EDGE + (freq - STATION_FREQ_LO) * (w - 1)
                  / (STATION_FREQ_HI - STATION_FREQ_LO);
}

/* 0 to 1000: how much of a station the needle is on */
static int signal_strength(void)
{
    int off;

    if (stations_nearest(t.freq, &off) < 0 || off >= REACH)
        return 0;
    return 1000 - off * 1000 / REACH;
}

/* What the .fms reads. Its picture changes all at once when the lock
 * does, or the band, so those redraw it in full. */
const struct radio_dial *radio_tuner_dial(void)
{
    static struct radio_dial dial;

    if (!t.open)
        return NULL;
    dial.freq = t.freq;
    dial.station = t.tuned;
    dial.signal = t.locked >= 0 ? 1000 : signal_strength();
    return &dial;
}

static void track_changed(unsigned short id, void *param)
{
    (void)id;
    (void)param;
    skin_request_full_update(FM_SCREEN);
}

/* Whether the wheel is on the volume: until it rests. A .fms shows it as
 * %mv, which the same tick drives. */
static bool volume_on(void)
{
    if (t.volume && !TIME_BEFORE(current_tick,
                                 global_status.last_volume_change
                                 + VOLUME_TICKS))
        t.volume = false;
    return t.volume;
}

/* The track heard, or NULL between stations */
static struct mp3entry *on_air(void)
{
    return t.tuned >= 0 && stations_playing() == t.tuned
           ? audio_current_track() : NULL;
}

static void draw_skin(void)
{
    skin_update(FM_SCREEN, SCREEN_MAIN,
                skin_do_full_update(FM_SCREEN, SCREEN_MAIN)
                ? SKIN_REFRESH_ALL : SKIN_REFRESH_NON_STATIC);
    skin_flush_dirty();
}

static void draw(void)
{
    char buf[64];
    int y, x, f, s, bars;
    int band_y = LCD_HEIGHT / 2 + VGAP(4);
    int tick = VGAP(10);
    int label_every = LCD_WIDTH >= 240 ? 40 : 80;
    struct mp3entry *id3;

    lcd_set_background(t.bg);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_clear_display();

    /* The title, and the signal on the right as bars */
    y = VGAP(8);
    text(t.font_bold, EDGE, y, t.fg, str(LANG_RADIO));
    s = t.locked >= 0 ? 1000 : signal_strength();
    bars = (s * 5 + 999) / 1000;
    for (int i = 0; i < 5; i++)
    {
        int bh = (i + 1) * t.ui_h / 6;
        int bx = LCD_WIDTH - EDGE - (5 - i) * HGAP(7);

        lcd_set_foreground(i < bars ? t.accent : t.grid);
        lcd_fillrect(bx, y + t.ui_h - bh, HGAP(5), bh);
    }

    /* The station, or the frequency alone between stations */
    y = band_y - VGAP(16) - 2 * t.ui_h;
    snprintf(buf, sizeof(buf), "%d.%d", t.freq / 10, t.freq % 10);
    if (t.tuned >= 0)
    {
        char name[40];

        stations_name(t.tuned, name, sizeof(name));
        text(t.font_bold, EDGE, y, t.fg, name);
        text(t.font_ui, EDGE, y + t.ui_h, t.dim, buf);
    }
    else
        text(t.font_bold, EDGE, y, t.dim, buf);

    /* The band: a rule, a tick a MHz, a label every four or eight */
    lcd_set_foreground(t.grid);
    lcd_hline(EDGE, LCD_WIDTH - EDGE - 1, band_y + tick);
    for (f = 880; f <= STATION_FREQ_HI; f += 10)
    {
        int th = f % 20 == 0 ? tick : tick / 2;

        x = band_x(f);
        lcd_set_foreground(t.grid);
        lcd_vline(x, band_y + tick - th, band_y + tick);
        if (f % label_every == 0)
        {
            snprintf(buf, sizeof(buf), "%d", f / 10);
            int w = text_width(t.font_ui, buf);

            text(t.font_ui, MIN(MAX(x - w / 2, 0), LCD_WIDTH - w),
                 band_y + tick + VGAP(4), t.dim, buf);
        }
    }

    /* A mark where each station is */
    for (int i = 0; i < stations_count(); i++)
    {
        x = band_x(stations_freq(i));
        lcd_set_foreground(i == t.tuned ? t.accent : t.fg);
        lcd_fillrect(x - 1, band_y - VGAP(2), 3, VGAP(5));
    }

    /* The needle */
    x = band_x(t.freq);
    lcd_set_foreground(t.accent);
    lcd_fillrect(x - 1, band_y - VGAP(10), 2, tick + VGAP(14));

    /* The volume while the wheel turns it, in place of what is on */
    if (volume_on())
    {
        int lo = sound_min(SOUND_VOLUME), hi = sound_max(SOUND_VOLUME);
        int w = LCD_WIDTH - 2 * EDGE;

        y = LCD_HEIGHT - VGAP(10) - t.ui_h / 2 - VGAP(2);
        lcd_set_foreground(t.grid);
        lcd_fillrect(EDGE, y, w, VGAP(4));
        lcd_set_foreground(t.accent);
        lcd_fillrect(EDGE, y, (global_status.volume - lo) * w / (hi - lo),
                     VGAP(4));
        lcd_update();
        return;
    }

    /* What is on */
    id3 = on_air();
    if (id3 != NULL && id3->title != NULL)
    {
        snprintf(buf, sizeof(buf), "%s%s%s", id3->title,
                 id3->artist ? " - " : "", id3->artist ? id3->artist : "");
        text(t.font_ui, EDGE, LCD_HEIGHT - VGAP(10) - t.ui_h, t.fg, buf);
    }
    lcd_update();
}

/** The presets list **/

#define ROW_ADD    (-1)
#define ROW_RESET  (-2)

/* Add Station first, where it is found without scrolling past the band,
 * then the presets, then Reset Stations */
static int row_of(int n)
{
    if (n == 0)
        return ROW_ADD;
    return n - 1 < stations_count() ? n - 1 : ROW_RESET;
}

static const char *preset_name(int n, void *data, char *buf, size_t size)
{
    (void)data;
    switch (row_of(n))
    {
    case ROW_ADD:
        return str(LANG_ADD_STATION);
    case ROW_RESET:
        return str(LANG_RESET_STATIONS);
    default:
        stations_name(row_of(n), buf, size);
        return buf;
    }
}

static const char *addable_name(int n, void *data, char *buf, size_t size)
{
    (void)data;
    stations_addable_name(n, buf, size);
    return buf;
}

static int pending_remove = -1;

static int presets_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_CONTEXT)
    {
        int n = gui_synclist_get_sel_pos(lists);

        if (row_of(n) >= 0)
        {
            pending_remove = row_of(n);
            return ACTION_STD_CANCEL;
        }
    }
    return action;
}

/* The presets by name. Returns the one chosen, -1 for none, or -2 for the
 * root menu. */
static int presets_list(void)
{
    struct simplelist_info info;
    int selection = MAX(0, t.locked) + 1;

    for (;;)
    {
        pending_remove = -1;
        simplelist_info_init(&info, str(LANG_RADIO), stations_count() + 2,
                             NULL);
        info.get_name = preset_name;
        info.action_callback = presets_action;
        info.selection = MIN(selection, stations_count() + 1);
        if (simplelist_show_list(&info))
            return -2;

        if (pending_remove >= 0)
        {
            if (yesno_pop(str(LANG_REMOVE_STATION)))
            {
                if (pending_remove == t.locked)
                    t.locked = -1;
                else if (pending_remove < t.locked)
                    t.locked--;
                stations_remove(pending_remove);
            }
            selection = pending_remove + 1;
            continue;
        }
        if (info.selection < 0)
            return -1;

        switch (row_of(info.selection))
        {
        case ROW_ADD:
        {
            struct simplelist_info add;
            int n = stations_addable();

            if (n == 0)
            {
                splash(HZ, ID2P(LANG_STATIONS_FULL));
                break;
            }
            simplelist_info_init(&add, str(LANG_ADD_STATION), n, NULL);
            add.get_name = addable_name;
            if (simplelist_show_list(&add))
                return -2;
            if (add.selection >= 0)
            {
                t.locked = -1;
                stations_add(add.selection);
            }
            break;
        }
        case ROW_RESET:
            if (yesno_pop(str(LANG_RESET_STATIONS)))
            {
                splash(0, ID2P(LANG_WAIT));
                t.locked = -1;
                stations_reset();
            }
            break;
        default:
            return row_of(info.selection);
        }
        selection = info.selection;
    }
}

/** The tuner **/

/* Bring preset n in: play it, joined live, or carry on with it if it is
 * already the one playing. False, with nothing heard, if it cannot be. */
static bool tune_in(int n)
{
    static char path[MAX_PATH];         /* off the main stack */

    if (t.tuned == n)
        return true;
    /* Stopped, the station is tuned in again, live, as any other is */
    if (stations_playing() == n && audio_status())
    {
        if (audio_status() & AUDIO_STATUS_PAUSE)
            audio_resume();
        t.tuned = n;
        return true;
    }
    if (!t.asked)
    {
        t.asked = true;
        if (!warn_on_pl_erase())
        {
            t.asked = false;
            t.refused = n;
            return false;
        }
    }
    /* The static plays on while the station is built and the disk spins
     * up */
    if (!stations_tune(n))
    {
        t.refused = n;
        splash(HZ * 2, ID2P(LANG_SOUND_MIX_NONE));
        return false;
    }
    t.tuned = n;
    t.paused = false;
    /* The station's colours with the needle, not half a second later when
     * its track starts */
    if (playlist_peek(0, path, sizeof(path)))
        dynamic_colors_show_next(path);
    return true;
}

/* Out of reach of the station heard: the music pauses */
static void tune_out(void)
{
    if (t.tuned < 0)
        return;
    t.tuned = -1;
    if (stations_playing() >= 0 && (audio_status() & AUDIO_STATUS_PLAY)
        && !(audio_status() & AUDIO_STATUS_PAUSE))
        audio_pause();
}

/* Lock on preset n: the needle on its frequency, the station clear */
static void lock_on(int n)
{
    if (!tune_in(n))
        return;
    t.freq = stations_freq(n);
    t.locked = n;
}

/* The mix: the station louder and the static quieter the nearer the needle
 * is, and the station clear once locked. Silent while none is heard, so one
 * started ahead plays unheard until the needle reaches it. */
static void mix(void)
{
    /* Paused, the static is quiet too */
    int s = t.locked >= 0 || t.paused ? 1000
          : t.tuned >= 0 ? signal_strength() : 0;

#ifdef HAVE_IDLE_SLEEP
    /* and asleep, whose pause leaves the needle where it is */
    if (idle_sleep_asleep())
        radio_static_level(0);
    else
#endif
        radio_static_level(1000 - s);
    /* A pause and its resume fade this same amplitude: set under them, the
     * level jumps each pass, which crackles */
    if (t.paused || pcmbuf_fading())
        return;
    mixer_channel_set_amplitude(PCM_MIXER_CHAN_PLAYBACK,
                                (unsigned)((uint64_t)MIX_AMP_UNITY * s
                                           / 1000));
}

static void stop(void);

/* Start the station the needle is nearing, unheard, so it is playing by the
 * time it comes within reach; pause it again once the needle turns away, and
 * stop it once it rests short of it. Never where tuning in would ask about
 * the playlist playing. */
static void tune_ahead(int near, int off)
{
    bool rested = TIME_AFTER(current_tick, t.moved + AHEAD_HOLD);

    if (t.ahead >= 0 && (near != t.ahead || off >= AHEAD || rested))
    {
        /* stopped once rested, so it is joined live when it comes in */
        if (stations_playing() == t.ahead
            && (audio_status() & AUDIO_STATUS_PLAY)
            && !(audio_status() & AUDIO_STATUS_PAUSE))
        {
            if (rested)
                stop();
            else
                audio_pause();
        }
        t.ahead = -1;
    }
    if (near < 0 || off >= AHEAD || near == t.ahead || near == t.refused
        || stations_playing() == near || rested
        || !TIME_AFTER(current_tick, t.moved + AHEAD_TICKS))
        return;
    /* Stopped, a modified playlist is still the listener's to keep */
    if (!t.asked && stations_playing() < 0
        && ((audio_status() & AUDIO_STATUS_PLAY) || pl_erase_asks()))
        return;
    if (stations_tune(near))
        t.ahead = near;
    else
        t.refused = near;
}

/* Each pass: what the needle, rested or not, brings in */
static void follow_needle(void)
{
    int off, near = stations_nearest(t.freq, &off);
    bool reach = near >= 0 && off < REACH;

    stations_needle(t.freq);
    if (t.locked >= 0)
        return;
    if (t.tuned >= 0 && (!reach || near != t.tuned))
        tune_out();
    if (reach && near != t.refused
        && TIME_AFTER(current_tick, t.moved + TUNE_TICKS))
    {
        if (off <= 1 && TIME_AFTER(current_tick, t.moved + LOCK_TICKS))
            lock_on(near);
        else if (t.tuned < 0)
            tune_in(near);
    }
    if (t.tuned < 0)
        tune_ahead(near, off);
    else
        t.ahead = -1;
}

/* The paused station back on, as a radio's: joined where it would be by
 * now. Stopped first, so it starts as from a stop, at full level. */
static void unpause(void)
{
    int n = stations_playing();

    if (!t.paused)
        return;
    t.paused = false;
    if (n < 0 || !(audio_status() & AUDIO_STATUS_PAUSE))
        return;
    audio_stop();
    stations_tune(n);
}

static void jump(int dir)
{
    int count = stations_count(), i;

    if (count == 0)
        return;
    if (dir > 0)
    {
        for (i = 0; i < count && stations_freq(i) <= t.freq; i++)
            ;
        i = i == count ? 0 : i;
    }
    else
    {
        for (i = count - 1; i >= 0 && stations_freq(i) >= t.freq; i--)
            ;
        i = i < 0 ? count - 1 : i;
    }
    /* Paused, another station is simply tuned in; the same one, the only
     * one, comes back on */
    if (i == t.tuned)
        unpause();
    t.paused = false;
    lock_on(i);
}

static void move(int steps)
{
    t.freq += steps;
    if (t.freq < STATION_FREQ_LO)
        t.freq = STATION_FREQ_LO;
    if (t.freq > STATION_FREQ_HI)
        t.freq = STATION_FREQ_HI;
    t.moved = current_tick;
    unpause();
    t.refused = -1;
    if (t.locked >= 0 && stations_freq(t.locked) != t.freq)
        t.locked = -1;
}

/* As Now Playing hands the screen to its skin and takes it back */
static void begin_screen(struct viewport *vp)
{
    radio_static_start();
    if (t.skin != NULL)
    {
        viewportmanager_theme_enable(SCREEN_MAIN, skin_has_sbs(t.skin), NULL);
        skin_backdrop_show(t.skin->data->backdrop_id);
        lcd_clear_display();
        skin_request_full_update(FM_SCREEN);
        send_event(GUI_EVENT_ACTIONUPDATE, (void *)1);
        return;
    }
    load_look();
    viewportmanager_theme_enable(SCREEN_MAIN, false, vp);
}

/* The static is the tuner's: silent, and no longer letting the Sleep Timer
 * sleep, under anything else on screen */
static void end_screen(void)
{
    radio_static_level(0);
    radio_static_stop();
    if (t.skin != NULL)
    {
        screens[SCREEN_MAIN].scroll_stop();
        skin_backdrop_show(sb_get_backdrop(SCREEN_MAIN));
        viewportmanager_theme_undo(SCREEN_MAIN, skin_has_sbs(t.skin));
        return;
    }
    lcd_setfont(FONT_UI);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
}

/* The presets list, the tuner's screen ended. True to leave for the root
 * menu. */
static bool stations_screen(struct viewport *vp)
{
    int n, was = t.tuned;

    /* As an ordinary list, as Decades' is: under ACTIVITY_FM every step of
     * it repaints the status bar in full */
    push_current_activity(ACTIVITY_OPTIONSELECT);
    n = presets_list();
    pop_current_activity();
    begin_screen(vp);
    stations_prepare(t.freq);
    /* The band may have changed under the station heard, or lost it */
    if (was >= 0)
    {
        t.tuned = stations_playing();
        if (t.tuned < 0)
            audio_pause();
    }
    if (t.locked >= 0)
        t.locked = t.tuned;
    /* The others name presets by where they were: one started unheard
     * stops, and a refused one may be tried again */
    if (t.ahead >= 0 && t.tuned < 0 && stations_playing() >= 0
        && (audio_status() & AUDIO_STATUS_PLAY)
        && !(audio_status() & AUDIO_STATUS_PAUSE))
        audio_pause();
    t.ahead = t.refused = -1;
    if (n == -2)
        return true;
    if (n >= 0)
        lock_on(n);
    else if (t.locked < 0 && stations_count() > 0)
        t.moved = current_tick;
    return false;
}

/* Where it was, while the track still says: stopped, it says 0:00, and the
 * station would be joined at its start */
static void stop(void)
{
    if (stations_playing() >= 0)
        stations_save();
    audio_stop();
}

/* Whether Now Playing's Select + Play action 'act' suits a station: none
 * about the playlist, a book or the play position, nor Delete */
static bool hotkey_suits(int act)
{
    switch (act)
    {
    case HOTKEY_OFF:
    case HOTKEY_VIEW_PLAYLIST:
    case HOTKEY_DELETE:
    case HOTKEY_BOOKMARK:
    case HOTKEY_BOOKMARK_LIST:
    case HOTKEY_SPOKEN_SPEED:
    case HOTKEY_SCRUB:
        return false;
    }
    return true;
}

/* Runs 'act' over the tuner, on the track heard: a Select + Play action, or
 * HOTKEY_CONTEXT_MENU for the radio's menu. True to leave for '*go_to'. */
static bool run_action(int act, struct viewport *vp, int *go_to)
{
    struct mp3entry *id3 = on_air();
    bool out = true;
    int r;

    t.volume = false;
    end_screen();
    if (id3 == NULL)
        r = ONPLAY_STATIONS;
    else if (act == HOTKEY_CONTEXT_MENU)
        r = context_menu_show_radio(id3->path);
    else
        r = context_menu_wps_hotkey(id3->path, act);

    *go_to = GO_TO_ROOT;
    switch (r)
    {
    case ONPLAY_STATIONS:
        return stations_screen(vp);
    case ONPLAY_STOP:
        out = !global_settings.party_mode;
        if (out)
        {
            stop();
            *go_to = GO_TO_PREVIOUS;
        }
        break;
    case ONPLAY_LEAVE:
        *go_to = context_menu_leave_for();
        break;
    case ONPLAY_MAINMENU:
        break;
    case ONPLAY_REVEAL_FILE:
        *go_to = GO_TO_FILEBROWSER;
        break;
    case ONPLAY_GO_TO_LIBRARY:
        *go_to = GO_TO_ALBUM_COVERS_TRACKS;
        break;
    case ONPLAY_PLAYLIST:
        *go_to = GO_TO_PLAYLIST_VIEWER;
        break;
    default:
        /* Album Covers can start another playlist, which is Now Playing's */
        out = stations_playing() < 0 && audio_status();
        *go_to = GO_TO_WPS;
        break;
    }
    /* Begun again even to leave, as the tuner's exit ends it. Theme Options
     * can change the theme, and its .fms with it. */
    t.skin = skin_get_gwps_loaded(FM_SCREEN, SCREEN_MAIN);
    begin_screen(vp);
    return out;
}

/* Whether another playlist plays where a station did, one a car or dock
 * started: it and the buttons the accessory sends are Now Playing's. Not a
 * tune that found nothing to add, which leaves the playlist empty. */
static bool replaced(void)
{
    if (stations_playing() >= 0)
        t.had_station = true;
    else if (t.had_station && playlist_amount() > 0
             && (audio_status() & AUDIO_STATUS_PLAY)
             && !(audio_status() & AUDIO_STATUS_PAUSE))
        return true;
    return false;
}

int radio_tuner(void)
{
    struct viewport vp;
    int ret = GO_TO_PREVIOUS;
    int playing;

    if (global_settings.party_mode && audio_status())
    {
        splash(HZ, ID2P(LANG_PARTY_MODE));
        return GO_TO_PREVIOUS;
    }
    splash(0, ID2P(LANG_WAIT));
    if (stations_load() == 0)
    {
        splash(HZ * 2, ID2P(LANG_SOUND_MIX_NONE));
        return GO_TO_PREVIOUS;
    }

    memset(&t, 0, sizeof(t));
    t.locked = t.tuned = t.refused = t.ahead = -1;
    playing = stations_playing();
    if (playing >= 0)
    {
        t.freq = stations_freq(playing);
        t.asked = true;
        /* Paused, it stays so until Play; stopped, it is tuned in again
         * below; else it plays on */
        t.paused = (audio_status() & AUDIO_STATUS_PAUSE) != 0;
        if (audio_status())
        {
            t.locked = t.tuned = playing;
            playing = -1;
        }
    }
    else
        t.freq = last_freq != 0 ? last_freq : stations_freq(0);
    t.moved = current_tick;
    stations_prepare(t.freq);
    t.skin = skin_get_gwps_loaded(FM_SCREEN, SCREEN_MAIN);
    t.open = true;
    /* The .fms's music tags read the track as Now Playing's do */
    wps_state_init();

    push_current_activity(ACTIVITY_FM);
    /* Its screen shows no cover: the music first */
    playback_art_late(true);
    begin_screen(&vp);
    add_event(PLAYBACK_EVENT_TRACK_CHANGE, track_changed);
    add_event(PLAYBACK_EVENT_CUR_TRACK_READY, track_changed);
    if (playing >= 0)
        lock_on(playing);

    for (;;)
    {
        int action;

        if (replaced())
        {
            ret = GO_TO_WPS;
            goto leave;
        }
        follow_needle();
        mix();
        if (t.skin != NULL)
        {
            draw_skin();
            action = skin_wait_for_action(FM_SCREEN, CONTEXT_WPS, HZ / 10);
        }
        else
        {
            draw();
            action = get_action(CONTEXT_WPS, HZ / 10);
        }
        switch (action)
        {
        case ACTION_WPS_VOLUP:
        case ACTION_WPS_VOLDOWN:
            if (volume_on())
            {
                adjust_volume(action == ACTION_WPS_VOLUP ? 1 : -1);
                setvol();
            }
            else
                move(action == ACTION_WPS_VOLUP ? 1 : -1);
            break;
        case ACTION_WPS_SKIPNEXT:
            jump(1);
            break;
        case ACTION_WPS_SKIPPREV:
            jump(-1);
            break;
        case ACTION_WPS_PLAY:
            /* Party Mode refuses a pause, as Now Playing's does */
            if (global_settings.party_mode)
                break;
            if (t.paused)
                unpause();
            else if (t.tuned >= 0 && stations_playing() == t.tuned
                     && (audio_status() & AUDIO_STATUS_PLAY)
                     && !(audio_status() & AUDIO_STATUS_PAUSE))
            {
                audio_pause();
                t.paused = true;
            }
            break;
#ifdef HAVE_IDLE_SLEEP
        /* The hold itself, where Stop waits for the release. Its press is
         * not kept, so Play held on still sleeps. */
        case ACTION_WPS_LONG_PLAY:
#endif
        case ACTION_WPS_STOP:
            /* A long press of Play stops the radio and leaves, as Now
             * Playing's stops. Party Mode refuses it. */
            if (global_settings.party_mode)
                break;
            stop();
            action_wait_for_release();
            goto leave;
        case ACTION_WPS_BROWSE:
            t.volume = !volume_on();
            global_status.last_volume_change = t.volume ? current_tick : 0;
            break;
        case ACTION_WPS_CONTEXT:
            if (run_action(HOTKEY_CONTEXT_MENU, &vp, &ret))
                goto leave;
            break;
        case ACTION_WPS_HOTKEY:
        {
            int act = HK_CTX_GET(0, global_settings.context_wps);

            /* Between stations there is no track for it to act on */
            if (!hotkey_suits(act) || on_air() == NULL)
                break;
            if (run_action(act, &vp, &ret))
                goto leave;
            break;
        }
        case ACTION_WPS_QUICKSCREEN:
        {
            /* Menu held: the quick screen, or Shortcuts in its place, as
             * Now Playing's. A shortcut that goes elsewhere leaves. */
            int qs = QUICKSCREEN_GOTO_SHORTCUTS_MENU;

            t.volume = false;
            end_screen();
            if (!global_settings.shortcuts_replaces_qs)
                qs = quick_screen_quick(action);
            if (qs == QUICKSCREEN_GOTO_SHORTCUTS_MENU)
                ret = do_shortcut_menu(NULL);
            /* Either can change the theme, and its .fms with it */
            t.skin = skin_get_gwps_loaded(FM_SCREEN, SCREEN_MAIN);
            begin_screen(&vp);
            if (qs == QUICKSCREEN_IN_USB)
                ret = GO_TO_ROOT;
            if (ret != GO_TO_PREVIOUS)
                goto leave;
            break;
        }
        case ACTION_WPS_MENU:
        case ACTION_STD_CANCEL:
            goto leave;
        case ACTION_REDRAW:
            /* After a theme change: its .fms, or none */
            end_screen();
            t.skin = skin_get_gwps_loaded(FM_SCREEN, SCREEN_MAIN);
            begin_screen(&vp);
            break;
        case ACTION_NONE:
            break;
        default:
            /* The USB screen runs inside the handler, so the static goes
             * first or it plays on under it */
            if (action == SYS_USB_CONNECTED)
                radio_static_stop();
            if (default_event_handler(action) == SYS_USB_CONNECTED)
            {
                ret = GO_TO_ROOT;
                goto leave;
            }
            break;
        }
    }

leave:
    remove_event(PLAYBACK_EVENT_TRACK_CHANGE, track_changed);
    remove_event(PLAYBACK_EVENT_CUR_TRACK_READY, track_changed);
    radio_static_stop();
    playback_art_late(false);
    /* Left anywhere: the station that was playing carries on, clear */
    mixer_channel_set_amplitude(PCM_MIXER_CHAN_PLAYBACK, MIX_AMP_UNITY);
    if (t.tuned < 0 && stations_playing() >= 0
        && (audio_status() & AUDIO_STATUS_PAUSE))
        audio_resume();
    last_freq = t.freq;
    if (stations_playing() >= 0 && audio_status())
        stations_save();
    end_screen();
    t.open = false;
    pop_current_activity();
    return ret;
}
