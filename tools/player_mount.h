/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The mounted player as macOS and Linux show it, for the desktop tools.
 * Windows has its own in each tool.
 ****************************************************************************/
#ifndef PLAYER_MOUNT_H
#define PLAYER_MOUNT_H

#ifndef _WIN32
/* The one mounted volume with a .rockbox folder at its root, or NULL after
 * printing what to type instead. tool names the program in that message. */
const char *player_mount_find(const char *tool);

/* Seconds to add to a time this computer reports for a file on the player
 * mounted at root, to get the number the player stores for it */
long player_mount_time_shift(const char *root);
#endif

#endif
