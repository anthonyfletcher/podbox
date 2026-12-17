/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to ebook_shelf.c: the Books screen.
 ****************************************************************************/
#ifndef _EBOOK_SHELF_H
#define _EBOOK_SHELF_H

#include "settings/menu_layout.h"

/* Every book by its title, and the In progress, Not started and Finished
 * lists above them; choosing a book opens it. A GO_TO_* code. */
int ebook_shelf_run(void);

/* Edit Menus > Books, and config.cfg's "books layout" */
int ebook_shelf_layout_editor(void);
LAYOUT_CFG_DECLARE(books_layout);

#endif /* _EBOOK_SHELF_H */
