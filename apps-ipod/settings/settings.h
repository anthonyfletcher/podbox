/***************************************************************************
 * Original code from RockBox
 * was: apps/settings.h
 * Copyright (C) 2002 by Stuart Martin
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The global_settings and global_status structures -- the entire persisted
 * state of the device -- plus the settings API.
 ****************************************************************************/

#ifndef __SETTINGS_H__
#define __SETTINGS_H__

#include <stdbool.h>
#include <stddef.h>
#include "inttypes.h"
#include "config.h"
#include "audiohw.h" /* for the AUDIOHW_* defines */
#include "skin/statusbar.h" /* for the statusbar values */
#include "screens/playback/quick_screen.h"
#include "skin/theme_options.h" /* THEME_OPTION_KEY_MAX */
#include "button.h"
#include "audio.h"
#include "dsp_proc_settings.h"
#include "system/output_sound.h" /* HAVE_OUTPUT_SOUND_* */

struct opt_items {
    unsigned const char* string;
    int32_t voice_id;
};

/** Setting values defines **/
#define MAX_FILENAME 32
#define MAX_PATHNAME 80

/* Cover Flow's filter chain, entered a slot at a time rather than typed: the
 * on-screen keyboard is a poor way to write one on a click wheel, and the
 * chains worth having are short. Three covers the shapes that matter -- a
 * colour filter, a levels filter, and the dither that tidies up after them.
 *
 * A slot's value indexes this list, which is also what the config file stores,
 * so there is one list rather than one for the file and one for the engine.
 * Entry 0 is "no filter"; the rest are chains as draw/img_filter.h spells
 * them. `blur` is not here and could not be: it needs a destination of its
 * own, and a slide is decoded into one sized for the picture. */
#define CAROUSEL_FILTER_SLOTS 3
#define CAROUSEL_FILTER_CFG_VALS \
    "off,bw,invert,brightness25,brightness-25,contrast40,contrast-40," \
    "saturate50,saturate-50,hue180,reduce4,dither,pixellate8"
#define CAROUSEL_FILTER_COUNT 13
#define CAROUSEL_FILTER_MAX   64   /* room for every slot, joined by '+' */

/* Rebuild the chain from the slots, compile it, and throw away any cached
 * artwork that no longer matches. */
#define MAX_PATHLIST (MAX_PATHNAME*2)

/* The longest config.cfg line read or written, setting name included. Reader
 * and writer truncate rather than fail, and a truncated line parses as a
 * shorter value, so one size serves both: sized apart, a value can be written
 * that cannot be read back. The longest line is "root menu order", which
 * main_menu_config.c caps at CFG_STR_SIZE and fails to build if that cap,
 * with the setting name, outgrows this. */
#define SETTINGS_MAX_LINE 640

/* The values are assigned to the enums so that they correspond to */
/* setting values in settings_list.c                               */

/* How much a generated playlist varies between runs. Shared by every playlist
   the engine builds, so the words mean one thing throughout. */
/* How much of each track the analysis listens to. Quick stops as soon as the
   tempo has settled, which is most of the time saved and most of the accuracy
   lost: it ends the sampling of loudness, timbre and key as well. */
enum {
    ANALYSIS_THOROUGH = 0,
    ANALYSIS_QUICK,
};

enum {
    MIX_VARY_PREDICTABLE = 0,   /* the same list until the library changes */
    MIX_VARY_WEEKLY,            /* the same list for a week, then a new one */
    MIX_VARY_VARIABLE,          /* a new list every time */
};

/* global_settings.on_repeat -- which plays On Repeat counts */
enum {
    ON_REPEAT_WEEKLY = 0,       /* last week's, kept all week */
    ON_REPEAT_MONTHLY,          /* last calendar month's, kept all month */
    ON_REPEAT_ROLLING,          /* the seven days up to now */
};

/* global_settings.album_show_year -- where an album list puts the year */
enum {
    ALBUM_YEAR_OFF = 0,
    ALBUM_YEAR_BEFORE,          /* "2004 – Album" */
    ALBUM_YEAR_AFTER,           /* "Album – 2004" */
};

/* global_settings.dialog_colors -- what a modal dialog does about colour.
 *
 * OFF and ON are the two the setting has always had, in the order it wrote
 * them, so an existing .cfg keeps its meaning. AUTO is the default, so a theme
 * that says nothing about dialogs gets the derived scheme rather than the flat
 * one. */
enum {
    DIALOG_COLORS_OFF = 0,   /* every colour inherited from the theme        */
    DIALOG_COLORS_ON = 1,    /* the nine colours named in the .cfg           */
    DIALOG_COLORS_AUTO = 2,  /* derived from the theme's, or the album's     */
};

/* global_settings.settings_mode -- how much of the settings tree is shown.
 *
 * There is one tree now, not two. STANDARD hides the rows tagged advanced;
 * EVERYTHING shows them. What counts as advanced is settings_tags.c, by one
 * rule: a setting is advanced if you need to know how the feature works to
 * set it, if it shapes something whose on/off row is elsewhere, if it
 * exists for one hardware case, or if it is theme-author territory.
 *
 * Two exceptions hold whatever the level: a destructive action is never
 * hidden -- hiding Update Database hides the fix for "my new album isn't
 * showing up" -- and an advanced setting is never the only way to undo a
 * visible problem. */
enum {
    SETTINGS_MODE_STANDARD = 0,
    SETTINGS_MODE_EVERYTHING = 1,
};

/* talk_voice: which voice speaks */
enum {
    TALK_VOICE_BUILT_IN = 0,    /* the synthesiser, throughout */
    TALK_VOICE_FILE_MENUS,      /* a .voice file says the menus, the synth
                                 * the names */
    TALK_VOICE_FILE_ONLY,       /* a .voice file; names spelled */
};

enum
{
    TRIG_MODE_OFF = 0,
    TRIG_MODE_NOREARM,
    TRIG_MODE_REARM
};

enum
{
    TRIG_TYPE_STOP = 0,
    TRIG_TYPE_PAUSE,
    TRIG_TYPE_NEW_FILE
};

enum {
    PLAYLIST_VIEWER_ENTRY_SHOW_FILE_NAME = 0,
    PLAYLIST_VIEWER_ENTRY_SHOW_FULL_PATH = 1,
    PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE_AND_ALBUM = 2,
    PLAYLIST_VIEWER_ENTRY_SHOW_ID3_TITLE = 3,
    PLAYLIST_VIEWER_ENTRY_SHOW_ID3_NUMBERED = 4 /* disc-track title - album */
};

enum {
    CROSSFADE_ENABLE_OFF = 0,
    CROSSFADE_ENABLE_AUTOSKIP,
    CROSSFADE_ENABLE_MANSKIP,
    CROSSFADE_ENABLE_SHUFFLE,
    CROSSFADE_ENABLE_SHUFFLE_OR_MANSKIP,
    CROSSFADE_ENABLE_ALWAYS,
};

enum {
    FOLDER_ADVANCE_OFF = 0,
    FOLDER_ADVANCE_NEXT,
    FOLDER_ADVANCE_RANDOM,
    /* Within the start directory */
    FOLDER_ADVANCE_NEXT_START,
    FOLDER_ADVANCE_RANDOM_START,
};

/* repeat mode options */
enum
{
    REPEAT_OFF = 0,
    REPEAT_ALL,
    REPEAT_ONE,
    REPEAT_SHUFFLE,
    REPEAT_AB,
    NUM_REPEAT_MODES
};

/* single mode options */
enum {
    SINGLE_MODE_OFF = 0,
    SINGLE_MODE_TRACK,
    SINGLE_MODE_ALBUM,
    SINGLE_MODE_ALBUM_ARTIST,
    SINGLE_MODE_ARTIST,
    SINGLE_MODE_COMPOSER,
    SINGLE_MODE_GROUPING,
    SINGLE_MODE_GENRE,
    SINGLE_MODE_PLAYLIST,
};

