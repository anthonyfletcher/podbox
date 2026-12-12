/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 by Hemant Kumar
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
#ifndef __MIKEY_TARGET_H__
#define __MIKEY_TARGET_H__

/* "Mikey" is the internal controller for the headphone jack microphone
 * and inline remote (I2C bus 0, address 0x72). */

/* Low-level register access. */
unsigned char mikey_read(int address);
int  mikey_write(int address, unsigned char val);
void mikey_reset(void);
int  mikey_probe(unsigned char *reg0);

/* Recording-path handover: while the jack mic is enabled the remote
 * polling backs off and Mikey stays in plain mic-bias mode. */
void mikey_set_mic_capture(bool enable);

/* Inline-remote button support. mikey_init() starts a polling thread;
 * mikey_button_read() returns the current button mask (multimedia key
 * codes, handled globally by default_event_handler: PLAYPAUSE, NEXT or
 * PREV for the centre button, VOLUME_UP/DOWN for volume; BUTTON_NONE if
 * nothing pressed) and is safe to call from the button tick. Whether the centre
 * button's clicks are counted into next/previous is set from the
 * application layer, so mikey_set_track_skip() is declared in button.h
 * with the codes it produces. */
void mikey_init(void);
int  mikey_button_read(void);

/* True once the controller has ever ACKed the bus (it only responds
 * while the jack is occupied, so this latches on first insertion;
 * stays false on the early 2007 models, which lack the chip). Shown
 * in the hardware debug screen. */
bool mikey_present(void);

#ifdef BUTTON_MAIN
/* Inline-remote multimedia codes reuse BUTTON_MAIN bits (PLAYPAUSE=SELECT,
 * VOLUME_UP=PLAY, etc.), so wheel and inline-remote inputs are kept
 * mutually exclusive. A held wheel button keeps ownership so the remote
 * cannot drop or re-press it; leaving either source holds the shared bits
 * at zero for two ticks so button_read()'s two-tick debounce cleanly
 * releases the outgoing source before the opposite source takes over. */
enum mikey_merge_owner {
    MIKEY_OWNER_NONE = 0,
    MIKEY_OWNER_WHEEL,
    MIKEY_OWNER_REMOTE,
};

struct mikey_button_merge {
    unsigned char owner;
    unsigned char prev_owner;
    unsigned char gap_ticks;
};

static inline int mikey_merge_buttons(struct mikey_button_merge *m,
                                      int btn, int remote)
{
    int wheel = btn & BUTTON_MAIN;
    int other = btn & ~BUTTON_MAIN;

    if (m->owner == MIKEY_OWNER_WHEEL)
    {
        if (wheel)
            return btn;
        m->owner = MIKEY_OWNER_NONE;
        m->prev_owner = MIKEY_OWNER_WHEEL;
        m->gap_ticks = 1;
        return other;
    }

    if (m->owner == MIKEY_OWNER_REMOTE)
    {
        if (remote && !wheel)
            return other | remote;
        m->owner = MIKEY_OWNER_NONE;
        m->prev_owner = MIKEY_OWNER_REMOTE;
        m->gap_ticks = 1;
        return other;
    }

    if (m->gap_ticks > 0)
    {
        m->gap_ticks--;
        if (m->prev_owner == MIKEY_OWNER_WHEEL && wheel)
        {
            m->owner = MIKEY_OWNER_WHEEL;
            m->gap_ticks = 0;
            return btn;
        }
        if (m->prev_owner == MIKEY_OWNER_REMOTE && remote && !wheel)
        {
            m->owner = MIKEY_OWNER_REMOTE;
            m->gap_ticks = 0;
            return other | remote;
        }
        return other;
    }

    if (wheel)
    {
        m->owner = MIKEY_OWNER_WHEEL;
        return btn;
    }
    if (remote)
    {
        m->owner = MIKEY_OWNER_REMOTE;
        return other | remote;
    }
    return other;
}
#endif /* BUTTON_MAIN */

#endif /* __MIKEY_TARGET_H__ */
