/* The simulator's filesystem layer for the desktop tools. macOS reads FAT
 * names out decomposed (an accent as its own character after the letter),
 * where the player, and macOS itself when opening a file, take the name as
 * stored, which is composed; so on macOS each name read from a directory is
 * composed to NFC before the layer sees it, or every accented path would
 * look like a new file. */
#define RB_FILESYSTEM_OS
#include "config.h"
#include "system.h"
#include "file.h"
#include "dir.h"

#ifdef __APPLE__
#include "rbunicode.h"

static OS_DIRENT_T *nfc_readdir(OS_DIR_T *dirp)
{
    OS_DIRENT_T *d = os_readdir(dirp);

    if (d != NULL)
        utf8_normalize(d->d_name);  /* never longer than what it composes */
    return d;
}

#undef os_readdir
#define os_readdir nfc_readdir
#endif

#include "../uisimulator/common/filesystem-sim.c"
