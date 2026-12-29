/***************************************************************************
 * Original code from RockBox
 * was: apps/filetypes.h
 * Copyright (C) 2002 Henrik Backe
 * GNU General Public License (version 2+)
 *
 * Interface to filetypes.c and the FILE_ATTR_* attribute constants.
 ****************************************************************************/
#ifndef _FILETYPES_H_
#define _FILETYPES_H_

#include <stdbool.h>
#include "config.h"
#include "screens/browse/browser.h"

/* using attribute bits not used by FAT (FAT uses lower 7) */
#define FILE_ATTR_THUMBNAIL 0x0080 /* corresponding .talk file exists */
/* (this also reflects the sort order if by type) */
#define FILE_ATTR_M3U   0x0200 /* playlist */
#define FILE_ATTR_AUDIO 0x0300 /* audio file */
#define FILE_ATTR_CFG   0x0400 /* config file */
#define FILE_ATTR_WPS   0x0500 /* wps config file */
#define FILE_ATTR_FONT  0x0600 /* font file */
#define FILE_ATTR_LNG   0x0700 /* binary lang file */
#define FILE_ATTR_ROCK  0x0800 /* binary rockbox plugin */
#define FILE_ATTR_MOD   0x0900 /* firmware file */
#define FILE_ATTR_RWPS  0x0A00 /* remote-wps config file */
#define FILE_ATTR_BMP   0x0B00 /* backdrop bmp file */
#define FILE_ATTR_KBD   0x0C00 /* keyboard file */
#define FILE_ATTR_FMR   0x0D00 /* preset file */
#define FILE_ATTR_CUE   0x0E00 /* cuesheet file */
#define FILE_ATTR_SBS   0x0F00 /* statusbar file */
#define FILE_ATTR_RSBS  0x1000 /* remote statusbar file */
#define FILE_ATTR_LUA   0x1100 /* Lua rockbox plugin */
/* 0x1200 and 0x1300 are deliberately unused. These constants are explicit
 * rather than sequential, and the gap keeps every value below stable; do not
 * fill it in or renumber to close it. */
#define FILE_ATTR_OPX   0x1400 /* open plugins shortcut */
#define FILE_ATTR_LOG   0x1500 /* log file */
#define FILE_ATTR_TXT   0x1600 /* document handled by the core text viewer */
#define FILE_ATTR_IMG   0x1700 /* image handled by the core image viewer */
/* Not a file type: the browser's synthetic Search row carries it so that the
 * enter dispatch, which is a switch over these values, can route the row
 * without a second mechanism. No extension maps to it, so filetype_get_attr()
 * never produces it and only browser_disk_load() ever sets it. */
#define FILE_ATTR_SEARCH 0x1800
/* The other two synthetic rows, on the playlist catalogue only: a playlist
 * built from how the music sounds is a playlist, so it is offered where the
 * saved ones are rather than in a menu of its own. Same reasoning as the row
 * above -- no extension maps to either. */
#define FILE_ATTR_MOODS    0x1900
#define FILE_ATTR_JOURNEYS 0x1a00
/* The core text viewer's too, apart from FILE_ATTR_TXT for their icons */
#define FILE_ATTR_BOOK     0x1b00
#define FILE_ATTR_LYRICS   0x1c00
/* An Arcade cart, played by games/arcade/shell.c */
#define FILE_ATTR_GAME     0x1d00
/* The catalogue's On Repeat row, synthetic like the Moods row */
#define FILE_ATTR_ON_REPEAT 0x1e00
/* The catalogue's Decades and Genres rows, synthetic like the Moods row */
#define FILE_ATTR_DECADES  0x1f00
#define FILE_ATTR_GENRES   0x2000
/* The catalogue's Radio row, which opens the tuner */
#define FILE_ATTR_RADIO    0x2100
/* A video, played by the core video viewer */
#define FILE_ATTR_VIDEO    0x2200
/* The catalogue's Build a Playlist row, which opens the builder */
#define FILE_ATTR_BUILD    0x2300
#define FILE_ATTR_MASK  0xFF00 /* which bits tree.c uses for file types */

/* The rows the browser invents rather than reads off the disk. They name an
 * action, not a file, so a picker must not hand one back as the chosen file
 * and the context menu has nothing to act on. Takes an already-masked value.
 *
 * The catalogue is always BROWSE_SELECTONLY, so a row missing from here is
 * returned as a filename the moment it is selected -- which looks exactly
 * like a row that does nothing. */
static inline bool file_attr_is_row(int masked)
{
    return masked == FILE_ATTR_SEARCH || masked == FILE_ATTR_MOODS ||
           masked == FILE_ATTR_JOURNEYS || masked == FILE_ATTR_ON_REPEAT ||
           masked == FILE_ATTR_DECADES || masked == FILE_ATTR_GENRES ||
           masked == FILE_ATTR_RADIO || masked == FILE_ATTR_BUILD;
}

long filetype_get_voiceclip(int attr);

/* init the filetypes structs.
   uses audio buffer for storage, so call early in init... */
void filetype_init(void) INIT_ATTR;

void read_viewer_theme_file(void);
void read_color_theme_file(void);

/* Return the attribute (FILE_ATTR_*) of the file */
int filetype_get_attr(const char* file);
int filetype_get_color(const char* name, int attr);
int filetype_get_icon(int attr);

/* returns true if the attr is supported */
bool  filetype_supported(int attr);

/* If `attr` is a type owned by a core-linked viewer (text/image), runs that
 * viewer on `file`, stores its GO_TO_* code in *rc and returns true. Returns
 * false (leaving *rc alone) when there is no core viewer for the type. */
bool  filetype_open_core_viewer(int attr, const char *file, int *rc);


#endif
