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
 ****************************************************************************/

/* The USB serial number of a player whose storage is an SD card. Apple's
 * iPod driver on Windows names the disk it passes on after it, so a player
 * identifying as an iPod with no serial never mounts. */

#include "config.h"
#include "sdmmc.h"
#include "usb_sd_serial.h"

int usb_sd_serial(short *p)
{
    static const char hex[] = "0123456789ABCDEF";
    tCardInfo *card = card_get_info(0);
    /* The card's manufacturer ID and serial; zeros with no card in */
    unsigned long long id = 0;
    int i;

    if(card->initialized > 0)
        id = (unsigned long long)card_extract_bits(card->cid, 127, 8) << 32 |
             card_extract_bits(card->cid, 55, 32);

    for(i = USB_SD_SERIAL_LEN - 1; i >= 0; i--, id >>= 4)
        p[i] = hex[id & 0xf];
    return USB_SD_SERIAL_LEN;
}
