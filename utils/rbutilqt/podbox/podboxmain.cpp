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

#include <QAction>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QSvgWidget>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QTextBrowser>
#include <QVBoxLayout>

#include "podboxmain.h"
#include "podboxversion.h"
#include "podboxlists.h"
#include "podboxh2.h"
#include "podboxlibrary.h"
#include "podboxstyle.h"
#include "playerbuildinfo.h"
#include "rbsettings.h"
#include "rockboxinfo.h"
#include "httpget.h"
#include "zipinstaller.h"
#include "progressloggergui.h"
#include "utils.h"
#include "gitversion.h"
#include "Logger.h"

static const char help_url[] = "https://github.com/anthonyfletcher/podbox#readme";

PodboxMain::PodboxMain(QMainWindow* window)
    : QObject(window), m_window(window)
{
    setObjectName("podboxMain");
    brand();

    /* Under the device line: the version, then the buttons */
    QGroupBox* device = m_window->findChild<QGroupBox*>("groupBoxDevice");
    QGridLayout* grid = qobject_cast<QGridLayout*>(device->layout());
    m_status = new QLabel(device);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::RichText);
    grid->addWidget(m_status, 2, 1, 1, 3);
    QHBoxLayout* buttons = new QHBoxLayout;
    m_update = new QPushButton(tr("&Update"), device);
    m_extras = new QPushButton(device);
    buttons->addWidget(m_update);
    buttons->addWidget(m_extras);
    buttons->addStretch();
    grid->addLayout(buttons, 3, 1, 1, 3);
    m_update->hide();
    m_extras->hide();
    connect(m_update, &QAbstractButton::clicked, this, &PodboxMain::startUpdate);
    connect(m_extras, &QAbstractButton::clicked, this, &PodboxMain::showExtras);

    connect(&m_poll, &QTimer::timeout, this, &PodboxMain::poll);
    m_poll.start(2000);
    poll();
}

void PodboxMain::brand(void)
{
    m_window->setWindowTitle(tr("PodBox Installer"));
    m_window->setWindowIcon(QIcon(":/podbox/podbox-app-icon.svg"));

    QSvgWidget* logo = m_window->findChild<QSvgWidget*>("logoLabel");
    bool dark = m_window->palette().color(QPalette::Window).lightness() < 128;
    logo->load(QLatin1String(dark ? ":/podbox/podbox-horizontal-on-dark.svg"
                                  : ":/podbox/podbox-horizontal.svg"));
    /* The lockup is 987 x 256 */
    logo->setFixedSize(239, 62);
    logo->setToolTip(tr("PodBox Installer: installs and updates PodBox, "
                        "and its themes and games."));
    logo->setAccessibleName(tr("PodBox logo"));

    /* The player speaks with its own voice: no talk or voice files to make */
    QTabWidget* tabs = m_window->findChild<QTabWidget*>("tabWidget");
    QWidget* speech = m_window->findChild<QWidget*>("accessibility");
    if(tabs && speech)
        tabs->removeTab(tabs->indexOf(speech));
    QWidget* install = m_window->findChild<QWidget*>("selective");
    QWidget* uninstall = m_window->findChild<QWidget*>("uninstall");
    if(tabs && install && uninstall) {
        tabs->setTabText(tabs->indexOf(install), tr("&Install"));
        tabs->setTabText(tabs->indexOf(uninstall), tr("&Backup && Uninstall"));
        tabs->insertTab(tabs->indexOf(install) + 1, new PodboxLibrary(tabs),
                        tr("&Library"));
    }
    QPushButton* go = m_window->findChild<QPushButton*>("installButton");
    if(go)
        PodboxStyle::setPrimary(go);
    QMenu* speechMenu = m_window->findChild<QMenu*>("menuAccessibility");
    if(speechMenu)
        speechMenu->menuAction()->setVisible(false);
    for(const char* name : { "actionInstall_Rockbox_Utility_on_player",
                             "actionShow_Changelog" }) {
        QAction* a = m_window->findChild<QAction*>(name);
        if(a)
            a->setVisible(false);
    }
    QAction* help = m_window->findChild<QAction*>("action_Help");
    if(help) {
        disconnect(help, &QAction::triggered, nullptr, nullptr);
        connect(help, &QAction::triggered,
                []() { QDesktopServices::openUrl(QUrl(help_url)); });
    }
}

