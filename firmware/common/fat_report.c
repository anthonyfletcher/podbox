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
 * A few filesystem failures, and the disk driver's recoveries, held for a log. The filesystem cannot write a
 * log itself -- the failure is often inside a cache lock, and writing would
 * go back through the same code -- so it stores them here and the app layer
 * takes them later (apps-ipod/system/debug_log.c). Threads are cooperative
 * and neither side yields, so the ring needs no lock.
 ****************************************************************************/
#include "config.h"
#include "kernel.h"
#include "fat_report.h"

#define FAT_REPORT_HELD 32

static struct fat_report held[FAT_REPORT_HELD];
static unsigned int head, count, dropped_count;

void fat_report(int what, unsigned long a, long b)
{
    fat_report3(what, a, b, 0);
}

void fat_report3(int what, unsigned long a, long b, long c)
{
    if (count == FAT_REPORT_HELD)
    {
        dropped_count++;
        return;
    }
    struct fat_report *r = &held[(head + count++) % FAT_REPORT_HELD];
    r->tick = current_tick;
    r->what = what;
    r->a = a;
    r->b = b;
    r->c = c;
}

bool fat_report_take(struct fat_report *r, unsigned int *dropped)
{
    if (!count)
        return false;
    *r = held[head];
    head = (head + 1) % FAT_REPORT_HELD;
    *dropped = 0;
    if (!--count)
    {
        *dropped = dropped_count;
        dropped_count = 0;
    }
    return true;
}
