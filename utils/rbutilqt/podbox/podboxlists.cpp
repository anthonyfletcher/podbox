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

#include <QCoreApplication>
#include <QFont>
#include <QListWidgetItem>
#include <QSettings>
#include "podboxlists.h"
#include "rbsettings.h"
#include "zipinstaller.h"

namespace PodboxLists {

QString installedVersion(const QString& mountpoint, const QString& section)
{
    QSettings log(mountpoint + "/.rockbox/rbutil.log", QSettings::IniFormat);
    log.beginGroup(section);
    /* The keys are file paths, which QSettings reads as subgroups */
    const QStringList keys = log.allKeys();
    return keys.isEmpty() ? QString() : log.value(keys.first()).toString();
}

bool isUpdate(const QString& mountpoint, const QString& section,
              const QString& listVersion)
{
    QString installed = installedVersion(mountpoint, section);
    return !installed.isEmpty() && !listVersion.isEmpty()
        && installed != listVersion;
}

void markUpdate(QListWidgetItem* item, const QString& section,
                const QString& listVersion)
{
    QString mountpoint = RbSettings::value(RbSettings::Mountpoint).toString();
    if(!isUpdate(mountpoint, section, listVersion))
        return;
    QFont f = item->font();
    f.setBold(true);
    item->setFont(f);
    item->setToolTip(QCoreApplication::translate("PodboxLists",
                     "A newer version is available."));
    item->setSelected(true);
}

void setDestination(ZipInstaller* installer, const QStringList& urls)
{
    for(const QString& url : urls)
        if(!url.endsWith(".pbg", Qt::CaseInsensitive))
            return;
    QString games = "Games/";
    installer->setUnzip(false);
    installer->setTarget(games);
}

int countUpdates(const QString& mountpoint, const QString& listFile,
                 const QString& prefix)
{
    QSettings list(listFile, QSettings::IniFormat);
    int n = 0;
    for(const QString& group : list.childGroups()) {
        QString name = list.value(group + "/name").toString().trimmed();
        if(!name.isEmpty()
           && isUpdate(mountpoint, prefix + name,
                       list.value(group + "/version").toString()))
            n++;
    }
    return n;
}

}