void PodboxMain::trimConfig(QDialog* config)
{
    /* The TTS engine and encoder only make talk and voice files */
    QTabWidget* tabs = config->findChild<QTabWidget*>("tabConfiguration");
    QWidget* tts = config->findChild<QWidget*>("tabTts");
    if(tabs && tts)
        tabs->removeTab(tabs->indexOf(tts));
}

void PodboxMain::buildInfoReady(void)
{
    m_info = true;
    m_listsFor.clear();
    /* The next poll refreshes, outside any other event loop */
    m_infoTime = QDateTime();
    checkSelf();
}

void PodboxMain::poll(void)
{
    /* A dialog or a download below runs its own event loop, in which the
     * timer fires again */
    if(m_busy)
        return;
    m_busy = true;
    pollPlayer();
    m_busy = false;
}

void PodboxMain::pollPlayer(void)
{
    QString current = RbSettings::value(RbSettings::Mountpoint).toString();
    QString found;
    if(!current.isEmpty() && QFileInfo(current).isDir()) {
        found = current;
    }
    else {
        const QStringList mounts = Utils::mountpoints();
        for(const QString& m : mounts) {
            if(QFileInfo::exists(m + "/.rockbox/rockbox-info.txt")) {
                found = m;
                break;
            }
        }
        if(!found.isEmpty()) {
            /* A player that is not the configured one: make it the one */
            RockboxInfo info(found);
            QString target = info.target();
            QString platform = RbSettings::value(RbSettings::Platform).toString();
            LOG_INFO() << "PodBox player found at" << found << target;
            RbSettings::setValue(RbSettings::Mountpoint, found);
            bool ask = false;
            if(platform.split('.').at(0) != target) {
                /* The H2 family shares one target: only the owner knows
                 * the player and its revision */
                if(target == "erosqnative")
                    ask = true;
                else if(!PlayerBuildInfo::instance()->playerValue(
                            target + "/name").toString().isEmpty())
                    RbSettings::setValue(RbSettings::Platform, target);
            }
            RbSettings::sync();
            if(ask) {
                QMessageBox::information(m_window, tr("Choose your player"),
                    tr("This player is one of the HiFi Walker H2, AIGO Eros Q "
                       "and Surfans F20. Choose which, by the Version shown "
                       "under System Settings > About The Player on its "
                       "original firmware."));
                QMetaObject::invokeMethod(m_window, "configDialog");
            }
            else {
                QMetaObject::invokeMethod(m_window, "updateSettings");
            }
        }
    }

    bool connected = !found.isEmpty();
    QDateTime t = QFileInfo(found + "/.rockbox/rockbox-info.txt").lastModified();
    if(connected != m_connected || found != m_mountpoint || t != m_infoTime) {
        m_connected = connected;
        m_mountpoint = found;
        m_infoTime = t;
        refresh();
    }
}

