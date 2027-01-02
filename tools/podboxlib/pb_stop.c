/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * A desktop tool asked to stop: see pb_stop.h.
 *
 * The host's stdio, not the player-rooted file layer: the file is on this
 * computer. So this file includes nothing of the firmware's.
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include "pb_stop.h"

bool pb_stop_requested(void)
{
    static bool asked;
    const char *path;
    FILE *f;

    if (asked)
        return true;
    path = getenv("PODBOX_STOP");
    if (path == NULL || *path == '\0')
        return false;
    f = fopen(path, "rb");
    if (f != NULL)
    {
        fclose(f);
        asked = true;
    }
    return asked;
}