/* dynamic_colors_background: which of the album's two colours is the
 * background -- as extracted, the lighter, or the darker. */
enum
{
    DYNAMIC_BG_AUTO = 0,
    DYNAMIC_BG_LIGHT,
    DYNAMIC_BG_DARK
};

enum
{
    BROWSER_DEFAULT_FILES = 0,
    BROWSER_DEFAULT_DB,
    BROWSER_DEFAULT_PL_CAT
};

enum
{
    AA_OFF = 0,
    AA_PREFER_EMBEDDED,
    AA_PREFER_IMAGE_FILE,
    AA_PREFER_CACHE
};

/* Accessory Artwork: Off, or the Album Art setting's own order, or one of its
 * orders chosen for the car alone (CAR_ARTWORK_x - 1 is that AA_PREFER_x) */
enum
{
    CAR_ARTWORK_OFF = 0,
    CAR_ARTWORK_AS_ALBUM_ART,
    CAR_ARTWORK_EMBEDDED,
    CAR_ARTWORK_IMAGE_FILE,
    CAR_ARTWORK_CACHE
};

/* Which picture the now-playing screen shows. The artwork cache holds both,
 * keyed by folder, so this only chooses which folder to ask it about -- see
 * load_cached_albumart() in audio/playback.c.
 *
 * WPS_ART_AUTO takes the choice from where the playlist was built: an artist
 * portrait when it came from one of the artist menus (or Artist Portraits),
 * the album cover otherwise, and the album cover again when the artist has no
 * portrait. */
enum
{
    WPS_ART_ALBUM = 0,
    WPS_ART_ARTIST,
    WPS_ART_AUTO
};

/* Database search: which of the three tags is scanned first, and so which
 * results appear first -- the scan appends and never sorts. Indexes the table
 * in screens/system/db_search.c, so the two must stay in step. */
enum
{
    DB_SEARCH_ORDER_TRACK_ALBUM_ARTIST = 0,
    DB_SEARCH_ORDER_TRACK_ARTIST_ALBUM,
    DB_SEARCH_ORDER_ALBUM_TRACK_ARTIST,
    DB_SEARCH_ORDER_ALBUM_ARTIST_TRACK,
    DB_SEARCH_ORDER_ARTIST_ALBUM_TRACK,
    DB_SEARCH_ORDER_ARTIST_TRACK_ALBUM,
    DB_SEARCH_ORDER_COUNT
};

enum {
    BOOK_SEARCH_TITLES_FIRST = 0,
    BOOK_SEARCH_AUTHORS_FIRST,
};

enum {
    PODCAST_SEARCH_EPISODES_FIRST = 0,
    PODCAST_SEARCH_SHOWS_FIRST,
};

/* Audiobooks' and Books' order: by name, or by author and then name */
enum {
    BOOKS_SORT_NAME = 0,
    BOOKS_SORT_AUTHOR_NAME,
};

/* Chapter Marks: none, a spoken-word genre's, or every file's */
enum {
    CHAPTER_MARKS_OFF = 0,
    CHAPTER_MARKS_SPOKEN,
    CHAPTER_MARKS_ALL,
};

/* dir filter options */
/* Note: Any new filter modes need to be added before NUM_FILTER_MODES.
 *       Any new rockbox browse filter modes (accessible through the menu)
 *       must be added after NUM_FILTER_MODES. */
/* Only the entries before NUM_FILTER_MODES reach disk: they are the values of
 * the "show files" setting. Everything after it is a compile-time argument to
 * browse_folder_info, so renumbering that half is free. SHOW_RWPS, SHOW_FMS,
 * SHOW_RFMS, SHOW_RSBS and SHOW_FMR were dropped from there -- the remote-LCD
 * and tuner browse modes, neither of which this fork has. */
enum { SHOW_ALL, SHOW_SUPPORTED, SHOW_MUSIC, SHOW_PLAYLIST, SHOW_ID3DB,
       NUM_FILTER_MODES,
       SHOW_WPS, SHOW_SBS, SHOW_CFG,
       SHOW_LNG, SHOW_MOD, SHOW_FONT, SHOW_PLUGINS, SHOW_M3U};

/* file and dir sort options */
enum { SORT_ALPHA, SORT_DATE, SORT_DATE_REVERSED, SORT_TYPE, /* available as settings */
       SORT_ALPHA_REVERSED, SORT_TYPE_REVERSED, SORT_AS_FILE }; /* internal use only */
enum { SORT_INTERPRET_AS_DIGIT, SORT_INTERPRET_AS_NUMBER };

/* recursive dir insert options */
enum { RECURSE_OFF, RECURSE_ON, RECURSE_ASK };

/* show path types */
enum { SHOW_PATH_OFF = 0, SHOW_PATH_CURRENT, SHOW_PATH_FULL };

/* scrollbar visibility/position */
enum { SCROLLBAR_OFF = 0, SCROLLBAR_LEFT, SCROLLBAR_RIGHT };

/* autoresume settings */
enum { AUTORESUME_NEXTTRACK_NEVER = 0, AUTORESUME_NEXTTRACK_ALWAYS,
       AUTORESUME_NEXTTRACK_CUSTOM};

/* Go to Album Via: the Music list Now Playing's Go to Album opens under */
enum { ALBUM_VIA_DIRECT = 0, ALBUM_VIA_ALBUM, ALBUM_VIA_ALBUMARTIST,
       ALBUM_VIA_ARTIST, ALBUM_VIA_GENRE };

/* Keyclick stuff */

 /* Not really a setting but several files should stay synced */
#define KEYCLICK_DURATION 2

/** virtual pointer stuff.. move to another .h maybe? **/
/* These define "virtual pointers", which could either be a literal string,
   or a mean a string ID if the pointer is in a certain range.
   This helps to save space for menus and options.

   While using 0 as the base address is fastest/simplest,
   it could result in a nullptr when ID==0 which C compilers try to
   helpfully "optimize" away.

   NOTE:  VIRT_PTR must point at an *invalid* address in the target
          memory map!
*/

#define VIRT_SIZE 0xFFFF /* more than enough for our string ID range */
#if defined(CPU_S5L87XX)
/* 256K IRAM at 0x0 */
#define VIRT_PTR ((unsigned char*)0x40000)
#elif defined(CPU_PP)
/* up to 64MB of DRAM at 0x0 */
#define VIRT_PTR ((unsigned char*)0x4000000)
#else
/* offset from 0x0 slightly */
#define VIRT_PTR ((unsigned char*)sizeof(char*))
#endif

/* form a "virtual pointer" out of a language ID */
#define ID2P(id) (VIRT_PTR + id)

/* resolve a pointer which could be a virtualized ID or a literal */
#define P2STR(p) (char *)((p>=VIRT_PTR && p<VIRT_PTR+VIRT_SIZE) ? str(p-VIRT_PTR) : p)

/* get the string ID from a virtual pointer, -1 if not virtual */
#define P2ID(p) ((p>=VIRT_PTR && p<VIRT_PTR+VIRT_SIZE) ? p-VIRT_PTR : -1)

/* !defined(HAVE_LCD_COLOR) implies HAVE_LCD_CONTRAST with default 40.
   Explicitly define HAVE_LCD_CONTRAST in config file for newer ports for
   simplicity. */



/** function prototypes **/
void reset_runtime(void);
void update_runtime(void);
void zero_runtime(void);
void settings_load(void) INIT_ATTR;
bool settings_load_config(const char* file, bool apply);

void status_save(bool force);
int settings_save(void);

/* defines for the options paramater */
enum {
    SETTINGS_SAVE_CHANGED = 0,
    SETTINGS_SAVE_ALL,
    SETTINGS_SAVE_THEME,
    SETTINGS_SAVE_SOUND,
    SETTINGS_SAVE_EQPRESET,
    SETTINGS_SAVE_RESUMEINFO,
    SETTINGS_SAVE_THEME_OVERLAY,
    SETTINGS_SAVE_SOUND_PROFILE,    /* sound and EQ, without the volume */
    SETTINGS_SAVE_LISTENING,        /* an output's own set */
};
bool settings_save_config(int options);
/* As above, leaving the path written in filename. False if the user
 * cancelled or the write failed. */
