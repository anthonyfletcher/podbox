/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/wps.h
 * Copyright (C) 2002 Björn Stenberg
 * GNU General Public License (version 2+)
 *
 * Interface to wps.c, including the wps_do_action() verbs other code uses
 * to control playback.
 ****************************************************************************/
#ifndef _WPS_H_
#define _WPS_H_

#include <stdbool.h>

struct mp3entry;

/* Please don't add anything else to here... */
struct wps_state
{
    struct mp3entry *id3;
    struct mp3entry *nid3;
    int ff_rewind_count;
    bool paused;
};

long gui_wps_show(void);
#ifdef USB_ENABLE_AUDIO
/* Now Playing as Line In, while a computer plays through the sound card */
long gui_wps_show_line_in(void);
/* Whether it shows now: there is no playlist to describe */
bool wps_line_in_showing(void);
#else
static inline bool wps_line_in_showing(void) { return false; }
#endif

enum wps_do_action_type
{
    WPS_PLAY,
    WPS_PAUSE,
    WPS_PLAYPAUSE, /* toggle */
};

void wps_do_action(enum wps_do_action_type, bool updatewps);
/* fade (if enabled) and pause the audio, optionally rewind a little */
#define pause_action(update) wps_do_action(WPS_PAUSE, update)
#define unpause_action(update) wps_do_action(WPS_PLAY, update)
#define wps_do_playpause(update) wps_do_action(WPS_PLAYPAUSE, update)

struct wps_state *get_wps_state(void);
/* The track the skin tags read, from what is playing now and kept up to
 * date from here on: for a skinned screen shown before Now Playing has been */
void wps_state_init(void);

/* A remote's seek, shown on the progress bar without drawing from the
 * caller's thread. A NULL track clears it. Position in milliseconds. */
void wps_set_seek_preview(struct mp3entry *id3, unsigned long position);

/* True while the wheel moves the play position (the Scrub action), for %ms */
bool wps_scrubbing(void);

/* in milliseconds */
#define DEFAULT_SKIP_THRESH          3000l

#endif /* _WPS_H_ */
