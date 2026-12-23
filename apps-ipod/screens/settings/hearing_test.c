/***************************************************************************
 * GNU General Public License (version 2+)
 * The hearing test, and the result it keeps. Each ear hears seven tones,
 * 1 kHz to 8 kHz, then 500 and 250 Hz, then 1 kHz again; the listener
 * turns each down until it is gone and up until it is only just heard.
 * The tones bypass the DSP (hearing_tone.c), so whatever would colour them
 * on the way out is set aside for the test and put back on every way out:
 * playback pauses, the balance centres, the codec's own bass and treble go
 * flat, Loudness's and Hearing Correction's volume make-up stops, and
 * Keyclick is quiet, as its click would take the tone's mixer channel. The
 * volume is the codec's alone, never the owner's: global_status.volume
 * keeps the owner's throughout, so a power-off mid-test saves nothing of
 * the test's, and volume_hold() keeps anything else from setting it.
 * A level is in tenths of a dB against full scale at 0 dB volume, split
 * between the codec's volume and the sine's own amplitude, which stays
 * between -40 and -6 dBFS so that it is clean in 16 bits. The test never
 * plays louder than 6 dB under a full-scale sine at the owner's volume, so
 * it does not start with the volume muted.
 * With a headphone correction set, each tone is moved by the correction's
 * response at its frequency, so the test hears the ears through corrected
 * headphones and the result is the listener's own.
 * The screens draw in the colours built-in screens take, from the theme's
 * fonts, like the EQ editor.
 * Parts, in order:
 *   - the test's order, state, colours and fonts
 *   - setting the sound aside and back
 *   - playing a level
 *   - drawing
 *   - the screens
 ****************************************************************************/

#include "config.h"
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "string-extra.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "font.h"
#include "button.h"
#include "audio.h"
#include "sound.h"
#include "timefuncs.h"
#include "fixedpoint.h"
#include "lang.h"
#include "input/action.h"
#include "settings/settings.h"
#include "speech/talk.h"
#include "system/volume.h"
#include "system/shutdown.h"
#include "draw/viewport.h"
#include "draw/color.h"
#include "draw/grey_art.h"
#include "draw/text_wrap.h"
#include "skin/skin_albumart_color.h"
#include "widgets/splash.h"
#include "widgets/yesno.h"
#include "widgets/dialog_prose.h"
#include "audio/hearing_tone.h"
#include "audio/sound_feedback.h"
#ifdef HAVE_IDLE_SLEEP
#include "idle_sleep.h"
#endif
#include "root_menu.h"
#include "eq_settings.h"
#include "eq_curve.h"
#include "eq_correction.h"
#include "hearing_fit.h"
#include "hearing_correction.h"
#include "hearing_test.h"

/** the test's order, state, colours and fonts **/

/* Tone indexes into hearing_tone_hz, per ear; the last is the retest */
static const unsigned char order[] = { 2, 3, 4, 5, 1, 0, 2 };
#define PER_EAR     ((int)ARRAYLEN(order))
#define STEPS       (2 * PER_EAR)
/* The right ear first, as an audiometer does */
#define STEP_EAR(s) ((s) < PER_EAR ? HEARING_RIGHT : HEARING_LEFT)

#define LEVEL_STEP  20          /* tenths of a dB a click */
#define START_UNDER 200         /* a tone starts this far under the most */
#define DIG_MAX     (-60)       /* the sine's level, tenths of a dBFS */
#define DIG_MIN     (-400)

#define VGAP(n)     ((n) * LCD_HEIGHT / 240)
#define HGAP(n)     ((n) * LCD_WIDTH / 320)
#define EDGE        HGAP(10)

static struct
{
    int step;
    int level;                  /* tenths of a dB */
    int corr[HEARING_TONES];    /* the correction at each tone, from 1 kHz */
    bool corrected;
    int owner_volume;           /* dB */
    int vol_min;
    bool was_playing;
    bool set_aside;
    struct hearing_result r;

    int font_ui, font_bold, font_small;
    int ui_h, small_h, row, srow;
    unsigned fg, bg, dim, grid, accent, accent2, warn;
} t;