bool settings_save_config_as(int options, char *filename, size_t len);

struct settings_list;
struct filename_setting;
void reset_setting(const struct settings_list *setting, void *var);
void reset_setting_by_user(const struct settings_list *setting);
void settings_reset(void);
void sound_settings_apply(void);
/* Every DSP stage and playback setting a sound profile carries, from
 * global_settings; settings_apply() runs it too. */
void settings_apply_dsp(void);
/* The DSP stages that shape the sound for the listener, not the track's
 * levels or the output's rate; settings_apply_dsp() runs it too. */
void settings_apply_listening(void);
/* The Compressor's strength: one of three fitted presets for its six
 * settings, Off (a threshold of 0 dB), or Custom for a hand-tuned set. */
enum
{
    COMPRESSOR_OFF = 0,
    COMPRESSOR_LIGHT,
    COMPRESSOR_MEDIUM,
    COMPRESSOR_STRONG,
    COMPRESSOR_CUSTOM,
};
/* Set compressor_strength from the six it summarises; Custom stays Custom
 * while the compressor is on */
void compressor_strength_sync(void);
/* Set the six as strength `val` does: Off zeroes the threshold, a preset
 * copies itself, Custom brings back the last hand-tuned set or, with
 * none, starts from Medium */
void compressor_strength_take(int val);
/* Write a sound profile to `path`, whole; false if the write failed. */
bool settings_write_sound_profile(const char *path);
/* Write the listening settings an output's own set holds to `path` */
bool settings_write_listening(const char *path);

/* call this after loading a .wps/.rwps or other skin files, so that the
 * skin buffer is reset properly
 */
void settings_apply_skins(void);

void settings_apply(bool read_disk);
void settings_apply_pm_range(void);
#ifdef HAVE_COMPOSITE_VIDEO_OUT
void settings_apply_tv_out(void);
void tv_out_size_set(int size);
#ifdef HAVE_VIDEOOUT_STANDARD
void tv_standard_set(int standard);
#endif
#endif

/* Shared "bold UI font" -- the theme's configured bold font (settings
 * 'font bold' / global_settings.bold_font_file), loaded once by settings_apply()
 * and reloaded on theme change. Returns the loaded font id, or the regular UI
 * font id if no bold font is configured (or it failed to load), so callers can
 * use it unconditionally. Do NOT font_unload() the returned id -- settings_apply
 * owns its lifecycle. */
int font_get_ui_bold(void);
/* The theme's heading font ('font heading'), loaded and owned as the bold
 * one is; -1 when the theme names none or it failed to load */
int font_get_ui_heading(void);
/* The theme's small font ('font small') for a second line under a name,
 * loaded and owned as the bold one is; the regular UI font when unset */
int font_get_ui_small(void);
void settings_display(void);

enum optiontype { RB_INT, RB_BOOL };

const struct settings_list* find_setting(const void* variable);
const struct settings_list* find_setting_by_cfgname(const char* name);

/* Whether a setting still holds its compiled default. Drives which settings
 * config.cfg bothers to write (SETTINGS_SAVE_CHANGED), and the screen that
 * lists what has been changed.
 *
 * Note what "default" means: the value compiled in, not the value the player
 * started life with. The shipped config.cfg sets around thirty settings at
 * first boot, and every one of those reads as changed. */
bool settings_is_changed(const struct settings_list *setting);

/* --- Theme-local appearance overrides --- */

/* Record that the user changed `setting` themselves, and write it to the
 * current theme's overlay.
 *
 * Loading a theme resets every F_THEMERESET setting before reading the theme's
 * own .cfg, which is right -- a theme naming no backdrop must not inherit the
 * last one's -- but it also destroys anything the user set by hand, including
 * on a reload of the same theme. The overlay is what survives that: it is read
 * straight after the theme's .cfg, so the user's choices land on top.
 *
 * Ignores anything without F_THEMERESET. Those are exactly the settings a
 * theme load would otherwise discard, and keeping the overlay to them stops it
 * becoming a second config.cfg with its own precedence rules.
 *
 * Call it from any path that writes an appearance setting *without* going
 * through option_screen() -- the colour pickers, Clear Backdrop. A missed one
 * is a tweak that silently fails to survive the next theme load. */
void settings_mark_user_tweak(const struct settings_list *setting);

/* Drop the current theme's overlay and reload the theme, so it looks the way
 * its author shipped it. Returns false if there was nothing to forget. */
bool settings_forget_theme_tweaks(void);
bool cfg_int_to_string(const struct settings_list *setting, int val, char* buf, int buf_len);
bool cfg_string_to_int(const struct settings_list *setting, int* out, const char* str);
void cfg_to_string(const struct settings_list *setting, char* buf, int buf_len);
bool string_to_cfg(const char *name, char* value, bool *theme_changed);

bool copy_filename_setting(char *buf, size_t buflen, const char *input,
                           const struct filename_setting *fs);
bool set_bool_options(const char* string, const bool* variable,
                      const char* yes_str, int yes_voice,
                      const char* no_str, int no_voice,
                      void (*function)(bool));

bool set_bool(const char* string, const bool* variable);
bool set_int(const unsigned char* string, const char* unit, int voice_unit,
             const int* variable,
             void (*function)(int), int step, int min, int max,
             const char* (*formatter)(char*, size_t, int, const char*) );

/* use this one if you need to create a lang from the value (i.e with TALK_ID()) */
bool set_int_ex(const unsigned char* string, const char* unit, int voice_unit,
             const int* variable,
             void (*function)(int), int step, int min, int max,
             const char* (*formatter)(char*, size_t, int, const char*),
             int32_t (*get_talk_id)(int, int));

void set_file(const char* filename, char* setting);

bool set_option(const char* string, const void* variable, enum optiontype type,
                const struct opt_items* options, int numoptions, void (*function)(int));

const char* setting_get_cfgvals(const struct settings_list *setting);

/** global_settings and global_status struct definitions **/

struct system_status
{
    int volume;     /* audio output volume in decibels range depends on the dac */
    int resume_index;  /* index in playlist (-1 for no active resume) */
    uint32_t resume_crc32; /* crc32 of the name of the file */
    uint32_t resume_elapsed; /* elapsed time in last file */
    uint32_t resume_offset; /* byte offset in mp3 file */
    /* Folder the dynamic-colour palette was last taken from, hashed the way
       the art cache keys on it, or 0 for none. It sits beside the resume point
       because it answers what the resume point cannot: resume_crc32 is of the
       filename alone, so nothing else here names the folder whose cached
       thumbnail the palette came from. */
    uint32_t resume_art_hash;
    /* Write-only, and not persisted: firmware/sound.c and
       lib/rbcodec/dsp/tdspeed.c store the value they applied here. Both mirror
       upstream, so the fields have to stay even though this fork has no pitch
       screen to set or restore them. */
    int32_t resume_pitch;
    int32_t resume_speed;
    int runtime;       /* current runtime since last charge */
    int topruntime;    /* top known runtime */
    int dircache_size;      /* directory cache structure last size, 22 bits */
    /* int, not a narrower type: the SYSTEM_STATUS macro flags these F_T_INT,
       so settings.c loads and saves them through an int pointer. A 1-byte
       member leaves the other three to alignment padding, which is what
       reaches .resume.cfg. */
    int last_screen;
    int  viewer_icon_count;
    int last_volume_change; /* tick the last volume change happened. skins use this */
    int font_id[NB_SCREENS]; /* font id of the settings font for each screen */

    int resume_modified; /* playlist is modified (=> warn before erase) */
    /* When a debug log was last switched on, in seconds since 1970, towards
       Switch Off After */
    int debug_log_since;
};

