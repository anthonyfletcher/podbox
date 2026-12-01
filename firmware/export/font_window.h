/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Read-ahead through a cached font's bitmaps while its glyph cache is filled.
 ****************************************************************************/
#ifndef FONT_WINDOW_H
#define FONT_WINDOW_H

#include <stdint.h>

/* Between these two, reads from `fd` through font_window_read() are served
 * from one large read of the file ahead of them */
void font_window_begin(int fd);
void font_window_end(void);

/* `len` bytes at `offset` of `fd` into `buf` */
void font_window_read(int fd, int32_t offset, void *buf, int len);

#endif