static void load_colours(void)
{
    struct screen_palette p;

    dynamic_colors_screen(&p);
    t.fg = p.fg;
    t.bg = p.bg;
    t.dim = p.dim;
    t.accent = p.accent;
    t.accent2 = p.fg;           /* the left ear: the accent pair can match */
    t.grid = color_blend(t.bg, t.fg, 28);
    t.warn = LCD_RGBPACK(255, 90, 74);
#ifdef HAVE_LCD_SHADOW_GREY
    /* Flat greys off the ground's: the right ear at full contrast, the left
     * a step down */
    t.bg = grey_exact(t.bg);
    t.fg = grey_exact_apart(t.fg, t.bg);
    t.accent = t.fg;
    t.warn = t.fg;
    t.dim = grey_exact_apart(t.dim, t.bg);
    t.accent2 = t.dim;
    t.grid = grey_exact_apart(t.grid, t.bg);
#endif
}

static void load_fonts(void)
{
    t.font_ui = screens[SCREEN_MAIN].getuifont();
    t.font_bold = font_get_ui_bold();
    t.font_small = font_get_ui_small();
    t.ui_h = font_get(t.font_ui)->height;
    t.small_h = font_get(t.font_small)->height;
    t.row = t.ui_h + VGAP(6);
    t.srow = t.small_h + VGAP(5);
}

/* Headphone Correction's response at each tone against 1 kHz, as it plays
 * with the equaliser on */
static void load_correction(void)
{
    static struct eq_curve c;
    static struct eq_band_setting bands[EQ_CORRECTION_MAX];
    int n = global_settings.eq_enabled ? eq_correction_bands(bands) : 0;
    int at_1k;

    memset(t.corr, 0, sizeof t.corr);
    t.corrected = n > 0;
    if (!t.corrected)
        return;
    eq_curve_init(&c, eq_dsp_frequency());
    for (int b = 0; b < n && b < EQ_NUM_BANDS; b++)
        eq_curve_set_band(&c, b, &bands[b]);
#define POINT(hz) ((eq_curve_position(hz) * (EQ_CURVE_POINTS - 1) \
                    + 32768) >> 16)
    at_1k = eq_curve_total(&c, POINT(1000));
    for (int k = 0; k < HEARING_TONES; k++)
        t.corr[k] = (eq_curve_total(&c, POINT(hearing_tone_hz[k]))
                     - at_1k) / 10;
#undef POINT
}

/** setting the sound aside and back **/

/* The volume's make-up while the test plays: none. A NULL function would
 * leave the last make-up standing in sound.c. */
static int no_gain(int volume)
{
    (void)volume;
    return 0;
}

static bool no_click(int action, void *data)
{
    (void)action;
    (void)data;
    return false;
}

static void set_aside(void)
{
    if (t.set_aside)
        return;
    t.set_aside = true;
    t.owner_volume = global_status.volume;
    t.vol_min = sound_min(SOUND_VOLUME);
    t.was_playing = (audio_status() & (AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE))
                    == AUDIO_STATUS_PLAY;
    if (t.was_playing)
        audio_pause();
    volume_hold(true);
    sound_set_dsp_gain_fn(no_gain);
    sound_set_balance(0);
#ifdef AUDIOHW_HAVE_BASS
    sound_set_bass(0);
#endif
#ifdef AUDIOHW_HAVE_TREBLE
    sound_set_treble(0);
#endif
}

static void wait_silent(void)
{
    long until = current_tick + HZ / 5;

    hearing_tone_stop();
    while (!hearing_tone_silent() && TIME_BEFORE(current_tick, until))
        sleep(1);
}

static void put_back(void)
{
    if (!t.set_aside)
        return;
    t.set_aside = false;
    wait_silent();
    volume_hold(false);
    global_status.volume = t.owner_volume;
    sound_set_balance(global_settings.balance);
#ifdef AUDIOHW_HAVE_BASS
    sound_set_bass(global_settings.bass);
#endif
#ifdef AUDIOHW_HAVE_TREBLE
    sound_set_treble(global_settings.treble);
#endif
    loudness_update();          /* its make-up, and the owner's volume */
    if (t.was_playing)
        audio_resume();
}

/** playing a level **/

static int level_max(void)
{
    return t.owner_volume * 10 + DIG_MAX;
}