struct user_settings
{
    /* audio settings */
    int balance;    /* stereo balance: -100 - +100 -100=left  0=bal +100=right  */
    int bass;       /* bass boost/cut in decibels                               */
    int treble;     /* treble boost/cut in decibels                             */
    int channel_config; /* Stereo, Mono, Custom, Mono left, Mono right, Karaoke */
    int stereo_width; /* 0-255% */

    int bass_cutoff;
    int treble_cutoff;

    /* Crossfade */
    int crossfade;     /* Enable crossfade (0=off, 1=shuffle, 2=trackskip,
                                            3=shuff&trackskip, 4=always) */
    int crossfade_fade_in_delay;      /* Fade in delay (0-15s)             */
    int crossfade_fade_out_delay;     /* Fade out delay (0-15s)            */
    int crossfade_fade_in_duration;   /* Fade in duration (0-15s)          */
    int crossfade_fade_out_duration;  /* Fade out duration (0-15s)         */
    int crossfade_fade_out_mixmode;   /* Fade out mode (0=crossfade,1=mix) */

    /* Replaygain */
    struct replaygain_settings replaygain_settings;

    /* Crossfeed */
    int crossfeed;                              /* crossfeed type */
    unsigned int crossfeed_direct_gain;         /* dB x 10 */
    unsigned int crossfeed_cross_gain;          /* dB x 10 */
    unsigned int crossfeed_hf_attenuation;      /* dB x 10 */
    unsigned int crossfeed_hf_cutoff;           /* Frequency in Hz */
    int crossfeed_angle;                        /* VSPEAKERS_* */

    /* EQ */
    bool eq_enabled;            /* Enable equalizer */
    unsigned int eq_precut;     /* dB */
    bool eq_auto_headroom;      /* precut follows the curve's peak */
    /* Headphone Correction's file in EQS_DIR/headphones, "" for Off */
    unsigned char eq_correction[80+1];
    int eq_correction_overflow; /* If Too Many Bands: 0 keep both */
    int eq_editor_mode;         /* EQ_EDITOR_* in eq_editor.h */
    struct eq_band_setting eq_band_settings[EQ_NUM_BANDS]; /* for each band */

    /* Misc. swcodec */
    int  beep;              /* system beep volume when changing tracks etc. */
    int  keyclick;          /* keyclick volume */
    int  keyclick_repeats;  /* keyclick on repeats */
    int  dithering_enabled; /* enum dither_modes */


    /* misc options */



    int  pause_rewind; /* time in s to rewind when pausing */
    int  unplug_mode; /* pause on headphone unplug */
    bool unplug_autoresume; /* disable auto-resume if no phones */

    const struct settings_list *qs_items[QUICKSCREEN_ITEM_COUNT];

    int timeformat;    /* time format: 0=24 hour clock, 1=12 hour clock */

    int disk_spindown; /* time until disk spindown, in seconds (0=off) */
    int buffer_margin; /* audio buffer watermark margin, in seconds */
    int storage_mode;  /* 0=auto, 1=HDD, 2=SSD */

    int dirfilter;     /* 0=display all, 1=only supported, 2=only music,
                          3=dirs+playlists, 4=ID3 database */
    int show_filename_ext; /* show filename extensions in file browser?
                              0 = no, 1 = yes, 2 = only unknown 0 */
    int default_codepage;   /* set default codepage for tag conversion */
    bool hold_lr_for_scroll_in_list; /* hold L/R scrolls the list left/right */
    bool play_selected; /* Plays selected file even in shuffle mode */
    int single_mode;    /* single mode - stop after every track, album, album artist,
                           artist, composer, work, or genre */
    bool party_mode;    /* party mode - unstoppable music */
    bool cuesheet;
    int chapter_marks;  /* CHAPTER_MARKS_*: whose chapter marks are read out
                           of the file itself */
    bool car_adapter_mode; /* 0=off 1=on */
    int car_adapter_mode_delay; /* delay before resume,  in seconds*/
    int start_in_screen;
    int wps_select_action; /* a hotkey action, as item 0 -- see HK_CTX_SET */
    int wps_menu_action;   /* a hotkey action, as item 0 -- see HK_CTX_SET */
    int wps_long_press_play_action; /* the same, for a long press of PLAY */
    int go_to_album_via;   /* ALBUM_VIA_ */
    int ff_rewind_min_step; /* FF/Rewind minimum step size */
    int ff_rewind_accel; /* FF/Rewind acceleration (in seconds per doubling) */

    int peak_meter_release;   /* units per read out */
    int peak_meter_hold;      /* hold time for peak meter in 1/100 s */
    int peak_meter_clip_hold; /* hold time for clips */
    bool peak_meter_dbfs;     /* show linear or dbfs values */
    int peak_meter_min; /* range minimum */
    int peak_meter_max; /* range maximum */

    unsigned char wps_file[MAX_FILENAME+1];  /* last wps */
    unsigned char sbs_file[MAX_FILENAME+1];  /* last statusbar skin */
    /* The theme itself, as against the pieces above: the name of the last
     * .cfg loaded that described a look. Nothing reads it as a setting -- it
     * exists so an appearance tweak knows which theme's overlay to be written
     * to. See settings_mark_user_tweak(). */
    unsigned char theme_file[MAX_FILENAME+1];
    unsigned char lang_file[MAX_FILENAME+1]; /* last language */
    unsigned char playlist_catalog_dir[MAX_PATHNAME+1];
    int skip_length; /* skip length */
    int spoken_speed; /* percent, for spoken word only */
    int spoken_skip_length; /* skip_length for spoken word; -2 the same */
    /* resume_rewind and pause_rewind for spoken word; -1 the same */
    int spoken_resume_rewind;
    int spoken_pause_rewind;
    int max_files_in_dir; /* Max entries in directory (file browser) */
    int max_files_in_playlist; /* Max entries in playlist */
    int volume_type;   /* how volume is displayed: 0=graphic, 1=percent */
    int battery_display; /* how battery is displayed: 0=graphic, 1=percent */
    /* Which busy indicators a theme may show: %lh, %lb and %lw */
    bool show_disk_activity;
    bool show_background_tasks;
    bool show_working;
    bool show_icons;   /* 0=hide 1=show */
    int screen_transitions; /* 0=off 1=slide */
#ifdef HAVE_LCD_SHADOW_GREY
    int art_dithering; /* ART_DITHER_*, draw/grey_art.h */
#endif
    bool show_debug_menu; /* show the Debug entry in the System menu */
    int settings_mode; /* SETTINGS_MODE_* enum values */
    int statusbar;    /* STATUSBAR_* enum values */

    int scrollbar;    /* SCROLLBAR_* enum values */
    int scrollbar_width;

    int list_separator_height; /* -1=auto (== 1 currently), 0=disabled, X=height in pixels */
    int list_separator_color;
    /* goto current song when exiting WPS */
    bool browse_current; /* 1=goto current song,
                            0=goto previous location */
    bool scroll_paginated; /* 0=dont 1=do */
    bool list_wraparound;  /* wrap around to opposite end of list when scrolling */
    int  list_order;       /* order for numeric lists (ascending or descending) */
    int  scroll_speed;     /* long texts scrolling speed: 1-30 */
    int  scroll_box_speed; /* the same, for text scrolling upwards */
    int  bidir_limit;      /* bidir scroll length limit */
    int  scroll_delay;     /* delay (in 1/10s) before starting scroll */
    int  scroll_step;      /* pixels to advance per update */
    bool scrolling_enabled; /* off: text that would scroll is cut to fit */

