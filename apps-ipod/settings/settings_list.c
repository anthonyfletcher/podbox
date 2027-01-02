/***************************************************************************
 * Original code from RockBox
 * was: apps/settings_list.c
 * Copyright (C) 2007 Jonathan Gordon
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The settings table: one entry per setting giving its name, type, range,
 * default, config-file representation and voice clip. The single source of
 * truth for what a setting is.
 *
 * Almost the entire file is one array, settings[], built from the
 * *_SETTING macros defined at the top. Each macro fills a struct
 * settings_list, so reading an entry means reading the macro that made it --
 * the arguments are positional and there are a lot of them.
 *
 * Adding a setting means: a field in struct user_settings (settings.h), an
 * entry here, and a lang id. Nothing stores a setting's index -- lookups
 * scan the table, by cfg_name for config files and by the address of the
 * variable for find_setting() -- so entries can be reordered freely. What
 * order does affect is the order settings are written into config.cfg.
 *
 * A setting whose callback reaches the hardware is applied in
 * settings_apply() too: Reset Settings and a .cfg load run no callback.
 *
 * Parts, in order:
 *   - the value-wrapper and *_SETTING macros that build each entry
 *   - table data shared by several settings (choice strings, ranges)
 *   - settings[]: the table itself, grouped roughly as the menus present it
 *   - lookup helpers over the table
 ****************************************************************************/

#include "config.h"
#include <stdbool.h>
#include "string-extra.h"
#include "system.h"
#include "storage.h"
#include "lang.h"
#include "speech/talk.h"
#include "lcd.h"
#include "scroll_engine.h"
#include "button.h"
#include "backlight.h"
#include "sound.h"
#include "pcm_sink.h"
#include "pcm.h"
#include "iap-usb.h"
#include "settings.h"
#include "rbpaths.h"
#include "settings_list.h"
#include "usb.h"
#ifdef HAVE_USB_HOST_HID
#include "usb_host_hid.h"
#endif
#include "audio.h"
#include "power.h"
#include "powermgmt.h"
#include "idle_sleep.h"
#include "kernel.h"
#include "system/volume.h"
#include "system/strutil.h"     /* skip_whitespace() */
#include "system/debug_log.h"
#include "audio/playback.h"
#include "audio/dsd_out.h"
#include "widgets/list.h"
#include "rbunicode.h"
#include "audio/peak_meter.h"
#include "screens/settings/eq_settings.h"
#include "iap.h"
#include "skin/statusbar.h"
#include "screens/context_menu.h"
#include "playlist/playlist.h"
#include "playlist/stations.h"
#include "screens/browse/browser.h"
#include "screens/browse/browser_disk.h"     /* playlists layout */
#include "screens/browse/ebook_shelf.h"      /* books layout */
#include "screens/browse/browser_db.h"       /* music menu layout */
#include "playlist/mood_screen.h"            /* moods, journeys layouts */
#include "screens/settings/exported_settings.h" /* system layout */
#include "metadata/tag_trim.h"     /* tag_trim_init */
#include "metadata/art_cache.h"    /* enum art_album_source */
#include "root_menu.h"             /* root_menu_set_audiobooks_row */
#include "database/sound_mix.h"         /* SOUND_MIX_MAX */
#include "viewers/notes_viewer/notes_viewer.h"  /* notes_chose_* */

#include "audio/voice_thread.h"
#include "audio/spoken_speed.h"         /* spoken_speed_set */
#include "room.h"                       /* dsp_room_set_* */
#include "vinyl.h"                      /* dsp_vinyl_* */
#include "valve.h"                      /* dsp_valve_* */
#include "screens/settings/hearing_correction.h"
#include "vspeakers.h"                  /* VSPEAKERS_30 */
#include "system/output_sound.h"
#ifdef HAVE_LCD_COLOUR_MODE
#include "lcd-colour.h"
#include "system/screen_colour.h"
#endif
#include "files/videos.h"             /* HAVE_VIDEO_SHELF */
#ifdef HAVE_VIDEO_SHELF
#include "screens/browse/video_shelf.h"     /* videos layout */
#endif
#ifdef HAVE_BLUETOOTH
#include "bluetooth/bt.h"           /* bt_power_setting_changed */
#endif


#define UNUSED {.RESERVED=NULL}
#define INT(a) {.int_ = a}
#define UINT(a) {.uint_ = a}
#define BOOL(a) {.bool_ = a}
#define CHARPTR(a) {.charptr = a}
#define UCHARPTR(a) {.ucharptr = a}
#define FUNCTYPE(a) {.func = a}
#define NODEFAULT INT(0)


/* in all the following macros the args are:
    - flags: bitwise | or the F_ bits in settings_list.h
    - var: pointer to the variable being changed (usually in global_settings)
    - lang_id: LANG_* id to display in menus and setting screens for the setting
    - default: the default value for the variable, set if settings are reset
    - name: the name of the setting in config files
    - cfg_vals: comma separated list of legal values to write to cfg files.
                The values correspond to the values 0,1,2,etc. of the setting.
                NULL if just the number itself should be written to the file.
                No spaces between the values and the commas!
    - cb: the callback used by the setting screen.
*/

/* Use for int settings which use the set_sound() function to set them */
#define SOUND_SETTING(flags,var,lang_id,name,setting)                      \
            {flags|F_T_INT|F_T_SOUND|F_SOUNDSETTING|F_ALLOW_ARBITRARY_VALS, &global_settings.var, \
                lang_id, NODEFAULT,name,                              \
                {.sound_setting=(struct sound_setting[]){{setting}}} }

/* Use for bool variables which don't use LANG_SET_BOOL_YES and LANG_SET_BOOL_NO
      or dont save as "off" or "on" in the cfg.
   cfgvals are comma separated values (without spaces after the comma!) to write
      for 'false' and 'true' (in this order)
   yes_id is the lang_id for the 'yes' (or 'on') option in the menu
   no_id is the lang_id for the 'no' (or 'off') option in the menu
 */
#define BOOL_SETTING(flags,var,lang_id,default,name,cfgvals,yes_id,no_id,cb)\
            {flags|F_BOOL_SETTING, &global_settings.var,                    \
                lang_id, BOOL(default),name,                                \
                {.bool_setting=(struct bool_setting[]){{cb,yes_id,no_id,cfgvals}}} }

/* bool setting which does use LANG_YES and _NO and save as "off,on" */
#define OFFON_SETTING(flags,var,lang_id,default,name,cb)                    \
            BOOL_SETTING(flags,var,lang_id,default,name,off_on,             \
                LANG_SET_BOOL_YES,LANG_SET_BOOL_NO,cb)

/*system_status int variable which is saved to resume.cfg */
#define SYSTEM_STATUS(flags,var,default,name)                \
            {flags|F_RESUMESETTING|F_T_INT, &global_status.var,-1, \
             INT(default), name, UNUSED}
/* system_status settings items will be saved to resume.cfg
   Use for int which use the set_sound() function to set them
   These items WILL be included in the users exported settings files
 */
#define SYSTEM_STATUS_SOUND(flags,var,lang_id,name,setting)                 \
            {flags|F_T_INT|F_T_SOUND|F_SOUNDSETTING|F_ALLOW_ARBITRARY_VALS| \
             F_RESUMESETTING, &global_status.var, lang_id, NODEFAULT,name,  \
                {.sound_setting=(struct sound_setting[]){{setting}}} }

/* setting which stores as a filename (or another string) in the .cfgvals
    The string must be a char array (which all of our string settings are),
    not just a char pointer.
    prefix: The absolute path to not save in the variable, ex /.rockbox/wps_file
    suffix: The file extention (usually...) e.g .wps_file
    If the prefix is set (not NULL), then the suffix must be set as well.
 */
#define TEXT_SETTING(flags,var,name,default,prefix,suffix)      \
            {flags|F_T_UCHARPTR, &global_settings.var,-1,           \
                CHARPTR(default),name,                              \
                {.filename_setting=                                 \
                    (struct filename_setting[]){                    \
                        {prefix,suffix,sizeof(global_settings.var)}}} }

#define DIRECTORY_SETTING(flags,var,lang_id,name,default) \
    {flags|F_DIRNAME|F_T_UCHARPTR, &global_settings.var, lang_id, \
     CHARPTR(default), name, \
     {.filename_setting=(struct filename_setting[]){ \
         {NULL, NULL, sizeof(global_settings.var)}}}}

/*  Used for settings which use the set_option() setting screen.
    The ... arg is a list of pointers to strings to display in the setting
    screen. These can either be literal strings, or ID2P(LANG_*) */
#define CHOICE_SETTING(flags,var,lang_id,default,name,cfg_vals,cb,count,...)   \
            {flags|F_CHOICE_SETTING|F_T_INT,  &global_settings.var, lang_id,   \
                INT(default), name,                                  \
                {.choice_setting = (struct choice_setting[]){                  \
                    {cb, count, cfg_vals, {.desc = (const unsigned char*[])    \
                        {__VA_ARGS__}}}}}}

/* Similar to above, except the strings to display are taken from cfg_vals,
   the ... arg is a list of ID's to talk for the strings, can use TALK_ID()'s */
#define STRINGCHOICE_SETTING(flags,var,lang_id,default,name,cfg_vals,          \
                                                                cb,count,...)  \
            {flags|F_CHOICE_SETTING|F_T_INT|F_CHOICETALKS,                     \
                &global_settings.var, lang_id,                                 \
                INT(default), name,                                            \
                {.choice_setting = (struct choice_setting[]){                  \
                    {cb, count, cfg_vals, {.talks = (const int[]){__VA_ARGS__}}}}}}

/*  for settings which use the set_int() setting screen.
    unit is the UNIT_ define to display/talk.
    the first one saves a string to the config file,
    the second one saves the variable value to the config file */
#define INT_SETTING(flags, var, lang_id, default, name,                 \
                    unit, min, max, step, formatter, get_talk_id, cb)   \
            {flags|F_INT_SETTING|F_T_INT, &global_settings.var,         \
                lang_id, INT(default), name,                            \
                 {.int_setting = (struct int_setting[]){                \
                    {cb, unit, step, min, max, formatter, get_talk_id}}}}
#define INT_SETTING_NOWRAP(flags, var, lang_id, default, name,             \
                    unit, min, max, step, formatter, get_talk_id, cb)      \
            {flags|F_INT_SETTING|F_T_INT|F_NO_WRAP, &global_settings.var,  \
                lang_id, INT(default), name,                               \
                 {.int_setting = (struct int_setting[]){                   \
                    {cb, unit, step, min, max, formatter, get_talk_id}}}}
#define TABLE_SETTING(flags, var, lang_id, default, name, cfg_vals, \
                      unit, formatter, get_talk_id, cb, count, ...) \
            {flags|F_TABLE_SETTING|F_T_INT, &global_settings.var,   \
                lang_id, INT(default), name,                        \
                {.table_setting = (struct table_setting[]) {        \
                    {cb, formatter, get_talk_id, unit, count,       \
                    cfg_vals, (const int[]){__VA_ARGS__}}}}}
#define TABLE_SETTING_LIST(flags, var, lang_id, default, name, cfg_vals, \
                      unit, formatter, get_talk_id, cb, count, list) \
            {flags|F_TABLE_SETTING|F_T_INT, &global_settings.var,   \
                lang_id, INT(default), name,                        \
                {.table_setting = (struct table_setting[]) {        \
                    {cb, formatter, get_talk_id, unit, count, cfg_vals, list}}}}
#define CUSTOM_SETTING(flags, var, lang_id, default, name,              \
                       load_from_cfg, write_to_cfg,                     \
                       is_change, set_default)                          \
            {flags|F_CUSTOM_SETTING|F_T_CUSTOM|F_BANFROMQS,             \
                &global_settings.var, lang_id,                          \
                {.custom = (void*)default}, name,                       \
            {.custom_setting = (struct custom_setting[]){               \
        {load_from_cfg, write_to_cfg, is_change, set_default}}}}

#define VIEWPORT_SETTING(var,name)      \
        TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY,var,name,"-", NULL, NULL)

/* some sets of values which are used more than once, to save memory */
static const char off[] = "off";
static const char off_on[] = "off,on";
static const char off_on_ask[] = "off,on,ask";

/* On/off settings whose callbacks take the value as an int */
#ifdef USB_ENABLE_AUDIO
static void usb_audio_set(bool on)
{
    usb_set_audio_now(on);
}
#endif
#ifdef HAVE_USB_HOST_AUDIO
static void usb_dac_dsd_set(bool on)
{
    dsd_out_set_mode(on);
}

static void usb_dac_output_set(bool on)
{
    usb_set_dac_output(on);
}
#endif
static const char off_number_spell[] = "off,number,spell";
/* Reading Backlight's: the player's own timeout, always on, then the
 * timeouts long enough to read a page by */
static const int tv_backlight_times[] = {-1, 0, 30, 60, 120, 300, 600};
/* Spoken Word Skip Length's: Same as Music, then Skip Length's own */
static const int spoken_skip_times[] = {-2,-1,0,5,10,15,20,25,30,45,60,90,
                                        120,180,240,300,600,900};
/* The spoken-word rewinds': Same as Music, then the music setting's own */
static const int spoken_resume_rewind_times[] = {-1,0,5,10,15,20,25,30,35,40,
                                                 45,50,55,60};
static const int spoken_pause_rewind_times[] = {-1,0,1,2,3,4,5,6,7,8,9,10,11,
                                                12,13,14,15};
static const int timeout_sec_common[] = {-1,0,1,2,3,4,5,6,7,8,9,10,15,20,25,30,
                                        45,60,90,120,180,240,300,600,900,1200,
                                        1500,1800,2700,3600,4500,5400,6300,7200};
#if defined(HAVE_BACKLIGHT_FADING_INT_SETTING)
static const int backlight_fade[] = {0,100,200,300,500,1000,2000,3000,5000,10000};
#endif

static const char graphic_numeric[] = "graphic,numeric";

/* Default theme settings: none of them.
 *
 * These are what a theme load resets to before reading the theme, so naming a
 * theme's files here would mean a theme that mentions no skin of its own came
 * up wearing the shipped theme's -- the same inherited-look fault the reset
 * exists to prevent, just from the binary instead of from whatever was loaded
 * last. The shipped look is named by themes/default-config.cfg, which is the
 * first-boot config, and by the theme's own .cfg.
 *
 * "-" is the established "none" value and is what upstream's failsafe theme
 * uses for its font. Reaching these at all means no config.cfg has been
 * applied -- a fresh flash, or a Reset Settings -- and the honest answer there
 * is a bare screen and the built-in font, not somebody's theme. */
#define DEFAULT_WPSNAME  "-"
#define DEFAULT_SBSNAME  "-"
#define DEFAULT_FMS_NAME "cabbiev2"

  #define DEFAULT_FONT_HEIGHT 15
  #define DEFAULT_FONTNAME "-"
#define DEFAULT_GLYPHS 250
#define MIN_GLYPHS 50
#define MAX_GLYPHS 65540

#ifndef DEFAULT_FONTNAME
/* ugly expansion needed */
#define _EXPAND2(x) #x
#define _EXPAND(x) _EXPAND2(x)
#define DEFAULT_FONTNAME _EXPAND(DEFAULT_FONT_HEIGHT) "-Adobe-Helvetica"
#endif

    #define DEFAULT_ICONSET "tango_icons.16x16"
    #define DEFAULT_VIEWERS_ICONSET "tango_icons_viewers.16x16"


/* What a colours reset falls back to: a fixed set, not the shipped theme's --
 * those are named in themes/default-config.cfg. */
#define DEFAULT_THEME_FOREGROUND LCD_RGBPACK(0xe1, 0xf0, 0xee)
#define DEFAULT_THEME_BACKGROUND LCD_RGBPACK(0x00, 0x0c, 0x21)
#define DEFAULT_THEME_SELECTOR_START LCD_RGBPACK(0xff, 0xeb, 0x9c)
#define DEFAULT_THEME_SELECTOR_END LCD_RGBPACK(0xb5, 0x8e, 0x00)
#define DEFAULT_THEME_SELECTOR_TEXT LCD_RGBPACK(0x00, 0x00, 0x00)
#define DEFAULT_THEME_SEPARATOR  LCD_RGBPACK(0x80, 0x80, 0x80)

/* No backdrop, so that a theme which says nothing about one gets the plain
 * background colour rather than whatever image the previous theme left behind.
 * Upstream defaults to cabbiev2.bmp; that file is not in this build's zip, so
 * naming it here would only ever resolve to a failed load anyway. */
#define DEFAULT_BACKDROP    "-"


#define DEFAULT_TAGCACHE_SCAN_PATHS "/"

#ifdef SIMULATOR
/* Never, in a sim. There is no battery to save and a blanked window looks
 * exactly like a crash -- which costs an afternoon the first time. */
#define DEFAULT_BACKLIGHT_TIMEOUT 0
#else
#define DEFAULT_BACKLIGHT_TIMEOUT 15
#endif

# if !defined(TARGET_USB_CHARGING_DEFAULT)
#  define TARGET_USB_CHARGING_DEFAULT USB_CHARGING_ENABLE
# endif


/*
 * Total buffer size due to this setting = max files in dir * 52 bytes
 * Keep this in mind when selecting the maximum - if the maximum is too
 * high it's possible rockbox could hit OOM and become unusable until
 * the config file is deleted manually.
 *
 * Note the FAT32 limit is 65534 files per directory, but this limit
 * also applies to the database browser so it makes sense to support
 * larger maximums.
 */
# define MAX_FILES_IN_DIR_DEFAULT   5000
# define MAX_FILES_IN_DIR_MAX       100000
# define MAX_FILES_IN_DIR_STEP      1000

# define SCROLLBAR_DEFAULT SCROLLBAR_LEFT


static const char* list_pad_formatter(char *buffer, size_t buffer_size,
                                    int val, const char *unit)
{
    switch (val)
    {
        case -1: return str(LANG_AUTO);
        case  0: return str(LANG_OFF);
        default: break;
    }
    snprintf(buffer, buffer_size, "%d %s", val, unit);
    return buffer;
}

static int32_t list_pad_getlang(int value, int unit)
{
    switch (value)
    {
        case -1: return LANG_AUTO;
        case  0: return LANG_OFF;
        default: return TALK_ID(value, unit);
    }
}

static const char* formatter_time_unit_0_is_off(char *buffer, size_t buffer_size,
                                    int val, const char *unit)
{
    (void) buffer_size;
    (void) unit;
    if (val == 0)
        return str(LANG_OFF);
    return buffer;
}

static int32_t getlang_time_unit_0_is_off(int value, int unit)
{
    if (value == 0)
        return LANG_OFF;
    else
        return talk_time_intervals(value, unit, false);
}

static const char* formatter_time_unit_0_is_always(char *buffer, size_t buffer_size,
                                    int val, const char *unit)
{
    (void) buffer_size;
    (void) unit;
    if (val == -1)
        return str(LANG_NEVER);
    else if (val == 0)
        return str(LANG_ALWAYS);
    return buffer;
}

static int32_t getlang_time_unit_0_is_always(int value, int unit)
{
    if (value == -1)
        return LANG_NEVER;
    else if (value == 0)
        return LANG_ALWAYS;
    else
        return talk_time_intervals(value, unit, false);
}

static const char* formatter_time_unit_0_is_skip_track(char *buffer,
                                size_t buffer_size, int val, const char *unit)
{
    (void)unit;
    (void)buffer_size;
    if (val == -1)
        return str(LANG_SKIP_OUTRO);
    else if (val == 0)
        return str(LANG_SKIP_TRACK);
    return buffer;
}

static int32_t getlang_time_unit_0_is_skip_track(int value, int unit)
{
    (void)unit;
    if (value == -1)
        return LANG_SKIP_OUTRO;
    else if (value == 0)
        return LANG_SKIP_TRACK;
    else
        return talk_time_intervals(value, unit, false);
}

static const char* formatter_spoken_skip(char *buffer, size_t buffer_size,
                                         int val, const char *unit)
{
    if (val == -2)
        return str(LANG_SAME_AS_MUSIC);
    return formatter_time_unit_0_is_skip_track(buffer, buffer_size, val,
                                               unit);
}

static int32_t getlang_spoken_skip(int value, int unit)
{
    if (value == -2)
        return LANG_SAME_AS_MUSIC;
    return getlang_time_unit_0_is_skip_track(value, unit);
}

static const char* formatter_spoken_rewind(char *buffer, size_t buffer_size,
                                           int val, const char *unit)
{
    if (val == -1)
        return str(LANG_SAME_AS_MUSIC);
    return formatter_time_unit_0_is_off(buffer, buffer_size, val, unit);
}

static int32_t getlang_spoken_rewind(int value, int unit)
{
    if (value == -1)
        return LANG_SAME_AS_MUSIC;
    return getlang_time_unit_0_is_off(value, unit);
}

static const char* formatter_time_unit_0_is_eternal(char *buffer,
                                size_t buffer_size, int val, const char *unit)
{
    (void) buffer_size;
    (void) unit;
    if (val == 0)
        return str(LANG_PM_ETERNAL);
    return buffer;
}
static int32_t getlang_time_unit_0_is_eternal(int value, int unit)
{
    if (value == 0)
        return LANG_PM_ETERNAL;
    else
        return talk_time_intervals(value, unit, false);
}


static const char* formatter_unit_0_is_off(char *buffer, size_t buffer_size,
                                    int val, const char *unit)
{
    if (val == 0)
        return str(LANG_OFF);
    else
        snprintf(buffer, buffer_size, "%d %s", val, unit);
    return buffer;
}

static int32_t getlang_unit_0_is_off(int value, int unit)
{
    if (value == 0)
        return LANG_OFF;
    else
        return TALK_ID(value,unit);
}

/* Reading Brightness: 0 leaves the player's Brightness as it is */
static const char* formatter_brightness_0_is_player(char *buffer,
                                                    size_t buffer_size,
                                                    int val, const char *unit)
{
    (void)unit;
    if (val == 0)
        return str(LANG_TEXT_VIEWER_BRIGHTNESS_PLAYER);
    snprintf(buffer, buffer_size, "%d", val);
    return buffer;
}

static int32_t getlang_brightness_0_is_player(int value, int unit)
{
    if (value == 0)
        return LANG_TEXT_VIEWER_BRIGHTNESS_PLAYER;
    return TALK_ID(value, unit);
}

