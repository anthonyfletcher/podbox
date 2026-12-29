/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026 PodBox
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
#ifndef VIDEO_SW_H
#define VIDEO_SW_H

#include <stdbool.h>
#include "hw_video_decoder.h"

/* The decoder of codec (VIDEO_*): the hardware's where it has one, else
 * one on the CPU (HAVE_SW_VIDEO_DECODER); NULL when there is neither */
const struct hw_video_decoder_api *video_decoder(int codec);

/* Whether api decodes on the CPU */
bool video_decoder_on_cpu(const struct hw_video_decoder_api *api);

#endif /* VIDEO_SW_H */
