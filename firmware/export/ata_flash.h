/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Alan Korr
 * Copyright (C) 2026 Sergei Sarkisian
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#ifndef __ATA_FLASH_H__
#define __ATA_FLASH_H__

/* 1 if a drive's IDENTIFY words say it is flash, for ata_disk_isssd().
 * With unknown_model_is_flash, a readable model that is not a 1.8" disk
 * maker's counts as flash (an adapter), unless the drive gives a rotation
 * speed or is a microdrive. */
int ata_identify_says_flash(const unsigned short *id,
                            int unknown_model_is_flash);

#endif /* __ATA_FLASH_H__ */