static const char* formatter_reading_backlight(char *buffer,
                                               size_t buffer_size,
                                               int val, const char *unit)
{
    (void)buffer_size;
    (void)unit;
    if (val == -1)
        return str(LANG_TEXT_VIEWER_BRIGHTNESS_PLAYER);
    if (val == 0)
        return str(LANG_ALWAYS);
    return buffer;
}

static int32_t getlang_reading_backlight(int value, int unit)
{
    if (value == -1)
        return LANG_TEXT_VIEWER_BRIGHTNESS_PLAYER;
    if (value == 0)
        return LANG_ALWAYS;
    return talk_time_intervals(value, unit, false);
}

static void crossfeed_cross_set(int val)
{
   (void)val;
   dsp_set_crossfeed_cross_params(global_settings.crossfeed_cross_gain,
                                  global_settings.crossfeed_hf_attenuation,
                                  global_settings.crossfeed_hf_cutoff);
}

static void surround_set_factor(int val)
{
    (void)val;
    dsp_surround_set_cutoff(global_settings.surround_fx1, global_settings.surround_fx2);
}

/* Each cuts the loudness range of ten varied tracks by about a quarter, a
 * half and two thirds, with the least gain pumping of every combination
 * that does; none passes full scale. Ratio, makeup and knee are the
 * settings' choice indices. */
static const struct compressor_settings compressor_presets[] =
{
    [COMPRESSOR_LIGHT]  = { .threshold = -6,  .ratio = 1, .makeup_gain = 0,
                            .knee = 1, .attack_time = 30,
                            .release_time = 1000 },
    [COMPRESSOR_MEDIUM] = { .threshold = -12, .ratio = 3, .makeup_gain = 1,
                            .knee = 1, .attack_time = 30,
                            .release_time = 100 },
    [COMPRESSOR_STRONG] = { .threshold = -18, .ratio = 4, .makeup_gain = 1,
                            .knee = 1, .attack_time = 30,
                            .release_time = 100 },
};

/* The last hand-tuned set, which Custom brings back: browsing the strength
 * row applies each preset it passes. Kept until the next settings apply, so
 * it never carries one output's set to another. */
static struct compressor_settings compressor_custom;
static bool compressor_custom_kept;

static void compressor_keep_custom(void)
{
    compressor_custom = global_settings.compressor_settings;
    compressor_custom_kept = true;
}

static int compressor_strength_of(const struct compressor_settings *s)
{
    if (s->threshold == 0)
        return COMPRESSOR_OFF;
    for (int i = COMPRESSOR_LIGHT; i <= COMPRESSOR_STRONG; i++)
    {
        if (!memcmp(s, &compressor_presets[i], sizeof *s))
            return i;
    }
    return COMPRESSOR_CUSTOM;
}

/* Custom stays Custom while the compressor is on, whatever the six match;
 * anything else is read from them */
void compressor_strength_sync(void)
{
    const struct compressor_settings *s = &global_settings.compressor_settings;
    int strength = COMPRESSOR_CUSTOM;

    if (global_settings.compressor_strength != COMPRESSOR_CUSTOM ||
        s->threshold == 0)
        strength = compressor_strength_of(s);
    global_settings.compressor_strength = strength;
    compressor_custom_kept = false;
    if (strength == COMPRESSOR_CUSTOM)
        compressor_keep_custom();
}

void compressor_strength_take(int val)
{
    struct compressor_settings *s = &global_settings.compressor_settings;

    if (val == COMPRESSOR_OFF)
        s->threshold = 0;
    else if (val != COMPRESSOR_CUSTOM)
        *s = compressor_presets[val];
    else if (compressor_custom_kept)
        *s = compressor_custom;
    else    /* Custom with nothing kept starts from Medium */
        *s = compressor_presets[COMPRESSOR_MEDIUM];
}

/* One of the six changed. It only ever moves the strength to Custom, never
 * away: the rows being set stay while the user scrolls through Off or a
 * preset's values, and the next settings apply reads Off back. */
static void compressor_set(int val)
{
    (void)val;
    const struct compressor_settings *s = &global_settings.compressor_settings;

    if (global_settings.compressor_strength != COMPRESSOR_CUSTOM)
        global_settings.compressor_strength = compressor_strength_of(s);
    if (global_settings.compressor_strength == COMPRESSOR_CUSTOM &&
        s->threshold != 0)
        compressor_keep_custom();
    dsp_set_compressor(s);
}

static void compressor_strength_set(int val)
{
    compressor_strength_take(val);
    dsp_set_compressor(&global_settings.compressor_settings);
}

static const char* db_format(char* buffer, size_t buffer_size, int value,
                      const char* unit)
{
    int v = abs(value);

    snprintf(buffer, buffer_size, "%s%d.%d %s", value < 0 ? "-" : "",
             v / 10, v % 10, unit);
    return buffer;
}

static int32_t get_dec_talkid(int value, int unit)
{
    return TALK_ID_DECIMAL(value, 1, unit);
}

static int32_t get_precut_talkid(int value, int unit)
{
    return TALK_ID_DECIMAL(-value, 1, unit);
}

struct eq_band_setting eq_defaults[EQ_NUM_BANDS] = {
    { EQ_FILTER_LOW_SHELF, 32, 7, 0 },
    { EQ_FILTER_PEAK, 64, 10, 0 },
    { EQ_FILTER_PEAK, 125, 10, 0 },
    { EQ_FILTER_PEAK, 250, 10, 0 },
    { EQ_FILTER_PEAK, 500, 10, 0 },
    { EQ_FILTER_PEAK, 1000, 10, 0 },
    { EQ_FILTER_PEAK, 2000, 10, 0 },
    { EQ_FILTER_PEAK, 4000, 10, 0 },
    { EQ_FILTER_PEAK, 8000, 10, 0 },
    { EQ_FILTER_HIGH_SHELF, 16000, 7, 0 },
};

/* Item 0 is the hotkey button; 1..4 are the configurable rows at the bottom
   of the WPS context menu. */
static const int wps_context_menu_default = HK_CTX_SET(0, HOTKEY_LYRICS);
static const int wps_select_default = HK_CTX_SET(0, HOTKEY_PREVIOUS_BROWSER);
static const int wps_menu_default = HK_CTX_SET(0, HOTKEY_PREVIOUS_SCREEN);
static const int wps_long_press_play_default = HK_CTX_SET(0, HOTKEY_ALBUM_COVERS);

static const int tree_hotkey_default = HOTKEY_OFF;
static const uint32_t context_hidden_default = 0;

/* "cutoff, q, gain" in the old format, "cutoff, q, gain, TYPE" in the new one.
 * A config written before the type existed carries no fourth field, and its
 * type comes from the setting name instead -- see the EQ_BAND_OLD entries
 * below. Each value is held to the editor's range: the curve and the filter
 * design divide by terms that reach zero far outside it. */
static void eq_load_from_cfg(void *setting, char *value, bool has_type)
{
    struct eq_band_setting *eq = setting;
    char *val_end, *end;

    val_end = value + strlen(value);

    /* cutoff/center */
    end = strchr(value, ',');
    if (!end) return;
    *end = '\0';
    eq->cutoff = MIN(MAX(atoi(value), EQ_CUTOFF_MIN), EQ_CUTOFF_MAX);

    /* q */
    value = end + 1;
    if (value > val_end) return;
    end = strchr(value, ',');
    if (!end) return;
    *end = '\0';
    eq->q = MIN(MAX(atoi(value), EQ_Q_MIN), EQ_Q_MAX);

    /* gain */
    value = end + 1;
    if (value > val_end) return;
    if (has_type)
    {
        end = strchr(value, ',');
        if (!end) return;
    }
    eq->gain = MIN(MAX(atoi(value), EQ_GAIN_MIN), EQ_GAIN_MAX);

    if (!has_type) return;

    /* type */
    value = end + 1;
    if (value > val_end) return;
    value = skip_whitespace(value);
    if (strcasecmp(value, "LOW_SHELF") == 0)
        eq->type = EQ_FILTER_LOW_SHELF;
    else if (strcasecmp(value, "PEAK") == 0)
        eq->type = EQ_FILTER_PEAK;
    else if (strcasecmp(value, "HIGH_SHELF") == 0)
        eq->type = EQ_FILTER_HIGH_SHELF;
}

static void eq_load_from_cfg_old_low_shelf(void *setting, char *value)
{
    eq_load_from_cfg(setting, value, false);
    ((struct eq_band_setting *)setting)->type = EQ_FILTER_LOW_SHELF;
}

static void eq_load_from_cfg_old_peak(void *setting, char *value)
{
    eq_load_from_cfg(setting, value, false);
    ((struct eq_band_setting *)setting)->type = EQ_FILTER_PEAK;
}

static void eq_load_from_cfg_old_high_shelf(void *setting, char *value)
{
    eq_load_from_cfg(setting, value, false);
    ((struct eq_band_setting *)setting)->type = EQ_FILTER_HIGH_SHELF;
}

static void eq_load_from_cfg_new(void *setting, char *value)
{
    eq_load_from_cfg(setting, value, true);
}

static char* eq_write_to_cfg(void *setting, char *buf, int buf_len)
{
    struct eq_band_setting *eq = setting;
    const char *type;

    switch (eq->type)
    {
    case EQ_FILTER_LOW_SHELF:
        type = "LOW_SHELF";
        break;
    case EQ_FILTER_HIGH_SHELF:
        type = "HIGH_SHELF";
        break;
    case EQ_FILTER_PEAK:
    default:
        type = "PEAK";
        break;
    }

    snprintf(buf, buf_len, "%d, %d, %d, %s", eq->cutoff, eq->q, eq->gain, type);
    return buf;
}

static bool eq_is_changed(void *setting, void *defaultval)
{
    struct eq_band_setting *eq = setting;

    return memcmp(eq, defaultval, sizeof(struct eq_band_setting));
}

static void eq_set_default(void* setting, void* defaultval)
{
    memcpy(setting, defaultval, sizeof(struct eq_band_setting));
}

#ifdef HAVE_PLAY_FREQ
static const char* formatter_freq_unit_0_is_auto(char *buffer, size_t buffer_size,
                                    int value, const char *unit)
{
    if (value == 0)
        return str(LANG_AUTO);
    else
        return db_format(buffer, buffer_size, value / 100, unit);
}

static int32_t getlang_freq_unit_0_is_auto(int value, int unit)
{
    if (value == 0) {
        return LANG_AUTO;
    } else {
        talk_value_decimal(value, unit, 3, false);
        return -1;
    }
}

static void playback_frequency_callback(int sample_rate_hz)
{
    /* An accessory sink owns its own rate; the setting drives the builtin
     * one only. */
    if (pcm_current_sink() == PCM_SINK_BUILTIN)
        audio_set_playback_frequency(sample_rate_hz);
}
#endif

/* One switch for both transports: the dock connector's serial line and the
 * USB accessory configuration. */
static void iap_enabled_set(bool enable)
{
    (void)enable;
#ifdef IPOD_ACCESSORY_PROTOCOL
    iap_enable(enable);
#endif
#ifdef USB_ENABLE_IAP
    usb_set_iap(enable);
#endif
}

#ifdef HAVE_CODEC_SUPPLY_LEVEL
/* The supply's step reaches the headphones, so a change made while a track
 * is playing or paused waits for main.c to apply it at the next start. */
static void codec_supply_callback(bool full)
{
    if (!(audio_status() & AUDIO_STATUS_PLAY))
        codec_supply_set(full);
}
#endif

#ifdef HAVE_WM8758
static void codec_reference_callback(int level)
{
    wm8758_set_vmid_normal(level == 1);
}
#endif

#ifdef HAVE_CS42L55
static void hp_amp_supply_callback(int level)
{
    cs42l55_set_hp_supply_full(level == 1);
}
#endif

#ifdef HAVE_EROS_QN_CODEC
static void hp_lo_select_apply(int arg)
{
    (void)arg;
    sound_settings_apply();
}
#endif

static void albumart_callback(int mode)
{
    set_albumart_mode(mode);
}

static void segregate_audiobooks_callback(bool segregate)
{
    root_menu_set_audiobooks_row(segregate);
}

static void segregate_podcasts_callback(bool segregate)
{
    root_menu_set_podcasts_row(segregate);
}

/* The pattern files are read at startup, so switching this on is also how an
 * edited trim.config or trim.txt is picked up without a reboot. */
static void trim_titles_callback(bool trim)
{
    (void)trim;
    tag_trim_init();
}

/* The buffered bitmap is chosen per track, so nothing changes on screen until
 * the artwork is fetched again. */
static void wps_art_source_callback(int mode)
{
    (void)mode;
    playback_update_aa_dims();
}

/* Switching a diagnostic log on gives it a header at once -- so an empty log
 * after a run means the worker never reached its first line, rather than
 * that logging was never on. */
static void debug_log_callback(bool on)
{
    (void)on;
    debug_log_apply();
}

/* perform shuffle/unshuffle of the current playlist based on the boolean provided */
static void shuffle_playlist_callback(bool shuffle)
{
    struct playlist_info *playlist = playlist_get_current();
    /* A radio station keeps its own order: the setting waits for the next
     * playlist */
    if (playlist->started && stations_playing() < 0)
    {
        if ((audio_status() & AUDIO_STATUS_PLAY) == AUDIO_STATUS_PLAY)
        {
            replaygain_update();
            if (shuffle)
            {
                playlist_randomise(playlist, current_tick, true);
            }
            else
            {
                playlist_sort(playlist, true);
            }
        }
    }
    iap_on_shuffle_state(shuffle);
}

static void repeat_mode_callback(int repeat)
{
    if ((audio_status() & AUDIO_STATUS_PLAY) == AUDIO_STATUS_PLAY)
    {
        audio_flush_and_reload_tracks();
    }
    iap_on_repeat_state(repeat);
}

static void treesort_callback(int value)
{
    (void) value;
    reload_directory();
}

static void qs_load_from_cfg(void *var, char *value)
{
    const struct settings_list **item = var;

    if (*value == '-')
        *item = NULL;
    else
    {
        /* Only what the menu could have put there: the quick-setting skin
         * tokens read a slot without checking it again */
        *item = find_setting_by_cfgname(value);
        if (!is_setting_quickscreenable(*item))
            *item = NULL;
    }
}

static char* qs_write_to_cfg(void *var, char *buf, int buf_len)
{
    const struct settings_list *setting = *(const struct settings_list **)var;

    strmemccpy(buf, setting ? setting->cfg_name : "-", buf_len);
    return buf;
}

static bool qs_is_changed(void* var, void* defaultval)
{
    const struct settings_list *defaultsetting = find_setting(defaultval);

    return var != defaultsetting;
}

static void qs_set_default(void* var, void* defaultval)
{
    *(const struct settings_list **)var = find_setting(defaultval);
}

/* volume limiter */
static void volume_limit_load_from_cfg(void* var, char*value)
{
    *(int*)var = atoi(value);
}
static char* volume_limit_write_to_cfg(void* setting, char*buf, int buf_len)
{
    int current = *(int*)setting;
    itoa_buf(buf, buf_len, current);
    return buf;
}
static bool volume_limit_is_changed(void* setting, void* defaultval)
{
    (void)defaultval;
    int current = *(int*)setting;
    return (current != volume_limit_default());
}
static void volume_limit_set_default(void* setting, void* defaultval)
{
    (void)defaultval;
    *(int*)setting = volume_limit_default();
}



#ifdef HAVE_LCD_COLOUR_MODE
/* Screen Colour, Night Warmth and the night hours, shown as they change */
static void screen_colour_changed(int value)
{
    (void)value;
    screen_colour_apply();
}

/* Night Warmth as its white's colour temperature */
static const char *formatter_night_warmth(char *buffer, size_t buffer_size,
                                          int val, const char *unit)
{
    (void)unit;
    snprintf(buffer, buffer_size, "%d K", lcd_colour_night_kelvin(val));
    return buffer;
}

static int32_t getlang_night_warmth(int value, int unit)
{
    (void)unit;
    return TALK_ID(lcd_colour_night_kelvin(value), UNIT_INT);
}

/* Night From and Until, minutes past midnight, as the clock shows a time */
static const char *formatter_night_hour(char *buffer, size_t buffer_size,
                                        int val, const char *unit)
{
    int h = val / 60, m = val % 60;

    (void)unit;
    if (global_settings.timeformat == 0)
        snprintf(buffer, buffer_size, "%02d:%02d", h, m);
    else
        snprintf(buffer, buffer_size, "%d:%02d %s", (h + 11) % 12 + 1, m,
                 h > 11 ? "PM" : "AM");
    return buffer;
}

static int32_t getlang_night_hour(int value, int unit)
{
    (void)unit;
    return TALK_ID(value * 60, UNIT_TIME);
}
#endif

/* Loads or frees the synthesiser's files */
static void speech_setting_changed(bool on)
{
    (void)on;
    talk_speech_changed();
}

static void speech_voice_changed(int voice)
{
    (void)voice;
    talk_speech_changed();
}

#if defined(HAVE_MIKEY_REMOTE) || defined(HAVE_USB_HOST_HID)
/* The inline remote's centre button and a USB headset's play/pause alike */
static void remote_track_skip_set(bool count)
{
#ifdef HAVE_MIKEY_REMOTE
    mikey_set_track_skip(count);
#endif
#ifdef HAVE_USB_HOST_HID
    usb_host_hid_set_track_skip(count);
#endif
}
#endif

const struct settings_list settings[] = {
/* system_status settings .resume.cfg */
    SYSTEM_STATUS_SOUND(F_NO_WRAP, volume, LANG_VOLUME, "volume", SOUND_VOLUME),
    SYSTEM_STATUS(0, resume_index,   -1,     "IDX"),
    SYSTEM_STATUS(0, resume_crc32,   -1,     "CRC"),
    SYSTEM_STATUS(0, resume_elapsed, -1,     "ELA"),
    SYSTEM_STATUS(0, resume_offset,  -1,     "OFF"),
    SYSTEM_STATUS(0, resume_modified, false, "PLM"),
    SYSTEM_STATUS(0, resume_art_hash, 0,     "AAH"),
    SYSTEM_STATUS(0, runtime,         0,     "CRT"),
    SYSTEM_STATUS(0, topruntime,      0,     "TRT"),
    SYSTEM_STATUS(0, last_screen,    -1,     "PVS"),
    SYSTEM_STATUS(0, debug_log_since, 0,     "DLS"),
    SYSTEM_STATUS(0, usb_last_choice, USB_CHOICE_DISK, "ULC"),
/* sound settings */
    CUSTOM_SETTING(F_NO_WRAP, volume_limit, LANG_VOLUME_LIMIT,
                  NULL, "volume limit",
                  volume_limit_load_from_cfg, volume_limit_write_to_cfg,
                  volume_limit_is_changed, volume_limit_set_default),
    SOUND_SETTING(0, balance, LANG_BALANCE, "balance", SOUND_BALANCE),
/* Tone controls */
    SOUND_SETTING(F_NO_WRAP,bass, LANG_BASS, "bass", SOUND_BASS),
    SOUND_SETTING(F_NO_WRAP,treble, LANG_TREBLE, "treble", SOUND_TREBLE),
/* Hardware EQ tone controls */
/* 3-d enhancement effect */
    CHOICE_SETTING(0, channel_config, LANG_CHANNEL_CONFIGURATION,
                   0,"channels",
                   "stereo,mono,custom,mono left,mono right,karaoke,swap",
                   hearing_channels_set, 7,
                   ID2P(LANG_CHANNEL_STEREO), ID2P(LANG_CHANNEL_MONO),
                   ID2P(LANG_CHANNEL_CUSTOM), ID2P(LANG_CHANNEL_LEFT),
                   ID2P(LANG_CHANNEL_RIGHT), ID2P(LANG_CHANNEL_KARAOKE),
                   ID2P(LANG_CHANNEL_SWAP)),
    SOUND_SETTING(0, stereo_width, LANG_STEREO_WIDTH,
                  "stereo_width", SOUND_STEREO_WIDTH),



    /* playback */
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, playlist_shuffle,
                  LANG_SHUFFLE, false, "shuffle", shuffle_playlist_callback),

    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, repeat_mode,
                   LANG_REPEAT, REPEAT_OFF, "repeat", "off,all,one,shuffle"
                   ",ab"
                   , repeat_mode_callback,
                   5,
                   ID2P(LANG_OFF), ID2P(LANG_ALL), ID2P(LANG_REPEAT_ONE),
                   ID2P(LANG_SHUFFLE)
                   ,ID2P(LANG_REPEAT_AB)
                  ), /* CHOICE_SETTING( repeat_mode ) */
#ifdef HAVE_PLAY_FREQ
     TABLE_SETTING(F_SOUNDSETTING|F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  play_frequency, LANG_FREQUENCY, 0, "playback frequency", "auto",
                  UNIT_KHZ, formatter_freq_unit_0_is_auto,
                  getlang_freq_unit_0_is_auto,
                  playback_frequency_callback,
                  3,0,SAMPR_44,SAMPR_48),
