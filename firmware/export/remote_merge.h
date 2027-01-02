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
#ifndef REMOTE_MERGE_H
#define REMOTE_MERGE_H

#include "button.h"

#ifdef BUTTON_MAIN
/* Multimedia codes reuse BUTTON_MAIN bits (PLAYPAUSE=SELECT, VOLUME_UP=PLAY,
 * etc.), so the wheel and a remote -- the 6G's inline remote, a USB
 * headset -- are kept mutually exclusive. A held wheel button keeps
 * ownership so the remote cannot drop or re-press it; leaving either source
 * holds the shared bits at zero for two ticks so button_read()'s two-tick
 * debounce cleanly releases the outgoing source before the opposite source
 * takes over. */
enum remote_merge_owner {
    REMOTE_OWNER_NONE = 0,
    REMOTE_OWNER_WHEEL,
    REMOTE_OWNER_REMOTE,
};

struct remote_button_merge {
    unsigned char owner;
    unsigned char prev_owner;
    unsigned char gap_ticks;
};

static inline int remote_merge_buttons(struct remote_button_merge *m,
                                      int btn, int remote)
{
    int wheel = btn & BUTTON_MAIN;
    int other = btn & ~BUTTON_MAIN;

    if (m->owner == REMOTE_OWNER_WHEEL)
    {
        if (wheel)
            return btn;
        m->owner = REMOTE_OWNER_NONE;
        m->prev_owner = REMOTE_OWNER_WHEEL;
        m->gap_ticks = 1;
        return other;
    }

    if (m->owner == REMOTE_OWNER_REMOTE)
    {
        if (remote && !wheel)
            return other | remote;
        m->owner = REMOTE_OWNER_NONE;
        m->prev_owner = REMOTE_OWNER_REMOTE;
        m->gap_ticks = 1;
        return other;
    }

    if (m->gap_ticks > 0)
    {
        m->gap_ticks--;
        if (m->prev_owner == REMOTE_OWNER_WHEEL && wheel)
        {
            m->owner = REMOTE_OWNER_WHEEL;
            m->gap_ticks = 0;
            return btn;
        }
        if (m->prev_owner == REMOTE_OWNER_REMOTE && remote && !wheel)
        {
            m->owner = REMOTE_OWNER_REMOTE;
            m->gap_ticks = 0;
            return other | remote;
        }
        return other;
    }

    if (wheel)
    {
        m->owner = REMOTE_OWNER_WHEEL;
        return btn;
    }
    if (remote)
    {
        m->owner = REMOTE_OWNER_REMOTE;
        return other | remote;
    }
    return other;
}
#endif /* BUTTON_MAIN */

#endif /* REMOTE_MERGE_H */
