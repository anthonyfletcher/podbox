/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * What CheckWPS links instead of the rest of the firmware.
 *
 * The parser is the real one from apps-ipod/skin/, so it reaches for whatever
 * the running firmware would have: a buflib heap, a status bar, the playback
 * engine, and every callback named by the settings table. None of that is
 * needed to answer "does this skin parse", so it is answered here instead.
 *
 * The rule is the one apps-ipod/sim/README.md states: a stub must fail the way
 * its caller already handles. Each group below says what its callers do with
 * the answer.
 *
 * Parts, in order:
 *   - the allocator, which always fails, and the bitmap loader, which does not
 *   - screen furniture: the status bar, the skinned list, the theme
 *   - the two settings lookups the parser makes, and the .cfg line check
 *   - the settings table's callbacks, which are addresses and nothing more
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#include "config.h"
#include "file.h"
#include "lcd.h"
#include "pcm_sink.h"
#include "pcm.h"
#include "font.h"
#include "buflib.h"
#include "debug.h"
#include "core_alloc.h"
#include "system/app_util.h"
#include "system/app_buffer.h"
#include "system/debug_log.h"
#include "settings/settings.h"
#include "settings/settings_list.h"
#include "settings/menu_layout.h"
#include "draw/screen_access.h"
#include "draw/viewport.h"
#include "draw/icon.h"
#include "widgets/list.h"
#include "skin/skin_engine.h"
#include "checkwps.h"

extern bool debug_wps;   /* checkwps.c: the -v flag */

/* ------------------------------------------------------------------------
 * The allocator, and the bitmap loader
 * --------------------------------------------------------------------- */

/* Nothing the parser allocates from the core is read back before it returns.
 * A failed core_alloc() leaves the skin tree in the parse buffer, which is
 * where CheckWPS looks at it, and leaves wps_data->wps_loaded false, which
 * only the render side asks about. So the allocator refuses everything and
 * the handle table is never reached. */
struct buflib_context core_ctx;

int core_alloc(size_t size) { (void)size; return 0; }

int core_alloc_ex(size_t size, struct buflib_callbacks *ops)
{
    (void)size; (void)ops; return 0;
}

int core_free(int handle) { (void)handle; return 0; }
void core_pin(int handle) { (void)handle; }
void core_unpin(int handle) { (void)handle; }

/* The one allocation that has to answer truthfully. Every skin bitmap goes
 * through here and a negative return aborts the parse -- which is the right
 * answer for a bitmap that is missing, and the wrong one for a bitmap that is
 * merely too large to hold. Opening the file settles the first question, and
 * CheckWPS has no opinion on the second. */
int core_load_bmp(const char *filename, struct bitmap *bm, const int bmformat,
                  ssize_t *buf_reqd, struct buflib_callbacks *ops)
{
    int fd = open(filename, O_RDONLY);

    (void)bm; (void)bmformat; (void)ops;

    if (fd < 0)
    {
        *buf_reqd = CLB_READ_ERR;
        return CLB_ALOC_ERR;
    }
    close(fd);
    *buf_reqd = 0;
    return 1;
}

/* The parse buffer, which the parser asks the application layer for. Twice the
 * 5G's 512KB, because a parsed skin is about twice its size here: a 64-bit
 * host stores the parser's offsets as pointers, eight bytes where the player
 * uses four. Any smaller and a skin that loads on the player fails here. */
static char parse_buffer[1024 * 1024];

void *app_get_buffer(size_t *buffer_size, const char *owner)
{
    (void)owner;
    *buffer_size = sizeof(parse_buffer);
    return parse_buffer;
}

/* ------------------------------------------------------------------------
 * Screen furniture
 * --------------------------------------------------------------------- */

/* The info viewport is the one cross-file channel between skins: every
 * viewport a .wps declares without colours of its own is filled from this one
 * by viewport_set_defaults(). Name an .sbs before a .wps on the command line
 * and checkwps.c stashes the .sbs's %Vi here, so the .wps resolves the way it
 * does on the player; with no .sbs it stays empty and viewport_set_defaults()
 * falls back to the full screen.
 *
 * The title is a separate matter: the parser's %Lt handling records a request
 * that nothing later reads. */
