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

#include <QGroupBox>
#include <QPushButton>
#include "podboxinstalltab.h"
#include "themesinstallwindow.h"
#include "playerbuildinfo.h"

namespace PodboxInstallTab {

static const char games_button[] = "podboxGamesCustomize";

ThemesInstallWindow* setup(QWidget* owner, Ui::SelectiveInstallWidget& ui)
{
    ui.fontsCheckbox->setChecked(false);
    ui.manualCheckbox->setChecked(false);
    for(QWidget* w : { (QWidget*)ui.fontsCheckbox, (QWidget*)ui.fontsLabel,
                       (QWidget*)ui.manualCheckbox, (QWidget*)ui.manualLabel,
                       (QWidget*)ui.manualCombobox })
        w->hide();

    /* One voice zip per player carries every language */
    ui.voiceCombobox->hide();
    ui.voiceLabel->setText(QObject::tr("Recorded voices for the menus, in "
                                       "twelve languages."));

    ui.themesLabel->setText(QObject::tr("Looks for the menus and the Now "
                                        "Playing screen."));
    ui.themesCustomize->setText(QObject::tr("Choose…"));

    ui.pluginDataCheckbox->setText(QObject::tr("&Games"));
    ui.pluginDataCheckbox->setChecked(false);
    ui.pluginDataLabe->setText(QObject::tr("Games for the Arcade."));

    ThemesInstallWindow* games = new ThemesInstallWindow(owner);
    games->setWindowTitle(QObject::tr("Install Games"));
    QGroupBox* details = games->findChild<QGroupBox*>("groupBox");
    if(details)
        details->setTitle(QObject::tr("Selected Game"));

    QPushButton* choose = new QPushButton(ui.themesCustomize->icon(),
                                          ui.themesCustomize->text(), owner);
    choose->setObjectName(games_button);
    ui.gridLayout_2->addWidget(choose, 6, 4);
    QObject::connect(choose, &QAbstractButton::clicked,
                     [games]() { games->show(); });
    QObject::connect(games, &ThemesInstallWindow::selected,
                     [&ui](int count) {
                         ui.pluginDataCheckbox->setChecked(count > 0); });
    return games;
}

void update(Ui::SelectiveInstallWidget& ui, ThemesInstallWindow* games,
            const QString& target)
{
    PlayerBuildInfo* info = PlayerBuildInfo::instance();
    QString url = info->serverValue("games_info_url").toString();
    games->setList(url, "Game: ");

    QString model = target.split('.').at(0);
    bool arcade = !url.isEmpty()
        && info->playerValue(target + "/games").toString() != "no"
        && info->playerValue(model + "/games").toString() != "no";
    QWidget* choose = ui.pluginDataCheckbox->parentWidget()
        ->findChild<QWidget*>(games_button);
    for(QWidget* w : { (QWidget*)ui.pluginDataCheckbox,
                       (QWidget*)ui.pluginDataLabe, choose })
        if(w)
            w->setVisible(arcade);
    if(!arcade)
        ui.pluginDataCheckbox->setChecked(false);
}

}
