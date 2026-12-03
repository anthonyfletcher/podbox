/***************************************************************************
 * GNU General Public License (version 2+)
 ****************************************************************************/
#ifndef SYSTEM_INFO_H
#define SYSTEM_INFO_H

#include <stdbool.h>

/* The player's state: battery, CPU, memory, storage, running time and
 * version. True when the user left for the root menu. */
bool system_info_screen(void);

#endif /* SYSTEM_INFO_H */