#endif

    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, album_art,
                   LANG_ALBUM_ART, AA_PREFER_CACHE, "album art",
                   "off,prefer embedded,prefer image file,prefer cache",
                   albumart_callback, 4,
                   ID2P(LANG_OFF), ID2P(LANG_PREFER_EMBEDDED),
                   ID2P(LANG_PREFER_IMAGE_FILE), ID2P(LANG_PREFER_CACHE)),

    /* LCD */
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS,
                    backlight_timeout, LANG_BACKLIGHT,
                    DEFAULT_BACKLIGHT_TIMEOUT, "backlight timeout",
                    off_on, UNIT_SEC, formatter_time_unit_0_is_always,
                    getlang_time_unit_0_is_always, backlight_set_timeout,
                    23, timeout_sec_common),
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS,
                    backlight_timeout_plugged, LANG_BACKLIGHT_ON_WHEN_CHARGING,
                    DEFAULT_BACKLIGHT_TIMEOUT, "backlight timeout plugged",
                    off_on, UNIT_SEC, formatter_time_unit_0_is_always,
                    getlang_time_unit_0_is_always, backlight_set_timeout_plugged,
                    23, timeout_sec_common),
    /* display */
     CHOICE_SETTING(F_TEMPVAR|F_THEMESETTING, cursor_style, LANG_INVERT_CURSOR,
                    3, "selector type",
                    "pointer,bar (inverse),bar (color),bar (gradient)", NULL, 4,
                    ID2P(LANG_INVERT_CURSOR_POINTER),
                    ID2P(LANG_INVERT_CURSOR_BAR),
                    ID2P(LANG_INVERT_CURSOR_COLOR),
                    ID2P(LANG_INVERT_CURSOR_GRADIENT)),
    CHOICE_SETTING(F_THEMESETTING|F_TEMPVAR|F_NEEDAPPLY, statusbar,
                  LANG_STATUS_BAR, STATUSBAR_TOP, "statusbar","off,top,bottom",
                  NULL, 3, ID2P(LANG_OFF), ID2P(LANG_STATUSBAR_TOP),
                  ID2P(LANG_STATUSBAR_BOTTOM)),
    CHOICE_SETTING(F_THEMESETTING|F_TEMPVAR, scrollbar,
                  LANG_SCROLL_BAR, SCROLLBAR_DEFAULT, "scrollbar","off,left,right",
                  NULL, 3, ID2P(LANG_OFF), ID2P(LANG_LEFT), ID2P(LANG_RIGHT)),
    INT_SETTING(F_THEMESETTING, scrollbar_width, LANG_SCROLLBAR_WIDTH, 6,
                "scrollbar width",UNIT_INT, 3, MAX(LCD_WIDTH/10,25), 1,
                NULL, NULL, NULL),
    TABLE_SETTING(F_THEMESETTING|F_ALLOW_ARBITRARY_VALS, list_separator_height, LANG_LIST_SEPARATOR,
                  0, "list separator height", "auto,off", UNIT_PIXEL,
                  list_pad_formatter, list_pad_getlang, NULL, 15,
                  -1,0,1,2,3,4,5,7,9,11,13,16,20,25,30),
    {F_T_INT|F_RGB|F_THEMESETTING ,&global_settings.list_separator_color,-1,
        INT(DEFAULT_THEME_SEPARATOR),"list separator color",UNUSED},
    CHOICE_SETTING(F_THEMESETTING, volume_type, LANG_VOLUME_DISPLAY, 0,
                   "volume display", graphic_numeric, NULL, 2,
                   ID2P(LANG_DISPLAY_GRAPHIC),
                   ID2P(LANG_DISPLAY_NUMERIC)),
    CHOICE_SETTING(F_THEMESETTING, battery_display, LANG_BATTERY_DISPLAY, 0,
                   "battery display", graphic_numeric, NULL, 2,
                   ID2P(LANG_DISPLAY_GRAPHIC), ID2P(LANG_DISPLAY_NUMERIC)),
    /* Disk activity is off by default: while music plays the disk is read
     * often enough to keep it lit, and every frame it animates is a status
     * bar repaint. */
    OFFON_SETTING(0, show_disk_activity, LANG_SHOW_DISK_ACTIVITY, false,
                  "show disk activity", NULL),
    OFFON_SETTING(0, show_background_tasks, LANG_SHOW_BACKGROUND_TASKS, true,
                  "show background tasks", NULL),
    OFFON_SETTING(0, show_working, LANG_SHOW_WORKING, true,
                  "show working", NULL),
    CHOICE_SETTING(0, timeformat, LANG_TIMEFORMAT, 1,
        "time format", "24hour,12hour", NULL, 2,
        ID2P(LANG_24_HOUR_CLOCK), ID2P(LANG_12_HOUR_CLOCK)),
    OFFON_SETTING(F_THEMESETTING,show_icons, LANG_SHOW_ICONS ,true,"show icons", NULL),
    CHOICE_SETTING(F_THEMESETTING, screen_transitions,
                   LANG_SCREEN_TRANSITIONS, 0,
                   "screen transitions", "off,slide", NULL, 2,
                   ID2P(LANG_OFF), ID2P(LANG_TRANSITION_SLIDE)),
#ifdef HAVE_LCD_COLOUR_MODE
    CHOICE_SETTING(0, screen_colour, LANG_SCREEN_COLOUR, LCD_COLOUR_NORMAL,
                   "screen colour", "off,night,auto,mono",
                   screen_colour_changed, 4,
                   ID2P(LANG_OFF), ID2P(LANG_SCREEN_COLOUR_NIGHT),
                   ID2P(LANG_SCREEN_COLOUR_AUTO),
                   ID2P(LANG_SCREEN_COLOUR_GREY)),
    INT_SETTING(F_NO_WRAP, night_warmth, LANG_NIGHT_WARMTH, 30,
                "night warmth", UNIT_INT, 10, 100, 10,
                formatter_night_warmth, getlang_night_warmth,
                screen_colour_changed),
    INT_SETTING(0, night_from, LANG_NIGHT_FROM, 22 * 60,
                "night from", UNIT_INT, 0, 24 * 60 - 15, 15,
                formatter_night_hour, getlang_night_hour,
                screen_colour_changed),
    INT_SETTING(0, night_until, LANG_NIGHT_UNTIL, 7 * 60,
                "night until", UNIT_INT, 0, 24 * 60 - 15, 15,
                formatter_night_hour, getlang_night_hour,
                screen_colour_changed),
#endif
#ifdef HAVE_LCD_SHADOW_GREY
    CHOICE_SETTING(F_THEMESETTING, art_dithering, LANG_ART_DITHERING, 0,
                   "art dithering", "smooth,pattern,classic", NULL, 3,
                   ID2P(LANG_ART_DITHER_SMOOTH), ID2P(LANG_ART_DITHER_PATTERN),
                   ID2P(LANG_ART_DITHER_CLASSIC)),
#endif
    OFFON_SETTING(0,show_debug_menu, LANG_SHOW_DEBUG_MENU, false,
                  "show debug menu", NULL),
    /* How much of the settings tree is shown. F_BANFROMQS because the
       quickscreen would be a strange place to change the shape of the settings
       menu from. */
    CHOICE_SETTING(F_BANFROMQS, settings_mode, LANG_SETTINGS_MODE,
                   SETTINGS_MODE_STANDARD, "settings mode",
                   "standard,everything",
                   NULL, 2, ID2P(LANG_SETTINGS_MODE_STANDARD),
                   ID2P(LANG_SETTINGS_MODE_EVERYTHING)),
    /* system */
#ifdef HAVE_IDLE_SLEEP
    /* the idle minutes before the sleep (idle_sleep.c) */
    INT_SETTING(F_TIME_SETTING, poweroff, LANG_SLEEP_AFTER, 5,
#else
    INT_SETTING(F_TIME_SETTING, poweroff, LANG_POWEROFF_IDLE, 10,
#endif
                "idle poweroff", UNIT_MIN, 0,60,1,
                formatter_time_unit_0_is_off, getlang_time_unit_0_is_off,
                set_poweroff_timeout),
    INT_SETTING(F_BANFROMQS, max_files_in_playlist,
                LANG_MAX_FILES_IN_PLAYLIST,
#if CONFIG_CPU == PP5022
                  /** Slow CPU benefits greatly from building smaller playlists
                  On the iPod Mini 2nd gen, creating a playlist of 2000 entries takes around 10 seconds */
                  2000,
#else
                  10000,
#endif
                  "max files in playlist", UNIT_INT, 1000, 32000, 1000,
                  NULL, NULL, NULL),
    INT_SETTING(F_BANFROMQS, max_files_in_dir, LANG_MAX_FILES_IN_DIR,
                MAX_FILES_IN_DIR_DEFAULT, "max files in dir", UNIT_INT,
                MAX_FILES_IN_DIR_STEP /* min */, MAX_FILES_IN_DIR_MAX,
                MAX_FILES_IN_DIR_STEP,
                NULL, NULL, NULL),
    CHOICE_SETTING(0, volume_adjust_mode, LANG_VOLUME_ADJUST_MODE,
                   VOLUME_ADJUST_PERCEPTUAL, "volume adjustment mode",
                   "direct,perceptual", NULL, 2,
                   ID2P(LANG_DIRECT), ID2P(LANG_PERCEPTUAL)),
    INT_SETTING_NOWRAP(0, volume_adjust_norm_steps, LANG_VOLUME_ADJUST_NORM_STEPS,
                       50, "perceptual volume step count", UNIT_INT,
                       MIN_NORM_VOLUME_STEPS, MAX_NORM_VOLUME_STEPS, 5,
                       NULL, NULL, NULL),
/* use this setting for user code even if there's no exchangable battery
 * support enabled */
#if BATTERY_CAPACITY_INC > 0
#if defined(IPOD_VIDEO)
    /* its easier to leave this one un-macro()ed for the time being */
    { F_T_INT|F_DEF_ISFUNC|F_INT_SETTING, &global_settings.battery_capacity,
        LANG_BATTERY_CAPACITY, FUNCTYPE(battery_default_capacity),
        "battery capacity" , {
            .int_setting = (struct int_setting[]) {
                { .option_callback = set_battery_capacity,
                  .unit = UNIT_MAH, .step = BATTERY_CAPACITY_INC,
                  .min = BATTERY_CAPACITY_MIN, .max = BATTERY_CAPACITY_MAX,
                  .formatter = NULL, .get_talk_id = NULL }}}},
#else /* IPOD_VIDEO */
    INT_SETTING(0, battery_capacity, LANG_BATTERY_CAPACITY,
                BATTERY_CAPACITY_DEFAULT, "battery capacity", UNIT_MAH,
                BATTERY_CAPACITY_MIN, BATTERY_CAPACITY_MAX,
                BATTERY_CAPACITY_INC, NULL, NULL, set_battery_capacity),
#endif /* IPOD_VIDEO */
#endif
#ifdef HAVE_IDLE_SLEEP
    /* hours of sleep on battery before the power-off, and the share of the
       battery it may use, whichever comes first (idle_sleep.c) */
    CHOICE_SETTING(0, sleep_poweroff, LANG_SLEEP_POWEROFF, 3,
                   "sleep poweroff", "2h,6h,12h,24h,2d,never",
                   idle_sleep_set_poweroff, 6,
                   ID2P(LANG_SLEEP_POWEROFF_2H),
                   ID2P(LANG_SLEEP_POWEROFF_6H), ID2P(LANG_SLEEP_POWEROFF_12H),
                   ID2P(LANG_SLEEP_POWEROFF_24H), ID2P(LANG_SLEEP_POWEROFF_2D),
                   ID2P(LANG_NEVER)),
    TABLE_SETTING(0, sleep_poweroff_used, LANG_SLEEP_POWEROFF_USED, 5,
                  "sleep poweroff used", "off", UNIT_PERCENT,
                  formatter_unit_0_is_off, getlang_unit_0_is_off,
                  idle_sleep_set_poweroff_used, 4, 0, 5, 10, 25),
#endif
#ifdef HAVE_SLEEP_32KHZ
    /* the sleep at 32 kHz, or the plain one only (idle_sleep.c) */
    OFFON_SETTING(0, sleep_deep, LANG_SLEEP_DEEP, true, "deep sleep",
                  idle_sleep_set_deep),
#endif
    /* Diagnostics: .rockbox/logs/battery.csv, one line a minute. */
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_battery, LANG_DEBUG_LOG_BATTERY, false,
                  "debug log battery", debug_log_callback),
    OFFON_SETTING(0, car_adapter_mode,
                  LANG_CAR_ADAPTER_MODE, false, "car adapter mode", NULL),
    INT_SETTING_NOWRAP(0, car_adapter_mode_delay, LANG_CAR_ADAPTER_MODE_DELAY,
                5, "delay before resume", UNIT_SEC, 5, 30, 5,
                NULL, NULL, NULL),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, iap_enabled,
                  LANG_ACCESSORY_PROTOCOL, true, "accessory protocol",
                  iap_enabled_set),
#ifdef USB_ENABLE_IAP
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, iap2_mode,
                   LANG_IAP2_ACCESSORIES, 1,
                   "iap2 accessories", "off,auto,on", usb_set_iap2_mode, 3,
                   ID2P(LANG_OFF), ID2P(LANG_AUTO), ID2P(LANG_ON)),
#ifdef USB_IAP_IDENTITY_ONLY
    /* No "this player": an iPod Classic unless chosen otherwise */
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, iap_identity,
                   LANG_IAP_IDENTITY,
                   USB_IDENTITY_IPOD_CLASSIC - USB_IDENTITY_FIRST,
                   "identify as",
                   "ipod video,ipod classic,iphone 4,iphone 5",
                   iap_identity_set, 4,
                   ID2P(LANG_IAP_IDENTITY_VIDEO),
                   ID2P(LANG_IAP_IDENTITY_CLASSIC),
                   ID2P(LANG_IAP_IDENTITY_IPHONE),
                   ID2P(LANG_IAP_IDENTITY_IPHONE5)),
#else
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, iap_identity,
                   LANG_IAP_IDENTITY, USB_IDENTITY_OWN,
                   "identify as",
                   "this player,ipod video,ipod classic,iphone 4,iphone 5",
                   iap_identity_set, 5, ID2P(LANG_IAP_IDENTITY_OWN),
                   ID2P(LANG_IAP_IDENTITY_VIDEO),
                   ID2P(LANG_IAP_IDENTITY_CLASSIC),
                   ID2P(LANG_IAP_IDENTITY_IPHONE),
                   ID2P(LANG_IAP_IDENTITY_IPHONE5)),
#endif
#endif
    CHOICE_SETTING(0, car_artwork, LANG_CAR_ARTWORK, CAR_ARTWORK_CACHE,
                   "car artwork",
                   "off,as album art,prefer embedded,prefer image file,"
                   "prefer cache", NULL, 5,
                   ID2P(LANG_OFF), ID2P(LANG_AS_ALBUM_ART),
                   ID2P(LANG_PREFER_EMBEDDED), ID2P(LANG_PREFER_IMAGE_FILE),
                   ID2P(LANG_PREFER_CACHE)),
    STRINGCHOICE_SETTING(0, iap_browse_size, LANG_ACCESSORY_BROWSING, 2,
                         "accessory browsing", "off,5000,10000,20000,40000",
                         NULL, 5, LANG_OFF,
                         TALK_ID(5000, UNIT_INT), TALK_ID(10000, UNIT_INT),
                         TALK_ID(20000, UNIT_INT), TALK_ID(40000, UNIT_INT)),
#ifdef IPOD_ACCESSORY_PROTOCOL
    CHOICE_SETTING(0, serial_bitrate, LANG_SERIAL_BITRATE, 0, "serial bitrate",
                   "auto,9600,19200,38400,57600", iap_bitrate_set, 5, ID2P(LANG_SERIAL_BITRATE_AUTO),
           ID2P(LANG_SERIAL_BITRATE_9600),ID2P(LANG_SERIAL_BITRATE_19200),
           ID2P(LANG_SERIAL_BITRATE_38400),ID2P(LANG_SERIAL_BITRATE_57600)),
#endif
#ifdef HAVE_ACCESSORY_SUPPLY
    OFFON_SETTING(0, accessory_supply, LANG_ACCESSORY_SUPPLY,
                  true, "accessory power supply", accessory_supply_set),
#endif
#ifdef HAVE_LINEOUT_POWEROFF
    OFFON_SETTING(0, lineout_active, LANG_LINEOUT,
                  true, "lineout", lineout_set),
#endif
#ifdef HAVE_COMPOSITE_VIDEO_OUT
    /* Each change restarts the TV picture, so only a selected value does. */
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, tv_out_size,
                   LANG_TV_OUT_SIZE, 0, "tv out size",
                   "1x,2x", tv_out_size_set, 2,
                   ID2P(LANG_TV_OUT_SIZE_1X), ID2P(LANG_TV_OUT_SIZE_2X)),
#ifdef HAVE_VIDEOOUT_STANDARD
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, tv_standard,
                   LANG_TV_STANDARD, 1, "tv standard",
                   "pal,ntsc", tv_standard_set, 2,
                   ID2P(LANG_TV_STANDARD_PAL), ID2P(LANG_TV_STANDARD_NTSC)),
#endif
#endif
#if defined(HAVE_MIKEY_REMOTE) || defined(HAVE_USB_HOST_HID)
    OFFON_SETTING(0, remote_track_skip, LANG_REMOTE_TRACK_SKIP,
                  true, "remote track skip", remote_track_skip_set),
#endif


    BOOL_SETTING(0, bl_filter_first_keypress,
                 LANG_FIRST_BUTTON_PRESS, true,
                 "backlight filters first keypress", off_on,
                 LANG_FIRST_PRESS_LIGHTS_ONLY, LANG_FIRST_PRESS_ALSO_ACTS,
                 NULL),

/** End of old RTC config block **/


    OFFON_SETTING(0, caption_backlight, LANG_CAPTION_BACKLIGHT,
                  false, "caption backlight", NULL),

    OFFON_SETTING(F_BANFROMQS, bl_selective_actions,
                  LANG_ACTION_ENABLED, false,
                  "No Backlight On Selected Actions", NULL),

    INT_SETTING(F_BANFROMQS, bl_selective_actions_mask,
                LANG_BACKLIGHT_SELECTIVE,
                0, "Selective Backlight Actions", UNIT_INT,
                0, 2048,2, NULL, NULL, NULL),
    INT_SETTING(F_NO_WRAP, brightness, LANG_BRIGHTNESS,
                DEFAULT_BRIGHTNESS_SETTING, "brightness",UNIT_INT,
                MIN_BRIGHTNESS_SETTING, MAX_BRIGHTNESS_SETTING, 1,
                NULL, NULL, backlight_set_brightness),
#ifdef HAVE_LCD_CONTRAST
    INT_SETTING(F_NO_WRAP, contrast, LANG_CONTRAST,
                DEFAULT_CONTRAST_SETTING, "contrast", UNIT_INT,
                MIN_CONTRAST_SETTING, MAX_CONTRAST_SETTING, 1,
                NULL, NULL, lcd_set_contrast),
#endif
    /* backlight fading */
#if defined(HAVE_BACKLIGHT_FADING_INT_SETTING)
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS, backlight_fade_in,
                  LANG_BACKLIGHT_FADE_IN, 300, "backlight fade in", "off",
                  UNIT_MS, formatter_time_unit_0_is_off, getlang_time_unit_0_is_off,
                  backlight_set_fade_in, 7, backlight_fade),
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS, backlight_fade_out,
                  LANG_BACKLIGHT_FADE_OUT, 2000, "backlight fade out", "off",
                  UNIT_MS, formatter_time_unit_0_is_off,
                  getlang_time_unit_0_is_off,
                  backlight_set_fade_out, 10, backlight_fade),
