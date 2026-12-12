/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2021 Solomon Peachy, Dana Conrad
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
#ifndef _BUTTON_TARGET_H_
#define _BUTTON_TARGET_H_

/* Main unit's buttons */
#define BUTTON_POWER       0x00000001
#define BUTTON_MENU        0x00000002
#define BUTTON_BACK        0x00000004
#define BUTTON_PLAY        0x00000008
#define BUTTON_NEXT        0x00000010
#define BUTTON_PREV        0x00000020
#define BUTTON_VOL_UP      0x00000040
#define BUTTON_VOL_DOWN    0x00000080
#define BUTTON_SCROLL_BACK 0x00000100
#define BUTTON_SCROLL_FWD  0x00000200

#define BUTTON_MAIN  (BUTTON_POWER | BUTTON_MENU | BUTTON_BACK | BUTTON_PREV | \
                      BUTTON_NEXT | BUTTON_PLAY | BUTTON_VOL_UP | BUTTON_VOL_DOWN | BUTTON_SCROLL_BACK | BUTTON_SCROLL_FWD)

#define BUTTON_LEFT BUTTON_PREV
#define BUTTON_RIGHT BUTTON_NEXT

/* A car's or dock's buttons over USB iAP, the iPods' remote codes */
#ifdef USB_ENABLE_IAP
#define BUTTON_RC_DOWN          0x01000000
#define BUTTON_RC_UP            0x00800000
#define BUTTON_RC_SELECT        0x00400000
#define BUTTON_RC_MENU          0x00200000
#define BUTTON_RC_PLAY          0x00100000
#define BUTTON_RC_STOP          0x00080000
#define BUTTON_RC_LEFT          0x00040000
#define BUTTON_RC_RIGHT         0x00020000
#define BUTTON_RC_VOL_UP        0x00010000
#define BUTTON_RC_VOL_DOWN      0x00008000
#define BUTTON_RC_NEXT_ALBUM    0x00004000
#define BUTTON_RC_PREV_ALBUM    0x00002000
#define BUTTON_RC_NEXT_PLAYLIST 0x00001000
#define BUTTON_RC_PREV_PLAYLIST 0x00000800

#define BUTTON_REMOTE (BUTTON_RC_UP|BUTTON_RC_DOWN \
                |BUTTON_RC_SELECT|BUTTON_RC_MENU \
                |BUTTON_RC_PLAY|BUTTON_RC_STOP \
                |BUTTON_RC_LEFT|BUTTON_RC_RIGHT\
                |BUTTON_RC_VOL_UP|BUTTON_RC_VOL_DOWN \
                |BUTTON_RC_NEXT_ALBUM|BUTTON_RC_PREV_ALBUM \
                |BUTTON_RC_NEXT_PLAYLIST|BUTTON_RC_PREV_PLAYLIST)
#endif

/* Software power-off */
#define POWEROFF_BUTTON BUTTON_POWER
#define POWEROFF_COUNT  25

#endif /* _BUTTON_TARGET_H_ */