    bool dircache;          /* enable directory cache */
    bool tagcache_scan_on_eject; /* rescan after a USB session that wrote? */
    bool tagcache_scan_on_startup; /* also check for changes at boot? */
    bool year_from_folder;       /* a "YYYY - " folder name replaces the year */
    bool skip_ipod_games;        /* the scan leaves out /iPod_Control/Games_RO */
    /* Database search. The two counts are indices into evenly spaced choice
     * lists, not the values themselves. */
    int db_search_max_rows;      /* 0..7 -> 25..200 results, in steps of 25 */
    int db_search_min_letters;   /* 0..2 -> 1..3 letters before a scan runs */
    int db_search_order;         /* DB_SEARCH_ORDER_*, for music */
    int audiobook_search_order;  /* the same, for Audiobooks' Search */
    int podcast_search_order;    /* PODCAST_SEARCH_*: episodes or shows first */
    int book_search_order;       /* BOOK_SEARCH_*: titles or authors first */
    /* Read guest credits ("feat. X") out of titles and per-track artists, so
     * the browser can list them. Off, the table is never built. */
    bool featured_artists;
    bool split_album_artists;   /* "A; B" in Album Artist is two artists */
    /* Liner notes and biographies from /Notes and beside the music. Off,
     * nothing reads /Notes and no menu offers them. */
    bool liner_notes;
    int liner_notes_colours;        /* NOTES_COLOURS_*, notes_viewer.h */
    int liner_notes_text;           /* Custom's: NOTES_FROM_* */
    int liner_notes_links;
    int liner_notes_page;
    int liner_notes_dim;            /* and NOTES_STYLE_AUTO or NOTES_FROM_*+1 */
    int liner_notes_heads;
    int liner_notes_quote;
    int liner_notes_rgb[6];         /* each one's Chosen Colour, native, in
                                       that order: text, links, page, dim,
                                       heads, quote */
    bool liner_notes_banners;       /* the picture at the top of a page */
    bool liner_notes_progress;      /* the line along the foot */
    int liner_notes_subheadings;    /* NOTES_SUB_*, notes_viewer.h */
    int liner_notes_open_at;        /* NOTES_OPEN_* */
    int liner_notes_when_playing;   /* NOTES_PLAYING_* */
    /* Which of the rows above a Music list are shown: [All Tracks],
     * [Random] and [Shuffle Albums] */
    bool show_all_tracks_row;
    bool show_random_row;
    bool show_shuffle_albums_row;
    /* Drop a trailing "(feat. X)", "(Taylor's Version)" or "- 2021 Remaster"
     * from the album and track names the skin shows. The tags themselves are
     * untouched; /.rockbox/trim.config says what counts. */
    bool trim_titles;
    bool autoresume_enable;   /* enable auto-resume feature? */
    int autoresume_automatic; /* resume next track? 0=never, 1=always,
                                 2=custom */
    unsigned char autoresume_paths[MAX_PATHLIST+1]; /* colon-separated list */
    unsigned char tagcache_scan_paths[MAX_PATHLIST+1];

    /* The sound analysis, and the playlists built from it. Off until somebody
       turns it on: it is worth nothing until a scan has run, and the scan is
       a night's work. */
    bool playlist_engine;
    int track_playlist;       /* MIX_VARY_* */
    int analysis_depth;       /* ANALYSIS_* */
    int mood_playlist;        /* MIX_VARY_* */
    int mix_length;           /* tracks in a generated playlist */
    bool continue_playing;    /* extend a playlist that runs out */
    bool mix_starts_with_selected; /* Play Similar/Wind Down lead with it */

    int on_repeat;            /* ON_REPEAT_* */
    int on_repeat_length;     /* tracks in the On Repeat playlist */

    unsigned char backdrop_file[MAX_PATHNAME+1];  /* backdrop bitmap file */
    unsigned char usb_image_file[MAX_PATHNAME+1]; /* the USB screen's image */

    int bg_color; /* background color native format */
    int fg_color; /* foreground color native format */
    int lss_color; /* background color for the selector or start color for the gradient */
    int lse_color; /* end color for the selector gradient */
    int lst_color; /* color of the text for the selector */
    unsigned char colors_file[MAX_FILENAME+1];
    bool dynamic_colors; /* auto-color from album art */
    int  dynamic_colors_background; /* DYNAMIC_BG_*: which of the pair it is */

    /* Filters applied to cached artwork as the carousel and the database
     * browser read it, one slot each, run in order. A theme-wide property
     * rather than a skin tag, because the carousel is not skinned at all and
     * the browser's thumbnails come from one cache shared by every row. */
    int wps_art_source;  /* WPS_ART_*: album cover, artist portrait, or by
                            where the playlist came from */

    /* Modal dialog chrome (widgets/dialog.h). Applied in settings_apply() via
     * dialog_set_default_style(). The metrics always apply; what the colours do
     * depends on dialog_colors, one of DIALOG_COLORS_*. */
    int dialog_box_border_width;
    int dialog_box_margin;
    /* The drop shadow is chrome, not part of the dialog_colors palette: both
     * of these apply whatever dialog_colors is set to, so a theme can style
     * the shadow without having to take over all nine colours as well. */
    int dialog_box_shadow;          /* offset in px; 0 == no shadow */
    int dialog_box_shadow_color;
    int dialog_btn_border_width;
    int dialog_btn_border_radius;
    int dialog_colors;
    int dialog_box_fg;
    int dialog_box_bg;
    int dialog_box_border;
    int dialog_btn_fg;
    int dialog_btn_bg;
    int dialog_btn_border;
    int dialog_btn_fg_sel;      /* the selected button */
    int dialog_btn_bg_sel;
    int dialog_btn_border_sel;

    /* Corner radius of the progress bar drawn by draw/progress_bar.c. */
    int progress_bar_radius;

