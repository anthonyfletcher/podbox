/***************************************************************************
 * PodBox Installer
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 * A download named in rbutil.ini, build-info or a theme list is a path under
 * that file's base URL, or a full URL used as given. The full form lets one
 * list point at files on several hosts.
 ****************************************************************************/

#ifndef PODBOXURL_H
#define PODBOXURL_H

#include <QString>

inline QString podboxUrl(const QString& base, const QString& path)
{
    if(path.startsWith("https://") || path.startsWith("http://"))
        return path;
    return base + path;
}

#endif
