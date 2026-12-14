/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to book_index.c: the title, author, subjects, series and cover
 * of every ebook.
 ****************************************************************************/
#ifndef _BOOK_INDEX_H
#define _BOOK_INDEX_H

#include <stdbool.h>
#include <stdint.h>
#include "file.h"                               /* MAX_PATH */
#include "viewers/text_viewer/txt_source.h"     /* TS_BOOK_* */

/* Memory the documents walk takes while it brings the index up to date */
#define BOOK_INDEX_WORK_BYTES (160 * 1024)

/* One book. title and author are empty where the book names none, and
 * subjects too, else one to a line; series too, its place in it
 * series_pos (ts_book's). */
struct book_entry
{
    const char *path;
    const char *title;
    const char *author;
    const char *subjects;
    const char *series;
    int series_pos;
    int parts;                  /* spine items */
    long cover_at;              /* the cover's offset in the file, or -1 */
    uint32_t cover_csize;       /* its size as stored */
    uint32_t cover_usize;       /* and unpacked */
    int cover_method;           /* 0 stored, 8 deflated */
};

/* The documents walk's side, on the background thread: begin, then each
 * book file it passes with its directory entry's size and time, then end.
 * A book is opened only when it is new or its size or time moved. An
 * interrupted walk keeps the old entries of the books it did not reach. */
void book_index_begin(void);
void book_index_found(const char *path, unsigned long size,
                      unsigned long mtime);
/* True when anything was added, changed or removed */
bool book_index_end(bool completed);

/* Whether the index is there but written by an older version, so cannot be
 * read until the documents walk writes it again */
bool book_index_stale(void);

/* Whether the index holds any book: read once, and again after each walk */
bool book_index_has_books(void);

/* Whether `path` is a book the index takes */
bool book_index_is_book(const char *path);

/* Where book_index_each() puts each book's strings. Each caller has its
 * own: the art cache's thread walks the index while the Books screen does. */
struct book_index_text
{
    char path[MAX_PATH];
    char title[TS_BOOK_TITLE];
    char author[TS_BOOK_AUTHOR];
    char subjects[TS_BOOK_SUBJECTS];
    char series[TS_BOOK_SERIES];
};

/* Every indexed book, until `fn` returns false. The strings are in `text`,
 * and last only for the call. */
typedef bool (*book_index_fn)(const struct book_entry *e, void *data);
void book_index_each(book_index_fn fn, void *data,
                     struct book_index_text *text);

#endif /* _BOOK_INDEX_H */
