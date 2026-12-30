/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * See cfg_staged.c.
 ****************************************************************************/
#ifndef CFG_STAGED_H
#define CFG_STAGED_H

/* Renames every <name>.cfg_ in .rockbox and .rockbox/themes to <name>.cfg,
 * replacing the file of that name. Call while the disk is the player's. */
void cfg_staged_rename(void);

#endif
