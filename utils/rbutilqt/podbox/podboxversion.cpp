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
 ****************************************************************************/

#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include "podboxversion.h"

namespace PodboxVersion {

Parsed parse(const QString& version)
{
    static const QRegularExpression re(
        "^([0-9a-f]{7,40})?(M?)-([0-9]{2})([0-9]{2})([0-9]{2})$");
    Parsed p;
    auto m = re.match(version.trimmed());
    if(!m.hasMatch())
        return p;
    p.date = QDate(2000 + m.captured(3).toInt(), m.captured(4).toInt(),
                   m.captured(5).toInt());
    p.commit = m.captured(1);
    p.modified = !m.captured(2).isEmpty();
    p.valid = p.date.isValid();
    return p;
}

Status compare(const QString& installed, const QString& release, bool podbox)
{
    Parsed i = parse(installed);
    if(!podbox || !i.valid)
        return NotPodbox;
    if(i.modified)
        return LocalBuild;
    Parsed r = parse(release);
    if(!r.valid)
        return NoRelease;
    if(!i.commit.isEmpty() && i.commit == r.commit)
        return UpToDate;
    if(r.date > i.date)
        return UpdateAvailable;
    if(r.date < i.date)
        return NewerThanRelease;
    /* The same day: a date-only version cannot be told from the release
     * built that day, and two commits released on one day are two builds. */
    if(i.commit.isEmpty() || r.commit.isEmpty())
        return UpToDate;
    return UpdateAvailable;
}

QString display(const QString& version)
{
    Parsed p = parse(version);
    if(!p.valid)
        return version;
    return QLocale().toString(p.date, "d MMM yyyy");
}

bool onPlayer(const QString& mountpoint)
{
    return !mountpoint.isEmpty()
        && QFileInfo::exists(mountpoint + "/.rockbox/docs/settings-help.txt");
}

}
