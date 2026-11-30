/***************************************************************************
 * Original code from RockBox
 * was: apps/gui/statusbar-skinned.h
 * Copyright (C) 2009 Thomas Martitz
 * Portions Copyright (C) 2026 RockPod contributors
 * GNU General Public License (version 2+)
 *
 * Interface to statusbar_skinned.c.
 ****************************************************************************/
#ifndef __STATUSBAR_SKINNED_H__
#define __STATUSBAR_SKINNED_H__

#define DEFAULT_UPDATE_DELAY (HZ/7)

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "config.h"
#include "kernel.h"
#include "draw/icon.h"
#include "skin_engine.h"

struct wps_data;

char* sb_create_from_settings(enum screen_type screen);
void sb_skin_init(void) INIT_ATTR;
struct viewport *sb_skin_get_info_vp(enum screen_type screen);
void sb_skin_update(enum screen_type screen, bool force);
/* Render now and take any UI viewport switch, before a screen draws into it. */
void sb_skin_settle(enum screen_type screen);

/* Leaving a full-screen skin for a list, every screen passed on the way back
 * would redraw the bar for itself. sb_skin_hold() makes those refreshes owed
 * instead: sb_skin_owe() is true for a refresh that is to be skipped, and the
 * bar's next update, or sb_skin_release() before a list draws, pays them once
 * for the screen arrived at. */
void sb_skin_hold(void);
bool sb_skin_owe(void);
void sb_skin_release(void);

/* One band of the bar's blurred cover while another screen covers it; true
 * while there is more to do. See skin_albumart_prefilter(). */
bool sb_skin_prefilter(void);

void sb_skin_set_update_delay(int delay);
void sb_skin_force_next_update(void);
/* Any of the four background index/cache passes is running -- what %lb shows. */
bool sb_background_busy(void);
/* What %lh, %lb and %lw show: the busy states, each with its Show setting. */
bool sb_show_disk_activity(void);
bool sb_show_background_tasks(void);
bool sb_show_working(void);
bool sb_set_title_text(const char* title, enum themable_icons icon, enum screen_type screen);
bool sb_set_persistent_title(const char* title, enum themable_icons icon,
                             enum screen_type screen);
void sb_skin_has_title(enum screen_type screen);
/* Whether the skin draws a list's header itself (%LH), or the title must
 * carry the part of it that matters most */
void sb_skin_uses_header(enum screen_type screen);
bool sb_skin_has_header(enum screen_type screen);
/* Whether the skin marks a selecting list's ticked rows itself (%Lm), or
 * the rows' text must carry [x] */
void sb_skin_uses_mark(enum screen_type screen);
bool sb_skin_has_mark(enum screen_type screen);
/* Whether the skin lays out list rows (%Lb): a list finding no row layout
 * set has the bar render first, which sets one */
void sb_skin_uses_rows(enum screen_type screen);
bool sb_skin_has_rows(enum screen_type screen);
const char* sb_get_title(enum screen_type screen);
const char* sb_get_persistent_title(enum screen_type screen);
enum themable_icons sb_get_icon(enum screen_type screen);


int sb_get_backdrop(enum screen_type screen);
/* True when the base skin carries the quickscreen tags, i.e. draws that screen
   itself and wants the built-in layout to stand down. */
bool sb_skin_draws_quickscreen(enum screen_type screen);
void sb_process(enum screen_type screen, struct wps_data *data, bool preprocess);

void do_sbs_update_callback(unsigned short id, void *param);
#endif /* __STATUSBAR_SKINNED_H__ */
