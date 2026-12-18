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
/* Flash told from a spinning disk by the drive's IDENTIFY words.
 *
 * - 217, nominal rotation rate: 0x0001 solid state, 0x0401-0xfffe a speed,
 *   0 not reported (the FC1307A CF->SD adapters, for one). Some CF adapters
 *   give 0x0001 byte-swapped, 0x0100, a value the standard reserves.
 * - 168, form factor: 0x06 and over are flash only (mSATA, M.2).
 * - 169 bit 0: TRIM.
 * - 163, CF advanced timing modes: microdrives give 0, everything else
 *   (iFlash too) more, often without the CFA bit.
 * - 83 bit 2, the CFA feature set, meant only when bits 15:14 are 01.
 *   Microdrives have it and are disks: they set 160 bit 15, CF+ power
 *   level 1, which flash CF does not, though newer cards and the CF->SD
 *   adapters may.
 * - 0 = 0x848a or 0x844a, the CompactFlash signature, which microdrives
 *   give too, so it is taken with 160 as 83's bit is.
 * - the model: an iFlash says so. Apple's disks are Toshiba (MK...) and
 *   Samsung (HS...); Hitachi (HTC..., HTS...) made 1.8" disks too. */
#include "ata_flash.h"

#define MODEL_FIRST_WORD 27
#define MODEL_LEN        40 /* letters, two to a word, high byte first */

static int model_char(const unsigned short *id, int i)
{
    const unsigned short w = id[MODEL_FIRST_WORD + i / 2];
    return (i & 1) ? (w & 0xff) : (w >> 8);
}

/* the letters of s at at, and their count, or 0 */
static int model_match(const unsigned short *id, int at, const char *s)
{
    int i = 0;
    while (s[i] && at + i < MODEL_LEN
           && model_char(id, at + i) == (unsigned char)s[i])
        i++;
    return s[i] ? 0 : i;
}

static int model_has(const unsigned short *id, const char *s)
{
    for (int at = 0; at < MODEL_LEN; at++)
        if (model_match(id, at, s))
            return 1;
    return 0;
}

/* a word of the model that is s and then a digit, as MK3008GAL */
static int model_word(const unsigned short *id, const char *s)
{
    for (int at = 0; at < MODEL_LEN; at++)
    {
        if (at && model_char(id, at - 1) != ' ')
            continue;
        const int n = model_match(id, at, s);
        if (n && at + n < MODEL_LEN)
        {
            const int c = model_char(id, at + n);
            if (c >= '0' && c <= '9')
                return 1;
        }
    }
    return 0;
}

/* printable, with a letter or digit: not blank or unread */
static int model_readable(const unsigned short *id)
{
    int letters = 0;
    for (int i = 0; i < MODEL_LEN; i++)
    {
        const int c = model_char(id, i);
        if (c && (c < ' ' || c > '~'))
            return 0;
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')
            || (c >= 'a' && c <= 'z'))
            letters++;
    }
    return letters > 0;
}

static int model_is_disk(const unsigned short *id)
{
    return model_has(id, "TOSHIBA") || model_has(id, "SAMSUNG")
        || model_has(id, "HITACHI") || model_word(id, "MK")
        || model_word(id, "HS") || model_word(id, "HTC")
        || model_word(id, "HTS");
}

int ata_identify_says_flash(const unsigned short *id,
                            int unknown_model_is_flash)
{
    const unsigned short rate = id[217];
    const int speed = rate >= 0x0401 && rate <= 0xfffe;
    const int microdrive = id[160] & (1 << 15);

    return rate == 0x0001 || rate == 0x0100         /* solid state */
        || (id[168] & 0x0f) >= 0x06                 /* flash form factor */
        || (id[169] & (1 << 0))                     /* TRIM */
        || id[163] > 0                              /* CF advanced timing */
        || ((id[83] & 0xc004) == 0x4004 && !microdrive)    /* CFA, valid */
        || ((id[0] == 0x848a || id[0] == 0x844a)    /* CF signature */
            && !microdrive && !speed)
        || model_has(id, "iFlash")
        || (unknown_model_is_flash && !speed && !microdrive
            && model_readable(id) && !model_is_disk(id));
}
