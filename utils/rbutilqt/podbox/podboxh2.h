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
 * What the H2 family's guide leaves to the computer once the card is back:
 * update.upt removed after the bootloader is in, and a flash.img from the
 * bootloader's Dump entire flash kept on the computer and turned into the
 * Bluetooth file, which no zip can carry.
 ****************************************************************************/

#ifndef PODBOXH2_H
#define PODBOXH2_H

#include <QString>

class QWidget;

namespace PodboxH2 {

/* Does whatever the card needs, asking where it must. podbox: whether
 * PodBox is on the card. Returns a line for the status bar, or empty. */
QString chores(QWidget* parent, const QString& mountpoint, bool podbox);

}

#endif
