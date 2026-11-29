/***************************************************************************
 * GNU General Public License (version 2+)
 ****************************************************************************/
#ifndef SIGNAL_PATH_H
#define SIGNAL_PATH_H

#include <stdbool.h>

/* What happens to the sound between the file and the output, and whether it
 * arrives bit for bit. True when the user left for the root menu. */
bool signal_path_screen(void);

#endif /* SIGNAL_PATH_H */
