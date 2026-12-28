/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The tag table: one row per setting worth finding, saying what it is about
 * and whether it is advanced. See settings_tags.h for what the two kinds of
 * tag mean.
 *
 * The table is keyed by cfg name, so it is a table of contents for
 * settings_list.c rather than an edit to it. A key naming no setting is a
 * fault; settings_tags_validate() is what finds one, since the compiler
 * cannot.
 *
 * Untagged settings are fine. Those with no menu entry at all (remembered
 * state -- the quickscreen slots, the root menu order, the start directory)
 * are deliberately absent: search skips anything with no name to show, so a
 * row for one would never be reached.
 *
 * Parts, in order:
 *   - the topic names
 *   - the table
 *   - resolving a setting to its row
 *   - the interface
 ****************************************************************************/

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "logf.h"
#include "string-extra.h"
#include "lang.h"
#include "settings.h"
#include "settings_list.h"
#include "settings_tags.h"
#include "system/text_match.h"

/* ---- the topic names ---------------------------------------------------- */

/* What a topic is called when it is searched for. Ordered by tag value so the
 * lookup can be a plain scan. */
static const struct {
    uint16_t tag;
    const char *name;
} topic_names[] = {
    { TAG_SOUND,       "sound"      },
    { TAG_PLAYBACK,    "playback"   },
    { TAG_PLAYLIST,    "playlist"   },
    { TAG_LIBRARY,     "library"    },
    { TAG_DATABASE,    "database"   },
    { TAG_ARTWORK,     "artwork"    },
    { TAG_APPEARANCE,  "appearance" },
    { TAG_SCROLLING,   "scrolling"  },
    { TAG_THEMEAUTHOR, "theme"      },
    { TAG_BATTERY,     "battery"    },
    { TAG_SYSTEM,      "system"     },
    { TAG_USB,         "usb"        },
    { TAG_VOICE,       "voice"      },
};

/* ---- the table ---------------------------------------------------------- */

struct tag_row {
    const char *cfg_name;
    uint16_t    tags;
    const char *words;   /* extra search terms, space separated; NULL if none */
};

/* Words earn their place only where the name and the topics do not already
 * reach them: an abbreviation, the other spelling of a pair, a misspelling
 * that actually happens, or the symptom someone would search for rather than
 * the setting that fixes it. */