#endif
    OFFON_SETTING(0, scrolling_enabled, LANG_SCROLLING_ENABLED, true,
                  "scrolling enabled", NULL),
    INT_SETTING(F_THEMESETTING|F_PADTITLE, scroll_speed, LANG_SCROLL_SPEED, 9,"scroll speed",
                UNIT_INT, 0, 17, 1, NULL, NULL, lcd_scroll_speed),
    INT_SETTING(F_THEMESETTING|F_PADTITLE, scroll_box_speed,
                LANG_SCROLL_BOX_SPEED, 10, "vertical scroll speed",
                UNIT_INT, 0, 17, 1, NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING|F_TIME_SETTING | F_PADTITLE, scroll_delay, LANG_SCROLL_DELAY,
                1000, "scroll delay", UNIT_MS, 0, 3000, 100,
                formatter_time_unit_0_is_off,
                getlang_time_unit_0_is_off, lcd_scroll_delay),
    INT_SETTING(F_THEMESETTING, bidir_limit, LANG_BIDIR_SCROLL, 50, "bidir limit",
                UNIT_PERCENT, 0, 200, 25, NULL, NULL, lcd_bidir_scroll),
    OFFON_SETTING(F_THEMESETTING, offset_out_of_view, LANG_SCREEN_SCROLL_VIEW,
                  false, "Screen Scrolls Out Of View", NULL),
    OFFON_SETTING(F_THEMESETTING, disable_mainmenu_scrolling, LANG_DISABLE_MAINMENU_SCROLLING,
                  false, "Disable main menu scrolling", NULL),
    INT_SETTING(F_THEMESETTING|F_PADTITLE, scroll_step, LANG_SCROLL_STEP, 6, "scroll step",
                UNIT_PIXEL, 1, LCD_WIDTH, 1, NULL, NULL, lcd_scroll_step),
    INT_SETTING(F_THEMESETTING|F_PADTITLE, screen_scroll_step, LANG_SCREEN_SCROLL_STEP, 16,
                "screen scroll step", UNIT_PIXEL, 1, LCD_WIDTH, 1, NULL, NULL, NULL),
    OFFON_SETTING(0,scroll_paginated,LANG_SCROLL_PAGINATED,
                  false,"scroll paginated",NULL),
    OFFON_SETTING(0,list_wraparound,LANG_LIST_WRAPAROUND,
                  true,"list wraparound",NULL),
    CHOICE_SETTING(0, list_order, LANG_LIST_ORDER,
                   1,
                   /* values are defined by the enum in option_select.h */
                   "list order", "descending,ascending",
                   NULL, 2, ID2P(LANG_DESCENDING), ID2P(LANG_ASCENDING)),

    {F_T_INT|F_RGB|F_THEMESETTING ,&global_settings.fg_color,-1,
        INT(DEFAULT_THEME_FOREGROUND),"foreground color",UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING ,&global_settings.bg_color,-1,
        INT(DEFAULT_THEME_BACKGROUND),"background color",UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING ,&global_settings.lss_color,-1,
        INT(DEFAULT_THEME_SELECTOR_START),"line selector start color",UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING ,&global_settings.lse_color,-1,
        INT(DEFAULT_THEME_SELECTOR_END),"line selector end color",UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING ,&global_settings.lst_color,-1,
        INT(DEFAULT_THEME_SELECTOR_TEXT),"line selector text color",UNUSED},


    /* Modal dialog chrome: the metrics and colours under Appearance ->
     * Dialogs, or a theme .cfg names them all.
     * The metric defaults are the chrome a theme gets for saying nothing, so
     * they are the shipped look -- a rounded card with a soft shadow -- rather
     * than dialog_style_default()'s bare 1px square borders. The corners and
     * the shadow are sized for 240 rows and scaled to the screen.
     *
     * F_THEMERESET throughout is what makes "for saying nothing" true. Without
     * it every value below is inherited, so a theme is handed the last theme's
     * dialog chrome -- square buttons on a theme that never asked for them.
     * It applies equally to a value set from the menu: the next theme load
     * returns it to the default below. */
    INT_SETTING(F_THEMESETTING|F_THEMERESET, dialog_box_border_width,
        LANG_DIALOG_BOX_BORDER_WIDTH, 1, "dialog box border width",
        UNIT_PIXEL, 0, 10, 1, NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING|F_THEMERESET, dialog_box_radius,
        LANG_DIALOG_BOX_RADIUS, 8 * LCD_HEIGHT / 240, "dialog box radius",
        UNIT_PIXEL, 0, 16, 1, NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING|F_THEMERESET, dialog_box_margin,
        LANG_DIALOG_BOX_MARGIN, 10, "dialog box margin",
        UNIT_PIXEL, 0, 40, 1, NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING|F_THEMERESET, dialog_box_shadow,
        LANG_DIALOG_BOX_SHADOW, 8 * LCD_HEIGHT / 240, "dialog box shadow",
        UNIT_PIXEL, 0, 16, 1, NULL, NULL, NULL),
    /* Unlike the nine below, not gated on dialog_colors. */
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET,
        &global_settings.dialog_box_shadow_color, LANG_DIALOG_BOX_SHADOW_COLOR,
        INT(LCD_BLACK), "dialog box shadow colour", UNUSED},
    INT_SETTING(F_THEMESETTING|F_THEMERESET, dialog_btn_border_width,
        LANG_DIALOG_BTN_BORDER_WIDTH, 2, "dialog button border width",
        UNIT_PIXEL, 0, 10, 1, NULL, NULL, NULL),
    /* Rounded to sit inside the box's corners, less the gap between them */
    INT_SETTING(F_THEMESETTING|F_THEMERESET, dialog_btn_border_radius,
        LANG_DIALOG_BTN_BORDER_RADIUS, 5 * LCD_HEIGHT / 240,
        "dialog button border radius",
        UNIT_PIXEL, 0, 20, 1, NULL, NULL, NULL),
    /* off:  every dialog colour is inherited from the theme, flat.
     * on:   the nine colours below are used instead.
     * auto: the built-in screens' palette -- the album's while dynamic
     *       colours are running, else the theme's pair (the default). */
    CHOICE_SETTING(F_THEMESETTING|F_THEMERESET, dialog_colors,
                   LANG_DIALOG_COLORS, DIALOG_COLORS_AUTO,
                   "dialog colours", "off,on,auto", NULL, 3,
                   ID2P(LANG_OFF), ID2P(LANG_ON), ID2P(LANG_AUTO)),
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET, &global_settings.dialog_box_fg,
        -1, INT(DEFAULT_THEME_FOREGROUND), "dialog box foreground", UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET, &global_settings.dialog_box_bg,
        -1, INT(DEFAULT_THEME_BACKGROUND), "dialog box background", UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET,
        &global_settings.dialog_box_border, -1,
        INT(DEFAULT_THEME_FOREGROUND), "dialog box border colour", UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET, &global_settings.dialog_btn_fg,
        -1, INT(DEFAULT_THEME_FOREGROUND), "dialog button foreground", UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET, &global_settings.dialog_btn_bg,
        -1, INT(DEFAULT_THEME_BACKGROUND), "dialog button background", UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET,
        &global_settings.dialog_btn_border, -1,
        INT(DEFAULT_THEME_FOREGROUND), "dialog button border colour", UNUSED},
    /* the selected button defaults to the inverse-video look of the plain box */
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET,
        &global_settings.dialog_btn_fg_sel, -1,
        INT(DEFAULT_THEME_BACKGROUND), "dialog button foreground selected",
        UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET,
        &global_settings.dialog_btn_bg_sel, -1,
        INT(DEFAULT_THEME_FOREGROUND), "dialog button background selected",
        UNUSED},
    {F_T_INT|F_RGB|F_THEMESETTING|F_THEMERESET,
        &global_settings.dialog_btn_border_sel, -1,
        INT(DEFAULT_THEME_FOREGROUND), "dialog button border colour selected",
        UNUSED},

    /* Progress bar chrome, config-file only for the same reason as the dialog
     * metrics above, F_THEMERESET included. The border rounds to this and the
     * fill to one less, so a radius of 1 is the smallest that rounds
     * anything. */
    {F_T_INT|F_THEMESETTING|F_THEMERESET, &global_settings.progress_bar_radius,
        -1, INT(2), "progress bar radius", UNUSED},

    /* more playback */
    OFFON_SETTING(0,play_selected,LANG_PLAY_SELECTED,true,"play selected",NULL),
    CHOICE_SETTING(0, single_mode, LANG_SINGLE_MODE, 0,
                  "single mode",
                  "off,track,album,album artist,artist,composer,work,genre,playlist",
                  NULL, 9,
                  ID2P(LANG_OFF),
                  ID2P(LANG_TRACK),
                  ID2P(LANG_ID3_ALBUM),
                  ID2P(LANG_ID3_ALBUMARTIST),
                  ID2P(LANG_ID3_ARTIST),
                  ID2P(LANG_ID3_COMPOSER),
                  ID2P(LANG_ID3_GROUPING),
                  ID2P(LANG_ID3_GENRE),
                  ID2P(LANG_PLAYLIST)),
    OFFON_SETTING(0,party_mode,LANG_PARTY_MODE,false,"party mode",NULL),
    OFFON_SETTING(0,fade_on_stop,LANG_FADE_ON_STOP,true,"volume fade",NULL),
    INT_SETTING(F_TIME_SETTING, ff_rewind_min_step, LANG_FFRW_STEP, 1,
                "scan min step", UNIT_SEC, 1, 60, 1, NULL, NULL, NULL),
    CHOICE_SETTING(0, ff_rewind_accel, LANG_FFRW_ACCEL, 2,
                   "seek acceleration", "very fast,fast,normal,slow,very slow", NULL, 5,
                   ID2P(LANG_VERY_FAST), ID2P(LANG_FAST), ID2P(LANG_NORMAL),
                   ID2P(LANG_SLOW) , ID2P(LANG_VERY_SLOW)),
    TABLE_SETTING(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS, buffer_margin,
                  LANG_MP3BUFFER_MARGIN, 5, "antiskip", NULL, UNIT_SEC,
                  NULL, NULL,
                  NULL,8, 5,15,30,60,120,180,300,600),
    /* disk */
    INT_SETTING(F_TIME_SETTING, disk_spindown, LANG_SPINDOWN, 5, "disk spindown",
                    UNIT_SEC, 3, 254, 1, NULL, NULL, STORAGE_FUNCTION(spindown)),
#ifdef HAVE_DISK_STORAGE
    CHOICE_SETTING(0, storage_mode, LANG_STORAGE_MODE, 0,
                   "storage mode", "auto,hdd,ssd",
                   STORAGE_FUNCTION(set_storage_mode), 3,
                   ID2P(LANG_AUTO), ID2P(LANG_STORAGE_HDD),
                   ID2P(LANG_STORAGE_SSD)),
#endif
    /* browser */
    TEXT_SETTING(0, start_directory, "start directory", "/", NULL, NULL),
    CHOICE_SETTING(0, dirfilter, LANG_FILTER, SHOW_SUPPORTED, "show files",
                   "all,supported,music,playlists", NULL, 4, ID2P(LANG_ALL),
                   ID2P(LANG_FILTER_SUPPORTED), ID2P(LANG_FILTER_MUSIC),
                   ID2P(LANG_PLAYLISTS)),
    /* file sorting */
    OFFON_SETTING(0, sort_case, LANG_SORT_CASE, false, "sort case", NULL),
    CHOICE_SETTING(0, sort_dir, LANG_SORT_DIR, 0 ,
                   "sort dirs", "alpha,oldest,newest", treesort_callback, 3,
                   ID2P(LANG_SORT_ALPHA), ID2P(LANG_SORT_DATE),
                   ID2P(LANG_SORT_DATE_REVERSE)),
    CHOICE_SETTING(0, sort_file, LANG_SORT_FILE, 0 ,
                   "sort files", "alpha,oldest,newest,type", treesort_callback, 4,
                   ID2P(LANG_SORT_ALPHA), ID2P(LANG_SORT_DATE),
                   ID2P(LANG_SORT_DATE_REVERSE) , ID2P(LANG_SORT_TYPE)),
    CHOICE_SETTING(0, sort_documents, LANG_SORT_DOCUMENTS, 0,
                   "sort documents", "alpha,reverse,newest", NULL, 3,
                   ID2P(LANG_SORT_ALPHA), ID2P(LANG_SORT_ALPHA_REVERSE),
                   ID2P(LANG_SORT_DATE_REVERSE)),
    CHOICE_SETTING(0, sort_images, LANG_SORT_IMAGES, 0,
                   "sort images", "alpha,reverse,newest", NULL, 3,
                   ID2P(LANG_SORT_ALPHA), ID2P(LANG_SORT_ALPHA_REVERSE),
                   ID2P(LANG_SORT_DATE_REVERSE)),
    CHOICE_SETTING(0, sort_playlists, LANG_SORT_PLAYLISTS, 0 ,
                   "sort playlists", "alpha,oldest,newest", treesort_callback, 3,
                   ID2P(LANG_SORT_ALPHA), ID2P(LANG_SORT_DATE),
                   ID2P(LANG_SORT_DATE_REVERSE)),
    CHOICE_SETTING(0, interpret_numbers, LANG_SORT_INTERPRET_NUMBERS, 1,
                    "sort interpret number", "digits,numbers",treesort_callback, 2,
                    ID2P(LANG_SORT_INTERPRET_AS_DIGIT),
                    ID2P(LANG_SORT_INTERPRET_AS_NUMBERS)),
    CHOICE_SETTING(0, show_filename_ext, LANG_SHOW_FILENAME_EXT, 3,
                   "show filename exts", "off,on,unknown,view_all", NULL , 4 ,
                   ID2P(LANG_OFF), ID2P(LANG_ON), ID2P(LANG_UNKNOWN_TYPES),
                   ID2P(LANG_EXT_ONLY_VIEW_ALL)),
    OFFON_SETTING(0,browse_current,LANG_FOLLOW,false,"follow playlist",NULL),
    OFFON_SETTING(F_THEMESETTING,playlist_viewer_icons,LANG_SHOW_ICONS,true,
                  "playlist viewer icons",NULL),
    OFFON_SETTING(F_THEMESETTING,playlist_viewer_indices,LANG_SHOW_INDICES,true,
                  "playlist viewer indices",NULL),
    CHOICE_SETTING(F_THEMESETTING, playlist_viewer_track_display, LANG_TRACK_DISPLAY,
                   PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE,
                   "playlist viewer track display",
                   "track name,full path,title and album from tags,title from tags,"
                   "numbered title and album from tags",
                   NULL, 5, ID2P(LANG_DISPLAY_TRACK_NAME_ONLY),
                   ID2P(LANG_DISPLAY_FULL_PATH),ID2P(LANG_DISPLAY_TITLEALBUM_FROMTAGS),
                   ID2P(LANG_DISPLAY_TITLE_FROMTAGS),
                   ID2P(LANG_DISPLAY_NUMBERED_FROMTAGS)),
    CHOICE_SETTING(0, recursive_dir_insert, LANG_RECURSE_DIRECTORY , RECURSE_ON,
                   "recursive directory insert", off_on_ask, NULL , 3 ,
                   ID2P(LANG_OFF), ID2P(LANG_ON), ID2P(LANG_ASK)),
    CHOICE_SETTING(0, on_repeat, LANG_ON_REPEAT, ON_REPEAT_WEEKLY,
                   "on repeat", "weekly,monthly,rolling", NULL, 3,
                   ID2P(LANG_MIX_WEEKLY), ID2P(LANG_ON_REPEAT_MONTHLY),
                   ID2P(LANG_ON_REPEAT_ROLLING)),
    INT_SETTING(0, on_repeat_length, LANG_ON_REPEAT_LENGTH, 30,
                "on repeat length", UNIT_INT, 5, 100, 5, NULL, NULL, NULL),
    CHOICE_SETTING(0, decade_genre_playlist, LANG_DECADE_GENRE_PLAYLIST,
                   MIX_VARY_WEEKLY, "decade genre playlist",
                   "predictable,weekly,variable", NULL, 3,
                   ID2P(LANG_MIX_PREDICTABLE), ID2P(LANG_MIX_WEEKLY),
                   ID2P(LANG_MIX_VARIABLE)),
    INT_SETTING(0, decade_genre_length, LANG_DECADE_GENRE_LENGTH, 40,
                "decade genre length", UNIT_INT, 5, SOUND_MIX_MAX, 5, NULL,
                NULL, NULL),
    CHOICE_SETTING(0, station_memory, LANG_STATION_MEMORY, 3,
                   "station memory",
                   "off,1 day,3 days,1 week,2 weeks,1 month", NULL, 6,
                   ID2P(LANG_OFF), ID2P(LANG_STATION_MEMORY_DAY),
                   ID2P(LANG_STATION_MEMORY_3DAYS),
                   ID2P(LANG_STATION_MEMORY_WEEK),
                   ID2P(LANG_STATION_MEMORY_2WEEKS),
                   ID2P(LANG_STATION_MEMORY_MONTH)),
    /* peak meter */
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS, peak_meter_clip_hold,
                  LANG_PM_CLIP_HOLD, 60, "peak meter clip hold", "eternal",
                  UNIT_SEC, formatter_time_unit_0_is_eternal,
                  getlang_time_unit_0_is_eternal, peak_meter_set_clip_hold,
                  31, &timeout_sec_common[1]), /* skip -1 entry */
    TABLE_SETTING(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS, peak_meter_hold,
                  LANG_PM_PEAK_HOLD, 500, "peak meter hold", off, UNIT_MS,
                  formatter_time_unit_0_is_off, getlang_time_unit_0_is_off,NULL,
                  18, 0,200,300,500,1000,2000,3000,4000,5000,6000,7000,8000,
                  9000,10000,15000,20000,30000,60000),
    INT_SETTING(0, peak_meter_release, LANG_PM_RELEASE, 8, "peak meter release",
                UNIT_PM_TICK, 1, 0x7e, 1, NULL, NULL,NULL),
    OFFON_SETTING(0,peak_meter_dbfs,LANG_PM_DBFS,true,"peak meter dbfs",NULL),
    {F_T_INT, &global_settings.peak_meter_min, LANG_PM_MIN,INT(60),
        "peak meter min", UNUSED},
    {F_T_INT, &global_settings.peak_meter_max, LANG_PM_MAX,INT(0),
        "peak meter max", UNUSED},
    /* voice */
    OFFON_SETTING(F_TEMPVAR|F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  talk_menu, LANG_SPEAK_ALOUD, false, "talk menu",
                  speech_setting_changed),
    CHOICE_SETTING(F_TEMPVAR|F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                   talk_voice, LANG_VOICE, TALK_VOICE_BUILT_IN, "talk voice",
                   "built-in,voice file for menus,voice file only",
                   speech_voice_changed, 3, ID2P(LANG_VOICE_BUILT_IN),
                   ID2P(LANG_VOICE_FILE_MENUS), ID2P(LANG_VOICE_FILE_ONLY)),
    INT_SETTING(0, talk_speech_rate, LANG_SPEECH_RATE, 100, "speech rate",
                UNIT_PERCENT, 50, 150, 10, NULL, NULL, NULL),
    CHOICE_SETTING(0, talk_dir, LANG_VOICE_DIR, 2,
                   "talk dir", off_number_spell, NULL, 3,
                   ID2P(LANG_OFF), ID2P(LANG_VOICE_NUMBER),
                   ID2P(LANG_VOICE_SPELL)),
    OFFON_SETTING(F_TEMPVAR, talk_dir_clip, LANG_VOICE_DIR_TALK, false,
                  "talk dir clip", NULL),
    CHOICE_SETTING(0, talk_file, LANG_VOICE_FILE, 2,
                   "talk file", off_number_spell, NULL, 3,
                   ID2P(LANG_OFF), ID2P(LANG_VOICE_NUMBER),
                   ID2P(LANG_VOICE_SPELL)),
    OFFON_SETTING(F_TEMPVAR, talk_file_clip, LANG_VOICE_FILE_TALK, false,
                  "talk file clip", NULL),
    OFFON_SETTING(F_TEMPVAR, talk_filetype, LANG_VOICE_FILETYPE, false,
                  "talk filetype", NULL),
    OFFON_SETTING(0, talk_list_title, LANG_SAY_LIST_TITLES, false,
                  "say list titles", NULL),
    CHOICE_SETTING(0, talk_track_change, LANG_ANNOUNCE_TRACK_CHANGE, 0,
                   "announce track change", "off,over music,pause music",
                   NULL, 3, ID2P(LANG_OFF), ID2P(LANG_ANNOUNCE_OVER_MUSIC),
                   ID2P(LANG_ANNOUNCE_PAUSE_MUSIC)),
    OFFON_SETTING(F_TEMPVAR, talk_battery_level, LANG_TALK_BATTERY_LEVEL, false,
                  "Announce Battery Level", NULL),
    INT_SETTING(0, talk_mixer_amp, LANG_TALK_MIXER_LEVEL, 100,
        "talk mixer level", UNIT_PERCENT, 0, 100, 5, NULL, NULL, voice_set_mixer_level),



    CHOICE_SETTING(0, next_folder, LANG_NEXT_FOLDER, FOLDER_ADVANCE_OFF,
                   "folder navigation",
                   "off,on,random,constrained,random constrained", NULL, 5,
                   ID2P(LANG_SET_BOOL_NO), ID2P(LANG_NEXT_FOLDER_NEXT),
                   ID2P(LANG_NEXT_FOLDER_RANDOM),
                   ID2P(LANG_NEXT_FOLDER_NEXT_START),
                   ID2P(LANG_NEXT_FOLDER_RANDOM_START)),

    BOOL_SETTING(0, autoresume_enable, LANG_AUTORESUME, false,
                 "autoresume enable", off_on,
                 LANG_SET_BOOL_YES, LANG_SET_BOOL_NO, NULL),
    CHOICE_SETTING(0, autoresume_automatic, LANG_AUTORESUME_AUTOMATIC,
                   AUTORESUME_NEXTTRACK_NEVER,
                   "autoresume next track", "never,all,custom",
                   NULL, 3,
                   ID2P(LANG_SET_BOOL_NO),
                   ID2P(LANG_ALWAYS),
                   ID2P(LANG_AUTORESUME_CUSTOM)),
    TEXT_SETTING(0, autoresume_paths, "autoresume next track paths",
                 "/podcast:/podcasts", NULL, NULL),

    /* A flag only: the menu row offers the analysis when it is switched on
     * (general_settings.c), which neither a .cfg nor the Quick Screen should */
    OFFON_SETTING(0, playlist_engine,
                  LANG_ACTION_ENABLED, false, "playlist engine", NULL),
    OFFON_SETTING(0, continue_playing, LANG_CONTINUE_PLAYING, false,
                  "continue playing", NULL),
    OFFON_SETTING(0, mix_starts_with_selected, LANG_MIX_STARTS_WITH_SELECTED,
                  true, "mix starts with selected", NULL),
    CHOICE_SETTING(0, analysis_depth, LANG_ANALYSIS_DEPTH,
                   ANALYSIS_THOROUGH, "analysis depth", "thorough,quick",
                   NULL, 2,
                   ID2P(LANG_ANALYSIS_THOROUGH), ID2P(LANG_ANALYSIS_QUICK)),
    INT_SETTING(0, mix_length, LANG_MIX_LENGTH, 40, "generated playlist length",
                UNIT_INT, 5, SOUND_MIX_MAX, 5, NULL, NULL, NULL),
    CHOICE_SETTING(0, mood_playlist, LANG_MOOD_PLAYLIST,
                   MIX_VARY_WEEKLY, "mood playlist",
                   "predictable,weekly,variable", NULL, 3,
                   ID2P(LANG_MIX_PREDICTABLE),
                   ID2P(LANG_MIX_WEEKLY),
                   ID2P(LANG_MIX_VARIABLE)),
    CHOICE_SETTING(0, track_playlist, LANG_TRACK_PLAYLIST,
                   MIX_VARY_PREDICTABLE, "track playlist",
                   "predictable,weekly,variable", NULL, 3,
                   ID2P(LANG_MIX_PREDICTABLE),
                   ID2P(LANG_MIX_WEEKLY),
                   ID2P(LANG_MIX_VARIABLE)),
    TEXT_SETTING(0, tagcache_scan_paths, "database scan paths",
                 DEFAULT_TAGCACHE_SCAN_PATHS, NULL, NULL),

    /* replay gain */
    CHOICE_SETTING(F_SOUNDSETTING, replaygain_settings.type,
                   LANG_REPLAYGAIN_MODE, REPLAYGAIN_SHUFFLE, "replaygain type",
                   "track,album,track shuffle,off", NULL, 4, ID2P(LANG_TRACK_GAIN),
                   ID2P(LANG_ALBUM_GAIN), ID2P(LANG_SHUFFLE_GAIN), ID2P(LANG_OFF)),
    OFFON_SETTING(F_SOUNDSETTING, replaygain_settings.noclip,
                  LANG_REPLAYGAIN_NOCLIP, false, "replaygain noclip", NULL),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, replaygain_settings.preamp,
                       LANG_REPLAYGAIN_PREAMP, 0, "replaygain preamp",
                       UNIT_DB, -120, 120, 5, db_format, get_dec_talkid, NULL),

    CHOICE_SETTING(0, beep, LANG_BEEP, 0, "beep", "off,weak,moderate,strong",
                   NULL, 4, ID2P(LANG_OFF), ID2P(LANG_WEAK),
                   ID2P(LANG_MODERATE), ID2P(LANG_STRONG)),

    /* crossfade */
    CHOICE_SETTING(F_SOUNDSETTING, crossfade, LANG_CROSSFADE_ENABLE, 0,
                   "crossfade",
                   "off,auto track change,man track skip,shuffle,shuffle or man track skip,always",
                   NULL, 6, ID2P(LANG_OFF), ID2P(LANG_AUTOTRACKSKIP),
                   ID2P(LANG_MANTRACKSKIP), ID2P(LANG_SHUFFLE),
                   ID2P(LANG_SHUFFLE_TRACKSKIP), ID2P(LANG_ALWAYS)),
    INT_SETTING(F_TIME_SETTING | F_SOUNDSETTING, crossfade_fade_in_delay,
                LANG_CROSSFADE_FADE_IN_DELAY, 0,
                "crossfade fade in delay", UNIT_SEC, 0, 7, 1, NULL, NULL, NULL),
    INT_SETTING(F_TIME_SETTING | F_SOUNDSETTING, crossfade_fade_out_delay,
                LANG_CROSSFADE_FADE_OUT_DELAY, 0,
                "crossfade fade out delay", UNIT_SEC, 0, 7, 1, NULL, NULL,NULL),
    INT_SETTING(F_TIME_SETTING | F_SOUNDSETTING, crossfade_fade_in_duration,
                LANG_CROSSFADE_FADE_IN_DURATION, 2,
                "crossfade fade in duration", UNIT_SEC, 0, 15, 1, NULL, NULL, NULL),
    INT_SETTING(F_TIME_SETTING | F_SOUNDSETTING, crossfade_fade_out_duration,
                LANG_CROSSFADE_FADE_OUT_DURATION, 2,
                "crossfade fade out duration", UNIT_SEC, 0, 15, 1, NULL, NULL, NULL),
    CHOICE_SETTING(F_SOUNDSETTING, crossfade_fade_out_mixmode,
                   LANG_CROSSFADE_FADE_OUT_MODE, 0,
                   "crossfade fade out mode", "crossfade,mix", NULL, 2,
                   ID2P(LANG_CROSSFADE), ID2P(LANG_MIX)),

    /* crossfeed */
    CHOICE_SETTING(F_SOUNDSETTING, crossfeed, LANG_CROSSFEED, 0,"crossfeed",
                   "off,meier,custom,virtual", eq_crossfeed_set, 4,
                   ID2P(LANG_OFF), ID2P(LANG_CROSSFEED_MEIER),
                   ID2P(LANG_CROSSFEED_CUSTOM),
                   ID2P(LANG_CROSSFEED_VIRTUAL)),
    CHOICE_SETTING(F_SOUNDSETTING, crossfeed_angle, LANG_CROSSFEED_ANGLE,
                   VSPEAKERS_30, "crossfeed angle", "30,45",
                   eq_crossfeed_angle_set, 2,
                   ID2P(LANG_CROSSFEED_ANGLE_30),
                   ID2P(LANG_CROSSFEED_ANGLE_45)),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, crossfeed_direct_gain,
                       LANG_CROSSFEED_DIRECT_GAIN, -15,
                       "crossfeed direct gain", UNIT_DB, -60, 0, 5,
                       db_format, get_dec_talkid,dsp_set_crossfeed_direct_gain),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, crossfeed_cross_gain,
                       LANG_CROSSFEED_CROSS_GAIN, -60,
                       "crossfeed cross gain", UNIT_DB, -120, -30, 5,
                       db_format, get_dec_talkid, crossfeed_cross_set),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, crossfeed_hf_attenuation,
                       LANG_CROSSFEED_HF_ATTENUATION, -160,
                       "crossfeed hf attenuation", UNIT_DB, -240, -60, 5,
                       db_format, get_dec_talkid, crossfeed_cross_set),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, crossfeed_hf_cutoff,
                       LANG_CROSSFEED_HF_CUTOFF, 700,
                       "crossfeed hf cutoff", UNIT_HERTZ, 500, 2000, 100,
                       NULL, NULL, crossfeed_cross_set),

    /* room */
    CHOICE_SETTING(F_SOUNDSETTING, room, LANG_ROOM, ROOM_OFF, "room",
                   "off,small,medium,large", dsp_room_set_preset, 4,
                   ID2P(LANG_OFF), ID2P(LANG_ROOM_SMALL),
                   ID2P(LANG_ROOM_MEDIUM), ID2P(LANG_ROOM_LARGE)),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, room_level, LANG_ROOM_LEVEL, 50,
                       "room level", UNIT_PERCENT, 0, 100, 5,
                       NULL, NULL, dsp_room_set_level),
    OFFON_SETTING(F_SOUNDSETTING, room_tail, LANG_ROOM_TAIL, false,
                  "room tail", dsp_room_set_tail),
    /* The 5G's, 4G's, photo's and mini's CPUs have well under half the 6G's
     * speed: they start lighter. The player's budget, not the headphones': no
     * sound profile carries it */
    CHOICE_SETTING(0, room_reflections, LANG_ROOM_REFLECTIONS,
#if defined(IPOD_VIDEO) || defined(IPOD_4G) || defined(IPOD_COLOR) \
    || defined(IPOD_MINI)
                   ROOM_REFLECT_6,
#else
                   ROOM_REFLECT_8,
#endif
                   "room reflections", "8,8 half rate,6,4",
                   dsp_room_set_reflections, 4,
                   ID2P(LANG_ROOM_REFLECT_8), ID2P(LANG_ROOM_REFLECT_8_HALF),
                   ID2P(LANG_ROOM_REFLECT_6), ID2P(LANG_ROOM_REFLECT_4)),
    OFFON_SETTING(F_SOUNDSETTING, vinyl, LANG_VINYL, false, "vinyl",
                  dsp_vinyl_enable),
    CHOICE_SETTING(F_SOUNDSETTING, vinyl_noise, LANG_VINYL_NOISE,
                   VINYL_NOISE_LIGHT, "vinyl noise", "off,light,medium,heavy",
                   dsp_vinyl_set_noise, 4,
                   ID2P(LANG_OFF), ID2P(LANG_VINYL_NOISE_LIGHT),
                   ID2P(LANG_VINYL_NOISE_MEDIUM),
                   ID2P(LANG_VINYL_NOISE_HEAVY)),
    OFFON_SETTING(F_SOUNDSETTING, vinyl_wow, LANG_VINYL_WOW, false,
                  "vinyl wow", dsp_vinyl_set_wow),
    CHOICE_SETTING(F_SOUNDSETTING, hearing_correction, LANG_HEARING_CORRECTION,
                   HEARING_OFF, "hearing correction", "off,light,medium,strong",
                   hearing_correction_set, 4,
                   ID2P(LANG_OFF), ID2P(LANG_HEARING_LIGHT),
                   ID2P(LANG_HEARING_MEDIUM), ID2P(LANG_HEARING_STRONG)),
    CHOICE_SETTING(F_SOUNDSETTING, valve_amp, LANG_VALVE_AMP, VALVE_OFF,
                   "valve amp", "off,subtle,warm,hot",
                   hearing_valve_set, 4,
                   ID2P(LANG_OFF), ID2P(LANG_VALVE_SUBTLE),
                   ID2P(LANG_VALVE_WARM), ID2P(LANG_VALVE_HOT)),
    CHOICE_SETTING(F_SOUNDSETTING, valve_sag, LANG_VALVE_SAG,
                   VALVE_SAG_LIGHT, "valve sag", "off,light,heavy",
                   dsp_valve_set_sag, 3,
                   ID2P(LANG_OFF), ID2P(LANG_VINYL_NOISE_LIGHT),
                   ID2P(LANG_VINYL_NOISE_HEAVY)),
    CHOICE_SETTING(F_SOUNDSETTING, valve_drive, LANG_VALVE_DRIVE,
                   VALVE_DRIVE_FIXED, "valve drive", "fixed,with volume",
                   valve_set_drive, 2,
                   ID2P(LANG_VALVE_DRIVE_FIXED),
                   ID2P(LANG_VALVE_DRIVE_VOLUME)),
    OFFON_SETTING(F_SOUNDSETTING, loudness, LANG_LOUDNESS, false,
                  "loudness", loudness_enable),
    /* Up to the codec's greatest volume: +6 dB on the WM8758, WM8975 and
     * WM8731, +12 on the CS42L55 */
    INT_SETTING_NOWRAP(F_SOUNDSETTING, loudness_reference,
                       LANG_LOUDNESS_REFERENCE, -10, "loudness reference",
#if defined(IPOD_VIDEO) || defined(IPOD_4G) || defined(IPOD_COLOR) \
    || defined(IPOD_MINI)
                       UNIT_DB, -60, 6, 1,
#else
                       UNIT_DB, -60, 12, 1,
#endif
                       NULL, NULL, loudness_set_reference),
    /* Remembered: the sound profile last loaded or saved, by name */
    TEXT_SETTING(0, sound_profile, "sound profile", "", NULL, NULL),
