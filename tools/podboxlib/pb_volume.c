/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The volume names a desktop tool stores in paths, for the player chosen at
 * run time rather than the one it was compiled for.
 *
 * The firmware names a volume from its storage type, a compile-time macro,
 * into a table only firmware/common/pathfuncs.c can see. Every reader of that
 * table goes through get_volume_name() or make_volume_root(), so the tools
 * compile pathfuncs.c with those two renamed to pb_fw_*, and these take
 * their place: the same format, with pb_player()'s name.
 ****************************************************************************/

#include <limits.h>
#include <stdio.h>
#include "config.h"
#include "mv.h"
#include "pathfuncs.h"
#include "pb_player.h"

#ifdef HAVE_MULTIVOLUME

int get_volume_name(int volume, char *buffer)
{
    if (volume < 0 || volume == ROOT_VOLUME)
    {
        char *t = buffer;
        if (volume == ROOT_VOLUME)
            *t++ = PATH_ROOTCHR;
        *t = '\0';
        return t - buffer;
    }

    volume %= VOL_NUM_MAX; /* as the path parser would have it */

    return snprintf(buffer, VOL_MAX_LEN + 1, "%c%s%d%c", VOL_START_TOK,
                    pb_player()->volume_dec, volume, VOL_END_TOK);
}

int make_volume_root(int volume, char *buffer)
{
    char *t = buffer;
    if (volume >= 0 && volume != ROOT_VOLUME)
        *t++ = PATH_ROOTCHR;
    t += get_volume_name(volume, t);
    return t - buffer;
}

#endif /* HAVE_MULTIVOLUME */