struct viewport *sb_skin_get_info_vp(enum screen_type screen)
{
    (void)screen;
    return checkwps_have_sbs_info_vp ? &checkwps_sbs_info_vp : NULL;
}

const char *sb_get_persistent_title(enum screen_type screen)
{
    (void)screen; return NULL;
}

bool sb_set_title_text(const char *title, enum themable_icons icon,
                       enum screen_type screen)
{
    (void)title; (void)icon; (void)screen; return false;
}

int sb_get_backdrop(enum screen_type screen) { (void)screen; return -1; }
void sb_skin_has_title(enum screen_type screen) { (void)screen; }
bool sb_skin_owe(void) { return false; }
void sb_skin_uses_header(enum screen_type screen) { (void)screen; }
void sb_skin_uses_mark(enum screen_type screen) { (void)screen; }
void sb_skin_uses_rows(enum screen_type screen) { (void)screen; }
void sb_skin_update(enum screen_type screen, bool force)
{
    (void)screen; (void)force;
}
void sb_skin_force_next_update(void) { }

void do_sbs_update_callback(unsigned short id, void *param)
{
    (void)id; (void)param;
}

void skinlist_set_cfg(enum screen_type screen, struct listitem_viewport_cfg *cfg)
{
    (void)screen; (void)cfg;
}

void skin_request_full_update(enum skinnable_screens skin) { (void)skin; }
bool skin_take_dirty(enum screen_type screen) { (void)screen; return false; }
bool skin_flush_inhibited(void) { return false; }
void skin_flush_dirty(void) { }
void wps_playlist_percent_enable(void) { }

/* The framebuffer a viewport points at when it has none of its own. Nothing
 * here draws, so it only has to exist. */
struct frame_buffer_t lcd_framebuffer_default;

/* font_load() in checkwps.c resolves the path and checks the bundle; the
 * glyph budget is a buffer size, and there is no buffer. */
int font_load_ex(const char *path, size_t buffer_size, int glyphs)
{
    (void)buffer_size; (void)glyphs;
    return font_load(path);
}

/* Event subscriptions, the tick and the yield: the viewport manager and the
 * alternating-sublines parser want all three, and nothing runs concurrently
 * with a parse. */
bool add_event(unsigned short id,
               void (*handler)(unsigned short id, void *event_data))
{
    (void)id; (void)handler; return true;
}

void remove_event(unsigned short id,
                  void (*handler)(unsigned short id, void *data))
{
    (void)id; (void)handler;
}

void send_event(unsigned short id, void *data) { (void)id; (void)data; }
void yield(void) { }
volatile long current_tick = 0;

void splashf(int ticks, const char *fmt, ...) { (void)ticks; (void)fmt; }

/* firmware/debug.c formats into a buffer and hands it to a debug() that does
 * nothing on a native target, which is where the reason for a failure after
 * the parse -- a missing bitmap, an unloadable font -- goes. Here it goes to
 * stderr under -v, which is what turns a bare "WPS parsing failure" into a
 * sentence naming the file. A skin that parses cleanly is chatty enough that
 * this is not on by default. */
