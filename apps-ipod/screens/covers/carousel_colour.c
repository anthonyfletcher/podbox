/***************************************************************************
 * Each cover's own colour, drawn while the cover itself is not loaded.
 * GNU General Public License (version 2+)
 *
 * A table of RGB565 colours indexed by the cover's art key, one size per
 * player and one file for albums and artists alike: two keys can share a
 * slot, which shows one cover's colour for another's until it loads. The
 * colour is the mean of the cover's pixels, learned when the loader reads
 * it, and the file keeps it for the first frame next time.
 *
 * Parts: the table, then learning and looking up, then the file.
 ****************************************************************************/
#include <string.h>
#include "config.h"
#include "system.h"           /* MIN */
#include "file.h"
#include "system/library_files.h"
#include "carousel_colour.h"

#define COLOURS_MAGIC 0x50424343    /* "PBCC" */
/* A 32nd of the app buffer, at most 64K slots: 32K on the 5G. A power of two,
 * as a key picks its slot by mask. */
#define COLOURS_SLOTS MIN(PLUGIN_BUFFER_SIZE / 32, 65536)

static uint16_t *table;     /* 0 is no colour */
static unsigned int mask;
static bool learned;        /* changed since the file was read */
size_t cover_colours_size(void)
{
    return COLOURS_SLOTS * sizeof(uint16_t);
}

void cover_colours_open(void *store)
{
    uint32_t head[2];
    unsigned int n = COLOURS_SLOTS;
    int fd;

    table = store;
    mask = n - 1;
    learned = false;
    memset(table, 0, n * sizeof(uint16_t));

    fd = open(LIB_COVER_COLOURS_FILE, O_RDONLY);
    if (fd < 0)
        return;
    /* a file from another player is dropped: its slots mean other keys */
    if (read(fd, head, sizeof(head)) != sizeof(head)
        || head[0] != COLOURS_MAGIC || head[1] != n
        || read(fd, table, n * sizeof(uint16_t))
           != (ssize_t)(n * sizeof(uint16_t)))
        memset(table, 0, n * sizeof(uint16_t));
    close(fd);
}

/* The mean of every 16th pixel, a 128-square cover giving 1,024 */
void cover_colours_learn(unsigned int key, const uint16_t *px, int count)
{
    unsigned long r = 0, g = 0, b = 0, n = 0;
    uint16_t c;

    if (!table || !key || count <= 0)
        return;
    for (int i = 0; i < count; i += 16, n++)
    {
        r += px[i] >> 11;
        g += (px[i] >> 5) & 0x3f;
        b += px[i] & 0x1f;
    }
    c = (r / n) << 11 | (g / n) << 5 | (b / n);
    if (c == 0)
        c = 1;          /* 0 is no colour; one step of blue is black enough */
    if (table[key & mask] != c)
    {
        table[key & mask] = c;
        learned = true;
    }
}

bool cover_colour(unsigned int key, uint16_t *colour)
{
    if (!table || !key || !table[key & mask])
        return false;
    *colour = table[key & mask];
    return true;
}

void cover_colours_close(void)
{
    uint32_t head[2] = { COLOURS_MAGIC, mask + 1 };
    int fd;

    if (!table)
        return;
    if (learned)
    {
        fd = open(LIB_COVER_COLOURS_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd >= 0)
        {
            ssize_t size = (mask + 1) * sizeof(uint16_t);
            bool ok = write(fd, head, sizeof(head)) == (ssize_t)sizeof(head)
                      && write(fd, table, size) == size;

            /* The reader drops a short file anyway: leave none */
            if (close(fd) < 0 || !ok)
                remove(LIB_COVER_COLOURS_FILE);
        }
    }
    table = NULL;
}
