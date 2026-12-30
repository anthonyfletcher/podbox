/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The player a desktop tool is pointed at. One build of each tool serves all
 * six players, compiled for the HiFi Walker H2, which has every feature the
 * tools meet; what differs between the players is taken from here once the
 * player is known, from the rockbox-info.txt its zip installed.
 ****************************************************************************/
#ifndef PLAYER_PROFILE_H
#define PLAYER_PROFILE_H

#include <stdbool.h>

struct player_profile
{
    const char *target;      /* as rockbox-info.txt names it */
    int lcd_width;
    int lcd_height;
    const char *storage;     /* the volume's name in every stored path */
    bool aac_sbr;            /* decodes HE-AAC at twice the core's rate */
    bool vtx;                /* plays VTX files */
};

extern const struct player_profile *player;

/* Reads the player at sim_root_dir and applies it. False, having said why,
 * when the player cannot be told. */
bool player_profile_load(void);

/* In pathfuncs_tool.c: names every volume "<storage#>" */
void player_volume_names(const char *storage);

#endif
