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
 * The theme and game lists against what is on the player. rbutil.log holds
 * a section per install, "Theme: <name>" or "Game: <name>", each file in it
 * keyed to the list's version at the time; an item whose list version
 * differs has been republished.
 ****************************************************************************/

#ifndef PODBOXLISTS_H
#define PODBOXLISTS_H

#include <QString>
#include <QStringList>

class QListWidgetItem;
class ZipInstaller;

namespace PodboxLists {

/* The version installed under that rbutil.log section, or empty. */
QString installedVersion(const QString& mountpoint, const QString& section);

/* Whether a list item installed under section is behind listVersion. */
bool isUpdate(const QString& mountpoint, const QString& section,
              const QString& listVersion);

/* Ticks and marks a list row whose item is installed and behind. */
void markUpdate(QListWidgetItem* item, const QString& section,
                const QString& listVersion);

/* A list of bare carts (.pbg) is copied into Games/ at the player's root,
 * which the Arcade searches and a firmware install leaves alone; anything
 * else is unzipped onto the root. */
void setDestination(ZipInstaller* installer, const QStringList& urls);

/* How many items of a list file (logged under prefix) are behind. */
int countUpdates(const QString& mountpoint, const QString& listFile,
                 const QString& prefix);

}

#endif