static int level_min(void)
{
    return t.vol_min * 10 + DIG_MIN;
}

static int floor_div(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* Plays the step's tone at t.level, with the correction folded in */
static void play_level(void)
{
    int k = order[t.step % PER_EAR];
    int p = MIN(t.level + t.corr[k], level_max());
    int vol = -floor_div(-(p - DIG_MAX), 10);   /* the least that reaches p */
    int dig, amp;

    vol = MAX(t.vol_min, MIN(vol, t.owner_volume));
    dig = MAX(DIG_MIN, MIN(p - vol * 10, DIG_MAX));
    amp = (int)(((int64_t)32767 * fp_factor(((long)dig << 16) / 10, 16)) >> 16);

    wait_silent();
    sound_set_volume(vol);
    global_status.volume = t.owner_volume;
    hearing_tone_start(hearing_tone_hz[k], STEP_EAR(t.step), amp);
}

static void begin_step(void)
{
    t.level = MAX(level_min(), t.owner_volume * 10 - START_UNDER);
    play_level();
}

/** drawing **/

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

static void text_right(int font, int right, int y, unsigned colour,
                       const char *s)
{
    text(font, right - text_width(font, s), y, colour, s);
}

static void text_centre(int font, int y, unsigned colour, const char *s)
{
    text(font, (LCD_WIDTH - text_width(font, s)) / 2, y, colour, s);
}

/* A paragraph's height, wrapped to the screen's text width */
static int wrapped_h(int font, const char *s)
{
    return text_wrap_count(s, LCD_WIDTH - 2 * EDGE, font)
           * font_get(font)->height;
}

static int wrapped(int font, int y, unsigned colour, const char *s,
                   char align)
{
    lcd_setfont(font);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(colour);
    int lines = text_wrap_draw(&screens[SCREEN_MAIN], s, EDGE, y,
                               LCD_WIDTH - 2 * EDGE, align);
    lcd_set_drawmode(DRMODE_SOLID);
    return y + lines * font_get(font)->height;
}

/* Anti-aliased, centred at (cx, cy) in sixteenths of a pixel, radius r16
 * likewise, as the EQ editor's band markers: coverage is (r - distance)
 * across the one-pixel edge, taken without a square root. */
static void disc16(int cx, int cy, int r16, unsigned colour)
{
    lcd_set_foreground(colour);
    for (int y = (cy - r16) >> 4; y <= (cy + r16) >> 4; y++)
    {
        int dy = y * 16 + 8 - cy;
        for (int x = (cx - r16) >> 4; x <= (cx + r16) >> 4; x++)
        {
            int dx = x * 16 + 8 - cx;
            int e = r16 * r16 - dx * dx - dy * dy;
            int cov = e <= 0 ? 0
                    : (e * LCD_BLEND_OPAQUE + 16 * r16) / (32 * r16);
            lcd_blendrect(x, y, 1, 1, MIN(cov, LCD_BLEND_OPAQUE));
        }
    }
}

/* A filled dot of radius r pixels, centred on the pixel (x, y) */
static void dot(int x, int y, int r, unsigned colour)
{
    disc16(x * 16 + 8, y * 16 + 8, r * 16 + 8, colour);
}

/* Column x covered from top16 to bot16, sixteenths of a pixel, the end
 * pixels by how much of them the span takes */
static void span16(int x, int top16, int bot16, unsigned colour)
{
    lcd_set_foreground(colour);
    for (int y = top16 >> 4; y <= (bot16 - 1) >> 4; y++)
    {
        int a = MAX(top16, y * 16), b = MIN(bot16, y * 16 + 16);
        if (b > a)
            lcd_blendrect(x, y, 1, 1, (b - a) * LCD_BLEND_OPAQUE / 16);
    }
}

/* A line w16 thick from (xa, ya) to (xb, yb), pixels, xa < xb: each column
 * spans where the line enters and leaves it, so a steep run leaves no gap */
static void line16(int xa, int ya, int xb, int yb, int w16, unsigned colour)
{
    for (int x = xa; x < xb; x++)
    {
        int y0 = ya * 16 + 8 + (yb - ya) * 16 * (x - xa) / (xb - xa);
        int y1 = ya * 16 + 8 + (yb - ya) * 16 * (x + 1 - xa) / (xb - xa);
        span16(x, MIN(y0, y1) - w16 / 2, MAX(y0, y1) + w16 / 2, colour);
    }
}

/* A ring w pixels wide: a disc, then the ground's disc inside it */
static void ring(int x, int y, int r, int w, unsigned colour)
{
    dot(x, y, r, colour);
    disc16(x * 16 + 8, y * 16 + 8, (r - w) * 16 + 8, t.bg);
}

static void clear(void)
{
    lcd_set_background(t.bg);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_clear_display();
}

static void draw_title(const char *left, const char *right, unsigned colour)
{
    text(t.font_bold, EDGE,
         VGAP(4) + (t.row - font_get(t.font_bold)->height) / 2, t.fg, left);
    if (right)
        text_right(t.font_small, LCD_WIDTH - EDGE,
                   VGAP(4) + (t.row - t.small_h) / 2, colour, right);
}

static int foot_top(void)
{
    return LCD_HEIGHT - VGAP(4) - t.row - t.srow;
}

/* Two lines each side under a rule: the small font over the bold */
static void draw_footer(const char *l1, const char *l2,
                        const char *r1, const char *r2)
{
    int foot = foot_top();
    int y1 = foot + (t.srow - t.small_h) / 2;
    int y2 = foot + t.srow + (t.row - font_get(t.font_bold)->height) / 2;

    lcd_set_foreground(t.grid);
    lcd_hline(EDGE, LCD_WIDTH - EDGE - 1, foot - VGAP(3));
    if (l1)
        text(t.font_small, EDGE, y1, t.dim, l1);
    if (l2)
        text(t.font_bold, EDGE, y2, t.fg, l2);
    if (r1)
        text_right(t.font_small, LCD_WIDTH - EDGE, y1, t.dim, r1);
    if (r2)
        text_right(t.font_bold, LCD_WIDTH - EDGE, y2, t.fg, r2);
}

static void format_hz(char *buf, size_t len, int hz)
{
    if (hz >= 1000)
        snprintf(buf, len, "%d kHz", hz / 1000);
    else
        snprintf(buf, len, "%d Hz", hz);
}

static void format_db(char *buf, size_t len, int tenths)
{
    snprintf(buf, len, "%s%d.%d dB", tenths < 0 ? "-" : "+",
             abs(tenths) / 10, abs(tenths) % 10);
}

static void draw_testing(void)
{
    char buf[32];
    int k = order[t.step % PER_EAR];
    int foot = foot_top();
    int gap = (LCD_WIDTH - 2 * EDGE) / STEPS;
    int dot_r = MAX(2, gap / 6);
    /* Bottom up: the dots, the instruction, the tone, then the rings in the
     * room left under the title */
    int dots_y = foot - VGAP(8) - dot_r - 2;
    int turn_y = dots_y - dot_r - VGAP(10)
                 - wrapped_h(t.font_small, str(LANG_HEARING_TURN));
    int tone_y = turn_y - VGAP(2) - font_get(t.font_bold)->height;
    int top = VGAP(4) + t.row, bottom = tone_y - VGAP(6);
    int cy = (top + bottom) / 2;
    int r = MIN(HGAP(24), (bottom - top) / 2 - 1);

    clear();
    snprintf(buf, sizeof buf, str(LANG_HEARING_STEP_OF), t.step + 1, STEPS);
    draw_title(str(STEP_EAR(t.step) == HEARING_RIGHT ? LANG_HEARING_RIGHT_EAR
                                                     : LANG_HEARING_LEFT_EAR),
               buf, t.dim);

    /* A tone and two rings round it */
    if (r >= 6)
    {
        int w = MAX(1, r / 12);
        ring(LCD_WIDTH / 2, cy, r, w, color_blend(t.bg, t.accent, 80));
        ring(LCD_WIDTH / 2, cy, r * 7 / 12, w,
             color_blend(t.bg, t.accent, 160));
        dot(LCD_WIDTH / 2, cy, MAX(2, r / 5), t.accent);
    }

    format_hz(buf, sizeof buf, hearing_tone_hz[k]);
    text_centre(t.font_bold, tone_y, t.fg, buf);
    wrapped(t.font_small, turn_y, t.dim, str(LANG_HEARING_TURN), 'c');

    for (int s = 0; s < STEPS; s++)
    {
        int x = EDGE + gap * s + gap / 2;
        unsigned c = STEP_EAR(s) == HEARING_RIGHT ? t.accent : t.accent2;
        if (s < t.step)
            dot(x, dots_y, dot_r, c);
        else if (s == t.step)
            ring(x, dots_y, dot_r + 2, 1, t.fg);
        else
            ring(x, dots_y, dot_r, 1, t.grid);
    }

    snprintf(buf, sizeof buf, "%d dB", t.level / 10);
    draw_footer(str(LANG_HEARING_TONE_LEVEL), buf, str(LANG_HEARING_SELECT),
                str(LANG_HEARING_I_HEAR_IT));
    lcd_update();
}

static int strength_lang(int s)
{
    return s == HEARING_LIGHT ? LANG_HEARING_LIGHT
         : s == HEARING_STRONG ? LANG_HEARING_STRONG
         : s == HEARING_MEDIUM ? LANG_HEARING_MEDIUM : LANG_OFF;
}

static void draw_result(const struct hearing_result *r, int strength)
{
    static const char *const tone_short[HEARING_TONES] =
        { "250", "500", "1k", "2k", "4k", "8k" };
    int sf[HEARING_EARS][HEARING_TONES];
    int foot = foot_top();
    int lab = foot - VGAP(6) - t.srow;
    int legend = VGAP(4) + t.row;
    int y0 = legend + t.srow + VGAP(6);
    int y1 = lab - VGAP(6);
    int x0 = EDGE + text_width(t.font_small, "-20") + HGAP(6);
    int x1 = LCD_WIDTH - EDGE - HGAP(6);
    int range = 200, most, ear, tone;
    char buf[48], db[16];
    const char *note;
    unsigned note_colour = t.dim;

    hearing_shortfall(r->thr, sf);
    for (int e = 0; e < HEARING_EARS; e++)
        for (int k = 0; k < HEARING_TONES; k++)
            while (sf[e][k] > range)
                range += 100;
#define PX(k) (x0 + (x1 - x0) * (k) / (HEARING_TONES - 1))
#define PY(v) (y0 + (y1 - y0) * (v) / range)

    clear();
    if (hearing_varies(r))
    {
        note = str(LANG_HEARING_VARIES);
        note_colour = t.warn;
    }
    else if (!r->correction[0])
        note = str(LANG_HEARING_INCLUDES_HEADPHONES);
    else
        note = str(LANG_HEARING_RELATIVE);
    draw_title(str(LANG_HEARING_YOUR_HEARING), note, note_colour);

    /* The legend, right-aligned: a dot and each ear's name */
    {
        int right = LCD_WIDTH - EDGE, ly = legend + (t.srow - t.small_h) / 2;
        int dr = MAX(2, t.small_h / 5);
        for (int e = HEARING_RIGHT; e >= HEARING_LEFT; e--)
        {
            const char *name = str(e == HEARING_RIGHT ? LANG_RIGHT : LANG_LEFT);
            unsigned c = e == HEARING_RIGHT ? t.accent : t.accent2;
            int w = text_width(t.font_small, name);
            text(t.font_small, right - w, ly, t.dim, name);
            dot(right - w - HGAP(4) - dr, ly + t.small_h / 2, dr, c);
            right -= w + HGAP(4) + 2 * dr + HGAP(12);
        }
    }

    for (int v = 0; v <= range; v += range / 2)
    {
        lcd_set_foreground(v ? t.grid : color_blend(t.bg, t.fg, 90));
        lcd_hline(x0, x1, PY(v));
        snprintf(buf, sizeof buf, v ? "-%d" : "0", v / 10);
        text_right(t.font_small, x0 - HGAP(6), PY(v) - t.small_h / 2, t.dim,
                   buf);
    }
    for (int k = 0; k < HEARING_TONES; k++)
        text(t.font_small, PX(k) - text_width(t.font_small, tone_short[k]) / 2,
             lab + (t.srow - t.small_h) / 2, t.dim, tone_short[k]);

    for (int e = 0; e < HEARING_EARS; e++)
    {
        unsigned c = e == HEARING_RIGHT ? t.accent : t.accent2;
        for (int k = 0; k + 1 < HEARING_TONES; k++)
            line16(PX(k), PY(sf[e][k]), PX(k + 1), PY(sf[e][k + 1]),
                   MAX(16, HGAP(2) * 16), c);
        for (int k = 0; k < HEARING_TONES; k++)
            dot(PX(k), PY(sf[e][k]), MAX(1, HGAP(3)), c);
    }
#undef PX
#undef PY

    most = hearing_most_boost(r, strength, &ear, &tone);
    if (most > 0)
    {
        format_hz(db, sizeof db, hearing_tone_hz[tone]);
        snprintf(buf, sizeof buf, "%s, %s", str(LANG_HEARING_MOST_BOOST), db);
        format_db(db, sizeof db, most);
        char right[48];
        snprintf(right, sizeof right, "%s %s",
                 str(ear == HEARING_RIGHT ? LANG_RIGHT : LANG_LEFT), db);
        draw_footer(str(LANG_HEARING_CORRECTION), str(strength_lang(strength)),
                    buf, right);
    }
    else
        draw_footer(str(LANG_HEARING_CORRECTION), str(strength_lang(strength)),
                    str(LANG_HEARING_MOST_BOOST),
                    str(LANG_HEARING_NONE_NEEDED));
    lcd_update();
}

/** the screens **/

/* The strength the wheel moves through on the result screen */
static int step_strength(int s, int dir)
{
    s += dir;
    return MAX(HEARING_LIGHT, MIN(s, HEARING_STRONG));
}

/* Returns 1 to keep, 0 to drop, MENU_ATTACHED_USB */
static int result_screen(const struct hearing_result *r, bool fresh)
{
    int strength = global_settings.hearing_correction;

    if (strength == HEARING_OFF)
        strength = HEARING_MEDIUM;
    while (true)
    {
        draw_result(r, strength);
        int action = get_action(CONTEXT_SETTINGS, HZ / 2);

        switch (action)
        {
        case ACTION_SETTINGS_INC:
        case ACTION_SETTINGS_INCREPEAT:
        case ACTION_SETTINGS_DEC:
        case ACTION_SETTINGS_DECREPEAT:
        {
            int dir = action == ACTION_SETTINGS_INC
                      || action == ACTION_SETTINGS_INCREPEAT ? 1 : -1;
            strength = step_strength(strength, dir);
            if (!fresh)
            {
                global_settings.hearing_correction = strength;
                hearing_apply();
            }
            if (global_settings.talk_menu)
                talk_id(strength_lang(strength), false);
            break;
        }
        case ACTION_STD_OK:
            if (fresh)
                global_settings.hearing_correction = strength;
            return 1;
        case ACTION_STD_CANCEL:
            if (!fresh)
                return 1;
            if (yesno_pop(str(LANG_HEARING_DISCARD)))
                return 0;
            break;
        case ACTION_NONE:
            if (dynamic_colors_needs_repaint())
                load_colours();
            break;
        default:
            if (default_event_handler(action) == SYS_USB_CONNECTED)
                return MENU_ATTACHED_USB;
            break;
        }
    }
}

/* Events that neither leave the screen nor touch the sound: handled with
 * the test's sound left as it is */
static bool event_quiet(long action)
{
    return action == SYS_BATTERY_UPDATE
#ifdef HAVE_IDLE_SLEEP
        || action == SYS_SLEEP_FLUSH
#endif
        || action == SYS_ACCESSORY_CONNECTED;
}

/* Returns 0 when left or done, MENU_ATTACHED_USB */
static int run_test(void)
{
    t.step = 0;
    set_aside();
    begin_step();
    while (true)
    {
        draw_testing();
        keyclick_set_callback(no_click, NULL);
        int action = get_action(CONTEXT_SETTINGS, HZ / 10);

#ifdef HAVE_HEADPHONE_DETECTION
        if (!headphones_inserted())
        {
            put_back();
            splash(HZ * 2, str(LANG_HEARING_UNPLUGGED));
            return 0;
        }
#endif
        switch (action)
        {
        case ACTION_SETTINGS_INC:
        case ACTION_SETTINGS_INCREPEAT:
        case ACTION_SETTINGS_DEC:
        case ACTION_SETTINGS_DECREPEAT:
        {
            int dir = action == ACTION_SETTINGS_INC
                      || action == ACTION_SETTINGS_INCREPEAT ? 1 : -1;
            int level = MAX(level_min(), MIN(t.level + dir * LEVEL_STEP,
                                             level_max()));
            if (level != t.level)
            {
                t.level = level;
                play_level();
            }
            break;
        }
        case ACTION_STD_OK:
        {
            int e = STEP_EAR(t.step), i = t.step % PER_EAR;
            if (i == PER_EAR - 1)
                t.r.retest[e] = t.level;
            else
                t.r.thr[e][order[i]] = t.level;
            if (++t.step == STEPS)
            {
                put_back();
                return 0;
            }
            begin_step();
            break;
        }
        case ACTION_STD_CANCEL:
            put_back();
            return -1;
        case ACTION_NONE:
            break;
        default:
            if (action & SYS_EVENT)
            {
                if (event_quiet(action))
                {
                    default_event_handler(action);
                    break;
                }
                put_back();
                if (default_event_handler(action) == SYS_USB_CONNECTED)
                    return MENU_ATTACHED_USB;
                set_aside();
                play_level();
            }
            break;
        }
    }
}

static void begin_screen(struct viewport *vp)
{
    load_fonts();
    load_colours();
    viewportmanager_theme_enable(SCREEN_MAIN, false, vp);
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    cpu_boost(true);
#endif
}

static void end_screen(void)
{
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    cpu_boost(false);
#endif
    lcd_setfont(FONT_UI);
    viewportmanager_theme_undo(SCREEN_MAIN, true);
}

/* The start, in the theme's dialog: true to begin */
static bool ask(void)
{
    static char body[512];

    strlcpy(body, str(LANG_HEARING_INTRO), sizeof body);
    strlcat(body, "\n\n", sizeof body);
    strlcat(body, str(LANG_HEARING_HOW), sizeof body);
    if (!t.corrected)
    {
        strlcat(body, "\n\n", sizeof body);
        strlcat(body, str(LANG_HEARING_NO_CORRECTION), sizeof body);
    }
    return dialog_prose_confirm(str(LANG_HEARING_TEST), body,
                                str(LANG_SOUND_SCAN_START),
                                str(LANG_SOUND_SCAN_NOT_NOW), true);
}

int hearing_test_screen(void)
{
    struct viewport vp;
    int ret = 0;

    memset(&t, 0, sizeof t);
    load_correction();

    /* Menu during the test comes back here */
    while (ask())
    {
        if (global_status.volume <= sound_min(SOUND_VOLUME))
        {
            splash(HZ * 3, str(LANG_HEARING_VOLUME_UP));
            break;
        }
        begin_screen(&vp);
        int got = run_test();
        if (got < 0)
        {
            end_screen();
            continue;
        }
        if (got == 0 && t.step == STEPS)
        {
            struct tm *tm = get_time();
            t.r.year = tm->tm_year + 1900;
            t.r.month = tm->tm_mon + 1;
            t.r.day = tm->tm_mday;
            if (t.corrected)
                eq_correction_name(t.r.correction, sizeof t.r.correction);
            got = result_screen(&t.r, true);
            if (got == 1)
            {
                hearing_keep(&t.r);
                hearing_apply();
                settings_save();
            }
        }
        if (got == MENU_ATTACHED_USB)
            ret = got;
        put_back();
        end_screen();
        break;
    }

    return ret;
}

int hearing_result_screen(void)
{
    struct viewport vp;
    const struct hearing_result *r = hearing_result();
    int was = global_settings.hearing_correction, ret;

    if (!r)
    {
        splash(HZ * 2, str(LANG_HEARING_NO_RESULT));
        return 0;
    }
    memset(&t, 0, sizeof t);
    begin_screen(&vp);
    ret = result_screen(r, false);
    end_screen();
    if (global_settings.hearing_correction != was)
        settings_save();
    return ret == MENU_ATTACHED_USB ? ret : 0;
}