#ifdef HAVE_OUTPUT_SOUND_DAC
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, usb_dac_sound,
                   LANG_USB_DAC_SOUND, OUTPUT_SOUND_SAME,
                   "usb dac sound", "same,own,off", output_sound_choice_set, 3,
                   ID2P(LANG_OUTPUT_SOUND_SAME), ID2P(LANG_OUTPUT_SOUND_OWN),
                   ID2P(LANG_OFF)),
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, dock_sound,
                   LANG_DOCK_CAR_SOUND, OUTPUT_SOUND_OFF,
                   "dock and car sound", "same,own,off",
                   output_sound_choice_set, 3,
                   ID2P(LANG_OUTPUT_SOUND_SAME), ID2P(LANG_OUTPUT_SOUND_OWN),
                   ID2P(LANG_OFF)),
#endif
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, bluetooth_sound,
                   LANG_BLUETOOTH_SOUND, OUTPUT_SOUND_SAME,
                   "bluetooth sound", "same,own,off",
                   output_sound_choice_set, 3,
                   ID2P(LANG_OUTPUT_SOUND_SAME), ID2P(LANG_OUTPUT_SOUND_OWN),
                   ID2P(LANG_OFF)),
#endif

    /* equalizer */
    OFFON_SETTING(F_EQSETTING, eq_enabled, LANG_EQUALIZER_ENABLED, false,
                  "eq enabled", eq_enabled_option_callback),

    INT_SETTING_NOWRAP(F_EQSETTING, eq_precut, LANG_EQUALIZER_PRECUT, 0,
                       "eq precut", UNIT_DB, 0, 240, 1, eq_precut_format,
                       get_precut_talkid, dsp_set_eq_precut),
    OFFON_SETTING(F_EQSETTING, eq_auto_headroom, LANG_EQUALIZER_AUTO_HEADROOM, true,
                  "eq auto headroom", eq_enabled_option_callback),
    /* Not F_EQSETTING: an EQ preset leaves the correction as it is */
    TEXT_SETTING(F_SOUNDSETTING, eq_correction, "eq headphone correction",
                 "", NULL, NULL),
    /* The player's battery, not the sound: a profile leaves it alone */
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                   eq_correction_overflow, LANG_EQ_CORRECTION_OVERFLOW, 1,
                   "eq correction overflow", "keep both,correction only",
                   eq_correction_overflow_set, 2,
                   ID2P(LANG_EQ_KEEP_BOTH), ID2P(LANG_EQ_CORRECTION_ONLY)),
    /* The player's battery too, so not F_EQSETTING */
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, eq_fewer_filters,
                  LANG_EQ_FEWER_FILTERS, false, "eq fewer filters",
                  eq_enabled_option_callback),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, eq_light_rounding,
                  LANG_EQ_LIGHT_ROUNDING, false, "eq light rounding",
                  dsp_set_eq_light_rounding),
    /* Remembered: the mode the curve editor last showed. */
    INT_SETTING(F_BANFROMQS, eq_editor_mode, -1, 0, "eq editor mode",
                UNIT_INT, 0, 2, 1, NULL, NULL, NULL),

/* The pre-type setting names, kept so an existing config or EQ preset still
   loads. F_DEPRECATED reads them but never writes them back, so a config saved
   after this point uses the "eq filter N" names below. */
#define EQ_BAND_OLD(id, string, type) \
        CUSTOM_SETTING(F_EQSETTING|F_DEPRECATED, eq_band_settings[id], -1, \
                  &eq_defaults[id], string,                     \
                  eq_load_from_cfg_old_##type, eq_write_to_cfg, \
                  eq_is_changed, eq_set_default)
    EQ_BAND_OLD(0, "eq low shelf filter", low_shelf),
    EQ_BAND_OLD(1, "eq peak filter 1", peak),
    EQ_BAND_OLD(2, "eq peak filter 2", peak),
    EQ_BAND_OLD(3, "eq peak filter 3", peak),
    EQ_BAND_OLD(4, "eq peak filter 4", peak),
    EQ_BAND_OLD(5, "eq peak filter 5", peak),
    EQ_BAND_OLD(6, "eq peak filter 6", peak),
    EQ_BAND_OLD(7, "eq peak filter 7", peak),
    EQ_BAND_OLD(8, "eq peak filter 8", peak),
    EQ_BAND_OLD(9, "eq high shelf filter", high_shelf),
#undef EQ_BAND_OLD

#define EQ_BAND(id, string) \
        CUSTOM_SETTING(F_EQSETTING, eq_band_settings[id], -1,   \
                  &eq_defaults[id], string,                     \
                  eq_load_from_cfg_new, eq_write_to_cfg,        \
                  eq_is_changed, eq_set_default)
    EQ_BAND(0, "eq filter 0"),
    EQ_BAND(1, "eq filter 1"),
    EQ_BAND(2, "eq filter 2"),
    EQ_BAND(3, "eq filter 3"),
    EQ_BAND(4, "eq filter 4"),
    EQ_BAND(5, "eq filter 5"),
    EQ_BAND(6, "eq filter 6"),
    EQ_BAND(7, "eq filter 7"),
    EQ_BAND(8, "eq filter 8"),
    EQ_BAND(9, "eq filter 9"),
#undef EQ_BAND

    /* dithering */
    CHOICE_SETTING(F_SOUNDSETTING, dithering_enabled, LANG_DITHERING,
                   DITHER_OFF, "dithering enabled", "off,on,auto",
                   dsp_dither_enable, 3, ID2P(LANG_OFF), ID2P(LANG_ALWAYS),
                   ID2P(LANG_AUTO)),
#ifdef HAVE_CODEC_SUPPLY_LEVEL
    OFFON_SETTING(0, codec_supply_full, LANG_CODEC_SUPPLY_FULL, false,
                  "codec supply full", codec_supply_callback),
#endif
#ifdef HAVE_WM8758
    CHOICE_SETTING(0, codec_reference, LANG_CODEC_REFERENCE, 0,
                   "codec reference", "low power,normal",
                   codec_reference_callback, 2,
                   ID2P(LANG_CODEC_REFERENCE_LOW_POWER), ID2P(LANG_NORMAL)),
#endif
#ifdef HAVE_CS42L55
    CHOICE_SETTING(0, hp_amp_supply, LANG_HP_AMP_SUPPLY, 0,
                   "headphone amp supply", "adaptive,full",
                   hp_amp_supply_callback, 2,
                   ID2P(LANG_HP_AMP_SUPPLY_ADAPTIVE),
                   ID2P(LANG_HP_AMP_SUPPLY_FULL)),
#endif
#ifdef AUDIOHW_HAVE_SHORT_ROLL_OFF
    CHOICE_SETTING(F_SOUNDSETTING, roll_off, LANG_FILTER_ROLL_OFF, 0,
                   "roll_off", "sharp,slow,short,bypass",
                   sound_set_filter_roll_off, 4,
                   ID2P(LANG_FILTER_SHARP), ID2P(LANG_FILTER_SLOW),
                   ID2P(LANG_FILTER_SHORT), ID2P(LANG_FILTER_BYPASS)),
#endif
#ifdef HAVE_EROS_QN_CODEC
    CHOICE_SETTING(0, hp_lo_select, LANG_HP_LO_SELECT, 0,
                   "headphone lineout select", "auto,headphone,lineout",
                   hp_lo_select_apply, 3,
                   ID2P(LANG_AUTO), ID2P(LANG_HEADPHONE), ID2P(LANG_LINEOUT)),
#endif
    /* surround */
     TABLE_SETTING(F_TIME_SETTING | F_SOUNDSETTING, surround_enabled,
                  LANG_SURROUND, 0, "surround enabled", off,
                  UNIT_MS, formatter_time_unit_0_is_off,
                  getlang_time_unit_0_is_off,
                  hearing_surround_set, 6,
                  0,5,8,10,15,30),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, surround_balance,
                       LANG_SURROUND_BALANCE, 35,
                       "surround balance", UNIT_PERCENT, 0, 99,
                       1, NULL, NULL, dsp_surround_set_balance),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, surround_fx1,
                       LANG_SURROUND_FX1, 3400,
                       "surround_fx1", UNIT_HERTZ, 600, 8000,
                       200, NULL, NULL, surround_set_factor),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, surround_fx2,
                       LANG_SURROUND_FX2, 320,
                       "surround_fx2", UNIT_HERTZ, 40, 400,
                       40, NULL, NULL, surround_set_factor),
    OFFON_SETTING(F_SOUNDSETTING, surround_method2, LANG_SURROUND_METHOD2, false,
                  "side only", dsp_surround_side_only),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, surround_mix,
                       LANG_SURROUND_MIX, 50,
                       "surround mix", UNIT_PERCENT, 0, 100,
                       5, NULL, NULL, dsp_surround_mix),
    /* auditory fatigue reduction */
    CHOICE_SETTING(F_SOUNDSETTING|F_NO_WRAP, afr_enabled,
                       LANG_AFR, 0,"afr enabled",
                       "off,weak,moderate,strong", hearing_afr_set, 4,
                       ID2P(LANG_OFF), ID2P(LANG_WEAK),ID2P(LANG_MODERATE),ID2P(LANG_STRONG)),
    /* PBE */
    INT_SETTING_NOWRAP(F_SOUNDSETTING, pbe,
                       LANG_PBE, 0,
                       "pbe", UNIT_PERCENT, 0, 100,
                       25, NULL, NULL, hearing_pbe_set),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, pbe_precut,
                       LANG_PBE_PRECUT, -25,
                       "pbe precut", UNIT_DB, -45, 0,
                       1, db_format, NULL, dsp_pbe_precut),
    /* compressor: the strength, then the six it sets. A file's Off or preset
       wins over its six (read_config_lines); Custom leaves them to decide */
    CHOICE_SETTING(F_SOUNDSETTING|F_NO_WRAP, compressor_strength,
                   LANG_COMPRESSOR, COMPRESSOR_OFF, "compressor",
                   "off,light,medium,strong,custom", compressor_strength_set, 5,
                   ID2P(LANG_OFF), ID2P(LANG_COMPRESSOR_LIGHT),
                   ID2P(LANG_COMPRESSOR_MEDIUM), ID2P(LANG_COMPRESSOR_STRONG),
                   ID2P(LANG_COMPRESSOR_CUSTOM)),
    INT_SETTING_NOWRAP(F_SOUNDSETTING, compressor_settings.threshold,
                       LANG_COMPRESSOR_THRESHOLD, 0,
                       "compressor threshold", UNIT_DB, 0, -24,
                       -3, formatter_unit_0_is_off, getlang_unit_0_is_off,
                       compressor_set),
    CHOICE_SETTING(F_SOUNDSETTING|F_NO_WRAP, compressor_settings.makeup_gain,
                   LANG_COMPRESSOR_GAIN, 1, "compressor makeup gain",
                   "off,auto", compressor_set, 2,
                   ID2P(LANG_OFF), ID2P(LANG_AUTO)),
    CHOICE_SETTING(F_SOUNDSETTING|F_NO_WRAP, compressor_settings.ratio,
                   LANG_COMPRESSOR_RATIO, 1, "compressor ratio",
                   "2:1,4:1,6:1,10:1,limit", compressor_set, 5,
                   ID2P(LANG_COMPRESSOR_RATIO_2), ID2P(LANG_COMPRESSOR_RATIO_4),
                   ID2P(LANG_COMPRESSOR_RATIO_6), ID2P(LANG_COMPRESSOR_RATIO_10),
                   ID2P(LANG_COMPRESSOR_RATIO_LIMIT)),
    CHOICE_SETTING(F_SOUNDSETTING|F_NO_WRAP, compressor_settings.knee,
                   LANG_COMPRESSOR_KNEE, 1, "compressor knee",
                   "hard knee,soft knee", compressor_set, 2,
                   ID2P(LANG_COMPRESSOR_HARD_KNEE), ID2P(LANG_COMPRESSOR_SOFT_KNEE)),
    INT_SETTING_NOWRAP(F_TIME_SETTING | F_SOUNDSETTING,
                       compressor_settings.attack_time,
                       LANG_COMPRESSOR_ATTACK, 5,
                       "compressor attack time", UNIT_MS, 0, 30,
                       5, NULL, NULL, compressor_set),
    INT_SETTING_NOWRAP(F_TIME_SETTING | F_SOUNDSETTING,
                       compressor_settings.release_time,
                       LANG_COMPRESSOR_RELEASE, 500,
                       "compressor release time", UNIT_MS, 100, 1000,
                       100, NULL, NULL, compressor_set),

#ifdef AUDIOHW_HAVE_BASS_CUTOFF
    SOUND_SETTING(F_NO_WRAP, bass_cutoff, LANG_BASS_CUTOFF,
                  "bass cutoff", SOUND_BASS_CUTOFF),
#endif
#ifdef AUDIOHW_HAVE_TREBLE_CUTOFF
    SOUND_SETTING(F_NO_WRAP, treble_cutoff, LANG_TREBLE_CUTOFF,
                  "treble cutoff", SOUND_TREBLE_CUTOFF),
