/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Room: the early reflections of a small room around a pair of speakers in
 * front of the listener, and the room's echo after them.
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
#ifndef ROOM_H
#define ROOM_H

#include <stdbool.h>

enum
{
    ROOM_OFF = 0,
    ROOM_SMALL,
    ROOM_MEDIUM,
    ROOM_LARGE,
};

/* Room Reflections' choices */
enum
{
    ROOM_REFLECT_8 = 0,
    ROOM_REFLECT_8_HALF,
    ROOM_REFLECT_6,
    ROOM_REFLECT_4,
};

/* Each change fades over 20 ms, while the music plays */
void dsp_room_set_preset(int preset);           /* ROOM_OFF.. ROOM_LARGE */
void dsp_room_set_level(int percent);
void dsp_room_set_reflections(int choice);      /* ROOM_REFLECT_* */
void dsp_room_set_tail(bool on);

#endif /* ROOM_H */
