/* The firmware's path functions for the desktop tools, which name each volume
 * after the storage of the player in hand, not of the player they were built
 * for: "/<HDD0>" on an iPod, "/<microSD0>" on the H2. */
#include "../firmware/common/pathfuncs.c"
#include "player_profile.h"

void player_volume_names(const char *storage)
{
    FOR_EACH_VOLUME(-1, volume)
        snprintf(vol_dec_strings[volume], VOL_MAX_LEN + 1, "%c%s%d%c",
                 VOL_START_TOK, storage, volume, VOL_END_TOK);
}