#endif
    /*enable dircache for all targets > 2MB of RAM by default*/
    OFFON_SETTING(F_BANFROMQS,dircache,LANG_DIRCACHE_ENABLE,true,"dircache",NULL),
    SYSTEM_STATUS(0, dircache_size, 0, "DSZ"),

    OFFON_SETTING(F_BANFROMQS, tagcache_scan_on_eject, LANG_TAGCACHE_SCAN_ON_EJECT, true,
                  "tagcache_scan_on_eject", NULL),
    /* Separate from the above: that one rescans after a USB session that wrote
     * to us, which is when the library has demonstrably changed. This one is
     * the boot-time check, which on a player whose library only changes over
     * USB is usually looking for changes that cannot have happened. */
    OFFON_SETTING(F_BANFROMQS, tagcache_scan_on_startup, LANG_SCAN_ON_STARTUP,
                  false, "tagcache_scan_on_startup", NULL),
    /* Read at scan time only, so a change reaches the database at the next
     * rebuild and not before. */
    OFFON_SETTING(F_BANFROMQS, year_from_folder, LANG_YEAR_FROM_FOLDER,
                  false, "year from folder", NULL),
    /* Read at scan time too: the next update drops or adds the games' audio */
    OFFON_SETTING(F_BANFROMQS, skip_ipod_games, LANG_SKIP_IPOD_GAMES,
                  true, "skip ipod games", NULL),
    /* Database search. The row and letter counts are choices rather than int
     * settings so the steps are fixed and the config file holds the figure as
     * written. Both store the index; db_search.c turns it back into a count. */
    STRINGCHOICE_SETTING(F_BANFROMQS, db_search_max_rows, LANG_DB_SEARCH_MAX_ROWS,
                         1, "search max rows", "25,50,75,100,125,150,175,200",
                         NULL, 8,
                         TALK_ID(25, UNIT_INT), TALK_ID(50, UNIT_INT),
                         TALK_ID(75, UNIT_INT), TALK_ID(100, UNIT_INT),
                         TALK_ID(125, UNIT_INT), TALK_ID(150, UNIT_INT),
                         TALK_ID(175, UNIT_INT), TALK_ID(200, UNIT_INT)),
    STRINGCHOICE_SETTING(F_BANFROMQS, db_search_min_letters,
                         LANG_DB_SEARCH_MIN_LETTERS, 0, "search min letters",
                         "1,2,3", NULL, 3,
                         TALK_ID(1, UNIT_INT), TALK_ID(2, UNIT_INT),
                         TALK_ID(3, UNIT_INT)),
    OFFON_SETTING(F_BANFROMQS, db_search_restrict_letters,
                  LANG_DB_SEARCH_RESTRICT_LETTERS, false,
                  "search restrict letters", NULL),
    CHOICE_SETTING(F_BANFROMQS, db_search_order, LANG_DB_SEARCH_ORDER,
                   DB_SEARCH_ORDER_TRACK_ALBUM_ARTIST, "search order",
                   "track album artist,track artist album,"
                   "album track artist,album artist track,"
                   "artist album track,artist track album",
                   NULL, DB_SEARCH_ORDER_COUNT,
                   ID2P(LANG_DB_SEARCH_ORDER_TRACK_ALBUM_ARTIST),
                   ID2P(LANG_DB_SEARCH_ORDER_TRACK_ARTIST_ALBUM),
                   ID2P(LANG_DB_SEARCH_ORDER_ALBUM_TRACK_ARTIST),
                   ID2P(LANG_DB_SEARCH_ORDER_ALBUM_ARTIST_TRACK),
                   ID2P(LANG_DB_SEARCH_ORDER_ARTIST_ALBUM_TRACK),
                   ID2P(LANG_DB_SEARCH_ORDER_ARTIST_TRACK_ALBUM)),
    /* The same orders in the same cfg words: track, album and artist are a
     * chapter, a book and an author */
    CHOICE_SETTING(F_BANFROMQS, audiobook_search_order,
                   LANG_AUDIOBOOK_SEARCH_ORDER,
                   DB_SEARCH_ORDER_ALBUM_ARTIST_TRACK, "search order audiobooks",
                   "track album artist,track artist album,"
                   "album track artist,album artist track,"
                   "artist album track,artist track album",
                   NULL, DB_SEARCH_ORDER_COUNT,
                   ID2P(LANG_SEARCH_ORDER_CHAPTER_BOOK_AUTHOR),
                   ID2P(LANG_SEARCH_ORDER_CHAPTER_AUTHOR_BOOK),
                   ID2P(LANG_SEARCH_ORDER_BOOK_CHAPTER_AUTHOR),
                   ID2P(LANG_SEARCH_ORDER_BOOK_AUTHOR_CHAPTER),
                   ID2P(LANG_SEARCH_ORDER_AUTHOR_BOOK_CHAPTER),
                   ID2P(LANG_SEARCH_ORDER_AUTHOR_CHAPTER_BOOK)),
    CHOICE_SETTING(F_BANFROMQS, podcast_search_order,
                   LANG_PODCAST_SEARCH_ORDER,
                   PODCAST_SEARCH_EPISODES_FIRST, "search order podcasts",
                   "episodes,shows", NULL, 2,
                   ID2P(LANG_SEARCH_ORDER_EPISODES_SHOWS),
                   ID2P(LANG_SEARCH_ORDER_SHOWS_EPISODES)),
    CHOICE_SETTING(F_BANFROMQS, book_search_order, LANG_BOOK_SEARCH_ORDER,
                   BOOK_SEARCH_TITLES_FIRST, "search order books",
                   "titles,authors", NULL, 2,
                   ID2P(LANG_SEARCH_ORDER_TITLES_AUTHORS),
                   ID2P(LANG_SEARCH_ORDER_AUTHORS_TITLES)),
    CHOICE_SETTING(F_TEMPVAR, default_codepage, LANG_DEFAULT_CODEPAGE, 14,
                   "default codepage",
                   /* The order must match with that in unicode.c */
                   "iso8859-1,iso8859-7,iso8859-8,cp1251,iso8859-11,cp1256,"
                   "iso8859-9,iso8859-2,cp1250,cp1252,sjis,gb2312,ksx1001,big5,utf-8",
                   NULL, 15,
                   ID2P(LANG_CODEPAGE_LATIN1),
                   ID2P(LANG_CODEPAGE_GREEK),
                   ID2P(LANG_CODEPAGE_HEBREW), ID2P(LANG_CODEPAGE_CYRILLIC),
                   ID2P(LANG_CODEPAGE_THAI), ID2P(LANG_CODEPAGE_ARABIC),
                   ID2P(LANG_CODEPAGE_TURKISH),
                   ID2P(LANG_CODEPAGE_LATIN_EXTENDED),
                   ID2P(LANG_CODEPAGE_CENTRAL_EUROPEAN),
                   ID2P(LANG_CODEPAGE_WESTERN_EUROPEAN),
                   ID2P(LANG_CODEPAGE_JAPANESE),
                   ID2P(LANG_CODEPAGE_SIMPLIFIED), ID2P(LANG_CODEPAGE_KOREAN),
                   ID2P(LANG_CODEPAGE_TRADITIONAL), ID2P(LANG_CODEPAGE_UTF8)),
    OFFON_SETTING(0, capitalise_words, LANG_CAPITALISE_WORDS, true,
                  "capitalise words", NULL),

    OFFON_SETTING(0, warnon_erase_dynplaylist, LANG_WARN_ERASEDYNPLAYLIST_MENU,
                  true, "warn when erasing dynamic playlist",NULL),
    OFFON_SETTING(0, keep_current_track_on_replace_playlist, LANG_KEEP_CURRENT_TRACK_ON_REPLACE,
                  true, "keep current track when replacing playlist",NULL),
    OFFON_SETTING(0, show_shuffled_adding_options, LANG_SHOW_SHUFFLED_ADDING_OPTIONS, true,
                      "show shuffled adding options", NULL),

    CHOICE_SETTING(0, browser_default, LANG_DEFAULT_BROWSER,
                      1,
                      "default browser",
                      "files,database,playlists",
                      NULL,
                      3
                      ,ID2P(LANG_DIR_BROWSER),
                      ID2P(LANG_MUSIC_BROWSER),
                      ID2P(LANG_PLAYLISTS)),

    CHOICE_SETTING(0, backlight_on_button_hold,
                   LANG_BACKLIGHT_ON_BUTTON_HOLD,
                   1,
                   "backlight on button hold", "normal,off,on",
                   backlight_set_on_button_hold, 3,
                   ID2P(LANG_NORMAL), ID2P(LANG_OFF), ID2P(LANG_ON)),

#ifdef HAVE_LCD_SLEEP_SETTING
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS,
                    lcd_sleep_after_backlight_off, LANG_LCD_SLEEP_AFTER_BACKLIGHT_OFF,
                    5, "lcd sleep after backlight off",
                    off_on, UNIT_SEC, formatter_time_unit_0_is_always,
                    getlang_time_unit_0_is_always, lcd_set_sleep_after_backlight_off,
                    23, timeout_sec_common),
#endif

    OFFON_SETTING(0, hold_lr_for_scroll_in_list, -1, true,
                  "hold_lr_for_scroll_in_list",NULL),
    CHOICE_SETTING(0, show_path_in_browser, LANG_SHOW_PATH, SHOW_PATH_CURRENT,
                   "show path in browser", "off,current directory,full path",
                   NULL, 3, ID2P(LANG_OFF), ID2P(LANG_SHOW_PATH_CURRENT),
                   ID2P(LANG_DISPLAY_FULL_PATH)),


    CHOICE_SETTING(0, unplug_mode, LANG_HEADPHONE_UNPLUG, 2,
                   "pause on headphone unplug", "off,pause,pause and resume",
                   NULL, 3, ID2P(LANG_OFF), ID2P(LANG_PAUSE),
                   ID2P(LANG_HEADPHONE_UNPLUG_RESUME)),
    OFFON_SETTING(0, unplug_autoresume,
                  LANG_HEADPHONE_UNPLUG_DISABLE_AUTORESUME, false,
                  "disable autoresume if phones not present",NULL),
    INT_SETTING(F_TIME_SETTING, pause_rewind, LANG_PAUSE_REWIND, 0,
                "rewind duration on pause", UNIT_SEC, 0, 15, 1,
                formatter_time_unit_0_is_off, getlang_time_unit_0_is_off, NULL),
    TABLE_SETTING_LIST(F_TIME_SETTING, spoken_pause_rewind,
                  LANG_SPOKEN_PAUSE_REWIND, -1, "spoken word rewind on pause",
                  "music,off", UNIT_SEC, formatter_spoken_rewind,
                  getlang_spoken_rewind, NULL, 17, spoken_pause_rewind_times),
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY, font_file, "font",
                     DEFAULT_FONTNAME, FONT_DIR "/", ".fnt"),
    /* No font of its own: unset means the regular UI font, so a theme naming
     * only "font" gets a bold that matches it rather than the last theme's.
     * F_THEMERESET is what makes that true -- without it the setting keeps the
     * previous value and the fallback in font_get_ui_bold() never runs. */
    TEXT_SETTING(F_THEMESETTING|F_THEMERESET, bold_font_file, "font bold",
                     "-", FONT_DIR "/", ".fnt"),
    TEXT_SETTING(F_THEMESETTING|F_THEMERESET, heading_font_file,
                     "font heading", "-", FONT_DIR "/", ".fnt"),
    TEXT_SETTING(F_THEMESETTING|F_THEMERESET, small_font_file,
                     "font small", "-", FONT_DIR "/", ".fnt"),
    INT_SETTING(0, glyphs_to_cache, LANG_GLYPHS, DEFAULT_GLYPHS,
                "glyphs", UNIT_INT, MIN_GLYPHS, MAX_GLYPHS, 10,
                NULL, NULL, NULL),
    /* Core text viewer (viewers/text_viewer) */
    /* Defaults to white on black: long-form reading wants a fixed, high
       contrast page, not the theme's (or the album's) colours. */
#ifdef HAVE_LCD_SHADOW_GREY
    /* The tints and Custom are hues, and a grey panel has none: the four
     * plain schemes only, which number the same */
    CHOICE_SETTING(0, text_viewer_colour_mode, LANG_TEXT_VIEWER_COLOUR, 3,
                   "text viewer colour mode",
                   "theme,inverted,black on white,white on black", NULL, 4,
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_INVERTED),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_BOW),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_WOB)),
#else
    CHOICE_SETTING(0, text_viewer_colour_mode, LANG_TEXT_VIEWER_COLOUR, 3,
                   "text viewer colour mode",
                   "theme,inverted,black on white,white on black,cream,peach,"
                   "yellow,sepia,night,custom", NULL, 10,
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_INVERTED),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_BOW),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_WOB),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_CREAM),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_PEACH),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_YELLOW),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_SEPIA),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_NIGHT),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_CUSTOM)),
#endif
    INT_SETTING(F_NO_WRAP, text_viewer_brightness, LANG_TEXT_VIEWER_BRIGHTNESS,
                0, "text viewer brightness", UNIT_INT,
                0, MAX_BRIGHTNESS_SETTING, 1,
                formatter_brightness_0_is_player,
                getlang_brightness_0_is_player, NULL),
    TABLE_SETTING_LIST(F_TIME_SETTING, text_viewer_backlight,
                       LANG_TEXT_VIEWER_BACKLIGHT, -1, "text viewer backlight",
                       "player,always", UNIT_SEC, formatter_reading_backlight,
                       getlang_reading_backlight, NULL,
                       7, tv_backlight_times),
    /* Custom's pair, set with the colour picker from the reader's menu */
    {F_T_INT|F_RGB, &global_settings.text_viewer_fg, -1,
        INT(LCD_RGBPACK(0, 0, 0)), "text viewer text colour", UNUSED},
    {F_T_INT|F_RGB, &global_settings.text_viewer_bg, -1,
        INT(LCD_RGBPACK(0xfa, 0xf3, 0xdc)), "text viewer page colour", UNUSED},
    OFFON_SETTING(0, text_viewer_margin, LANG_TEXT_VIEWER_MARGIN, true,
                  "text viewer margin", NULL),
    CHOICE_SETTING(0, text_viewer_orientation, LANG_TEXT_VIEWER_ORIENTATION,
                   0, "text viewer orientation", "upright,right hand,left hand",
                   NULL, 3, ID2P(LANG_TEXT_VIEWER_UPRIGHT),
                   ID2P(LANG_TEXT_VIEWER_RIGHT_HAND),
                   ID2P(LANG_TEXT_VIEWER_LEFT_HAND)),
    OFFON_SETTING(0, text_viewer_pictures, LANG_TEXT_VIEWER_PICTURES, true,
                  "text viewer pictures", NULL),
    OFFON_SETTING(0, text_viewer_wheel_scrub, LANG_TEXT_VIEWER_WHEEL_SCRUB,
                  false, "text viewer wheel scrubs", NULL),
    CHOICE_SETTING(0, text_viewer_align, LANG_LYRICS_ALIGN, 0,
                   "text viewer alignment", "left,justified", NULL, 2,
                   ID2P(LANG_LEFT), ID2P(LANG_TEXT_VIEWER_JUSTIFIED)),
    OFFON_SETTING(0, text_viewer_indent, LANG_TEXT_VIEWER_INDENT, true,
                  "text viewer indent", NULL),
    INT_SETTING(0, text_viewer_line_spacing, LANG_TEXT_VIEWER_LINE_SPACING, 0,
                "text viewer line spacing", UNIT_INT, 0, 8, 1,
                NULL, NULL, NULL),
    /* A screen too short for the 20 point reads in the theme's own font */
    TEXT_SETTING(0, text_viewer_font_file, "text viewer font",
                 LCD_HEIGHT >= 240 ? "22-noto-serif" :
                 LCD_HEIGHT >= 176 ? "20-noto-serif" : "",
                 FONT_DIR "/", ".fnt"),
    CHOICE_SETTING(0, text_viewer_footer, LANG_TEXT_VIEWER_FOOTER, 0,
                   "text viewer footer", "off,page,chapter,book", NULL, 4,
                   ID2P(LANG_OFF), ID2P(LANG_TEXT_VIEWER_PAGE_NUMBER),
                   ID2P(LANG_TEXT_VIEWER_CHAPTER_PROGRESS),
                   ID2P(LANG_TEXT_VIEWER_BOOK_PROGRESS)),
    CHOICE_SETTING(F_TEMPVAR|F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                   text_viewer_read_aloud, LANG_TEXT_VIEWER_READ_ALOUD, 0,
                   "text viewer read aloud", "off,page,continuous",
                   speech_voice_changed, 3,
                   ID2P(LANG_OFF), ID2P(LANG_READ_ALOUD_PAGE),
                   ID2P(LANG_READ_ALOUD_CONTINUOUS)),
    /* Synchronised lyrics viewer (apps-ipod/viewers/lyric_viewer) */
    CHOICE_SETTING(0, lyric_colour_mode, LANG_TEXT_VIEWER_COLOUR, 0,
                   "lyric colour mode",
                   "theme,inverted,black on white,white on black", NULL, 4,
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_INVERTED),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_BOW),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_WOB)),
    TEXT_SETTING(0, lyric_font_file, "lyric font", "", FONT_DIR "/", ".fnt"),
    INT_SETTING(0, lyric_line_spacing, LANG_TEXT_VIEWER_LINE_SPACING, 2,
                "lyric line spacing", UNIT_INT, 0, 10, 1, NULL, NULL, NULL),
    CHOICE_SETTING(0, lyric_align, LANG_LYRICS_ALIGN, 1, "lyric align",
                   "left,centre,right", NULL, 3,
                   ID2P(LANG_LEFT), ID2P(LANG_LYRICS_CENTRE),
                   ID2P(LANG_RIGHT)),
    INT_SETTING(0, lyric_prev_opacity, LANG_LYRICS_PREV_OPACITY, 30,
                "lyric previous opacity", UNIT_PERCENT, 0, 100, 5,
                NULL, NULL, NULL),
    INT_SETTING(0, lyric_next_opacity, LANG_LYRICS_NEXT_OPACITY, 55,
                "lyric next opacity", UNIT_PERCENT, 0, 100, 5,
                NULL, NULL, NULL),
    /* An index, not a duration -- CHOICE_SETTING stores the position in the
     * list. The viewer turns it into milliseconds, so the scale can be
     * retuned without invalidating a saved config. */
    CHOICE_SETTING(0, lyric_anim, LANG_LYRICS_ANIM, 2, "lyric animation",
                   "off,fast,normal,slow", NULL, 4,
                   ID2P(LANG_OFF), ID2P(LANG_LYRICS_ANIM_FAST),
                   ID2P(LANG_LYRICS_ANIM_NORMAL), ID2P(LANG_LYRICS_ANIM_SLOW)),
    OFFON_SETTING(0, lyric_highlight, LANG_LYRICS_HIGHLIGHT, true,
                  "lyric highlight", NULL),
    OFFON_SETTING(0, lyric_backlight, LANG_LYRICS_BACKLIGHT, true,
                  "lyric backlight", NULL),
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY,wps_file, "wps",
                     DEFAULT_WPSNAME, WPS_DIR "/", ".wps"),
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY,sbs_file, "sbs",
                     DEFAULT_SBSNAME, SBS_DIR "/", ".sbs"),
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY,fms_file, "fms",
                     "", WPS_DIR "/", ".fms"),
    /* Deliberately neither F_THEMESETTING nor F_THEMERESET: this records
     * *which* theme is loaded, so a theme .cfg must not be able to set it and
     * loading one must not clear it before it can be written. */
    TEXT_SETTING(0, theme_file, "theme", "", THEME_DIR "/", ".cfg"),
    TEXT_SETTING(0,lang_file,"lang","",LANG_DIR "/",".lng"),
    /* F_THEMERESET: a theme that names no backdrop means it wants none, not
     * the last theme's image showing through everything it draws. */
    TEXT_SETTING(F_THEMESETTING|F_THEMERESET|F_NEEDAPPLY,backdrop_file,"backdrop",
                     DEFAULT_BACKDROP, NULL, NULL),
    TEXT_SETTING(F_THEMESETTING|F_THEMERESET|F_NEEDAPPLY, usb_image_file,
                 "usb image", "-", NULL, NULL),
    TEXT_SETTING(0,kbd_file,"kbd","-",ROCKBOX_DIR "/",".kbd"),
    CHOICE_SETTING(0, usb_charging, LANG_USB_CHARGING, TARGET_USB_CHARGING_DEFAULT, "usb charging",
                   "off,on,force", NULL, 3, ID2P(LANG_SET_BOOL_NO),
                   ID2P(LANG_SET_BOOL_YES), ID2P(LANG_FORCE)),
    OFFON_SETTING(F_BANFROMQS,cuesheet,LANG_CUESHEET_ENABLE,false,"cuesheet support",
                  NULL),
    CHOICE_SETTING(F_BANFROMQS, chapter_marks, LANG_CHAPTER_MARKS,
                   CHAPTER_MARKS_SPOKEN, "chapter marks",
                   "off,spoken word,all", NULL, 3,
                   ID2P(LANG_OFF), ID2P(LANG_CHAPTER_MARKS_SPOKEN),
                   ID2P(LANG_ALL)),
    TABLE_SETTING_LIST(F_TIME_SETTING | F_ALLOW_ARBITRARY_VALS, skip_length,
                  LANG_SKIP_LENGTH, 0, "skip length",
                  "outro,track",
                  UNIT_SEC, formatter_time_unit_0_is_skip_track,
                  getlang_time_unit_0_is_skip_track, NULL,
                  25, timeout_sec_common),
    TABLE_SETTING_LIST(F_TIME_SETTING, spoken_skip_length,
                  LANG_SPOKEN_SKIP_LENGTH, -2, "spoken word skip length",
                  "music,outro,track", UNIT_SEC, formatter_spoken_skip,
                  getlang_spoken_skip, NULL, 18, spoken_skip_times),
    INT_SETTING(F_NO_WRAP, spoken_speed, LANG_SPOKEN_WORD_SPEED, 100,
                "spoken word speed", UNIT_PERCENT, 50, 250, 5,
                NULL, NULL, spoken_speed_set),
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY, start_in_screen, LANG_START_SCREEN, 1,
                   "start in screen", "previous,root,files,"
#define START_DB_COUNT 1
                   "db,"
                   "wps,menu"
                   , NULL,
    (5 + START_DB_COUNT),
                   ID2P(LANG_PREVIOUS_SCREEN), ID2P(LANG_MAIN_MENU),
                   ID2P(LANG_DIR_BROWSER),
                   ID2P(LANG_MUSIC_BROWSER),
                   ID2P(LANG_RESUME_PLAYBACK), ID2P(LANG_SETTINGS)
                  ),
    CUSTOM_SETTING(0, wps_select_action, LANG_WPS_SELECT_ACTION,
                   &wps_select_default, "wps select action",
                   wps_context_menu_load_from_cfg, wps_context_menu_write_to_cfg,
                   wps_context_menu_is_changed, wps_context_menu_set_default),
    CUSTOM_SETTING(0, wps_menu_action, LANG_WPS_MENU_ACTION,
                   &wps_menu_default, "wps menu action",
                   wps_context_menu_load_from_cfg, wps_context_menu_write_to_cfg,
                   wps_context_menu_is_changed, wps_context_menu_set_default),
    CUSTOM_SETTING(0, wps_long_press_play_action,
                   LANG_WPS_LONG_PRESS_PLAY_ACTION,
                   &wps_long_press_play_default, "wps long press play action",
                   wps_context_menu_load_from_cfg, wps_context_menu_write_to_cfg,
                   wps_context_menu_is_changed, wps_context_menu_set_default),
    TEXT_SETTING(0, theme_toggle, "theme toggle", "", NULL, NULL),
    CHOICE_SETTING(0, go_to_album_via, LANG_GO_TO_ALBUM_VIA, ALBUM_VIA_DIRECT,
                   "go to album via", "direct,album,album artist,artist,genre",
                   NULL, 5, ID2P(LANG_DIRECT), ID2P(LANG_ID3_ALBUM),
                   ID2P(LANG_ID3_ALBUMARTIST), ID2P(LANG_ID3_ARTIST),
                   ID2P(LANG_ID3_GENRE)),

    /* Customizable icons */
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY, icon_file, "iconset", DEFAULT_ICONSET,
                     ICON_DIR "/", ".bmp"),
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY, viewers_icon_file, "viewers iconset",
                     DEFAULT_VIEWERS_ICONSET,
                     ICON_DIR "/", ".bmp"),
    TEXT_SETTING(F_THEMESETTING|F_NEEDAPPLY, colors_file, "filetype colours", "-",
                     THEME_DIR "/", ".colours"),
    /* Off unless a theme asks for it: it repaints in colours taken from the
     * album art, which a skin not written for it has no reason to expect.
     * F_THEMERESET so loading such a skin turns it back off. F_TEMPVAR on
     * this and the next, so neither takes effect until it is chosen: live,
     * each value scrolled past recolours the whole screen under the open
     * option list, and a turn from light to dark leaves it drawn wrongly.
     * A grey panel has no colours to take, so it has neither. */
