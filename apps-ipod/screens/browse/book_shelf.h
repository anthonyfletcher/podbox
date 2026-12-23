/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to book_shelf.c: the Audiobooks shelf's In progress, Not started
 * and Finished rows.
 ****************************************************************************/
#ifndef _BOOK_SHELF_H
#define _BOOK_SHELF_H

#include <stdbool.h>
#include <stdint.h>

/* Which list. Carried in a built-in row's extraseek, so append only. */
enum book_shelf {
    BOOK_SHELF_IN_PROGRESS,
    BOOK_SHELF_NOT_STARTED,
    BOOK_SHELF_FINISHED,
};

/* How many books each list holds, indexed by enum book_shelf. False when
 * that could not be read -- the database is busy, or the app buffer is in
 * use. */
bool book_shelf_count(int counts[3]);

/* Which list the next book_shelf_run() shows. The database browser's rows arm
 * this before returning GO_TO_BOOK_SHELF, because a browse level can hand back
 * only a bare screen code. */
void book_shelf_arm(enum book_shelf which);

/* The armed list. Choosing a book plays it -- from where it was left if it is
 * in progress, from the start otherwise. Returns a GO_TO_* code. */
int book_shelf_run(void);

/* The context menu of a book: mark it In progress, Not started or Finished.
 * 'current' is the enum book_shelf it is listed under, or -1 to work it out
 * from its saved position. True if a mark was made. *to_root is set when USB
 * took the menu, for the main menu. */
bool book_shelf_mark_menu(const char *book, int current, bool *to_root);

/* The bookmarks of book id 'book', listed to choose from or delete. True if
 * one was chosen: book_shelf_play_mark() then plays the book from it, which
 * the shelf does only once it has let go of the app buffer. *to_root is set
 * when the list was left for the main menu. */
bool book_shelf_pick_mark(const char *book, bool *to_root);
int book_shelf_play_mark(void);

/* Create Bookmark where the loaded book is playing, saying how it went */
void book_shelf_create_mark(void);

/* The loaded book's bookmarks, played from the one chosen. A GO_TO_* code:
 * GO_TO_WPS once one plays. */
int book_shelf_playing_marks(void);

/* Whether the file whose path_key() is 'track' is the last track of the book
 * 'book' -- its album -- in the order the shelf plays it. False where either
 * is not found. */
bool book_shelf_is_last_track(const char *book, uint64_t track);

/* Whether 'elapsed' ms into the track numbered 'disc' and 'tracknum' is in
 * the last 2% of the book 'book', counting every track of it. False where the
 * book is not found. */
bool book_shelf_near_end(const char *book, int disc, int tracknum,
                         unsigned long elapsed);

/* The audiobook the file at 'path' is a track of: its whole length, and what
 * is left of it from 'elapsed' ms into that track, at its own pace. False for
 * a file that is no book's, and without the database in RAM, which holds the
 * book's tracks. */
bool book_shelf_time(const char *path, unsigned long elapsed,
                     unsigned long long *left, unsigned long long *total);

#endif /* _BOOK_SHELF_H */