static const struct tag_row tag_rows[] = {

/* --- sound ------------------------------------------------------------- */
{ "volume",              TAG_SOUND,                              NULL },
{ "volume limit",        TAG_SOUND,                              "maximum loud" },
{ "bass",                TAG_SOUND,                              "base low end" },
{ "bass cutoff",         TAG_ADVANCED|TAG_SOUND,                 "base corner frequency" },
{ "treble",              TAG_SOUND,                              "high" },
{ "treble cutoff",       TAG_ADVANCED|TAG_SOUND,                 "corner frequency" },
{ "loudness",            TAG_SOUND,                              "bass quiet low volume contour" },
{ "loudness reference",  TAG_SOUND,                              "loudness bass volume" },
{ "balance",             TAG_SOUND,                              "left right" },
{ "channels",            TAG_SOUND,                              "mono stereo karaoke swap configuration" },
{ "stereo_width",        TAG_SOUND,                              "stereo width" },
{ "volume fade",         TAG_SOUND|TAG_PLAYBACK,                 "fade stop pause" },
{ "dithering enabled",   TAG_ADVANCED|TAG_SOUND,                 "dither noise" },
#ifdef HAVE_CODEC_SUPPLY_LEVEL
{ "codec supply full",   TAG_ADVANCED|TAG_SOUND,                 "voltage noise headroom" },
#endif
#ifdef HAVE_WM8758
{ "codec reference",     TAG_ADVANCED|TAG_SOUND,                 "vmid noise hiss" },
#endif
#ifdef HAVE_CS42L55
{ "headphone amp supply", TAG_ADVANCED|TAG_SOUND|TAG_BATTERY,    "class h rail distortion" },
#endif
#ifdef AUDIOHW_HAVE_SHORT_ROLL_OFF
{ "roll_off",            TAG_ADVANCED|TAG_SOUND,                 "dac filter ringing" },
#endif
#ifdef HAVE_EROS_QN_CODEC
{ "headphone lineout select", TAG_ADVANCED|TAG_SOUND,            "line out jack socket" },
#endif
{ "afr enabled",         TAG_SOUND,                              "auditory fatigue harsh listening" },
#ifdef HAVE_OUTPUT_SOUND_DAC
{ "usb dac sound",      TAG_SOUND|TAG_USB,                      "usb dac output eq equalizer flat" },
#endif
#ifdef HAVE_OUTPUT_SOUND_DOCK
{ "dock and car sound",  TAG_SOUND|TAG_USB,                      "dock car amplifier receiver output eq equalizer flat" },
#endif
#ifdef HAVE_OUTPUT_SOUND_BLUETOOTH
{ "bluetooth sound",     TAG_SOUND,                              "bluetooth headphones speaker output eq equalizer flat" },
#endif
{ "volume adjustment mode",     TAG_ADVANCED|TAG_SOUND|TAG_SYSTEM, "perceptual steps" },
{ "perceptual volume step count", TAG_ADVANCED|TAG_SOUND|TAG_SYSTEM, "steps" },

/* crossfeed: the first row turns it on, the rest shape it */
{ "crossfeed",               TAG_SOUND,                          "headphone meier virtual speakers spatial hrtf" },
{ "crossfeed angle",         TAG_SOUND,                          "crossfeed virtual speakers" },
{ "crossfeed direct gain",   TAG_ADVANCED|TAG_SOUND,             "crossfeed" },
{ "crossfeed cross gain",    TAG_ADVANCED|TAG_SOUND,             "crossfeed" },
{ "crossfeed hf attenuation",TAG_ADVANCED|TAG_SOUND,             "crossfeed" },
{ "crossfeed hf cutoff",     TAG_ADVANCED|TAG_SOUND,             "crossfeed" },

/* room: the first row turns it on */
{ "room",                TAG_SOUND,                              "spatial reverb reflections speakers front" },
{ "room level",          TAG_SOUND,                              "room reflections" },
{ "room tail",           TAG_SOUND|TAG_BATTERY,                  "room reverb echo decay" },
{ "room reflections",    TAG_ADVANCED|TAG_SOUND|TAG_BATTERY,     "room cpu" },
{ "vinyl",               TAG_SOUND,                              "record turntable lp analogue crackle" },
{ "vinyl noise",         TAG_SOUND,                              "vinyl record crackle hiss surface" },
{ "vinyl wow",           TAG_SOUND,                              "vinyl record turntable pitch flutter" },
{ "hearing correction",  TAG_SOUND,                              "hearing test ear ears loss boost audiogram" },
{ "valve amp",           TAG_SOUND,                              "valve tube amplifier warm warmth harmonic distortion" },
{ "valve sag",           TAG_SOUND,                              "valve tube amplifier power supply dynamics" },
{ "valve drive",         TAG_SOUND,                              "valve tube amplifier volume overdrive" },

/* equalizer. The per-band filters carry no lang_id, so they are not here:
 * search would have no name to show for them. */
{ "eq enabled",          TAG_SOUND,                              "eq equalizer equaliser" },
{ "eq precut",           TAG_ADVANCED|TAG_SOUND,                 "eq equalizer headroom clipping" },
{ "eq auto headroom",    TAG_ADVANCED|TAG_SOUND,                 "eq equalizer precut clipping" },
{ "eq correction overflow", TAG_ADVANCED|TAG_SOUND,              "headphone correction autoeq bands battery" },
{ "eq fewer filters",    TAG_ADVANCED|TAG_SOUND,                 "eq equalizer bands fit cpu battery" },
{ "eq light rounding",   TAG_ADVANCED|TAG_SOUND,                 "eq equalizer cpu battery precision" },

/* haas surround */
{ "surround enabled",    TAG_SOUND,                              "haas surround" },
{ "surround balance",    TAG_ADVANCED|TAG_SOUND,                 "haas surround" },
{ "surround_fx1",        TAG_ADVANCED|TAG_SOUND,                 "haas surround band fx1" },
{ "surround_fx2",        TAG_ADVANCED|TAG_SOUND,                 "haas surround band fx2" },
{ "side only",           TAG_ADVANCED|TAG_SOUND,                 "haas surround" },
{ "surround mix",        TAG_SOUND,                              "haas surround dry wet mix" },

/* perceptual bass enhancement */
{ "pbe",                 TAG_SOUND,                              "perceptual bass base" },
{ "pbe precut",          TAG_ADVANCED|TAG_SOUND,                 "perceptual bass clipping" },

/* compressor: the strength turns it on and sets the rest */
{ "compressor",              TAG_SOUND,                          "compressor dynamic range quiet loud night light medium strong" },
{ "compressor threshold",    TAG_ADVANCED|TAG_SOUND,                          "compressor dynamic range" },
{ "compressor makeup gain",  TAG_ADVANCED|TAG_SOUND,             "compressor" },
{ "compressor ratio",        TAG_ADVANCED|TAG_SOUND,             "compressor limit" },
{ "compressor knee",         TAG_ADVANCED|TAG_SOUND,             "compressor" },
{ "compressor attack time",  TAG_ADVANCED|TAG_SOUND,             "compressor" },
{ "compressor release time", TAG_ADVANCED|TAG_SOUND,             "compressor" },

/* replaygain */
{ "replaygain type",     TAG_SOUND|TAG_PLAYBACK,                 "replaygain loudness level" },
{ "replaygain noclip",   TAG_ADVANCED|TAG_SOUND|TAG_PLAYBACK,    "replaygain clipping" },
{ "replaygain preamp",   TAG_ADVANCED|TAG_SOUND|TAG_PLAYBACK,    "replaygain" },

/* --- playback ------------------------------------------------------------ */
{ "shuffle",             TAG_PLAYBACK,                           "random" },
{ "repeat",              TAG_PLAYBACK,                           NULL },
{ "play selected",       TAG_PLAYBACK,                           NULL },
{ "single mode",         TAG_PLAYBACK,                           "stop after" },
{ "party mode",          TAG_PLAYBACK,                           "queue" },
{ "cuesheet support",    TAG_ADVANCED|TAG_PLAYBACK,                           "cue sheet" },
{ "chapter marks",       TAG_ADVANCED|TAG_PLAYBACK,        "chapter audiobook book m4b m4a ogg opus" },
{ "folder navigation",   TAG_PLAYBACK,                           "auto change directory next folder random constrain start" },
{ "skip length",         TAG_ADVANCED|TAG_PLAYBACK,                           "podcast jump" },
{ "spoken word skip length", TAG_ADVANCED|TAG_PLAYBACK,                       "audiobook podcast jump" },
{ "spoken word speed",   TAG_PLAYBACK,                                        "audiobook podcast faster slower tempo" },
{ "prevent track skip",  TAG_ADVANCED|TAG_PLAYBACK,              "lock kiosk" },
{ "rewind across tracks",TAG_ADVANCED|TAG_PLAYBACK,              "rewind previous" },
{ "resume rewind",       TAG_ADVANCED|TAG_PLAYBACK,              "rewind before resume" },
{ "rewind duration on pause", TAG_ADVANCED|TAG_PLAYBACK,         "rewind unpause" },
{ "spoken word resume rewind", TAG_ADVANCED|TAG_PLAYBACK,        "audiobook podcast rewind before resume" },
{ "spoken word rewind on pause", TAG_ADVANCED|TAG_PLAYBACK,      "audiobook podcast rewind unpause" },
{ "antiskip",            TAG_ADVANCED|TAG_PLAYBACK,              "stutter skipping buffer" },
{ "beep",                TAG_ADVANCED|TAG_PLAYBACK,              "skip beep" },
{ "playback frequency",  TAG_ADVANCED|TAG_PLAYBACK|TAG_SYSTEM,   "sample rate hz" },
{ "play log",            TAG_ADVANCED|TAG_PLAYBACK,              "scrobble last.fm logging" },
{ "scan min step",       TAG_ADVANCED|TAG_PLAYBACK,              "fast forward rewind seek" },
{ "seek acceleration",   TAG_ADVANCED|TAG_PLAYBACK,              "fast forward rewind" },
{ "pause on headphone unplug", TAG_PLAYBACK,                     "headphone unplug" },
{ "disable autoresume if phones not present", TAG_ADVANCED|TAG_PLAYBACK, "headphone resume" },
{ "album art",           TAG_ADVANCED|TAG_PLAYBACK|TAG_ARTWORK|TAG_APPEARANCE, "cover art artwork" },

/* crossfade: the first row turns it on, the rest shape it */
{ "crossfade",                     TAG_PLAYBACK,                 "overlap gapless" },
{ "crossfade fade in delay",       TAG_ADVANCED|TAG_PLAYBACK,    "crossfade" },
{ "crossfade fade in duration",    TAG_ADVANCED|TAG_PLAYBACK,    "crossfade" },
{ "crossfade fade out delay",      TAG_ADVANCED|TAG_PLAYBACK,    "crossfade" },
{ "crossfade fade out duration",   TAG_ADVANCED|TAG_PLAYBACK,    "crossfade" },
{ "crossfade fade out mode",       TAG_ADVANCED|TAG_PLAYBACK,    "crossfade mix" },

/* automatic resume */
{ "autoresume enable",    TAG_PLAYBACK,                          "resume position" },
{ "autoresume next track",TAG_ADVANCED|TAG_PLAYBACK,             "resume" },

/* --- playlists ----------------------------------------------------------- */
{ "sort playlists",      TAG_PLAYLIST|TAG_LIBRARY,               NULL },
{ "recursive directory insert", TAG_PLAYLIST,                    "subfolder insert" },
{ "on repeat",           TAG_PLAYLIST|TAG_LIBRARY,               "most played week month rolling" },
{ "on repeat length",    TAG_ADVANCED|TAG_PLAYLIST,              "tracks how many most played" },
{ "decade genre playlist", TAG_PLAYLIST|TAG_LIBRARY,            "decade genre year random varied repeatable weekly" },
{ "decade genre length", TAG_ADVANCED|TAG_PLAYLIST,              "tracks how many decade genre year" },
{ "station memory",      TAG_PLAYLIST|TAG_LIBRARY,               "radio station repeat fresh played week" },
{ "warn when erasing dynamic playlist", TAG_PLAYLIST,            "warn erase" },
{ "keep current track when replacing playlist", TAG_ADVANCED|TAG_PLAYLIST, NULL },
{ "show shuffled adding options", TAG_ADVANCED|TAG_PLAYLIST,     "shuffle add" },
{ "max files in playlist", TAG_ADVANCED|TAG_PLAYLIST|TAG_SYSTEM, "limit maximum size" },
{ "playlist viewer icons",   TAG_PLAYLIST|TAG_APPEARANCE,        "playlist viewer" },
{ "playlist viewer indices", TAG_PLAYLIST|TAG_APPEARANCE,        "playlist viewer numbers" },
{ "playlist viewer track display", TAG_PLAYLIST|TAG_APPEARANCE,  "playlist viewer" },

/* --- files and the browser ----------------------------------------------- */
{ "sort case",           TAG_ADVANCED|TAG_LIBRARY,               "sorting uppercase" },
{ "sort dirs",           TAG_LIBRARY,                            "sorting directories folders" },
{ "book sort by",        TAG_ADVANCED|TAG_LIBRARY,               "sorting books ebooks order author title" },
{ "sort documents",      TAG_ADVANCED|TAG_LIBRARY,               "sorting documents books order date newest" },
{ "sort images",         TAG_ADVANCED|TAG_LIBRARY,               "sorting images pictures order date newest" },
{ "sort files",          TAG_LIBRARY,                            "sorting" },
{ "sort interpret number", TAG_ADVANCED|TAG_LIBRARY,             "sorting numbers" },
{ "show files",          TAG_LIBRARY,                            "filter hide" },
{ "show filename exts",  TAG_LIBRARY,                            "extension" },
{ "follow playlist",     TAG_LIBRARY,                            NULL },
{ "show path in browser",TAG_LIBRARY|TAG_APPEARANCE,             "path title" },
{ "hotkey tree",         TAG_ADVANCED|TAG_LIBRARY,               "hotkey button" },
{ "max files in dir",    TAG_ADVANCED|TAG_LIBRARY|TAG_SYSTEM,    "limit maximum entries" },
{ "dircache",            TAG_ADVANCED|TAG_LIBRARY|TAG_SYSTEM,    "directory cache speed" },

/* --- the database -------------------------------------------------------- */
{ "tagcache_scan_on_startup",  TAG_ADVANCED|TAG_LIBRARY|TAG_DATABASE,         "database scan boot" },
{ "tagcache_scan_on_eject",    TAG_ADVANCED|TAG_LIBRARY|TAG_DATABASE,         "database scan usb eject" },
{ "database scan paths",       TAG_ADVANCED|TAG_LIBRARY|TAG_DATABASE, "directories folders" },
{ "year from folder",          TAG_ADVANCED|TAG_LIBRARY|TAG_DATABASE, "album release date folders" },
{ "skip ipod games",           TAG_ADVANCED|TAG_LIBRARY|TAG_DATABASE, "itunes click wheel game sounds ipod_control games_ro" },
{ "database sort albums by",   TAG_LIBRARY,                      "sorting albums year artist" },
{ "database sort artists by",  TAG_LIBRARY,                      "sorting artists most played" },
{ "audiobook sort books by", TAG_ADVANCED|TAG_LIBRARY,           "sorting audiobooks books order author title" },
{ "podcast sort shows by",  TAG_ADVANCED|TAG_LIBRARY,            "sorting podcasts shows newest episode latest" },
{ "podcast sort episodes by", TAG_ADVANCED|TAG_LIBRARY,          "sorting podcasts episodes oldest newest first order" },
{ "sort ignoring articles",    TAG_LIBRARY,                      "sorting ignore the a an artists albums" },
{ "album show year",           TAG_LIBRARY,                      "albums release date" },
{ "show all tracks row",       TAG_LIBRARY,                      "extra rows hide all tracks list top" },
{ "show random row",           TAG_LIBRARY,                      "extra rows hide random list top" },
{ "show shuffle albums row",   TAG_LIBRARY,                      "extra rows hide shuffle albums list top" },
{ "playlist engine",           TAG_LIBRARY|TAG_PLAYLIST,         "similar genius sound analysis mix" },
{ "track playlist",            TAG_ADVANCED|TAG_LIBRARY|TAG_PLAYLIST, "similar random varied repeatable" },
{ "analysis depth",            TAG_ADVANCED|TAG_LIBRARY|TAG_PLAYLIST, "scan speed accuracy quick thorough" },
{ "mood playlist",             TAG_ADVANCED|TAG_LIBRARY|TAG_PLAYLIST, "mood journey random varied repeatable" },
{ "generated playlist length", TAG_LIBRARY|TAG_PLAYLIST,         "tracks how many size mood similar" },
{ "mix starts with selected",  TAG_LIBRARY|TAG_PLAYLIST,         "similar wind down first seed" },
{ "continue playing",          TAG_LIBRARY|TAG_PLAYLIST,         "keep going endless extend never stop" },
{ "debug log tagcache",        TAG_ADVANCED|TAG_LIBRARY|TAG_DATABASE|TAG_SYSTEM, "log debug scan" },
{ "search max rows",     TAG_ADVANCED|TAG_LIBRARY,               "search find results" },
{ "search min letters",  TAG_ADVANCED|TAG_LIBRARY,               "search find letters" },
{ "search restrict letters", TAG_ADVANCED|TAG_LIBRARY,           "search find letters wheel skip only matching" },
{ "search order",        TAG_ADVANCED|TAG_LIBRARY,               "search find order music" },
{ "search order audiobooks", TAG_ADVANCED|TAG_LIBRARY,           "search find order audiobook chapters authors" },
{ "search order podcasts", TAG_ADVANCED|TAG_LIBRARY,             "search find order podcast episodes shows" },
{ "search order books",  TAG_ADVANCED|TAG_LIBRARY,               "search find order ebook titles authors" },
{ "featured artists",    TAG_LIBRARY,                            "guest feat credits" },
{ "split album artists", TAG_LIBRARY,                            "album artist joint duet collaboration portraits" },
{ "liner notes",         TAG_LIBRARY,                            "bio biography notes markdown people" },
{ "liner notes colours", TAG_LIBRARY|TAG_APPEARANCE,             "notes page colour color tint art" },
{ "liner notes text colour", TAG_LIBRARY|TAG_APPEARANCE,         "notes custom colour color white black" },
{ "liner notes link colour", TAG_LIBRARY|TAG_APPEARANCE,         "notes custom colour color highlight accent" },
{ "liner notes page colour", TAG_LIBRARY|TAG_APPEARANCE,         "notes custom colour color background" },
{ "liner notes dim colour", TAG_LIBRARY|TAG_APPEARANCE,          "notes custom colour color dimmed grey" },
{ "liner notes heading colour", TAG_LIBRARY|TAG_APPEARANCE,      "notes custom colour color headings titles" },
{ "liner notes pull line colour", TAG_LIBRARY|TAG_APPEARANCE,    "notes custom colour color quote rule" },
{ "liner notes banners", TAG_LIBRARY|TAG_APPEARANCE,             "notes page picture banner image" },
{ "liner notes progress line", TAG_LIBRARY|TAG_APPEARANCE,       "notes page progress bar playing position" },
{ "liner notes subheadings", TAG_LIBRARY|TAG_APPEARANCE,         "notes headings bold underline" },
{ "liner notes open at",  TAG_LIBRARY|TAG_PLAYBACK,               "notes now playing track album page land" },
{ "liner notes when playing", TAG_LIBRARY|TAG_PLAYBACK,           "notes play stay page now playing" },
{ "liner notes lyrics",   TAG_LIBRARY|TAG_PLAYBACK,               "notes lyrics words song page viewer" },
{ "liner notes track list lyrics", TAG_LIBRARY,                    "notes lyrics tracks list links lrc" },
{ "trim titles",         TAG_LIBRARY|TAG_APPEARANCE,             "tidy shorten feat remaster version" },
{ "segregate audiobooks", TAG_LIBRARY,                           "audiobook books spoken word" },
{ "segregate podcasts",  TAG_LIBRARY,                            "podcast show episode spoken word" },

/* --- artwork ------------------------------------------------------------- */
{ "art cache album source", TAG_ARTWORK,                         "thumbnail cache embedded cover folder" },
{ "art cache fast build",TAG_ADVANCED|TAG_ARTWORK,               "thumbnail cache" },
{ "debug log artcache",  TAG_ADVANCED|TAG_ARTWORK|TAG_SYSTEM,    "log debug thumbnail cover" },
{ "database album art",  TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows cover thumbnail" },
{ "database artist art", TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows photo thumbnail" },
{ "database artist cover", TAG_ADVANCED|TAG_ARTWORK|TAG_LIBRARY, "art rows portraits now playing photo album cover missing placeholder" },
{ "database featured artist art", TAG_ADVANCED|TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows featured guest photo thumbnail" },
{ "database audiobook art", TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows book cover thumbnail" },
{ "database author art", TAG_ADVANCED|TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows audiobook author photo thumbnail" },
{ "database author cover", TAG_ADVANCED|TAG_ARTWORK|TAG_LIBRARY, "art rows audiobook author photo book cover missing placeholder" },
{ "database book art", TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows ebook book cover thumbnail reading" },
{ "database video art", TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows video poster movie film tv show thumbnail" },
{ "database podcast art", TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows podcast show cover thumbnail" },
{ "database book author art", TAG_ADVANCED|TAG_ARTWORK|TAG_APPEARANCE|TAG_LIBRARY, "art rows ebook book author photo thumbnail reading" },
{ "database art row height", TAG_ADVANCED|TAG_ARTWORK|TAG_THEMEAUTHOR, "art rows" },
{ "wps art source",      TAG_ARTWORK|TAG_APPEARANCE,             "cover art artist photo" },
{ "dynamic colors",      TAG_APPEARANCE|TAG_ARTWORK,             "dynamic colours album" },
{ "dynamic colors background", TAG_APPEARANCE|TAG_ARTWORK,       "dynamic colours light dark" },

/* --- the carousel -------------------------------------------------------- */
{ "album covers on select",       TAG_LIBRARY|TAG_APPEARANCE,    "carousel cover flow" },
{ "album covers show album name", TAG_LIBRARY|TAG_APPEARANCE,    "carousel caption" },
{ "album covers show year",       TAG_LIBRARY|TAG_APPEARANCE,    "carousel caption" },
{ "album covers background",      TAG_APPEARANCE,                "carousel" },
{ "album covers statusbar",       TAG_APPEARANCE,                "carousel status bar" },
{ "album covers sort albums by",  TAG_LIBRARY,                   "carousel sorting year artist" },
{ "album covers sort artists by", TAG_LIBRARY,                   "carousel sorting" },
{ "album covers sort ignoring articles", TAG_LIBRARY,            "carousel sorting ignore the a an" },
{ "album covers sort same as music", TAG_LIBRARY,                "carousel sorting music" },
{ "album covers view mode",       TAG_APPEARANCE,                "carousel 3d flat" },
{ "album covers reflection",      TAG_APPEARANCE,                "carousel cover flow mirror" },
{ "album covers random spin",     TAG_ADVANCED|TAG_LIBRARY,      "carousel shuffle play hold" },
{ "album covers center margin",   TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "carousel 3d" },
{ "album covers slide tuck",      TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "carousel 3d" },
{ "album covers parallel slides", TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "carousel 3d" },
{ "album covers pile fade",       TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "carousel flat" },
{ "album covers pile offset",     TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "carousel flat" },
{ "album covers filter 1",        TAG_ADVANCED|TAG_APPEARANCE|TAG_ARTWORK, "carousel artwork filter image" },
{ "album covers filter 2",        TAG_ADVANCED|TAG_APPEARANCE|TAG_ARTWORK, "carousel artwork filter image" },
{ "album covers filter 3",        TAG_ADVANCED|TAG_APPEARANCE|TAG_ARTWORK, "carousel artwork filter image" },

/* --- the theme ----------------------------------------------------------- */
{ "wps",                 TAG_APPEARANCE,                         "theme while playing skin" },
{ "sbs",                 TAG_APPEARANCE,                         "theme base skin statusbar" },
{ "font",                TAG_APPEARANCE,                         "theme typeface" },
{ "font bold",           TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "theme typeface" },
{ "font heading",        TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "theme typeface title liner notes" },
{ "font small",          TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "theme typeface artist caption album covers" },
{ "backdrop",            TAG_APPEARANCE|TAG_THEMEAUTHOR,         "theme background image wallpaper" },
{ "iconset",             TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "icons theme" },
{ "viewers iconset",     TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "icons theme" },
{ "filetype colours",    TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "colors file browser" },
{ "ui viewport",         TAG_ADVANCED|TAG_THEMEAUTHOR,           "viewport layout" },
{ "progress bar radius", TAG_ADVANCED|TAG_THEMEAUTHOR,           "progress bar corner" },
{ "show icons",          TAG_APPEARANCE,                         "icons list" },
{ "screen transitions",  TAG_APPEARANCE,                         "animation slide" },
{ "screen colour",       TAG_APPEARANCE,                         "night mode warm blue light black white grey greyscale monochrome" },
{ "night warmth",        TAG_APPEARANCE,                         "night shift colour temperature kelvin warm blue light" },
{ "night from",          TAG_APPEARANCE,                         "auto night shift schedule evening time" },
{ "night until",         TAG_APPEARANCE,                         "auto night shift schedule morning time" },
{ "art dithering",       TAG_ARTWORK|TAG_APPEARANCE,             "grey greyscale cover picture smooth pattern classic" },
{ "foreground color",    TAG_APPEARANCE,                         "colour text" },
{ "background color",    TAG_APPEARANCE,                         "colour" },
{ "selector type",       TAG_APPEARANCE,                         "line selector cursor highlight" },
{ "line selector start color", TAG_APPEARANCE,                   "colour selector gradient" },
{ "line selector end color",   TAG_APPEARANCE,                   "colour selector gradient" },
{ "line selector text color",  TAG_APPEARANCE,                   "colour selector" },
{ "list separator height", TAG_ADVANCED|TAG_APPEARANCE,          "separator rule line" },
{ "list separator color",  TAG_ADVANCED|TAG_APPEARANCE,          "colour separator rule" },
{ "statusbar",           TAG_APPEARANCE,                         "status bar" },
{ "scrollbar",           TAG_APPEARANCE,                         "scroll bar" },
{ "scrollbar width",     TAG_ADVANCED|TAG_APPEARANCE,            "scroll bar" },
{ "volume display",      TAG_APPEARANCE,                         "status bar volume" },
{ "battery display",     TAG_APPEARANCE|TAG_BATTERY,             "status bar battery" },
{ "show disk activity",  TAG_ADVANCED|TAG_APPEARANCE,            "busy spinner" },
{ "show background tasks", TAG_ADVANCED|TAG_APPEARANCE|TAG_DATABASE, "busy spinner" },
{ "show working",        TAG_ADVANCED|TAG_APPEARANCE,            "busy spinner" },

/* dialogs: the first row picks how they are coloured, the rest are geometry
 * and the nine colours behind it */
{ "dialog colours",              TAG_APPEARANCE,                 "dialog colors box" },
{ "dialog box border width",     TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog box" },
{ "dialog box radius",           TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog box corner rounded" },
{ "dialog box margin",           TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog box" },
{ "dialog box shadow",           TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog box soft drop shadow" },
{ "dialog box shadow colour",    TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog box shadow color" },
{ "dialog box foreground",       TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour text" },
{ "dialog box background",       TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour" },
{ "dialog box border colour",    TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour color" },
{ "dialog button border width",  TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog button" },
{ "dialog button border radius", TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog button corner rounded" },
{ "dialog button foreground",    TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour text" },
{ "dialog button background",    TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour" },
{ "dialog button border colour", TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour color" },
{ "dialog button foreground selected", TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour text" },
{ "dialog button background selected", TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour" },
{ "dialog button border colour selected", TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "dialog colour color" },

/* the peak meter some themes draw */
{ "peak meter release",  TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "peak meter" },
{ "peak meter hold",     TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "peak meter" },
{ "peak meter clip hold",TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "peak meter clipping" },
{ "peak meter dbfs",     TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "peak meter scale" },
{ "peak meter min",      TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "peak meter range" },
{ "peak meter max",      TAG_ADVANCED|TAG_APPEARANCE|TAG_THEMEAUTHOR, "peak meter range" },

/* --- scrolling ----------------------------------------------------------- */
{ "scrolling enabled",   TAG_SCROLLING|TAG_APPEARANCE,           "scrolling text ellipsis cut truncate" },
{ "scroll speed",        TAG_SCROLLING|TAG_APPEARANCE,           "scrolling text" },
{ "vertical scroll speed", TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "scrolling text box notes description upwards" },
{ "scroll delay",        TAG_SCROLLING|TAG_APPEARANCE,           "scrolling text start" },
{ "scroll step",         TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "scrolling text" },
{ "bidir limit",         TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "bidirectional scrolling bounce" },
{ "screen scroll step",  TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "scrolling screen" },
{ "scroll paginated",    TAG_SCROLLING|TAG_APPEARANCE,           "paged scrolling list" },
{ "list wraparound",     TAG_SCROLLING|TAG_APPEARANCE,           "wrap list" },
{ "list order",          TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "list ascending descending" },
/* Both carry a sentence for a cfg name rather than the usual lowercase words.
   They are settings like any other; the odd keys are upstream's. */
{ "Screen Scrolls Out Of View", TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "scrolling offscreen edge" },
{ "Disable main menu scrolling", TAG_ADVANCED|TAG_SCROLLING|TAG_APPEARANCE, "scrolling main menu root" },
{ "hold_lr_for_scroll_in_list", TAG_ADVANCED|TAG_SCROLLING,      "list scrolling hold" },

/* --- the viewers --------------------------------------------------------- */
{ "text viewer colour mode",  TAG_APPEARANCE,                    "text viewer colors" },
{ "text viewer brightness",   TAG_APPEARANCE,                    "text viewer backlight" },
{ "text viewer backlight",    TAG_BATTERY|TAG_APPEARANCE,        "text viewer light screen timeout" },
{ "text viewer margin",       TAG_APPEARANCE,                    "text viewer" },
{ "text viewer pictures",     TAG_APPEARANCE,                    "text viewer images cover illustrations" },
{ "text viewer orientation",  TAG_APPEARANCE,                    "text viewer sideways rotate hand" },
{ "text viewer wheel scrubs", TAG_APPEARANCE,                    "text viewer scroll wheel seek jump" },
{ "text viewer alignment",    TAG_APPEARANCE,                    "text viewer justify" },
{ "text viewer indent",       TAG_APPEARANCE,                    "text viewer paragraph" },
{ "text viewer line spacing", TAG_ADVANCED|TAG_APPEARANCE,       "text viewer leading" },
{ "text viewer footer",       TAG_APPEARANCE,                    "text viewer" },
{ "text viewer read aloud",   TAG_VOICE,                         "text viewer speak read book" },
{ "text viewer font",         TAG_APPEARANCE,                    "text viewer typeface" },
{ "lyric colour mode",        TAG_APPEARANCE,                    "lyrics colors" },
{ "lyric align",              TAG_APPEARANCE,                    "lyrics alignment" },
{ "lyric line spacing",       TAG_ADVANCED|TAG_APPEARANCE,       "lyrics leading" },
{ "lyric previous opacity",   TAG_ADVANCED|TAG_APPEARANCE,       "lyrics fade" },
{ "lyric next opacity",       TAG_ADVANCED|TAG_APPEARANCE,       "lyrics fade" },
{ "lyric animation",          TAG_APPEARANCE,                    "lyrics scroll" },
{ "lyric highlight",          TAG_APPEARANCE,                    "lyrics words" },
{ "lyric backlight",          TAG_APPEARANCE|TAG_BATTERY,        "lyrics backlight" },
{ "lyric font",               TAG_APPEARANCE,                    "lyrics typeface" },

/* --- battery and power --------------------------------------------------- */
{ "backlight timeout",   TAG_BATTERY|TAG_APPEARANCE,             "backlight light screen timeout" },
{ "backlight timeout plugged", TAG_BATTERY|TAG_APPEARANCE,       "backlight light charging plugged" },
{ "backlight on button hold",  TAG_ADVANCED|TAG_BATTERY|TAG_APPEARANCE, "backlight lock hold" },
{ "caption backlight",   TAG_ADVANCED|TAG_BATTERY|TAG_APPEARANCE,"backlight track change" },
{ "backlight fade in",   TAG_ADVANCED|TAG_BATTERY|TAG_APPEARANCE,"backlight fade" },
{ "backlight fade out",  TAG_ADVANCED|TAG_BATTERY|TAG_APPEARANCE,"backlight fade" },
{ "backlight filters first keypress", TAG_ADVANCED|TAG_BATTERY,  "backlight first button" },
{ "No Backlight On Selected Actions", TAG_ADVANCED|TAG_BATTERY,  "backlight exemptions selective play seek skip volume" },
{ "lcd sleep after backlight off", TAG_ADVANCED|TAG_BATTERY,     "screen sleep panel" },
{ "brightness",          TAG_BATTERY|TAG_APPEARANCE,             "screen bright" },
{ "contrast",            TAG_APPEARANCE,                         "screen panel dark light smear" },
{ "idle poweroff",       TAG_BATTERY|TAG_SYSTEM,                 "idle sleep power off shutdown" },
{ "sleep poweroff",      TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "sleep power off shutdown turn" },
{ "sleep poweroff used", TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "sleep power off shutdown turn battery percent" },
{ "deep sleep",          TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "sleep deep wake battery standby" },
{ "sleeptimer duration", TAG_BATTERY|TAG_SYSTEM,                 "sleep timer" },
{ "sleeptimer on startup", TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,  "sleep timer boot" },
{ "keypress restarts sleeptimer", TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM, "sleep timer" },
{ "battery capacity",    TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "battery mah cell" },
{ "debug log battery",   TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "log debug battery drain runtime" },
{ "usb charging",        TAG_BATTERY|TAG_USB|TAG_SYSTEM,         "charge charging usb" },
{ "disk spindown",       TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "disk drive spin idle" },
{ "storage mode",        TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "disk ssd hdd drive" },
{ "car adapter mode",    TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "car adapter follow ignition power" },
{ "delay before resume", TAG_ADVANCED|TAG_BATTERY|TAG_SYSTEM,    "car adapter ignition resume" },

/* --- system -------------------------------------------------------------- */
{ "start in screen",     TAG_SYSTEM|TAG_APPEARANCE,              "start screen boot" },
{ "show shutdown message", TAG_ADVANCED|TAG_SYSTEM,                           "shutdown splash" },
{ "spun artwork",        TAG_ARTWORK | TAG_LIBRARY,           "spun playback report statistics cards album art sleeves memory" },
{ "spun top count",      TAG_LIBRARY,                            "spun playback report statistics top ten artists songs albums how many rows" },
{ "spun badge order",    TAG_LIBRARY,                            "spun playback report statistics achievements badges sort order earned date progress" },
{ "spun rank by",        TAG_LIBRARY,                            "spun playback report statistics top artists songs albums ranked plays minutes time listened" },
{ "show debug menu",     TAG_ADVANCED|TAG_SYSTEM,                "debug" },
{ "settings mode",       TAG_SYSTEM,                             "basic advanced" },
{ "time format",         TAG_SYSTEM,                             "clock 12 24 hour" },
{ "lang",                TAG_SYSTEM,                             "language" },
{ "default codepage",    TAG_ADVANCED|TAG_SYSTEM,                "codepage character set encoding" },
{ "capitalise words",    TAG_SYSTEM,                             "capitalize keyboard text entry upper lower case letters names" },
{ "glyphs",              TAG_ADVANCED|TAG_SYSTEM|TAG_APPEARANCE, "glyph cache font limit" },
{ "default browser",     TAG_LIBRARY|TAG_APPEARANCE,             "browser default" },
{ "wps select action",   TAG_APPEARANCE,                         "select action" },
{ "wps menu action",     TAG_APPEARANCE,                         "menu button back previous screen" },
{ "wps long press play action", TAG_APPEARANCE,                  "play button long press hold album covers stop" },
{ "go to album via",     TAG_ADVANCED|TAG_LIBRARY|TAG_APPEARANCE, "go to album artist genre path" },
{ "shortcuts instead of quickscreen", TAG_SYSTEM|TAG_APPEARANCE, "quickscreen shortcuts" },
{ "menu button",         TAG_SYSTEM,                             "menu button back up level main menu root buttons" },
{ "remember list positions", TAG_APPEARANCE, "remember list position cursor selection menu" },
{ "menu returns to top", TAG_APPEARANCE, "menu button main menu top first row" },
{ "keyclick",            TAG_ADVANCED|TAG_SYSTEM,                "keyclick click" },
{ "hardware keyclick",   TAG_ADVANCED|TAG_SYSTEM,                "keyclick click speaker" },
{ "keyclick repeats",    TAG_ADVANCED|TAG_SYSTEM,                "keyclick click" },
{ "accessory protocol",  TAG_ADVANCED|TAG_SYSTEM,                "accessory dock iap car remote protocol" },
{ "iap2 accessories",    TAG_ADVANCED|TAG_SYSTEM,                "iap2 car iphone accessory carplay usb" },
{ "identify as",         TAG_ADVANCED|TAG_SYSTEM,                "model ipod iphone car dock accessory usb product" },
{ "car artwork",         TAG_SYSTEM|TAG_ARTWORK,                 "car cover art artwork iap accessory dock" },
{ "accessory browsing",  TAG_ADVANCED|TAG_SYSTEM,                "accessory receiver car dock library browse usb iap" },
{ "serial bitrate",      TAG_ADVANCED|TAG_SYSTEM,                "accessory serial dock" },
{ "accessory power supply", TAG_ADVANCED|TAG_SYSTEM,             "accessory dock power supply" },
{ "lineout",             TAG_ADVANCED|TAG_SYSTEM,                "line out dock" },
{ "tv out size",         TAG_SYSTEM|TAG_APPEARANCE,              "tv video composite size scale double" },
{ "tv standard",         TAG_ADVANCED|TAG_SYSTEM,                "tv video composite pal ntsc standard" },
{ "remote track skip",   TAG_SYSTEM|TAG_PLAYBACK,                "remote earphone headphone double triple click next previous skip" },
{ "when connected",      TAG_USB|TAG_SYSTEM,                     "usb connect ask automatic charge only computer car" },
{ "usb mode",            TAG_USB|TAG_SYSTEM,                     "usb mass storage disk mode drive network computer automatic sound card" },
{ "in a car",            TAG_USB|TAG_SYSTEM,                     "car usb drive iphone carplay automatic" },
{ "usb step wait",       TAG_ADVANCED|TAG_USB|TAG_SYSTEM,        "usb automatic wait seconds try each mode" },
{ "usb-dac",             TAG_USB|TAG_SYSTEM|TAG_SOUND,           "usb dac audio sound card computer disk mode" },
{ "usb hid",             TAG_ADVANCED|TAG_USB|TAG_SYSTEM,        "usb hid keyboard remote act as" },
{ "usb keypad mode",     TAG_ADVANCED|TAG_USB|TAG_SYSTEM,        "usb hid keypad keyboard keys" },
{ "usb dac output",      TAG_USB|TAG_SYSTEM|TAG_PLAYBACK,        "usb dac audio dongle amp headphone output start automatically" },
{ "usb dac volume keys", TAG_USB|TAG_SYSTEM|TAG_SOUND,           "usb dac dongle bluetooth headset headphone buttons volume swipe" },
{ "usb dac dsd",         TAG_ADVANCED|TAG_USB|TAG_SOUND,         "usb dac dsd dop sacd dsf dff native bit perfect" },
{ "debug log usb",       TAG_ADVANCED|TAG_USB|TAG_SYSTEM,        "log debug usb car accessory" },
{ "debug log network",   TAG_ADVANCED|TAG_USB|TAG_SYSTEM,        "log debug network web page browser http dhcp" },
{ "bluetooth",           TAG_SYSTEM|TAG_PLAYBACK,                "bluetooth wireless headphones speaker airpods on off" },
{ "bluetooth on startup", TAG_SYSTEM,                             "bluetooth wireless startup boot automatically" },
{ "bluetooth auto off",  TAG_SYSTEM|TAG_BATTERY,                 "bluetooth wireless idle off battery" },
{ "bluetooth codec",     TAG_ADVANCED|TAG_SYSTEM|TAG_SOUND,      "bluetooth wireless codec sbc aptx ldac quality" },
{ "bluetooth ldac quality", TAG_ADVANCED|TAG_SYSTEM|TAG_SOUND,   "bluetooth wireless ldac bit rate quality kbps" },
{ "debug log bluetooth", TAG_ADVANCED|TAG_SYSTEM,                "log debug bluetooth wireless pair connect" },
{ "debug log expiry",    TAG_ADVANCED|TAG_SYSTEM,                "log debug switch off expire hours" },
{ "debug log playback",  TAG_ADVANCED|TAG_SYSTEM|TAG_PLAYBACK,   "log debug skip codec error track" },
{ "debug log theme",     TAG_ADVANCED|TAG_SYSTEM|TAG_APPEARANCE, "log debug theme skin font bitmap memory" },
{ "debug log tasks",     TAG_ADVANCED|TAG_SYSTEM,                "log debug background task database art scan" },
{ "debug log video",     TAG_ADVANCED|TAG_SYSTEM,                "log debug video movie stutter skip" },

/* --- voice --------------------------------------------------------------- */
{ "talk menu",           TAG_VOICE,                              "voice speak aloud menus" },
{ "talk voice",          TAG_VOICE,                              "voice built-in synthesiser file recorded menus names" },
{ "speech rate",         TAG_VOICE,                              "voice speech speed rate" },
{ "talk dir",            TAG_ADVANCED|TAG_VOICE,                 "voice directories" },
{ "talk file",           TAG_ADVANCED|TAG_VOICE,                 "voice filenames" },
{ "talk dir clip",       TAG_ADVANCED|TAG_VOICE,                 "voice clips" },
{ "talk file clip",      TAG_ADVANCED|TAG_VOICE,                 "voice clips" },
{ "talk filetype",       TAG_ADVANCED|TAG_VOICE,                 "voice file type" },
{ "say list titles",     TAG_ADVANCED|TAG_VOICE,                 "voice speak list menu title heading" },
{ "announce track change", TAG_VOICE,                             "voice speak track title artist song pause" },
{ "Announce Battery Level", TAG_ADVANCED|TAG_VOICE,              "voice speak battery level" },
{ "talk mixer level",    TAG_ADVANCED|TAG_VOICE,                 "voice volume" },
};

/* ---- resolving a setting to its row ------------------------------------- */

/* Each row's setting, resolved once on first use. Resolving costs one pass
 * over settings[] per row, so it is done lazily rather than at boot: a session
 * that never searches and never opens a menu with a hidden row never pays for
 * it.
 *
 * A row whose key names no setting resolves to NULL and then matches nothing,
 * which is why a typo is inert rather than dangerous -- and why
 * settings_tags_validate() has to exist to find one.
 *
 * Resolving to NULL is not always a fault: settings compiled in per target
 * (the backlight fades are iPod Video only, Remote Track Skip Classic only)
 * leave their row unresolved on the other build, and that is the row doing
 * its job. */
static const struct settings_list *row_setting[ARRAYLEN(tag_rows)];
static bool resolved;

static void resolve_rows(void)
{
    if (resolved)
        return;
    resolved = true;

    for (unsigned i = 0; i < ARRAYLEN(tag_rows); i++)
        row_setting[i] = find_setting_by_cfgname(tag_rows[i].cfg_name);
}

/* Compared by pointer, not by name: settings[] is a fixed array, so the
 * pointer identifies the setting and the scan costs no string work. */
static const struct tag_row *row_for(const struct settings_list *setting)
{
    if (!setting)
        return NULL;

    resolve_rows();

    for (unsigned i = 0; i < ARRAYLEN(tag_rows); i++)
        if (row_setting[i] == setting)
            return &tag_rows[i];

    return NULL;
}

/* ---- the interface ------------------------------------------------------ */

uint16_t settings_tags_get(const struct settings_list *setting)
{
    const struct tag_row *row = row_for(setting);
    return row ? row->tags : 0;
}

const char *settings_tag_name(uint16_t tag)
{
    for (unsigned i = 0; i < ARRAYLEN(topic_names); i++)
        if (topic_names[i].tag == tag)
            return topic_names[i].name;
    return NULL;
}

/* True if `query` starts a word in `text`.
 *
 * Deliberately not a plain substring search. "base" occurs inside "database",
 * so a substring match on the misspelling alias for Bass also returns Sort
 * Albums By (cfg name "database sort albums by") and -- worst -- every
 * setting tagged TAG_DATABASE, because the topic name contains it too.
 * Anchoring to a word start removes both at once.
 *
 * The cost is that a query has to start a word: "backlight" and "back" find
 * Backlight, "light" no longer does. That is what the search words column is
 * for -- a mid-word term someone would really type is added there as a word of
 * its own. */
static bool word_prefix_match(const char *text, const char *query)
{
    return text && text_match_word(text, query);
}

bool settings_tags_text_match(const char *text, const char *query)
{
    return text && query && *query && word_prefix_match(text, query);
}

bool settings_tags_match(const struct settings_list *setting,
                         const char *query)
{
    const struct tag_row *row;

    if (!setting || !query || !*query)
        return false;

    /* The two the setting carries itself. cfg_name is worth matching on its
     * own: it is what a .cfg file and every piece of documentation calls the
     * setting, and it often spells out what the menu name abbreviates. */
    if (setting->lang_id != -1
        && word_prefix_match(str(setting->lang_id), query))
        return true;
    if (word_prefix_match(setting->cfg_name, query))
        return true;

    row = row_for(setting);
    if (!row)
        return false;

    if (word_prefix_match(row->words, query))
        return true;

    /* Topic names last: they are the broadest match, so anything more specific
     * has already been tried. */
    for (unsigned i = 0; i < ARRAYLEN(topic_names); i++)
        if ((row->tags & topic_names[i].tag)
            && word_prefix_match(topic_names[i].name, query))
            return true;

    return false;
}

int settings_tags_validate(void)
{
    int bad = 0;

    resolve_rows();

    for (unsigned i = 0; i < ARRAYLEN(tag_rows); i++)
    {
        if (!row_setting[i])
        {
            logf("settings_tags: no such setting '%s'", tag_rows[i].cfg_name);
            bad++;
        }
    }

    return bad;
}