#ifndef HAVE_LCD_SHADOW_GREY
    OFFON_SETTING(F_THEMERESET|F_TEMPVAR, dynamic_colors,
                  LANG_DYNAMIC_COLORS, false, "dynamic colors", NULL),
    /* A light theme sets `light` so an album never turns it dark. */
    CHOICE_SETTING(F_THEMERESET|F_TEMPVAR, dynamic_colors_background,
                   LANG_DYNAMIC_COLORS_BACKGROUND, DYNAMIC_BG_AUTO,
                   "dynamic colors background", "auto,light,dark", NULL, 3,
                   ID2P(LANG_AUTO), ID2P(LANG_DYNAMIC_COLORS_LIGHT),
                   ID2P(LANG_DYNAMIC_COLORS_DARK)),
#endif
    /* Re-buffers the artwork on change, so the now-playing screen switches
     * picture without waiting for the next track. Dynamic colours need no
     * part in this: they are extracted from whatever bitmap was buffered. */
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, wps_art_source,
                   LANG_WPS_ART_SOURCE, WPS_ART_ALBUM, "wps art source",
                   "album,artist,auto", wps_art_source_callback, 3,
                   ID2P(LANG_WPS_ART_ALBUM), ID2P(LANG_WPS_ART_ARTIST),
                   ID2P(LANG_WPS_ART_AUTO)),
    CHOICE_SETTING(F_THEMESETTING, album_covers_view_mode, LANG_CAROUSEL_VIEW_MODE,
                  0, "album covers view mode", "3d,flat", NULL, 2,
                  ID2P(LANG_CAROUSEL_VIEW_3D), ID2P(LANG_CAROUSEL_VIEW_FLAT)),
    INT_SETTING(F_THEMESETTING, album_covers_pile_fade, LANG_CAROUSEL_PILE_FADE, 0,
                "album covers pile fade", UNIT_PERCENT, 0, 100, 5,
                NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING, album_covers_pile_offset, LANG_CAROUSEL_PILE_OFFSET, 0,
                "album covers pile offset", UNIT_PIXEL, 0, 8, 1,
                NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING, album_covers_center_margin, LANG_CENTRE_MARGIN, 0,
                "album covers center margin", UNIT_INT, 0, 80, 1,
                NULL, NULL, NULL),
    INT_SETTING(F_THEMESETTING, album_covers_slide_tuck, LANG_NUMBER_OF_SLIDES, 32,
                "album covers slide tuck", UNIT_INT, 0, 64, 1,
                NULL, NULL, NULL),
    OFFON_SETTING(F_THEMESETTING, album_covers_parallel_slides, LANG_SPACING, true,
                  "album covers parallel slides", NULL),
    CHOICE_SETTING(F_THEMESETTING, album_covers_reflection,
                   LANG_CAROUSEL_REFLECTION, 2,
                   "album covers reflection", "off,short,tall", NULL, 3,
                   ID2P(LANG_OFF), ID2P(LANG_CAROUSEL_REFLECTION_SHORT),
                   ID2P(LANG_CAROUSEL_REFLECTION_TALL)),
    /* Diagnostics: append what the two background workers are doing to
     * .rockbox/logs/tagcache.log and art.log. Both drive the same
     * "Building" indicator, so when it will not go away these say which. */
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_tagcache, LANG_DEBUG_LOG_TAGCACHE, false,
                  "debug log tagcache", debug_log_callback),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_artcache, LANG_DEBUG_LOG_ARTCACHE, false,
                  "debug log artcache", debug_log_callback),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_playback, LANG_DEBUG_LOG_PLAYBACK, false,
                  "debug log playback", debug_log_callback),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_skin, LANG_DEBUG_LOG_SKIN, false,
                  "debug log theme", debug_log_callback),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_tasks, LANG_DEBUG_LOG_TASKS, false,
                  "debug log tasks", debug_log_callback),
#if defined(HAVE_VIDEO_DECODER) || defined(HAVE_BCMFW_VIDEO)
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_video, LANG_DEBUG_LOG_VIDEO, false,
                  "debug log video", debug_log_callback),
#endif
    STRINGCHOICE_SETTING(0, debug_log_expiry, LANG_DEBUG_LOG_EXPIRY, 2,
                         "debug log expiry",
                         "1 hour,6 hours,24 hours,7 days,never", NULL, 5,
                         TALK_ID(1, UNIT_HOUR), TALK_ID(6, UNIT_HOUR),
                         TALK_ID(24, UNIT_HOUR), TALK_ID(168, UNIT_HOUR),
                         LANG_NEVER),
    CHOICE_SETTING(0, album_covers_random_spin, LANG_RANDOM_SPIN_LENGTH,
                   1, "album covers random spin", "short,medium,long", NULL, 3,
                   ID2P(LANG_RANDOM_SPIN_SHORT), ID2P(LANG_RANDOM_SPIN_MEDIUM),
                   ID2P(LANG_RANDOM_SPIN_LONG)),
    CHOICE_SETTING(F_THEMESETTING, album_covers_show_album_name, LANG_SHOW_ALBUM_TITLE,
                  4, "album covers show album name",
                  "hide,bottom,top,both top,both bottom", NULL, 5,
                  ID2P(LANG_HIDE_ALBUM_TITLE_NEW), ID2P(LANG_SHOW_AT_THE_BOTTOM_NEW),
                  ID2P(LANG_SHOW_AT_THE_TOP_NEW), ID2P(LANG_SHOW_ALL_AT_THE_TOP),
                  ID2P(LANG_SHOW_ALL_AT_THE_BOTTOM)),
    CHOICE_SETTING(0, album_covers_on_select, LANG_ON_ALBUM_SELECT,
                  0, "album covers on select",
                  "show tracks,play album", NULL, 2,
                  ID2P(LANG_SHOW_TRACKS), ID2P(LANG_PLAY_ALBUM)),
    /* The same choices as database_sort_albums_by below, in the same order. */
    CHOICE_SETTING(0, album_covers_sort_albums_by, LANG_SORT_ALBUMS_BY,
                  3, "album covers sort albums by",
                  "name,year,year descending,"
                  "artist+name,artist+year,artist+year descending", NULL, 6,
                  ID2P(LANG_NAME), ID2P(LANG_SORT_BY_YEAR_ASC),
                  ID2P(LANG_SORT_BY_YEAR_DESC), ID2P(LANG_ARTIST_PLUS_NAME),
                  ID2P(LANG_ARTIST_PLUS_YEAR),
                  ID2P(LANG_ARTIST_PLUS_YEAR_DESC)),
    /* Which Music menu rows are turned off, and the row set that was chosen
     * against, in a config.cfg with no "music menu layout" line: read once
     * into that layout, then cleared. Never shown as settings themselves, so
     * the lang ids here are only there because the table wants one. */
    INT_SETTING(F_BANFROMQS, music_menu_hidden, LANG_MUSIC_BROWSER, 0,
                "music menu hidden", UNIT_INT, 0, 0x7fffffff, 1,
                NULL, NULL, NULL),
    INT_SETTING(F_BANFROMQS, music_menu_sig, LANG_MUSIC_BROWSER, 0,
                "music menu signature", UNIT_INT, 0, 0x7fffffff, 1,
                NULL, NULL, NULL),
    /* Guest credits, mined out of the title and per-track artist tags. Off by
     * default: reading them is a guess at what a tag meant, and a library
     * whose owner did not ask for it should not grow rows out of one. Off,
     * db_featured builds nothing at all -- this is the gate that saves the
     * crawl, not one that only hides its result. */
    OFFON_SETTING(F_BANFROMQS, featured_artists, LANG_FEATURED_ARTISTS, false,
                  "featured artists", NULL),
    OFFON_SETTING(F_BANFROMQS, split_album_artists, LANG_SPLIT_ALBUM_ARTISTS,
                  false, "split album artists",
                  art_cache_split_artists_callback),
    /* Off by default: most owners never write a notes file, and on, a
     * background task reads /Notes and the art cache sweeps its pictures */
    OFFON_SETTING(F_BANFROMQS, liner_notes, LANG_ACTION_ENABLED, false,
                  "liner notes", NULL),
#ifdef HAVE_LCD_SHADOW_GREY
    /* No Custom on a grey panel: its colours are picked, and it has none.
     * Custom's rows below then never show. */
    CHOICE_SETTING(F_BANFROMQS, liner_notes_colours, LANG_NOTES_COLOURS, 0,
                   "liner notes colours", "art,theme,text viewer",
                   NULL, 3,
                   ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_COLOURS_TEXT_VIEWER)),
#else
    CHOICE_SETTING(F_BANFROMQS, liner_notes_colours, LANG_NOTES_COLOURS, 0,
                   "liner notes colours", "art,theme,text viewer,custom",
                   NULL, 4,
                   ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_COLOURS_TEXT_VIEWER),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_CUSTOM)),
#endif
    /* Custom's rows. Choosing Chosen Colour opens the colour picker, from
     * the callback, which runs only on Select so as not to open it while the
     * wheel passes the row. */
    CHOICE_SETTING(F_BANFROMQS|F_CB_ON_SELECT_ONLY, liner_notes_text,
                   LANG_TEXT_VIEWER_TEXT_COLOUR, 2,
                   "liner notes text colour", "art,theme,white,black,chosen",
                   notes_chose_text, 5, ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_WHITE), ID2P(LANG_NOTES_BLACK),
                   ID2P(LANG_NOTES_CHOSEN_COLOUR)),
    CHOICE_SETTING(F_BANFROMQS|F_CB_ON_SELECT_ONLY, liner_notes_links,
                   LANG_NOTES_LINK_COLOUR, 0,
                   "liner notes link colour", "art,theme,white,black,chosen",
                   notes_chose_links, 5, ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_WHITE), ID2P(LANG_NOTES_BLACK),
                   ID2P(LANG_NOTES_CHOSEN_COLOUR)),
    CHOICE_SETTING(F_BANFROMQS|F_CB_ON_SELECT_ONLY, liner_notes_page,
                   LANG_TEXT_VIEWER_PAGE_COLOUR, 3,
                   "liner notes page colour", "art,theme,white,black,chosen",
                   notes_chose_page, 5, ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_WHITE), ID2P(LANG_NOTES_BLACK),
                   ID2P(LANG_NOTES_CHOSEN_COLOUR)),
    CHOICE_SETTING(F_BANFROMQS|F_CB_ON_SELECT_ONLY, liner_notes_dim,
                   LANG_NOTES_DIM_COLOUR, 0, "liner notes dim colour",
                   "auto,art,theme,white,black,chosen",
                   notes_chose_dim, 6, ID2P(LANG_AUTO),
                   ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_WHITE), ID2P(LANG_NOTES_BLACK),
                   ID2P(LANG_NOTES_CHOSEN_COLOUR)),
    CHOICE_SETTING(F_BANFROMQS|F_CB_ON_SELECT_ONLY, liner_notes_heads,
                   LANG_NOTES_HEADING_COLOUR, 0, "liner notes heading colour",
                   "auto,art,theme,white,black,chosen",
                   notes_chose_heads, 6, ID2P(LANG_AUTO),
                   ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_WHITE), ID2P(LANG_NOTES_BLACK),
                   ID2P(LANG_NOTES_CHOSEN_COLOUR)),
    CHOICE_SETTING(F_BANFROMQS|F_CB_ON_SELECT_ONLY, liner_notes_quote,
                   LANG_NOTES_QUOTE_COLOUR, 0, "liner notes pull line colour",
                   "auto,art,theme,white,black,chosen",
                   notes_chose_quote, 6, ID2P(LANG_AUTO),
                   ID2P(LANG_NOTES_COLOURS_ART),
                   ID2P(LANG_TEXT_VIEWER_COLOUR_THEME),
                   ID2P(LANG_NOTES_WHITE), ID2P(LANG_NOTES_BLACK),
                   ID2P(LANG_NOTES_CHOSEN_COLOUR)),
    /* Each row's Chosen Colour, set with the colour picker */
    {F_T_INT|F_RGB, &global_settings.liner_notes_rgb[0], -1,
        INT(LCD_RGBPACK(0xff, 0xff, 0xff)), "liner notes chosen text colour",
        UNUSED},
    {F_T_INT|F_RGB, &global_settings.liner_notes_rgb[1], -1,
        INT(LCD_RGBPACK(0xff, 0xbf, 0x00)), "liner notes chosen link colour",
        UNUSED},
    {F_T_INT|F_RGB, &global_settings.liner_notes_rgb[2], -1,
        INT(LCD_RGBPACK(0, 0, 0)), "liner notes chosen page colour", UNUSED},
    {F_T_INT|F_RGB, &global_settings.liner_notes_rgb[3], -1,
        INT(LCD_RGBPACK(0x99, 0x99, 0x99)), "liner notes chosen dim colour",
        UNUSED},
    {F_T_INT|F_RGB, &global_settings.liner_notes_rgb[4], -1,
        INT(LCD_RGBPACK(0xff, 0xff, 0xff)),
        "liner notes chosen heading colour", UNUSED},
    {F_T_INT|F_RGB, &global_settings.liner_notes_rgb[5], -1,
        INT(LCD_RGBPACK(0xff, 0xbf, 0x00)),
        "liner notes chosen pull line colour", UNUSED},
#ifndef HAVE_LCD_SHADOW_GREY   /* a banner is a colour band 320 wide */
    OFFON_SETTING(F_BANFROMQS, liner_notes_banners, LANG_NOTES_BANNERS, true,
                  "liner notes banners", NULL),
#endif
    OFFON_SETTING(F_BANFROMQS, liner_notes_progress, LANG_NOTES_PROGRESS, true,
                  "liner notes progress line", NULL),
    CHOICE_SETTING(F_BANFROMQS, liner_notes_subheadings,
                   LANG_NOTES_SUBHEADINGS, NOTES_SUB_UNDERLINED,
                   "liner notes subheadings", "underlined,bold", NULL, 2,
                   ID2P(LANG_NOTES_UNDERLINED), ID2P(LANG_NOTES_BOLD)),
    CHOICE_SETTING(F_BANFROMQS, liner_notes_open_at, LANG_NOTES_OPEN_AT,
                   NOTES_OPEN_TRACK, "liner notes open at",
                   "playing track,album page", NULL, 2,
                   ID2P(LANG_NOTES_PLAYING_TRACK),
                   ID2P(LANG_NOTES_ALBUM_PAGE)),
    CHOICE_SETTING(F_BANFROMQS, liner_notes_when_playing,
                   LANG_NOTES_WHEN_PLAYING, NOTES_PLAYING_WPS,
                   "liner notes when playing", "now playing,stay on page",
                   NULL, 2, ID2P(LANG_NOTES_GO_TO_WPS),
                   ID2P(LANG_NOTES_STAY)),
    CHOICE_SETTING(F_BANFROMQS, liner_notes_lyrics, LANG_NOTES_LYRICS,
                   NOTES_LYRICS_VIEWER, "liner notes lyrics",
                   "lyrics viewer,page", NULL, 2,
                   ID2P(LANG_NOTES_LYRICS_VIEWER),
                   ID2P(LANG_NOTES_LYRICS_PAGE)),
    OFFON_SETTING(F_BANFROMQS, liner_notes_track_lyrics,
                  LANG_NOTES_TRACK_LYRICS, false,
                  "liner notes track list lyrics", NULL),
    /* Named by the rows themselves, so the setting reads as what it hides */
    OFFON_SETTING(F_BANFROMQS, show_all_tracks_row, LANG_TAGNAVI_ALL_TRACKS,
                  true, "show all tracks row", NULL),
    OFFON_SETTING(F_BANFROMQS, show_random_row, LANG_TAGNAVI_RANDOM,
                  true, "show random row", NULL),
    OFFON_SETTING(F_BANFROMQS, show_shuffle_albums_row,
                  LANG_TAGNAVI_SHUFFLE_ALBUMS, true,
                  "show shuffle albums row", NULL),
    /* Cosmetic and reversible: the tag keeps whatever it said, so this only
     * ever changes what is on the screen. Off by default because the list of
     * what to drop is a judgement about someone else's library. */
    OFFON_SETTING(F_BANFROMQS, trim_titles, LANG_TRIM_TITLES, false,
                  "trim titles", trim_titles_callback),
    /* The database browser's own album ordering. Separate from the carousel's
     * above, which has the same choices. */
    CHOICE_SETTING(0, database_sort_albums_by, LANG_OTHER_LISTS,
                  0, "database sort albums by",
                  "name,year,year descending,"
                  "artist+name,artist+year,artist+year descending", NULL, 6,
                  ID2P(LANG_NAME), ID2P(LANG_SORT_BY_YEAR_ASC),
                  ID2P(LANG_SORT_BY_YEAR_DESC), ID2P(LANG_ARTIST_PLUS_NAME),
                  ID2P(LANG_ARTIST_PLUS_YEAR),
                  ID2P(LANG_ARTIST_PLUS_YEAR_DESC)),
    /* The per-context overrides of the line above, three bits each (see
     * browser_db.c). Never shown as a setting itself -- the rows in
     * general_settings.c are the UI -- so the lang id here is only there
     * because the table wants one. */
    INT_SETTING(F_BANFROMQS, database_album_sort_ctx, LANG_SORT_ALBUMS_BY, 0,
                "database album sort contexts", UNIT_INT, 0, 0xfff, 1,
                NULL, NULL, NULL),
    OFFON_SETTING(0, sort_ignore_articles, LANG_SORT_IGNORE_ARTICLES, false,
                  "sort ignoring articles", NULL),
    /* The same choices as album_covers_sort_artists_by, in the same order. */
    CHOICE_SETTING(0, database_sort_artists_by, LANG_SORT_ARTISTS_BY,
                  0, "database sort artists by", "name,most played", NULL, 2,
                  ID2P(LANG_NAME), ID2P(LANG_MOST_PLAYED_ARTISTS)),
    CHOICE_SETTING(0, podcast_sort_shows_by, LANG_SORT_SHOWS_BY,
                  0, "podcast sort shows by",
                  "name,newest episode", NULL, 2,
                  ID2P(LANG_NAME), ID2P(LANG_NEWEST_EPISODE)),
    CHOICE_SETTING(0, podcast_sort_episodes_by, LANG_SORT_EPISODES_BY,
                  PODCAST_EPISODES_NEWEST, "podcast sort episodes by",
                  "newest first,oldest first", NULL, 2,
                  ID2P(LANG_EPISODES_NEWEST_FIRST),
                  ID2P(LANG_EPISODES_OLDEST_FIRST)),
    CHOICE_SETTING(0, audiobook_sort_books_by, LANG_SORT_AUDIOBOOKS_BY,
                  BOOKS_SORT_NAME, "audiobook sort books by",
                  "name,author+name", NULL, 2,
                  ID2P(LANG_NAME), ID2P(LANG_AUTHOR_PLUS_NAME)),
    CHOICE_SETTING(0, book_sort_by, LANG_SORT_BOOKS_BY,
                  BOOKS_SORT_NAME, "book sort by",
                  "name,author+name", NULL, 2,
                  ID2P(LANG_NAME), ID2P(LANG_AUTHOR_PLUS_NAME)),
    OFFON_SETTING(0, album_covers_sort_ignore_articles,
                  LANG_SORT_IGNORE_ARTICLES, false,
                  "album covers sort ignoring articles", NULL),
    OFFON_SETTING(0, album_covers_sort_same_as_music, LANG_SORT_SAME_AS_MUSIC,
                  false, "album covers sort same as music", NULL),
    /* "on" is After, so a config saved as "on" keeps its meaning. */
    CHOICE_SETTING(0, album_show_year, LANG_SHOW_YEAR_IN_ALBUM_LISTS,
                   ALBUM_YEAR_OFF, "album show year", "off,before,on", NULL, 3,
                   ID2P(LANG_SET_BOOL_NO), ID2P(LANG_YEAR_BEFORE_NAME),
                   ID2P(LANG_YEAR_AFTER_NAME)),
    CHOICE_SETTING(0, album_covers_sort_artists_by, LANG_SORT_ARTISTS_BY,
                  0, "album covers sort artists by", "name,most played", NULL, 2,
                  ID2P(LANG_NAME), ID2P(LANG_MOST_PLAYED_ARTISTS)),
    /* No menu row: marks that settings_load() has carried Music's Sort
     * Ignoring The/A/An into the carousel's own. */
    OFFON_SETTING(F_BANFROMQS, album_covers_articles_carried,
                  LANG_SORT_IGNORE_ARTICLES, false,
                  "album covers articles carried", NULL),
    /* No longer shown: its descending half is now part of the sort list above.
     * Read only so that settings_load() can carry a saved "descending" into
     * that list; nothing else consults it. */
    CHOICE_SETTING(F_BANFROMQS, album_covers_year_sort_order,
                  LANG_YEAR_SORT_ORDER,
                  0, "album covers year sort order", "ascending,descending",
                  NULL, 2, ID2P(LANG_ASCENDING), ID2P(LANG_DESCENDING)),
    /* As album show year: "on" is After. */
    CHOICE_SETTING(F_THEMESETTING, album_covers_show_year,
                   LANG_SHOW_YEAR_IN_ALBUM_TITLE, ALBUM_YEAR_OFF,
                   "album covers show year", "off,before,on", NULL, 3,
                   ID2P(LANG_SET_BOOL_NO), ID2P(LANG_YEAR_BEFORE_NAME),
                   ID2P(LANG_YEAR_AFTER_NAME)),