void PodboxMain::refresh(void)
{
    m_update->hide();
    if(!m_connected) {
        m_status->setText(tr("<b>No player found.</b> Connect it so that it "
                             "shows up as a drive, or choose it with Change."));
        m_extras->hide();
        return;
    }

    RockboxInfo info(m_mountpoint);
    QString installed = info.version();
    bool podbox = PodboxVersion::onPlayer(m_mountpoint);
    QString release = m_info ? PlayerBuildInfo::instance()->value(
        PlayerBuildInfo::BuildVersion, PlayerBuildInfo::TypeRelease).toString()
        : QString();
    QString have = PodboxVersion::display(installed);
    QString latest = PodboxVersion::display(release);

    switch(PodboxVersion::compare(installed, release, podbox)) {
    case PodboxVersion::NotPodbox:
        m_status->setText(tr("No PodBox on this player yet. Install it "
                             "below."));
        break;
    case PodboxVersion::NoRelease:
        m_status->setText(m_info
            ? tr("PodBox %1 installed.").arg(have)
            : tr("PodBox %1 installed. Looking for the latest release...")
                  .arg(have));
        break;
    case PodboxVersion::UpToDate:
        m_status->setText(tr("PodBox %1, up to date.").arg(have));
        break;
    case PodboxVersion::UpdateAvailable:
        m_status->setText(tr("<b>PodBox %1 installed, %2 available.</b>")
                          .arg(have, latest));
        m_update->show();
        break;
    case PodboxVersion::NewerThanRelease:
        m_status->setText(tr("PodBox %1, newer than the latest release "
                             "(%2).").arg(have, latest));
        break;
    case PodboxVersion::LocalBuild:
        m_status->setText(tr("PodBox %1, a local build.").arg(have));
        break;
    }

    if(info.target() == "erosqnative") {
        QString done = PodboxH2::chores(m_window, m_mountpoint, podbox);
        if(!done.isEmpty())
            m_window->statusBar()->showMessage(done, 10000);
    }

    if(m_info && podbox && m_listsFor != m_mountpoint) {
        m_listsFor = m_mountpoint;
        checkLists();
    }
}

QString PodboxMain::fetch(const QString& url)
{
    if(url.isEmpty())
        return QString();
    HttpGet get;
    get.setCache(false);
    QEventLoop loop;
    QNetworkReply::NetworkError result = QNetworkReply::NoError;
    connect(&get, &HttpGet::done, [&](QNetworkReply::NetworkError e) {
        result = e;
        loop.quit();
    });
    get.getFile(QUrl(url));
    loop.exec();
    if(result != QNetworkReply::NoError || get.httpResponse() != 200) {
        LOG_WARNING() << "could not fetch" << url << get.errorString();
        return QString();
    }
    return QString::fromUtf8(get.readAll());
}

