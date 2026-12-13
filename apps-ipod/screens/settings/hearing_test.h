/***************************************************************************
 * GNU General Public License (version 2+)
 * Interface to hearing_test.c.
 ****************************************************************************/
#ifndef _HEARING_TEST_H
#define _HEARING_TEST_H

/* Take Hearing Test: the test, then its result to keep or drop.
 * MENU_ATTACHED_USB if USB took the screen. */
int hearing_test_screen(void);

/* Hearing Result: the kept test, the wheel moving the strength.
 * MENU_ATTACHED_USB as above. */
int hearing_result_screen(void);

#endif
