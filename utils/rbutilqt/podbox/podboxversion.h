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
 * Whether the PodBox on a player is the latest release. A PodBox version is
 * the Version line of .rockbox/rockbox-info.txt: <commit>[M]-<yymmdd>, or
 * -<yymmdd> from a build with no commit to name.
 ****************************************************************************/

#ifndef PODBOXVERSION_H
#define PODBOXVERSION_H

#include <QDate>
#include <QString>

namespace PodboxVersion {

enum Status {
    NoRelease,          /* the release's version is not known */
    NotPodbox,          /* no PodBox on the player */
    UpToDate,
    UpdateAvailable,
    NewerThanRelease,   /* built after the latest release */
    LocalBuild,         /* built with uncommitted changes */
};

struct Parsed {
    bool valid = false;
    QString commit;     /* empty for a date-only version */
    bool modified = false;
    QDate date;
};

Parsed parse(const QString& version);

/* installed: the player's Version line. podbox: whether the player carries
 * PodBox's files at all, since upstream Rockbox's daily builds use the same
 * version form. */
Status compare(const QString& installed, const QString& release, bool podbox);

/* "28 Dec 2026", or the version itself when it does not parse. */
QString display(const QString& version);

/* Whether the drive carries PodBox's own files: the Explain text, which
 * every PodBox zip ships and upstream's never does. */
bool onPlayer(const QString& mountpoint);

}

#endif