    /* screens/covers/album_covers.c settings. What the choice settings'
     * integer values mean is in album_covers.h: enum show_album_name_values,
     * sort_albums_by_values and year_sort_order_values. */
    bool debug_log_tagcache;   /* append tag-database progress to a file */
    bool debug_log_artcache;   /* append art-cache progress to a file */
    int debug_log_expiry;      /* Switch Off After: 1 h, 6 h, 24 h, 7 d, never */
    bool debug_log_playback;   /* a line per track playback gives up on */
    bool debug_log_skin;       /* a line per skin file a theme loads */
    bool debug_log_tasks;      /* background passes started and finished */
    int  album_covers_view_mode;  /* CAROUSEL_VIEW_*: tilted, or flat piles */
    /* Flat view only: how far the two piles are blended toward the background,
     * so the cover in the middle stands out. Per cent; 0 leaves them solid. */
    int  album_covers_pile_fade;
    /* Flat view only: how far below the middle cover the piles sit, in pixels.
     * A cover eases down to it on its way out and back up on its way in. */
    int  album_covers_pile_offset;
    /* The three below shape the tilted view only; flat mode ignores them and
     * the menu hides them. */
    int  album_covers_center_margin;
    int  album_covers_slide_tuck;
    bool album_covers_parallel_slides;
    int  album_covers_reflection;   /* CAROUSEL_REFLECT_*: under the covers */
    int  album_covers_scroll_speed;
    int  album_covers_random_spin;  /* 0..2: covers a held PLAY passes */
    bool album_covers_wheel_glide;  /* a flick of the wheel coasts on */
    int  album_covers_transition_speed;
    int  album_covers_show_album_name;
    int  album_covers_on_select;  /* ON_SELECT_*: browse the album, or play it */
    int  album_covers_sort_albums_by;
    int  album_covers_sort_artists_by; /* SORT_ARTISTS_*: portraits ordering */
    /* The carousel's own Sort Ignoring The/A/An */
    bool album_covers_sort_ignore_articles;
    /* The carousel takes the Music lists' three sort settings instead of its
     * own. See carousel_album_order(). */
    bool album_covers_sort_same_as_music;
    int  album_covers_year_sort_order;
    /* Set once settings_load() has given the carousel's Sort Ignoring
     * The/A/An the Music lists' value */
    bool album_covers_articles_carried;
    int  album_covers_show_year;  /* ALBUM_YEAR_*, as album_show_year */
    int  album_covers_background; /* CAROUSEL_BG_*: the colour it fills with */
    int  album_covers_custom_color; /* ...when that is CAROUSEL_BG_CUSTOM */
    bool album_covers_statusbar;  /* show it, or take the screen and cover it */
    /* CAROUSEL_FILTER_CFG_VALS indices, run in order, on the slides only. */
    int  album_covers_filter[CAROUSEL_FILTER_SLOTS];
    /* A filter chain written out in full, as draw/img_filter.h spells them and
     * as %Cl takes them. Empty means the three slots above decide; anything
     * here overrides all of them. It exists because the slots are a menu
     * device -- a fixed list is what a settings screen can offer -- while a
     * .cfg is written by hand and has no such excuse. */
    char album_covers_filter_chain[CAROUSEL_FILTER_MAX];
    /* Music menu rows the user has turned off: one bit per row of
     * tagnavi.config's root menu, by position, valid only against the row set
     * whose signature is stored beside it. See browser_db.h. */
    int  music_menu_hidden;
    int  music_menu_sig;
    /* Rows hidden from each kind of context menu: a bit per row of the kind's
     * list in screens/context_menu.c, saved by the rows' names. */
#define CONTEXT_MENU_KINDS 8
    uint32_t context_hidden[CONTEXT_MENU_KINDS];
    /* DB_SORT_ALBUMS_*: how the database browser orders its album lists. The
     * year and artist come from the summary index, not the database. Separate
     * from the carousel's own sort, which offers the same choices. */
    int  database_sort_albums_by;
    /* DB_SORT_ARTISTS_*: how the database browser orders its artist lists. */
    int  database_sort_artists_by;
    /* PODCAST_SHOWS_*: how the Podcasts list orders its shows */
    int  podcast_sort_shows_by;
    /* BOOKS_SORT_*: how Audiobooks' and Books' lists order their books */
    int  audiobook_sort_books_by;
    int  book_sort_by;
    /* FLAT_SORT_*: how Documents and Images order their files */
    int  sort_documents;
    int  sort_images;
    /* Per-context overrides of the line above: three bits for each
     * DB_ALBUM_CTX_*, holding DB_SORT_ALBUMS_* + 1, or 0 for "follow
     * database_sort_albums_by". A context is the level an album list hangs
     * under, so Artist and Album Artist can order their albums differently
     * while everything else keeps one answer. See browser_db.h. */
    int  database_album_sort_ctx;
    /* Artists and albums sort past a leading "The ", "A " or "An ", in the
     * database browser and the carousel. See tagcache_sort_name(). */
    bool sort_ignore_articles;
    /* An album's year beside its name in the Music browser's album lists. */
    int  album_show_year;       /* ALBUM_YEAR_* */
    /* Album covers in the database browser (tall rows + the skin's %La tag). On
     * by default; a theme sets it off in its .cfg for the stock/fast list. Off
     * also means faster scrolling (no cover decode). */
    bool db_albumart;
    /* Artist art (a photo in <artist>/folder.jpg) on artist browse rows, same
     * mechanism as db_albumart. On by default. */
    bool db_artistart;
    /* An artist with no photograph shows the artist's latest album cover
     * instead of the placeholder: on their row, in Artist Portraits and as
     * Now Playing's artist art. Off by default. */
    bool db_artist_cover;
    /* The same photographs on the Featured Artists list, apart from the
     * album artists', since few people keep pictures of their guests. Off
     * by default. */
    bool db_featuredart;
    /* Art on the book rows of an audiobook browse, overriding the two above
     * for those lists only -- tall rows are a different bargain over a few
     * dozen books than over a few thousand albums. Off by default. */
    bool db_bookart;
    /* The same for the author rows, apart, since few people keep a photograph
     * of an author. Off by default. */
    bool db_authorart;
    /* The same as db_artist_cover for an audiobook author, with their latest
     * book's cover. Off by default. */
    bool db_author_cover;
    bool db_ebookauthorart;
    /* Show art on the Podcasts lists. On by default: a podcatcher embeds the
     * show's art in every episode. */
    bool db_podcastart;
    /* Covers on the Books lists. Off by default; a theme that draws art in
     * lists turns it on. */
    bool db_ebookart;
    /* Audiobooks kept apart from the music: spoken word out of the Music
     * menu, Album covers, Artist portraits and Random album, and the
     * Audiobooks row put in the main menu. One setting rather than two,
     * because half of the arrangement is no use on its own. Off by default:
     * it changes what a library looks like, and only an owner who has
     * audiobooks wants it. */
    bool segregate_audiobooks;
    /* The same for podcasts, with a Podcasts row of their own. Off, they are
     * music like any other track. */
    bool segregate_podcasts;
    /* Uniform row height when album or artist art is on -- a little above the
     * cover size so the square fits. Ignored when both are off. */
    int  db_art_row_height;
    /* Art cache generation: derive the smaller thumbnails from the largest one
     * instead of decoding the source image once per size. Roughly a third of the
     * work for a slightly softer small thumbnail. Off by default. */
    bool art_cache_fast_build;
    /* Where album art is taken from: enum art_album_source. */
    int  art_cache_album_source;

    int browser_default;        /* Default browser when accessed from WPS */

    /* playlist/playback settings */
    int  repeat_mode; /* 0=off 1=repeat all 2=repeat one 3=shuffle 4=ab */
    int  next_folder; /* move to next folder */
    int  recursive_dir_insert; /* should directories be inserted recursively */
    bool fade_on_stop; /* fade on pause/unpause/stop */
    bool playlist_shuffle;
    bool warnon_erase_dynplaylist; /* warn when erasing dynamic playlist */
    bool keep_current_track_on_replace_playlist;
    bool show_shuffled_adding_options; /* whether to display options for adding shuffled tracks to dynamic playlist */
    int album_art; /* switch off album art display or choose preferred source */
    bool rewind_across_tracks;

    /* playlist viewer settings */
    bool playlist_viewer_icons; /* display icons on viewer */
    bool playlist_viewer_indices; /* display playlist indices on viewer */
    int playlist_viewer_track_display; /* how to display tracks in viewer */

    /* voice UI settings */
    bool talk_menu; /* enable voice UI */
    int talk_voice; /* TALK_VOICE_* */
    int talk_speech_rate; /* synthesised speech, percent of normal */
    int talk_dir; /* voiced directories mode: 0=off 1=number 2=spell */
    bool talk_dir_clip; /* use directory .talk clips */
    int talk_file; /* voice file mode: 0=off, 1=number, 2=spell */
    bool talk_file_clip; /* use file .talk clips */
    bool talk_filetype; /* say file type */
    bool talk_battery_level;
    int talk_track_change; /* ANNOUNCE_* in speech/announce.h */
    bool talk_list_title;  /* say a list's title before its row */
    int  talk_mixer_amp; /* Relative volume of voices, MIX_AMP_MPUTE->MIX_AMP_UNITY */

    /* file browser sorting */
    bool sort_case; /* dir sort order: 0=case insensitive, 1=sensitive */
    int sort_dir;   /* 0=alpha, 1=date (old first), 2=date (new first) */
    int sort_file;  /* 0=alpha, 1=date, 2=date (new first), 3=type */
    int sort_playlists; /* in playlist catalog 0=alpha, 1=date, 2=date (new first) */
    int interpret_numbers; /* true=strnatcmp, false=strcmp */

    /* power settings */
    int poweroff;   /* idle power off timer */
#if BATTERY_CAPACITY_INC > 0
    int battery_capacity; /* in mAh */
#endif
#ifdef HAVE_IDLE_SLEEP
    int sleep_poweroff; /* Turn Off After Sleep: Auto, 2 h ... Never */
#endif
    int usb_charging;
    bool debug_log_battery;     /* the battery log, one line a minute */
    /* device settings */

