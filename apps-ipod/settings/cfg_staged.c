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

/* Renames the first <name>.cfg_ in dir after the 'skip' that would not
 * rename to <name>.cfg, replacing it. 1 renamed, 0 failed, -1 none left. */
static int rename_one(const char *dir, int skip)
{
    /* Off the main stack; only the UI thread calls this */
    static char from[MAX_PATH], to[MAX_PATH];
    struct dirent *e;
    DIR *d = opendir(dir);
    bool found = false;

    if (d == NULL)
        return -1;
    while (!found && (e = readdir(d)) != NULL)
    {
        size_t len = strlen(e->d_name);

        if (len > 5 && !strcasecmp(e->d_name + len - 5, ".cfg_")
            && skip-- <= 0)
            found = snprintf(from, sizeof from, "%s/%s", dir, e->d_name)
                    < (int)sizeof from;
    }
    closedir(d);
    if (!found)
        return -1;

    strlcpy(to, from, sizeof to);
    to[strlen(to) - 1] = '\0';
    remove(to);
    return rename(from, to) == 0;
}

/* Every staged file in dir; one that fails is left and the rest go on */
static void rename_all(const char *dir)
{
    int skip = 0, r;

    while ((r = rename_one(dir, skip)) >= 0)
        if (r == 0)
            skip++;
}

void cfg_staged_rename(void)
{
    rename_all(ROCKBOX_DIR);
    rename_all(THEME_DIR);
}
