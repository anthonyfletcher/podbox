/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Read-ahead through a cached font's bitmaps while glyph_cache_load() fills
 * its glyph cache.
 *
 * That load asks for its glyphs in code-point order, so their bitmaps come
 * in a forward run through the file. A file descriptor keeps one sector, and
 * file data has no other cache, so a glyph read past that sector costs a
 * storage command of its own: one a sector, some sixty for Latin-1 in an
 * 18 px font. Here the run is read FONT_WINDOW_SIZE at a time and each glyph
 * copied out.
 *
 * One window, used only on the UI thread, where fonts load.
 ****************************************************************************/
#include <string.h>

#include "config.h"
#include "system.h"
#include "file.h"
#include "font_window.h"

#define FONT_WINDOW_SIZE  8192
#define FONT_WINDOW_ALIGN 512

static unsigned char window[FONT_WINDOW_SIZE] STORAGE_ALIGN_ATTR;
static int window_fd = -1;
static int32_t window_start;
static int window_len;

void font_window_begin(int fd)
{
    window_fd = fd;
    window_start = 0;
    window_len = 0;
}

void font_window_end(void)
{
    window_fd = -1;
}

/* The window from the sector holding `offset`. Where that sector is already
 * in the window, what is held from it on is kept and the file read on from
 * where the last read stopped, so the read never seeks backwards. */
static void window_fill(int fd, int32_t offset)
{
    int32_t start = offset & ~(int32_t)(FONT_WINDOW_ALIGN - 1);
    int keep = 0;

    if (start >= window_start && start < window_start + window_len)
    {
        keep = window_start + window_len - start;
        memmove(window, window + (start - window_start), keep);
    }
    window_start = start;
    lseek(fd, start + keep, SEEK_SET);

    ssize_t got = read(fd, window + keep, FONT_WINDOW_SIZE - keep);
    window_len = keep + (got > 0 ? got : 0);
}

void font_window_read(int fd, int32_t offset, void *buf, int len)
{
    if (fd == window_fd && fd >= 0
        && len <= FONT_WINDOW_SIZE - FONT_WINDOW_ALIGN)
    {
        if (offset < window_start
            || offset + len > window_start + window_len)
            window_fill(fd, offset);

        /* Short only at the end of a damaged file: read as before */
        if (offset >= window_start
            && offset + len <= window_start + window_len)
        {
            memcpy(buf, window + (offset - window_start), len);
            return;
        }
    }

    lseek(fd, offset, SEEK_SET);
    read(fd, buf, len);
}
