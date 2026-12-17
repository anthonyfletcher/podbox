/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 * The disk cache written out before the firmware stops using the disk: a
 * reload, a power-off, a sleep, or the computer taking it over USB. A file
 * closed or renamed is already on the card; a write still in progress has
 * clusters taken in the cached FAT and its directory entry not yet updated,
 * and a cache dropped then leaves the card's FAT handing those clusters out
 * again (cross-linked files, a first cluster that is not valid). Written
 * out, that write costs at most lost chains.
 ****************************************************************************/
#include "config.h"
#include "file_internal.h"
#include "fat.h"
#include "storage.h"
#include "disk_commit.h"

void disk_commit_all(void)
{
    /* As writer, so no file operation is part way through a sector */
    file_internal_lock_WRITER();
    for (int i = 0; i < NUM_VOLUMES; i++)
        fat_commit(IF_MV(i));
    file_internal_unlock_WRITER();
#ifdef HAVE_STORAGE_FLUSH
    storage_flush();
#endif
}
