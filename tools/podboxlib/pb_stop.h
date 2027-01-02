/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A desktop tool asked to stop by the program that started it.
 *
 * The PodBox Installer creates the file the PODBOX_STOP environment variable
 * names, because a signal does not reach a Windows child with no console.
 * A tool that finds it finishes what it has in hand, writes what it has
 * done, and ends, as it does on Ctrl-C.
 ****************************************************************************/

#ifndef PB_STOP_H
#define PB_STOP_H

#include <stdbool.h>

bool pb_stop_requested(void);

#endif /* PB_STOP_H */
