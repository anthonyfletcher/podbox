/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to bg_task_info.c: a live view of the background tasks.
 ****************************************************************************/

#ifndef _BG_TASK_INFO_H_
#define _BG_TASK_INFO_H_

#include <stdbool.h>

/* A card each for the database, the artwork cache, the document and image
 * index and the EQ fit, refreshed every second. True when the user left for
 * the root menu or USB was attached. */
bool bg_task_info_screen(void);

#endif /* _BG_TASK_INFO_H_ */
