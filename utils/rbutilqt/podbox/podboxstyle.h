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
 * The installer's look: Qt's Fusion style, which follows the system's light
 * or dark mode, with PodBox orange as the accent, buttons and check boxes
 * drawn without Rockbox Utility's icons, and one orange primary button.
 ****************************************************************************/

#ifndef PODBOXSTYLE_H
#define PODBOXSTYLE_H

class QApplication;
class QPushButton;

namespace PodboxStyle {

/* Before any window is made */
void apply(QApplication& app);
/* The window's one main action, drawn in orange */
void setPrimary(QPushButton* button);

}

#endif
