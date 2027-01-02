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
 * The install tab as the PodBox Installer shows it: no fonts or manual rows,
 * since the firmware zip carries the fonts and there is no manual, and the
 * plugin-data row turned into Games, which installs from the games list
 * through a second theme window.
 ****************************************************************************/

#ifndef PODBOXINSTALLTAB_H
#define PODBOXINSTALLTAB_H

#include <QString>
#include "ui_selectiveinstallwidgetfrm.h"

class ThemesInstallWindow;

namespace PodboxInstallTab {

/* Rearranges the tab and returns the games window. */
ThemesInstallWindow* setup(QWidget* owner, Ui::SelectiveInstallWidget& ui);

/* Points the games window at build-info's list, and hides the row for a
 * player without the Arcade. */
void update(Ui::SelectiveInstallWidget& ui, ThemesInstallWindow* games,
            const QString& target);

}

#endif