void debugf(const char *fmt, ...)
{
    va_list ap;

    if (!debug_wps)
        return;

    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void ldebugf(const char *file, int line, const char *fmt, ...)
{
    va_list ap;

    if (!debug_wps)
        return;

    fprintf(stderr, "%s:%d ", file, line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void debug_init(void) { }

void panicf(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    fprintf(stderr, "PANIC: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(4);
}

/* ------------------------------------------------------------------------
 * The two settings lookups
 * --------------------------------------------------------------------- */

/* settings_list.c is linked for its table; settings.c is not, because it is
 * the front half of the settings system and reaches most of the application.
 * These two are all of it the parser calls, and both are a walk of the table.
 * %St and %pb(...,setting) are checked for existence at parse time and read no
 * further, so a name that is in the table is the whole answer. */
const struct settings_list *find_setting(const void *variable)
{
    for (int i = 0; i < nb_settings; i++)
        if (settings[i].setting == variable)
            return &settings[i];

    return NULL;
}

const struct settings_list *find_setting_by_cfgname(const char *name)
{
    for (int i = 0; i < nb_settings; i++)
        if (settings[i].cfg_name && !strcasecmp(settings[i].cfg_name, name))
            return &settings[i];

    return NULL;
}

/* A theme .cfg line. checkwps.c warns on false, so a name not in the table is
 * reported; the value is not checked, and nothing is applied. */
bool string_to_cfg(const char *name, char *value, bool *theme_changed)
{
    (void)value;
    (void)theme_changed;
    return find_setting_by_cfgname(name) != NULL;
}

/* qs_load_from_cfg() in settings_list.c, reached only from settings.c,
 * which CheckWPS does not link. */
bool is_setting_quickscreenable(const struct settings_list *setting)
{
    (void)setting;
    return false;
}

/* ------------------------------------------------------------------------
 * The settings table's callbacks
 *
 * Every entry in settings[] names the function that applies it, and those live
 * across the whole application. CheckWPS reads the table by cfg name and never
 * calls one, so each needs an address and nothing else. A new setting whose
 * callback is not here fails the link, which is where it should fail.
 * --------------------------------------------------------------------- */

void accessory_supply_set(bool on) { (void)on; }
void art_cache_album_source_callback(int source) { (void)source; }
void art_cache_split_artists_callback(bool on) { (void)on; }
void audio_flush_and_reload_tracks(void) { }
void audio_set_playback_frequency(unsigned int rate) { (void)rate; }
int  audio_status(void) { return 0; }
int  battery_default_capacity(void) { return 0; }
void backlight_set_brightness(int val) { (void)val; }
void backlight_set_fade_in(int value) { (void)value; }
void backlight_set_fade_out(int value) { (void)value; }
void backlight_set_on_button_hold(int index) { (void)index; }
void backlight_set_timeout(int value) { (void)value; }
void backlight_set_timeout_plugged(int value) { (void)value; }
void codec_supply_set(bool full) { (void)full; }
void cs42l55_set_hp_supply_full(bool full) { (void)full; }

bool context_hidden_is_changed(void *setting, void *defaultval)
{
    (void)setting; (void)defaultval; return false;
}

void context_hidden_load_from_cfg(void *setting, char *value)
{
    (void)setting; (void)value;
}

void context_hidden_set_default(void *setting, void *defaultval)
{
    (void)setting; (void)defaultval;
}

char *context_hidden_write_to_cfg(void *setting, char *buf, int buf_len)
{
    (void)setting; (void)buf_len; return buf;
}

void debug_log_apply(void) { }
/* skin_parser.c logs each load; CheckWPS reports on its own */
void debug_log(enum debug_log_id id, const char *fmt, ...)
{
    (void)id;
    (void)fmt;
}
bool debug_log_enabled(enum debug_log_id id) { (void)id; return false; }
void dsp_afr_enable(int var) { (void)var; }
void dsp_dither_enable(int mode) { (void)mode; }
void dsp_pbe_enable(int var) { (void)var; }
void dsp_pbe_precut(int var) { (void)var; }
void dsp_set_compressor(const struct compressor_settings *s) { (void)s; }
void dsp_set_crossfeed_cross_params(long lf_gain, long hf_gain, long cutoff)
{
    (void)lf_gain; (void)hf_gain; (void)cutoff;
}
void dsp_set_crossfeed_direct_gain(int gain) { (void)gain; }
void dsp_set_crossfeed_type(int type) { (void)type; }
void dsp_set_eq_precut(int precut) { (void)precut; }
void dsp_set_eq_light_rounding(bool light) { (void)light; }
void dsp_valve_set_preset(int preset) { (void)preset; }
void dsp_valve_set_sag(int sag) { (void)sag; }
void valve_set_drive(int mode) { (void)mode; }
void hearing_correction_set(int strength) { (void)strength; }
void hearing_afr_set(int value) { (void)value; }
void hearing_channels_set(int value) { (void)value; }
void hearing_pbe_set(int value) { (void)value; }
void hearing_surround_set(int value) { (void)value; }
void hearing_valve_set(int value) { (void)value; }
void idle_sleep_set_deep(bool on) { (void)on; }
void dsd_out_set_mode(int mode) { (void)mode; }
void dsp_room_set_preset(int preset) { (void)preset; }
void dsp_room_set_level(int percent) { (void)percent; }
void dsp_room_set_reflections(int choice) { (void)choice; }
void dsp_room_set_tail(bool on) { (void)on; }
void wm8758_set_vmid_normal(bool normal) { (void)normal; }
void dsp_surround_enable(int var) { (void)var; }
void dsp_surround_mix(int var) { (void)var; }
void dsp_surround_set_balance(int delay_ms) { (void)delay_ms; }
void dsp_surround_set_cutoff(int frq_l, int frq_h) { (void)frq_l; (void)frq_h; }
void dsp_surround_side_only(bool var) { (void)var; }
void dsp_vinyl_enable(bool on) { (void)on; }
void dsp_vinyl_set_noise(int level) { (void)level; }
void dsp_vinyl_set_wow(bool on) { (void)on; }
void loudness_enable(bool on) { (void)on; }
void loudness_set_reference(int reference) { (void)reference; }
void output_sound_choice_set(int choice) { (void)choice; }
void eq_enabled_option_callback(bool enabled) { (void)enabled; }
void eq_correction_overflow_set(int choice) { (void)choice; }
void eq_crossfeed_set(int type) { (void)type; }
void eq_crossfeed_angle_set(int angle) { (void)angle; }

const char *eq_precut_format(char *buffer, size_t buffer_size, int value,
                             const char *unit)
{
    (void)buffer_size; (void)value; (void)unit;
    return buffer;
}

void iap_bitrate_set(int ratenum) { (void)ratenum; }
void iap_enable(bool enable) { (void)enable; }
void iap_identity_set(int choice) { (void)choice; }
#ifdef USB_ENABLE_IAP
void iap_on_repeat_state(int state) { (void)state; }
void iap_on_shuffle_state(bool state) { (void)state; }
#endif
/* The menu layouts' CUSTOM_SETTING handlers, which only settings.c calls.
 * LAYOUT_CFG_DECLARE keeps each stub's signature that of the real one. */
#define CHECKWPS_LAYOUT_STUBS(prefix)                                       \
    LAYOUT_CFG_DECLARE(prefix);                                             \
    void prefix##_load_from_cfg(void *setting, char *value)                 \
    { (void)setting; (void)value; }                                         \
    char *prefix##_write_to_cfg(void *setting, char *buf, int buf_len)      \
    { (void)setting; (void)buf_len; return buf; }                           \
    bool prefix##_is_changed(void *setting, void *defaultval)               \
    { (void)setting; (void)defaultval; return false; }                      \
    void prefix##_set_default(void *setting, void *defaultval)              \
    { (void)setting; (void)defaultval; }

CHECKWPS_LAYOUT_STUBS(music_layout)
CHECKWPS_LAYOUT_STUBS(audiobooks_layout)
CHECKWPS_LAYOUT_STUBS(podcasts_layout)
CHECKWPS_LAYOUT_STUBS(books_layout)
CHECKWPS_LAYOUT_STUBS(videos_layout)
CHECKWPS_LAYOUT_STUBS(playlists_layout)
CHECKWPS_LAYOUT_STUBS(journeys_layout)
CHECKWPS_LAYOUT_STUBS(moods_layout)
CHECKWPS_LAYOUT_STUBS(system_layout)

void lcd_bidir_scroll(int threshold) { (void)threshold; }
void lcd_scroll_delay(int ms) { (void)ms; }
void lcd_scroll_speed(int speed) { (void)speed; }
void lcd_scroll_step(int pixels) { (void)pixels; }
#ifdef HAVE_LCD_CONTRAST
void lcd_set_contrast(int val) { (void)val; }   /* the 4G's Contrast */
#endif
void lcd_set_sleep_after_backlight_off(int seconds) { (void)seconds; }
#ifdef HAVE_LCD_COLOUR_MODE
void screen_colour_apply(void) { }
/* Night Warmth's formatter, which only the menu calls */
int lcd_colour_night_kelvin(int warmth) { (void)warmth; return 0; }
#endif
void lineout_set(bool on) { (void)on; }
void notes_chose_dim(int value) { (void)value; }
void notes_chose_heads(int value) { (void)value; }
void notes_chose_links(int value) { (void)value; }
void notes_chose_page(int value) { (void)value; }
void notes_chose_quote(int value) { (void)value; }
void notes_chose_text(int value) { (void)value; }
void spoken_speed_set(int pct) { (void)pct; }
int  volume_limit_default(void) { return 0; }
#ifdef HAVE_COMPOSITE_VIDEO_OUT
void tv_out_size_set(int size) { (void)size; }
#ifdef HAVE_VIDEOOUT_STANDARD
void tv_standard_set(int standard) { (void)standard; }
#endif
#endif
#ifdef HAVE_MIKEY_REMOTE
void mikey_set_track_skip(bool on) { (void)on; }
#endif
enum pcm_sink_ids pcm_current_sink(void) { return PCM_SINK_BUILTIN; }
void peak_meter_set_clip_hold(int time) { (void)time; }
void playback_update_aa_dims(void) { }
struct playlist_info *playlist_get_current(void) { return NULL; }

int playlist_randomise(struct playlist_info *playlist, unsigned int seed,
                       bool start_current)
{
    (void)playlist; (void)seed; (void)start_current; return 0;
}

int playlist_sort(struct playlist_info *playlist, bool start_current)
{
    (void)playlist; (void)start_current; return 0;
}

/* Shuffle's callback: no station plays */
int stations_playing(void) { return -1; }

void reload_directory(void) { }
void replaygain_update(void) { }

bool root_menu_is_changed(void *setting, void *defaultval)
{
    (void)setting; (void)defaultval; return false;
}

void root_menu_load_from_cfg(void *setting, char *value)
{
    (void)setting; (void)value;
}

void root_menu_set_audiobooks_row(bool on) { (void)on; }
void root_menu_set_podcasts_row(bool on) { (void)on; }

void root_menu_set_default(void *setting, void *defaultval)
{
    (void)setting; (void)defaultval;
}

char *root_menu_write_to_cfg(void *setting, char *buf, int buf_len)
{
    (void)setting; (void)buf_len; return buf;
}

void set_albumart_mode(int setting) { (void)setting; }
void set_battery_capacity(int capacity) { (void)capacity; }
void set_keypress_restarts_sleep_timer(bool enable) { (void)enable; }
void set_poweroff_timeout(int timeout) { (void)timeout; }
void idle_sleep_set_poweroff(int choice) { (void)choice; }
void idle_sleep_set_poweroff_used(int percent) { (void)percent; }
int  sound_max(int setting) { (void)setting; return 0; }
void sound_set_channels(int value) { (void)value; }
void tag_trim_init(void) { }

void talk_speech_changed(void) { }

int talk_time_intervals(long time, int unit_idx, bool enqueue)
{
    (void)time; (void)unit_idx; (void)enqueue; return 0;
}

int talk_value_decimal(long n, int unit, int decimals, bool enqueue)
{
    (void)n; (void)unit; (void)decimals; (void)enqueue; return 0;
}

void usb_set_dac_output(int mode) { (void)mode; }
void usb_set_hid(bool enable) { (void)enable; }
void usb_set_iap(bool enable) { (void)enable; }
void usb_set_iap2_mode(int mode) { (void)mode; }
void usb_set_identity(int identity) { (void)identity; }
void usb_set_mode(int mode) { (void)mode; }
void usb_set_mode_now(int mode) { (void)mode; }
void usb_set_audio_now(int value) { (void)value; }
void usb_set_connect_now(int connect) { (void)connect; }
void usb_set_car_mode_now(int mode) { (void)mode; }
void usb_set_step_wait(int seconds) { (void)seconds; }
void voice_set_mixer_level(int percent) { (void)percent; }

bool wps_context_menu_is_changed(void *setting, void *defaultval)
{
    (void)setting; (void)defaultval; return false;
}

void wps_context_menu_load_from_cfg(void *setting, char *value)
{
    (void)setting; (void)value;
}

void wps_context_menu_set_default(void *setting, void *defaultval)
{
    (void)setting; (void)defaultval;
}

char *wps_context_menu_write_to_cfg(void *setting, char *buf, int buf_len)
{
    (void)setting; (void)buf_len; return buf;
}
