/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to mix_menu.c: what holding Select on a decade, a genre, a mood
 * or a journey offers.
 ****************************************************************************/

#ifndef _MIX_MENU_H
#define _MIX_MENU_H

#include <stdbool.h>
#include <stdint.h>

/* The menu for the mix called 'name'. 'kind' and 'id' are what a station
 * playing it would be (see stations_find()), or kind -1 for one no station
 * plays. 'vary' is its Predictable/Weekly/Variable setting: Save as Playlist
 * is offered unless it is Variable. 'build' fills keys[SOUND_MIX_MAX] with
 * the list playing it would give, in order, and returns how many, or 0 or
 * below for none. True when USB took over. */
bool mix_menu(const char *name, int kind, uint32_t id, int vary,
              int (*build)(void *data, uint64_t *keys), void *data);
/* The same, for a row of a menu laid out by a layout: Move and Hide first
 * (Hide only if 'may_hide'), *chosen set to MIX_MOVE or MIX_HIDE when one of
 * those is picked, else 0. Moving and hiding are the caller's. */
enum { MIX_MOVE = 1, MIX_HIDE };
bool mix_menu_rows(const char *name, int kind, uint32_t id, int vary,
                   int (*build)(void *data, uint64_t *keys), void *data,
                   bool may_hide, int *chosen);

#endif /* _MIX_MENU_H */
