/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Where each list was left, for Remember List Positions. See list_memory.c.
 ****************************************************************************/
#ifndef _LIST_MEMORY_H_
#define _LIST_MEMORY_H_

#include <stdbool.h>
#include <stdint.h>

/* A list is named by 'key', something that stays put while it means the same
 * list -- a menu, a search instruction -- and 'sub', which tells apart the
 * lists one key draws. 'item' is the row and 'id' what was on it, for a list
 * whose rows can move. */
void list_memory_store(const void *key, uint32_t sub, int item, long id);
/* False with the setting off, or nothing stored */
bool list_memory_recall(const void *key, uint32_t sub, int *item, long *id);

#endif
