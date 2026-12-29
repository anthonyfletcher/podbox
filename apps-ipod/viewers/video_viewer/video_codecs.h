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
#ifndef VIDEO_CODECS_H
#define VIDEO_CODECS_H

#include "config.h"

/* VIDEO_CODECS: the VIDEO_* codecs the player decodes: the decoders that
 * return pictures (in hardware or on the CPU), or on the 5G both in the
 * BCM2722's images */
#if defined(HAVE_VIDEO_DECODER)
#define VIDEO_CODECS HAVE_VIDEO_DECODER
#elif defined(HAVE_BCMFW_VIDEO)
#define VIDEO_CODECS (VIDEO_H264 | VIDEO_MPEG4 | VIDEO_H263 | \
                      VIDEO_MPEG4_ASP)
#endif

/* The codecs lib/mp4v decodes, wherever it runs */
#define VIDEO_MP4V_CODECS (VIDEO_MPEG4 | VIDEO_H263 | VIDEO_MPEG4_ASP)

#endif /* VIDEO_CODECS_H */