void PodboxMain::startUpdate(void)
{
    PlayerBuildInfo* pbi = PlayerBuildInfo::instance();
    QString release = pbi->value(PlayerBuildInfo::BuildVersion,
                                 PlayerBuildInfo::TypeRelease).toString();
    QString upgrade = fetch(pbi->serverValue("notes/upgrade_url").toString());
    QString changes = fetch(pbi->serverValue("notes/changes_url").toString());

    QString text;
    if(!upgrade.trimmed().isEmpty())
        text += "## " + tr("Before you update") + "\n\n" + upgrade + "\n\n";
    if(!changes.trimmed().isEmpty())
        text += "## " + tr("What has changed") + "\n\n" + changes;

    QDialog dialog(m_window);
    dialog.setWindowTitle(tr("Update PodBox to %1")
                          .arg(PodboxVersion::display(release)));
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QTextBrowser* notes = new QTextBrowser(&dialog);
    notes->setOpenExternalLinks(true);
    notes->setMarkdown(text.isEmpty() ? tr("No release notes found.") : text);
    layout->addWidget(notes);
    QLabel* keep = new QLabel(tr("Your settings and library are kept. Changes "
                                 "you made to the files of the themes that come "
                                 "with PodBox are replaced."), &dialog);
    keep->setWordWrap(true);
    layout->addWidget(keep);
    QDialogButtonBox* box = new QDialogButtonBox(&dialog);
    box->addButton(tr("&Update"), QDialogButtonBox::AcceptRole);
    box->addButton(QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(box);
    dialog.resize(560, 480);
    if(dialog.exec() != QDialog::Accepted)
        return;

    ProgressLoggerGui* logger = new ProgressLoggerGui(m_window);
    logger->show();
    ZipInstaller* zip = new ZipInstaller(this);
    QString url = pbi->value(PlayerBuildInfo::BuildUrl,
                             PlayerBuildInfo::TypeRelease).toString();
    QString mountpoint = m_mountpoint;
    zip->setUrl(url);
    zip->setLogSection("Rockbox (Base)");
    zip->setLogVersion(release);
    zip->setMountPoint(mountpoint);
    if(!RbSettings::value(RbSettings::CacheDisabled).toBool())
        zip->setCache(true);
    connect(zip, &ZipInstaller::logItem, logger, &ProgressLoggerGui::addItem);
    connect(zip, &ZipInstaller::logProgress, logger, &ProgressLoggerGui::setProgress);
    connect(logger, &ProgressLoggerGui::aborted, zip, &ZipInstaller::abort);
    connect(zip, &ZipInstaller::done, [this, logger, zip, mountpoint](bool error) {
        if(!error) {
            /* The Windows tools PodBox shipped before the installer took
             * over their work: an update unzips over the player and would
             * never remove them */
            QDir(mountpoint + "/.rockbox/tools").removeRecursively();
            logger->addItem(tr("PodBox is up to date. Eject the player "
                               "before unplugging it."), LOGOK);
        }
        logger->setFinished();
        zip->deleteLater();
        m_infoTime = QDateTime();
        m_listsFor.clear();
    });
    zip->install();
}

void PodboxMain::checkLists(void)
{
    PlayerBuildInfo* pbi = PlayerBuildInfo::instance();
    QString platform = RbSettings::value(RbSettings::Platform).toString();
    QString theme = pbi->value(PlayerBuildInfo::ThemeName).toString();
    if(theme.isEmpty())
        theme = platform.split('.').at(0);
    QString themesUrl = pbi->serverValue("themes_info_url").toString();
    themesUrl.replace("%TARGET%", theme);

    QString model = platform.split('.').at(0);
    bool arcade = pbi->playerValue(platform + "/games").toString() != "no"
        && pbi->playerValue(model + "/games").toString() != "no";
    QString gamesUrl = arcade ? pbi->serverValue("games_info_url").toString()
                              : QString();

    auto count = [this](const QString& url, const char* prefix) {
        QString text = fetch(url);
        if(text.isEmpty())
            return 0;
        QTemporaryFile f;
        if(!f.open())
            return 0;
        f.write(text.toUtf8());
        f.close();
        return PodboxLists::countUpdates(m_mountpoint, f.fileName(), prefix);
    };
    m_themeUpdates = count(themesUrl, "Theme: ");
    m_gameUpdates = count(gamesUrl, "Game: ");

    if(m_themeUpdates + m_gameUpdates == 0) {
        m_extras->hide();
        return;
    }
    QStringList parts;
    if(m_themeUpdates)
        parts << (m_themeUpdates == 1 ? tr("1 theme update")
                  : tr("%1 theme updates").arg(m_themeUpdates));
    if(m_gameUpdates)
        parts << (m_gameUpdates == 1 ? tr("1 game update")
                  : tr("%1 game updates").arg(m_gameUpdates));
    m_extras->setText(parts.join(", "));
    m_extras->show();
}

void PodboxMain::showExtras(void)
{
    QTabWidget* tabs = m_window->findChild<QTabWidget*>("tabWidget");
    QWidget* install = m_window->findChild<QWidget*>("selective");
    if(tabs && install)
        tabs->setCurrentWidget(install);
    /* Only the updates: the firmware, bootloader and voice are not
     * installed again with them */
    for(const char* name : { "bootloaderCheckbox", "rockboxCheckbox",
                             "voiceCheckbox" }) {
        QCheckBox* c = m_window->findChild<QCheckBox*>(name);
        if(c)
            c->setChecked(false);
    }
    const char* name = m_themeUpdates ? "themesCustomize"
                                      : "podboxGamesCustomize";
    QPushButton* b = m_window->findChild<QPushButton*>(name);
    if(b)
        b->click();
}

void PodboxMain::checkSelf(void)
{
    PlayerBuildInfo* pbi = PlayerBuildInfo::instance();
    QString latest = pbi->serverValue("installer/version").toString();
    QString url = pbi->serverValue("installer/url").toString();
    if(latest.isEmpty() || latest <= QString(BUILDDATE))
        return;
    m_window->statusBar()->showMessage(
        tr("A newer PodBox Installer is available."));
    QMessageBox::information(m_window, tr("PodBox Installer update"),
        tr("<b>A newer PodBox Installer is available.</b><br/><br/>"
           "Get it from <a href='%1'>%1</a>").arg(url));
}
