/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to lcd_lab.c.
 ****************************************************************************/

#ifndef LCD_LAB_H
#define LCD_LAB_H

#include <stdbool.h>

/* Run the LCD lab until the user leaves. True if they left for the root
 * menu, or USB took the screen, matching the rest of the debug screens. */
bool lcd_lab_screen(void);

#endif /* LCD_LAB_H */
