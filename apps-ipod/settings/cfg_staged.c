/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Settings files written as <name>.cfg_ take their real name. Chrome and
 * Edge on Windows will not write a file ending .cfg, so the install page
 * writes each one with a trailing underscore and the player renames it: at
 * startup, before the settings load, and once a computer that wrote to the
 * disk has let go of it.
 ****************************************************************************/
#include <stdio.h>
#include "string-extra.h"
#include "config.h"
#include "file.h"
#include "dir.h"
#include "rbpaths.h"
#include "settings/cfg_staged.h"

/* Renames the first <name>.cfg_ in dir to <name>.cfg, replacing it. False
 * when there is none, or the rename failed, so the caller's loop ends. */
static bool rename_one(const char *dir)
{
    /* Off the main stack; only the UI thread calls this */
    static char from[MAX_PATH], to[MAX_PATH];
    struct dirent *e;
    DIR *d = opendir(dir);
    bool found = false;

    if (d == NULL)
        return false;
    while (!found && (e = readdir(d)) != NULL)
    {
        size_t len = strlen(e->d_name);

        if (len > 5 && !strcasecmp(e->d_name + len - 5, ".cfg_"))
            found = snprintf(from, sizeof from, "%s/%s", dir, e->d_name)
                    < (int)sizeof from;
    }
    closedir(d);
    if (!found)
        return false;

    strlcpy(to, from, sizeof to);
    to[strlen(to) - 1] = '\0';
    remove(to);
    return rename(from, to) == 0;
}

void cfg_staged_rename(void)
{
    while (rename_one(ROCKBOX_DIR))
        ;
    while (rename_one(THEME_DIR))
        ;
}
