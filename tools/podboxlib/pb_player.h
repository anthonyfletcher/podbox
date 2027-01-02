/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player a desktop tool is working on.
 *
 * One build of database_pb, artcache_pb and soundscan serves all six
 * players, so what their files differ by is chosen here when a run starts,
 * not when the tool is compiled:
 *
 *   the screen     sets the carousel's and the list rows' thumbnail sizes,
 *                  and with them the art cache's format version
 *                  (metadata/art_sizes.h, metadata/art_cache.h)
 *   the volume     is named in every path the player stores: "<HDD0>" on
 *                  the iPods, "<microSD0>" on the H2 (pb_volume.c)
 *
 * Everything else the tools write is the same for every player.
 ****************************************************************************/

#ifndef PB_PLAYER_H
#define PB_PLAYER_H

#include <stdbool.h>

struct pb_player
{
    const char *target;     /* tools/configure's name, as rockbox-info.txt */
    int lcd_width;
    int lcd_height;
    const char *volume_dec; /* the name in "/<name0>" */
};

/* Chooses the player by target name, or when target is NULL by the Target
 * line of /.rockbox/rockbox-info.txt, read through the simulator's file
 * layer: call it after sim_root_dir is set. False, with the player left as
 * it was, when neither names one of the six. */
bool pb_player_set(const char *target);

/* The player chosen. Until pb_player_set() succeeds, the one the tool was
 * compiled for. */
const struct pb_player *pb_player(void);

/* The list, for usage text */
const char *pb_player_targets(void);

#endif /* PB_PLAYER_H */
