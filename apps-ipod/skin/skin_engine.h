/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/skin_engine/skin_engine.h
 * Copyright (C) 2007 Nicolas Pennequin
 * Copyright (C) 2009 Jonathan Gordon
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * The skin engine's public interface: skin_update(), the skinnable_screens
 * enum, and the render-inhibit control.
 ****************************************************************************/

#ifndef _SKIN_ENGINE_H
#define _SKIN_ENGINE_H


#include "tag_table.h"
#include "draw/screen_access.h"

enum skinnable_screens {
    CUSTOM_STATUSBAR,
    WPS,
    FM_SCREEN,          /* the radio tuner's, from the theme's .fms */

    SKINNABLE_SCREENS_COUNT
};

struct skin_stats;
struct skin_viewport;
struct gui_wps;


/* Do a update_type update of the skinned screen */
void skin_update(enum skinnable_screens skin, enum screen_type screen,
                 unsigned int update_type);

/* Note that a skin was drawn but not flushed to the screen. The plain form
 * means "somewhere" and costs a whole-screen flush; the rect form says where.
 * Coordinates are absolute, as viewports store them.
 *
 * The regions are kept as a short list rather than merged into one box,
 * because the things a skin repaints are often at opposite corners -- a clock
 * top-left and a scrollbar down the right edge bound almost the whole display
 * between them, while separately they are a couple of thousand pixels. */
#define SKIN_MAX_DIRTY_RECTS 8

struct skin_dirty_rect { short x, y, w, h; };

void skin_mark_dirty(enum screen_type screen);
void skin_mark_dirty_rect(enum screen_type screen, int x, int y, int w, int h);
/* Whether anything owed a flush overlaps this region: something has drawn
 * there since the last flush. */
bool skin_dirty_rect_intersects(enum screen_type screen,
                                int x, int y, int w, int h);
/* Whether a whole screen is owed: one is drawn in the framebuffer that the
 * panel has not been sent. */
bool skin_owes_whole(enum screen_type screen);
/* A screen just opened is owed whole, its status bar drawn and its rows
 * still to come: what it lists may take a while to load. Marked by the
 * activity that opened it, until the screen is sent. */
void skin_mark_opened(enum screen_type screen);
bool skin_owes_opened(enum screen_type screen);
/* Take the pending-flush flag for a screen: says whether one is owed, and
 * clears it. Named for the clearing rather than the answer -- the caller is
 * taking responsibility for the flush, and one site calls it for that alone
 * and drops the answer. */
bool skin_take_dirty(enum screen_type screen);
/* Take the regions owed, clamped to the display, writing at most
 * SKIN_MAX_DIRTY_RECTS of them to `out`. Returns how many, 0 if none. */
int skin_take_dirty_rects(enum screen_type screen,
                          struct skin_dirty_rect *out);
/* Hold off the flush while something else owns the screen. Holds nest: each
 * true is released by one false. */
void skin_inhibit_flush(bool inhibit);
bool skin_flush_inhibited(void);
/* Draw scrolling lines static while something sits on top of the skin: the
 * scroll engine flushes on its own timer, so a line it owns paints through.
 * Holds nest; true once the last is released. */
bool skin_hold_scrolling(bool hold);
/* Flush now -- for drawing done outside the action loop */
void skin_flush_dirty(void);
/* Redraw cost since boot; difference two readings for a rate. Renderers and
 * flushers outside skin_display.c report their own time through the note_
 * calls so the totals cover every path that repaints the screen. */
unsigned int skin_flush_count(void);
unsigned int skin_render_usec(void);
unsigned int skin_flush_usec(void);
void skin_note_render(unsigned int usec);
void skin_note_flush(unsigned int usec);

bool skin_has_sbs(struct gui_wps *gwps);


/* load a backdrop into the skin buffer.
 * reuse buffers if the file is already loaded */
char* skin_backdrop_load(char* backdrop, char *bmpdir, enum screen_type screen);
bool skin_backdrop_init(void);
int skin_backdrop_assign(char* backdrop, char *bmpdir,
                          enum screen_type screen);
bool skin_backdrops_preload(void);
void skin_backdrop_show(int backdrop_id);
void skin_backdrop_load_setting(void);
void skin_backdrop_unload(int backdrop_id);
#define BACKDROP_BUFFERNAME "#backdrop_buffer#"
void skin_backdrop_set_buffer(int backdrop_id, struct skin_viewport *svp);
/* Moves each time a backdrop buffer is loaded or freed, after which no %VB
 * viewport may keep what it last drew there */
unsigned skin_backdrop_generation(void);

/* do the button loop as often as required for the peak meters to update
 * with a good refresh rate.
 * gwps is really gwps[NB_SCREENS]! don't wrap this in FOR_NB_SCREENS()
 */
int skin_wait_for_action(enum skinnable_screens skin, int context, int timeout);

/* Whether anyone sees the screen's moving parts: the LCD awake with its
 * light on, or TV out showing it whatever the player's own light does */
bool skin_screen_seen(void);

struct gui_wps *skin_get_gwps(enum skinnable_screens skin, enum screen_type screen);
struct gui_wps *skin_get_gwps_loaded(enum skinnable_screens skin,
                                     enum screen_type screen);
void gui_sync_skin_init(void);


bool skin_do_full_update(enum skinnable_screens skin, enum screen_type screen);
void skin_request_full_update(enum skinnable_screens skin);
void skin_request_busy_redraw(enum skinnable_screens skin);
void skin_request_update_locked(bool locked);

/* restart %Tl's idle timer, as though a button had just been pressed */
void skin_restart_input_timer(void);

bool dbg_skin_engine(void);

#endif