#define CAROUSEL_FILTER_CHOICES \
                   ID2P(LANG_OFF),               ID2P(LANG_FILTER_BW),  \
                   ID2P(LANG_FILTER_INVERT),     ID2P(LANG_FILTER_BRIGHTER), \
                   ID2P(LANG_FILTER_DARKER),     ID2P(LANG_FILTER_CONTRAST_UP), \
                   ID2P(LANG_FILTER_CONTRAST_DOWN), ID2P(LANG_FILTER_COLOUR_UP), \
                   ID2P(LANG_FILTER_COLOUR_DOWN), ID2P(LANG_FILTER_HUE), \
                   ID2P(LANG_FILTER_POSTERISE),  ID2P(LANG_DITHERING),   \
                   ID2P(LANG_FILTER_PIXELLATE)
    CHOICE_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_filter[0],
                   LANG_ARTWORK_FILTER_1, 0, "album covers filter 1",
                   CAROUSEL_FILTER_CFG_VALS, NULL,
                   CAROUSEL_FILTER_COUNT, CAROUSEL_FILTER_CHOICES),
    CHOICE_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_filter[1],
                   LANG_ARTWORK_FILTER_2, 0, "album covers filter 2",
                   CAROUSEL_FILTER_CFG_VALS, NULL,
                   CAROUSEL_FILTER_COUNT, CAROUSEL_FILTER_CHOICES),
    CHOICE_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_filter[2],
                   LANG_ARTWORK_FILTER_3, 0, "album covers filter 3",
                   CAROUSEL_FILTER_CFG_VALS, NULL,
                   CAROUSEL_FILTER_COUNT, CAROUSEL_FILTER_CHOICES),
    /* No menu row: a filter chain is not something to type on a click wheel,
     * and the three slots above are the screen's way of saying the same thing.
     * This is for a .cfg, where the fixed list is only in the way -- it takes
     * any chain the engine compiles, amounts and '+' included. */
    TEXT_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_filter_chain,
                 "album covers filter", "", NULL, NULL),
#undef CAROUSEL_FILTER_CHOICES
    /* Defaults for a theme that says nothing, not the shipped look. Few
     * status bars span the full width, and one that does not sits over a
     * screen that does as a gap rather than a bar.
     *
     * F_THEMERESET is what makes that true. Without it these keep the last
     * theme's answer, so a theme saying nothing inherits a reserved status bar
     * strip it never draws into, and the carousel runs with a gap along the
     * top. */
#ifdef HAVE_LCD_SHADOW_GREY     /* no colour to pick on a grey panel */
    CHOICE_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_background,
                  LANG_CAROUSEL_BACKGROUND,
                  1, "album covers background",
                  "foreground,background", NULL, 2,
                  ID2P(LANG_FOREGROUND_COLOR), ID2P(LANG_BACKGROUND_COLOR)),
#else
    CHOICE_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_background,
                  LANG_CAROUSEL_BACKGROUND,
                  1, "album covers background",
                  "foreground,background,custom", NULL, 3,
                  ID2P(LANG_FOREGROUND_COLOR), ID2P(LANG_BACKGROUND_COLOR),
                  ID2P(LANG_CAROUSEL_BG_CUSTOM)),
#endif
    /* Set by the Custom Colour row in album_covers_settings.c. */
    {F_T_INT|F_RGB|F_THEMESETTING, &global_settings.album_covers_custom_color,
        -1, INT(0), "album covers background color", UNUSED},
    /* Not on a greyscale player, whose screen is too short to share: left
     * at false, its carousel always has the whole screen */
#ifndef HAVE_LCD_SHADOW_GREY
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, album_covers_statusbar,
                  LANG_STATUS_BAR,
                  false, "album covers statusbar", NULL),
#endif
    /* A theme sets these, and Appearance > Interface Elements shows them.
     * They make rows grow to the tall height to fit a cover, so a theme whose
     * list config doesn't draw the %La cover gets tall rows with nothing in
     * them, and must say off in its .cfg. Album, audiobook and book covers are
     * on unless it does: nearly every one has a cover. Artist and author
     * photographs are off unless asked for, as few have one. F_THEMERESET so
     * a theme that says nothing gets the defaults rather than inheriting from
     * the last theme loaded. */
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_albumart, LANG_DB_ALBUM_ART,
                  true, "database album art", NULL),
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_artistart, LANG_DB_ARTIST_ART,
                  false, "database artist art", NULL),
    /* This and "database author cover" are the owner's choice about their
     * library, not the theme's, so a theme neither sets nor resets them */
    OFFON_SETTING(0, db_artist_cover, LANG_DB_ARTIST_COVER,
                  false, "database artist cover", NULL),
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_featuredart,
                  LANG_DB_FEATURED_ART, false, "database featured artist art",
                  NULL),
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_bookart, LANG_DB_BOOK_ART,
                  true, "database audiobook art", NULL),
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_authorart, LANG_DB_AUTHOR_ART,
                  false, "database author art", NULL),
    OFFON_SETTING(0, db_author_cover, LANG_DB_AUTHOR_COVER,
                  false, "database author cover", NULL),
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_ebookart, LANG_DB_EBOOK_ART,
                  true, "database book art", NULL),
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_ebookauthorart,
                  LANG_DB_EBOOK_AUTHOR_ART, false, "database book author art",
                  NULL),
#ifdef HAVE_VIDEO_SHELF
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_videoart,
                  LANG_DB_VIDEO_ART, true, "database video art", NULL),
#endif
    OFFON_SETTING(F_THEMESETTING|F_THEMERESET, db_podcastart,
                  LANG_DB_PODCAST_ART, true, "database podcast art", NULL),
    /* Auto, saved as "on": kept apart whenever the library holds any */
    BOOL_SETTING(F_BANFROMQS, segregate_audiobooks, LANG_SEGREGATE_AUDIOBOOKS,
                 true, "segregate audiobooks", off_on, LANG_AUTO, LANG_OFF,
                 segregate_audiobooks_callback),
    BOOL_SETTING(F_BANFROMQS, segregate_podcasts, LANG_SEGREGATE_PODCASTS,
                 true, "segregate podcasts", off_on, LANG_AUTO, LANG_OFF,
                 segregate_podcasts_callback),
    /* 0 leaves the skin's own row height; the bounds stop a hand-edited .cfg
     * giving a row taller than the screen. */
    INT_SETTING(F_THEMESETTING, db_art_row_height, -1, 52,
                "database art row height", UNIT_PIXEL, 0, LCD_HEIGHT, 1,
                NULL, NULL, NULL),
    OFFON_SETTING(0, art_cache_fast_build, LANG_ART_CACHE_FAST_BUILD, false,
                  "art cache fast build", NULL),
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                   art_cache_album_source, LANG_ART_CACHE_ALBUM_SOURCE,
                   ART_SOURCE_FILES_FIRST, "art cache album source",
                   "files,files then embedded,embedded then files,embedded",
                   art_cache_album_source_callback, 4,
                   ID2P(LANG_ART_SOURCE_FILES),
                   ID2P(LANG_ART_SOURCE_FILES_FIRST),
                   ID2P(LANG_ART_SOURCE_EMBEDDED_FIRST),
                   ID2P(LANG_ART_SOURCE_EMBEDDED)),
    /* keyclick */
#ifdef HAVE_HARDWARE_CLICK
    CHOICE_SETTING(0, keyclick, LANG_KEYCLICK_SOFTWARE, 0,
#else
    CHOICE_SETTING(0, keyclick, LANG_KEYCLICK, 0,
#endif
                   "keyclick", "off,weak,moderate,strong", NULL, 4,
                   ID2P(LANG_OFF), ID2P(LANG_WEAK), ID2P(LANG_MODERATE),
                   ID2P(LANG_STRONG)),
    OFFON_SETTING(0, keyclick_repeats, LANG_KEYCLICK_REPEATS, false,
                  "keyclick repeats", NULL),
#ifdef HAVE_HARDWARE_CLICK
    OFFON_SETTING(0, keyclick_hardware, LANG_KEYCLICK_HARDWARE, true,
        "hardware keyclick", NULL),
#endif
    TEXT_SETTING(0, playlist_catalog_dir, "playlist catalog directory",
                     PLAYLIST_CATALOG_DEFAULT_DIR, NULL, NULL),
    INT_SETTING(F_TIME_SETTING, sleeptimer_duration, LANG_SLEEP_TIMER_DURATION,
                30, "sleeptimer duration", UNIT_MIN, 5, 300, 5,
                NULL, NULL, NULL),
    OFFON_SETTING(0, sleeptimer_on_startup, LANG_SLEEP_TIMER_ON_POWER_UP, false,
                  "sleeptimer on startup", NULL),
    OFFON_SETTING(0, keypress_restarts_sleeptimer, LANG_KEYPRESS_RESTARTS_SLEEP_TIMER, false,
                  "keypress restarts sleeptimer", set_keypress_restarts_sleep_timer),

    OFFON_SETTING(0, show_shutdown_message, LANG_SHOW_SHUTDOWN_MESSAGE, true,
                  "show shutdown message", NULL),



   CUSTOM_SETTING(0, qs_items[QUICKSCREEN_TOP], LANG_TOP_QS_ITEM,
                  NULL, "qs top",
                  qs_load_from_cfg, qs_write_to_cfg,
                  qs_is_changed, qs_set_default),
   CUSTOM_SETTING(0, qs_items[QUICKSCREEN_LEFT], LANG_LEFT_QS_ITEM,
                  &global_settings.playlist_shuffle, "qs left",
                  qs_load_from_cfg, qs_write_to_cfg,
                  qs_is_changed, qs_set_default),
   CUSTOM_SETTING(0, qs_items[QUICKSCREEN_RIGHT], LANG_RIGHT_QS_ITEM,
                  &global_settings.repeat_mode, "qs right",
                  qs_load_from_cfg, qs_write_to_cfg,
                  qs_is_changed, qs_set_default),
   CUSTOM_SETTING(0, qs_items[QUICKSCREEN_BOTTOM], LANG_BOTTOM_QS_ITEM,
                  NULL, "qs bottom",
                  qs_load_from_cfg, qs_write_to_cfg,
                  qs_is_changed, qs_set_default),
   /* What the long press opens. Named for the thing being chosen rather than
      the override, so the two options read as alternatives; the cfg name and
      its off/on values are unchanged. */
   BOOL_SETTING(0, shortcuts_replaces_qs, LANG_USE_SHORTCUTS_INSTEAD_OF_QS,
                  false, "shortcuts instead of quickscreen", off_on,
                  LANG_SHORTCUTS_INSTEAD, LANG_ON, NULL),
    CHOICE_SETTING(0, menu_button, LANG_MENU_BUTTON, 0, "menu button",
                   "main menu,back", NULL, 2,
                   ID2P(LANG_MAIN_MENU), ID2P(LANG_BACK)),
    OFFON_SETTING(0, remember_list_positions, LANG_REMEMBER_LIST_POSITIONS,
                  false, "remember list positions", NULL),
    OFFON_SETTING(0, menu_returns_to_top, LANG_MENU_RETURNS_TO_TOP,
                  false, "menu returns to top", NULL),
    OFFON_SETTING(0, prevent_skip, LANG_PREVENT_SKIPPING, false, "prevent track skip", NULL),
    OFFON_SETTING(0, rewind_across_tracks, LANG_REWIND_ACROSS_TRACKS, false, "rewind across tracks", NULL),
    OFFON_SETTING(0, usb_hid, LANG_USB_HID, false, "usb hid", usb_set_hid),
    CHOICE_SETTING(0, usb_keypad_mode, LANG_USB_KEYPAD_MODE, 0,
            "usb keypad mode", "multimedia,presentation,browser"
            ",mouse"
            , NULL,
            4,
            ID2P(LANG_MULTIMEDIA_MODE), ID2P(LANG_PRESENTATION_MODE),
            ID2P(LANG_BROWSER_MODE)
            , ID2P(LANG_MOUSE_MODE)
    ), /* CHOICE_SETTING( usb_keypad_mode ) */
#ifdef HAVE_USB_HOST_AUDIO
    /* Saved as off or auto, as when it was a choice */
    BOOL_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, usb_dac_output,
                 LANG_USB_DAC_AUTO, true, "usb dac output", "off,auto",
                 LANG_SET_BOOL_YES, LANG_SET_BOOL_NO, usb_dac_output_set),
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, usb_dac_dsd,
                  LANG_USB_DAC_DSD, false, "usb dac dsd", usb_dac_dsd_set),
#endif
#ifdef HAVE_USB_HOST_HID
    OFFON_SETTING(0, usb_dac_volume_keys, LANG_USB_DAC_VOLUME_KEYS, false,
                  "usb dac volume keys", usb_host_hid_set_volume_keys),
#endif

#ifdef USB_ENABLE_AUDIO
    /* Saved as never or always, as the release's USB Sound Card was */
    BOOL_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, usb_audio,
                 LANG_USB_DISK_SOUND_CARD, false, "usb-dac", "never,always",
                 LANG_SET_BOOL_YES, LANG_SET_BOOL_NO, usb_audio_set),
#endif
#ifdef HAVE_USBSTACK
    /* Diagnostics: keep .rockbox/logs/usb.log current without the debug
     * menu's USB Log screen open. */
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_usb, LANG_DEBUG_LOG_USB, false,
                  "debug log usb", debug_log_callback),
#endif
#ifdef USB_ENABLE_NCM
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_network, LANG_DEBUG_LOG_NETWORK, false,
                  "debug log network", debug_log_callback),
#endif
#ifdef HAVE_BLUETOOTH
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED,
                  debug_log_bluetooth, LANG_DEBUG_LOG_BLUETOOTH, false,
                  "debug log bluetooth", debug_log_callback),
    /* A setting rather than a menu action, so it can go on the Quick
     * Screen and in Shortcuts */
    OFFON_SETTING(F_CB_ON_SELECT_ONLY|F_CB_ONLY_IF_CHANGED, bt_power,
                  LANG_BLUETOOTH, false,
                  "bluetooth", bt_power_setting_changed),
    OFFON_SETTING(0, bt_on_startup, LANG_BLUETOOTH_ON_STARTUP, false,
                  "bluetooth on startup", NULL),
    INT_SETTING(F_TIME_SETTING, bt_auto_off, LANG_BLUETOOTH_AUTO_OFF, 10,
                "bluetooth auto off", UNIT_MIN, 0, 60, 5,
                formatter_time_unit_0_is_off, getlang_time_unit_0_is_off,
                NULL),
    CHOICE_SETTING(0, bt_codec, LANG_BLUETOOTH_CODEC, 0, "bluetooth codec",
                   "auto,ldac,aptxhd,aptx,sbc", NULL, 5,
                   ID2P(LANG_AUTO), "LDAC", "aptX HD", "aptX", "SBC"),
    CHOICE_SETTING(0, bt_ldac_quality, LANG_BLUETOOTH_LDAC_QUALITY, 0,
                   "bluetooth ldac quality", "adaptive,990,660,330", NULL, 4,
                   ID2P(LANG_BLUETOOTH_ADAPTIVE), "990 kbps", "660 kbps",
                   "330 kbps"),
#endif



    /* Customizable list */
    VIEWPORT_SETTING(ui_vp_config, "ui viewport"),

    CUSTOM_SETTING(0, context_wps,
                   LANG_HOTKEY_WPS, /* lang string here is never actually used */
                   &wps_context_menu_default, "context_wps",
                   wps_context_menu_load_from_cfg, wps_context_menu_write_to_cfg,
                   wps_context_menu_is_changed, wps_context_menu_set_default),
    CUSTOM_SETTING(0, hotkey_tree,
                   LANG_HOTKEY_FILE_BROWSER, /* lang string here is never actually used */
                   &tree_hotkey_default, "hotkey tree",
                   wps_context_menu_load_from_cfg, wps_context_menu_write_to_cfg,
                   wps_context_menu_is_changed, wps_context_menu_set_default),
    /* Each kind of context menu's layout: which rows are hidden, saved by the
     * rows' keys. Never shown as settings themselves -- Appearance > Menus >
     * Context Menus is the UI -- so the lang ids here are only there because
     * the table wants one. */
#define CONTEXT_HIDDEN_SETTING(kind, name)                                    \
    CUSTOM_SETTING(0, context_layout[kind], LANG_CONTEXT_MENUS,               \
                   &context_hidden_default, name,                            \
                   context_hidden_load_from_cfg, context_hidden_write_to_cfg, \
                   context_hidden_is_changed, context_hidden_set_default)
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_NOW_PLAYING, "context hidden now playing"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_TRACK,  "context hidden track"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_ALBUM,  "context hidden album"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_ARTIST, "context hidden artist"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_FOLDER, "context hidden folder"),
    /* "book" is Audiobooks' menu, which had the name first */
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_AUDIOBOOK, "context hidden book"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_PODCAST, "context hidden podcast"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_BOOK,   "context hidden reading"),
    CONTEXT_HIDDEN_SETTING(CONTEXT_KIND_RADIO,  "context hidden radio"),
#undef CONTEXT_HIDDEN_SETTING
#define LAYOUT_SETTING(var, name)                                           \
    CUSTOM_SETTING(0, var, LANG_EDIT_MENUS, &context_hidden_default, name,  \
                   var##_load_from_cfg, var##_write_to_cfg,                 \
                   var##_is_changed, var##_set_default)
    LAYOUT_SETTING(playlists_layout, "playlists layout"),
    LAYOUT_SETTING(books_layout, "books layout"),
#ifdef HAVE_VIDEO_SHELF
    LAYOUT_SETTING(videos_layout, "videos layout"),
#endif
    LAYOUT_SETTING(music_layout, "music menu layout"),
    LAYOUT_SETTING(audiobooks_layout, "audiobooks layout"),
    LAYOUT_SETTING(podcasts_layout, "podcasts layout"),
    LAYOUT_SETTING(system_layout, "system layout"),
    LAYOUT_SETTING(moods_layout, "moods layout"),
    LAYOUT_SETTING(journeys_layout, "journeys layout"),
#undef LAYOUT_SETTING


    INT_SETTING(F_TIME_SETTING, resume_rewind, LANG_RESUME_REWIND, 0,
                "resume rewind", UNIT_SEC, 0, 60, 5,
                formatter_time_unit_0_is_off, getlang_time_unit_0_is_off, NULL),
    TABLE_SETTING_LIST(F_TIME_SETTING, spoken_resume_rewind,
                  LANG_SPOKEN_RESUME_REWIND, -1, "spoken word resume rewind",
                  "music,off", UNIT_SEC, formatter_spoken_rewind,
                  getlang_spoken_rewind, NULL, 14, spoken_resume_rewind_times),
   CUSTOM_SETTING(0, root_menu_customized,
                  LANG_ROCKBOX_TITLE, /* lang string here is never actually used */
                  NULL, "root menu order",
                  root_menu_load_from_cfg, root_menu_write_to_cfg,
                  root_menu_is_changed, root_menu_set_default),

    CHOICE_SETTING(F_CB_ON_SELECT_ONLY, usb_connect, LANG_WHEN_CONNECTED,
                   USB_CONNECT_AUTO, "when connected", "automatic,ask,charge",
                   usb_set_connect_now, 3, ID2P(LANG_AUTOMATIC),
                   ID2P(LANG_ASK), ID2P(LANG_USB_MODE_CHARGE)),
    /* The release's values keep their cfg names, which a saved value is
     * read back by; their order is free */
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY, usb_mode, LANG_WITH_A_COMPUTER,
                   USBMODE_DEFAULT, "usb mode",
                   "auto,network,mass storage,sound card,drive only,charge",
                   usb_set_mode_now, 6, ID2P(LANG_AUTOMATIC),
                   ID2P(LANG_USB_MODE_NETWORK),
                   ID2P(LANG_USB_MODE_MASS_STORAGE),
                   ID2P(LANG_USB_MODE_SOUND_CARD),
                   ID2P(LANG_USB_MODE_DRIVE_ONLY),
                   ID2P(LANG_USB_MODE_CHARGE)),
#if defined(HAVE_USB_POWER) && defined(USB_ENABLE_IAP)
    CHOICE_SETTING(F_CB_ON_SELECT_ONLY, car_connect, LANG_IN_A_CAR,
                   USB_CAR_PLAY, "in a car",
                   "automatic,play from car,usb drive,charge",
                   usb_set_car_mode_now, 4,
                   ID2P(LANG_AUTOMATIC), ID2P(LANG_PLAY_FROM_CAR),
                   ID2P(LANG_USB_MODE_DRIVE_ONLY), ID2P(LANG_USB_MODE_CHARGE)),
#endif
    INT_SETTING(0, usb_step_wait, LANG_USB_STEP_WAIT, 2, "usb step wait",
                UNIT_SEC, 1, 5, 1, NULL, NULL, usb_set_step_wait),
    CHOICE_SETTING(0, playback_log, LANG_LOGGING, 1, "play log",
                   "off,on,last.fm", NULL, 3,
                   ID2P(LANG_OFF), ID2P(LANG_ON), ID2P(LANG_AUDIOSCROBBLER)),
    OFFON_SETTING(0, spun_artwork, LANG_SPUN_ARTWORK, true, "spun artwork",
                  NULL),
    INT_SETTING(0, spun_top_count, LANG_SPUN_TOP_COUNT, 10, "spun top count",
                UNIT_INT, 5, 25, 5, NULL, NULL, NULL),
    CHOICE_SETTING(0, spun_badge_order, LANG_SPUN_BADGE_ORDER, 0,
                   "spun badge order", "table,earned,recent,closest", NULL, 4,
                   ID2P(LANG_SPUN_ORDER_TABLE), ID2P(LANG_SPUN_ORDER_EARNED),
                   ID2P(LANG_SPUN_ORDER_RECENT),
                   ID2P(LANG_SPUN_ORDER_CLOSEST)),
    CHOICE_SETTING(0, spun_rank_by, LANG_SPUN_RANK_BY, 0, "spun rank by",
                   "plays,minutes", NULL, 2,
                   ID2P(LANG_SPUN_RANK_PLAYS), ID2P(LANG_SPUN_RANK_MINUTES)),
};

const int nb_settings = sizeof(settings)/sizeof(*settings);

const struct settings_list* get_settings_list(int*count)
{
    *count = nb_settings;
    return settings;
}