    int  cursor_style; /* style of the selection cursor */
    int  screen_scroll_step;
    int  show_path_in_browser; /* 0=off, 1=current directory, 2=full path */
    bool offset_out_of_view;
    bool disable_mainmenu_scrolling;
    unsigned char icon_file[MAX_FILENAME+1];
    unsigned char viewers_icon_file[MAX_FILENAME+1];
    unsigned char font_file[MAX_FILENAME+1]; /* last font */
    /* Optional bold companion to font_file -- empty ("") means none is
     * configured, in which case anything that wants a bold look just
     * falls back to FONT_UI (font_file) unchanged. Currently only read by
     * screens/covers/album_covers.c, for the album name; not a general theme
     * concept like font_file, just a per-feature opt-in. */
    unsigned char bold_font_file[MAX_FILENAME+1];
    /* The theme's font for page titles; "-" means none */
    unsigned char heading_font_file[MAX_FILENAME+1];
    /* The theme's font for a second line under a name; "-" means none */
    unsigned char small_font_file[MAX_FILENAME+1];
    int glyphs_to_cache; /* default font allocation size in glyphs */
    /* Core text viewer (viewers/text_viewer). */
    int text_viewer_colour_mode;  /* TV_COLOUR_* */
    int text_viewer_fg;           /* TV_COLOUR_CUSTOM's text, native */
    int text_viewer_bg;           /* and its page */
    int text_viewer_brightness;   /* while reading; 0 is the player's own */
    int text_viewer_backlight;    /* seconds lit while reading; -1 the
                                     player's own timeout, 0 always on */
    bool text_viewer_margin;      /* inset the page by a small border */
    int text_viewer_align;        /* TV_ALIGN_* */
    bool text_viewer_indent;      /* a paragraph's first line indented */
    bool text_viewer_pictures;    /* a book's pictures, each on its own page */
    bool text_viewer_wheel_scrub; /* the wheel moves through the book */
    int text_viewer_orientation;  /* TV_ORIENT_* */
    int text_viewer_line_spacing; /* extra pixels between lines */
    unsigned char text_viewer_font_file[MAX_FILENAME+1]; /* "" = UI font */
    int  text_viewer_footer;  /* TV_FOOTER_*: what the foot of the page shows */
    int text_viewer_read_aloud;   /* TV_READ_* in text_viewer.h */
    /* Synchronised lyrics viewer (apps-ipod/viewers/lyric_viewer). */
    int lyric_colour_mode;        /* as text_viewer_colour_mode */
    unsigned char lyric_font_file[MAX_FILENAME+1]; /* "" = UI font */
    int lyric_line_spacing;       /* extra pixels between rows */
    int lyric_align;              /* 0 left, 1 centre, 2 right */
    int lyric_prev_opacity;       /* per cent, the line above */
    int lyric_next_opacity;       /* per cent, the line below */
    int lyric_anim;               /* 0 off, else the slide in ms */
    bool lyric_highlight;         /* light words as they are sung */
    bool lyric_backlight;         /* hold the backlight on */
    /* Spun (apps-ipod/viewers/playback_viewer). */
    bool spun_artwork;            /* draw sleeves on the cards that have one */
    int  spun_top_count;          /* rows a top-N section shows */
    int  spun_badge_order;        /* how the achievements are sorted */
    int  spun_rank_by;            /* 0 plays, 1 minutes listened */
    unsigned char kbd_file[MAX_FILENAME+1];  /* last keyboard */
    int  backlight_timeout;  /* backlight off timeout:  -1=never,
                                0=always, or time in seconds */
    bool caption_backlight; /* turn on backlight at end and start of track */
    bool bl_filter_first_keypress;   /* filter first keypress when dark? */
    int backlight_timeout_plugged;
    bool bl_selective_actions; /* backlight disable on some actions */
    int  bl_selective_actions_mask;/* mask of actions that will not enable backlight */
    int backlight_on_button_hold; /* what to do with backlight when hold
                                     switch is on */
    int lcd_sleep_after_backlight_off; /* when to put lcd to sleep after backlight
                                          has turned off:  -1=never, 0=always,
                                          or time in seconds */

#if defined(HAVE_BACKLIGHT_FADING_INT_SETTING)
    int backlight_fade_in;  /* backlight fade in timing: 0..3 */
    int backlight_fade_out; /* backlight fade in timing: 0..7 */
#endif
    int brightness;
#ifdef HAVE_LCD_CONTRAST
    int contrast;
#endif



    bool iap_enabled; /* answer iAP accessories, serial and USB */
    int iap_browse_size; /* 0=off, else index into 5000,10000,20000,40000 */
    int car_artwork;     /* CAR_ARTWORK_*: the art an iAP2 car is sent */
    int iap2_mode;       /* 0 off, 1 auto, 2 on: answering iAP2 over USB */
    int iap_identity;    /* USB_IDENTITY_*: the model accessories are told */
    int serial_bitrate; /* 0=auto 1=9600 2=19200 3=38400 4=57600 */
    bool accessory_supply; /* 0=off 1=on, accessory power supply for iPod */
#ifdef HAVE_CODEC_SUPPLY_LEVEL
    bool codec_supply_full; /* codec at 3.0V rather than 2.5V */
#endif
#ifdef HAVE_WM8758
    int codec_reference;    /* 0 VMID on the low-power divider, 1 normal */
#endif
#ifdef HAVE_CS42L55
    int hp_amp_supply;      /* 0 class H adaptive, 1 the full rail */
#endif
    bool lineout_active;
#ifdef HAVE_COMPOSITE_VIDEO_OUT
    int tv_out_size;      /* 0 the LCD pixel for pixel, 1 doubled */
#ifdef HAVE_VIDEOOUT_STANDARD
    int tv_standard;      /* 0 PAL, 1 NTSC */
#endif
#endif
#ifdef HAVE_MIKEY_REMOTE
    bool remote_track_skip; /* inline earphone remote: count centre clicks */
#endif

    bool prevent_skip;


    /* If values are just added to the end, no need to bump plugin API
       version. */
    /* new stuff to be added at the end */

    bool usb_hid;
    int usb_keypad_mode;
#ifdef HAVE_USB_HOST_AUDIO
    int usb_dac_output;         /* 0 off, 1 auto */
#endif

#ifdef USB_ENABLE_AUDIO
    int usb_audio;
#endif
#ifdef HAVE_USBSTACK
    bool debug_log_usb;         /* keep the USB log's file current */
#endif

    unsigned char ui_vp_config[64]; /* viewport string for the lists */

    struct compressor_settings compressor_settings;
    int compressor_strength;    /* COMPRESSOR_*, which sets the six above */

    int sleeptimer_duration; /* In minutes; 0=off */
    bool sleeptimer_on_startup;
    bool keypress_restarts_sleeptimer;

    bool show_shutdown_message; /* toggle whether display lights up and displays message
                                when shutting down */

    /* hotkey and WPS context menu assignments - several hotkey_action values
       (see context_menu.h) packed into one int with the HK_CTX_* macros.
       Item 0 is the hotkey button; for context_wps items 1..4 are the
       configurable rows at the bottom of the WPS context menu. */
    int context_wps;
    int hotkey_tree;

    /* When resuming playback (after a stop), rewind this number of seconds */
    int resume_rewind;





    bool keyclick_hardware; /* hardware piezo keyclick */

    char start_directory[MAX_PATHNAME+1];
    /* The theme option Theme Toggle changes, as "key:path" of its
       .preferences file; empty for none */
    char theme_toggle[THEME_OPTION_KEY_MAX + 1 + MAX_PATHNAME + 1];
    /* Has the root been customized from the .cfg file? false = no, true = loaded from cfg */
    bool root_menu_customized;
    /* The same, for each of the two reorderable menus */
    bool settings_menu_order_customized;
    bool wps_context_menu_order_customized;
    bool shortcuts_replaces_qs;
    bool remember_list_positions;   /* lists and menus open where left */
    bool menu_returns_to_top;       /* Menu lands on the main menu's top */

    int play_frequency; /* core audio output frequency selection */
    int volume_limit; /* maximum volume limit */

    int volume_adjust_mode;
    int volume_adjust_norm_steps;

    int surround_enabled;
    int surround_balance;
    int surround_fx1;
    int surround_fx2;
    bool surround_method2;
    int surround_mix;

