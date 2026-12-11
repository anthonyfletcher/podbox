/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to wake_test.c.
 ****************************************************************************/

#ifndef WAKE_TEST_H
#define WAKE_TEST_H

#include <stdbool.h>

/* Run the storage wake test until the user leaves. True if they left for
 * the root menu, or USB took the screen, matching the rest of the debug
 * screens. */
bool wake_test_screen(void);

#endif /* WAKE_TEST_H */
