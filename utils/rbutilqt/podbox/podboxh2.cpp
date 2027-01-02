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

#include <QApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>
#include "podboxh2.h"
#include "rbsettings.h"
#include "h2_btfile.h"

namespace PodboxH2 {

static void collect(const char* line, void* ctx)
{
    static_cast<QStringList*>(ctx)->append(QString::fromLocal8Bit(line));
}

/* Copies the dump to the computer and writes the Bluetooth file from it. */
static void backup(QWidget* parent, const QString& mountpoint,
                   const QString& flash)
{
    QString dir = QStandardPaths::writableLocation(
        QStandardPaths::DocumentsLocation) + "/PodBox H2 backups";
    QDir().mkpath(dir);
    QString platform = RbSettings::value(RbSettings::Platform).toString();
    QString copy = QString("%1/flash-%2-%3.img").arg(dir, platform,
        QDate::currentDate().toString("yyyy-MM-dd"));
    for(int n = 2; QFileInfo::exists(copy); n++)
        copy = QString("%1/flash-%2-%3-%4.img").arg(dir, platform,
            QDate::currentDate().toString("yyyy-MM-dd")).arg(n);

    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool copied = QFile::copy(flash, copy);
    QStringList lines;
    int written = h2_btfile_extract(
        QFile::encodeName(QDir::toNativeSeparators(flash)).constData(),
        QFile::encodeName(QDir::toNativeSeparators(
            mountpoint + "/.rockbox/bluetooth")).constData(),
        collect, &lines);
    QApplication::restoreOverrideCursor();

    QString text;
    text += copied ? QObject::tr("The backup is in %1.")
                         .arg(QDir::toNativeSeparators(copy))
                   : QObject::tr("<b>The backup could not be copied to "
                                 "%1.</b>").arg(QDir::toNativeSeparators(dir));
    text += "<br/><br/>";
    text += written > 0
        ? QObject::tr("The Bluetooth file is on the player: turn Bluetooth "
                      "on under System > Bluetooth.")
        : QObject::tr("<b>No Bluetooth file was written.</b><br/>%1")
              .arg(lines.join("<br/>"));
    if(!copied) {
        QMessageBox::warning(parent, QObject::tr("H2 backup"), text);
        return;
    }
    text += "<br/><br/>" + QObject::tr("Delete flash.img from the card? It "
                                       "takes 128 MB, and the backup is "
                                       "kept.");
    if(QMessageBox::question(parent, QObject::tr("H2 backup"), text,
                             QMessageBox::Yes | QMessageBox::No)
       == QMessageBox::Yes)
        QFile::remove(flash);
}

QString chores(QWidget* parent, const QString& mountpoint, bool podbox)
{
    QString message;

    /* The original firmware would offer the bootloader again. PodBox goes
     * on the card in the same run as update.upt, so only a PodBox that has
     * started (and saved its settings or begun its library) shows that the
     * bootloader is in. */
    QString upt = mountpoint + "/update.upt";
    bool started = QFileInfo::exists(mountpoint + "/.rockbox/config.cfg")
        || QFileInfo(mountpoint + "/.rockbox/library").isDir();
    if(podbox && started && QFileInfo::exists(upt) && QFile::remove(upt))
        message = QObject::tr("update.upt removed from the card: the "
                              "bootloader is installed.");

    /* Asked once for each dump */
    static QSet<QString> offered;
    QString flash = mountpoint + "/flash.img";
    QFileInfo fi(flash);
    QString key = QString("%1|%2|%3").arg(flash).arg(fi.size())
        .arg(fi.lastModified().toSecsSinceEpoch());
    if(fi.isFile() && !offered.contains(key)) {
        offered.insert(key);
        if(QMessageBox::question(parent, QObject::tr("H2 backup"),
            QObject::tr("The card holds flash.img, the dump of the player's "
                        "flash. Keep a copy on this computer and set up "
                        "Bluetooth from it?"),
            QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes)
            backup(parent, mountpoint, flash);
    }
    return message;
}

}