    int room;                   /* ROOM_OFF.. ROOM_LARGE */
    int room_level;             /* percent */
    bool room_tail;
    int room_reflections;       /* ROOM_REFLECT_* */
    bool vinyl;
    int vinyl_noise;            /* VINYL_NOISE_* */
    bool vinyl_wow;
    bool loudness;              /* Loudness Compensation */
    int loudness_reference;     /* volume, dB */
    /* The sound profile last loaded or saved, its name without ".cfg" */
    char sound_profile[MAX_FILENAME+1];
    /* Which sound settings reach each external output: OUTPUT_SOUND_* */
#ifdef HAVE_OUTPUT_SOUND_DAC
    int usb_dac_sound;
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
    int dock_sound;
#endif

    int pbe;
    int pbe_precut;

    int afr_enabled;

    int usb_mode;
    int playback_log; /* 0=off, 1=generic (ROCKBOX_DIR/playback.log),
                         2=Audioscrobbler (/.scrobbler.log) */

    /* One flag per menu of the m6 order tables: true when its cfg line was
       loaded. Appended here, never reordered: config.cfg names each line. */
    bool menu_order_settings_album_covers_filter_menu_customized;
    bool menu_order_settings_album_covers_menu_customized;
    bool menu_order_settings_album_covers_sort_menu_customized;
    bool menu_order_settings_art_cache_menu_customized;
    bool menu_order_settings_carousel_appearance_link_customized;
    bool menu_order_settings_carousel_appearance_menu_customized;
    bool menu_order_settings_backlight_menu_customized;
    bool menu_order_settings_peak_meter_menu_customized;
    bool menu_order_settings_scroll_settings_menu_customized;
    bool menu_order_settings_sel_backlight_customized;
    bool menu_order_settings_equalizer_menu_customized;
    bool menu_order_settings_accessories_menu_customized;
    bool menu_order_settings_album_sort_menu_customized;
    bool menu_order_settings_autoresume_menu_customized;
    bool menu_order_settings_car_adapter_mode_menu_customized;
    bool menu_order_settings_debug_logs_menu_customized;
    bool menu_order_settings_extra_rows_menu_customized;
    bool menu_order_settings_file_menu_customized;
    bool menu_order_settings_file_sort_menu_customized;
    bool menu_order_settings_keyclick_menu_customized;
    bool menu_order_settings_language_menu_customized;
    bool menu_order_settings_library_menu_customized;
    bool menu_order_settings_limits_menu_customized;
    bool menu_order_settings_liner_notes_menu_customized;
    bool menu_order_settings_maintenance_menu_customized;
    bool menu_order_settings_music_menu_customized;
    bool menu_order_settings_music_sort_menu_customized;
    bool menu_order_settings_playlist_engine_menu_customized;
    bool menu_order_settings_power_menu_customized;
    bool menu_order_settings_search_menu_customized;
    bool menu_order_settings_sleep_timer_menu_customized;
    bool menu_order_settings_startup_shutdown_menu_customized;
    bool menu_order_settings_storage_menu_customized;
    bool menu_order_settings_system_menu_customized;
    bool menu_order_settings_tagcache_menu_customized;
    bool menu_order_settings_tv_out_menu_customized;
    bool menu_order_settings_usb_dac_menu_customized;
    bool menu_order_settings_usb_menu_customized;
    bool menu_order_settings_viewers_menu_customized;
    bool menu_order_settings_voice_settings_menu_customized;
    bool menu_order_settings_wps_appearance_link_customized;
    bool menu_order_settings_wps_appearance_menu_customized;
    bool menu_order_settings_wps_settings_customized;
    bool menu_order_settings_lyric_viewer_menu_customized;
    bool menu_order_settings_manage_settings_customized;
    bool menu_order_settings_crossfade_settings_menu_customized;
    bool menu_order_settings_ff_rewind_settings_menu_customized;
    bool menu_order_settings_playback_settings_customized;
    bool menu_order_settings_replaygain_settings_menu_customized;
    bool menu_order_settings_unplug_menu_customized;
    bool menu_order_settings_currentplaylist_settings_menu_customized;
    bool menu_order_settings_playlist_options_customized;
    bool menu_order_settings_playlist_settings_customized;
    bool menu_order_settings_viewer_settings_menu_customized;
    bool menu_order_settings_lib_menu_customized;
    bool menu_order_settings_compressor_menu_customized;
    bool menu_order_settings_crossfeed_menu_customized;
    bool menu_order_settings_dock_sound_menu_customized;
    bool menu_order_settings_edit_dock_menu_customized;
    bool menu_order_settings_edit_usb_dac_menu_customized;
    bool menu_order_settings_effects_menu_customized;
    bool menu_order_settings_output_quality_menu_customized;
    bool menu_order_settings_outputs_menu_customized;
    bool menu_order_settings_room_menu_customized;
    bool menu_order_settings_sound_settings_customized;
    bool menu_order_settings_spatial_menu_customized;
    bool menu_order_settings_surround_menu_customized;
    bool menu_order_settings_usb_dac_sound_menu_customized;
    bool menu_order_settings_spun_menu_customized;
    bool menu_order_settings_text_viewer_menu_customized;
    bool menu_order_settings_activity_indicators_menu_customized;
    bool menu_order_settings_appearance_menu_customized;
    bool menu_order_settings_art_rows_menu_customized;
    bool menu_order_settings_colours_menu_customized;
    bool menu_order_settings_context_menus_menu_customized;
    bool menu_order_settings_dialog_settings_customized;
    bool menu_order_settings_elements_menu_customized;
    bool menu_order_settings_lss_settings_customized;
    bool menu_order_settings_menus_menu_customized;
    bool menu_order_settings_music_appearance_menu_customized;
    bool menu_order_settings_scrollbar_menu_customized;
    bool menu_order_settings_skins_menu_customized;
    bool menu_order_settings_time_menu_customized;
    bool menu_order_context_wps_playlist_menu_customized;
    bool menu_order_context_queue_menu_customized;
    bool menu_order_context_browser_playlist_menu_customized;
    bool menu_order_context_cat_playlist_menu_customized;
    bool menu_order_context_book_cat_menu_customized;
    bool menu_order_context_set_as_dir_menu_customized;
    bool menu_order_context_more_menu_customized;
    bool menu_order_context_manage_menu_customized;
    bool menu_order_context_wps_more_menu_customized;
    bool menu_order_context_browser_context_menu_customized;
    bool menu_order_context_now_playing_rows_customized;
    bool menu_order_context_track_rows_customized;
    bool menu_order_context_album_rows_customized;
    bool menu_order_context_artist_rows_customized;
    bool menu_order_context_folder_rows_customized;
    bool menu_order_context_audiobook_rows_customized;
    bool menu_order_context_podcast_rows_customized;
    bool menu_order_context_book_rows_customized;
    /* The m8 hide/order lines: one stored flag per new cfg line, appended
     * here in the order settings_list.c registers them. */
    bool settings_hidden_rows_customized;
    bool music_menu_order_customized;
    bool menu_hidden_context_wps_playlist_menu_customized;
    bool menu_hidden_context_queue_menu_customized;
    bool menu_hidden_context_browser_playlist_menu_customized;
    bool menu_hidden_context_cat_playlist_menu_customized;
    bool menu_hidden_context_book_cat_menu_customized;
    bool menu_hidden_context_set_as_dir_menu_customized;
    bool menu_hidden_context_more_menu_customized;
    bool menu_hidden_context_manage_menu_customized;
    bool menu_hidden_context_wps_more_menu_customized;
    bool menu_hidden_context_browser_context_menu_customized;
    /* m9: the Edit Context Menus picker's own order, appended last. */
    bool menu_order_settings_edit_context_menus_menu_customized;
};

/* global settings */
extern struct user_settings global_settings;
/* global status */
extern struct system_status global_status;

#endif /* __SETTINGS_H__ */
