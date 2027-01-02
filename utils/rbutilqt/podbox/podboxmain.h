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
 * The PodBox Installer's part of the main window, reached by object name so
 * Rockbox Utility's window class needs only two calls:
 *   - branding: title, icon, logo, help, and the Accessibility tab and the
 *     configuration's TTS tab hidden, and the Library tab
 *     (podboxlibrary.cpp)
 *   - the player: a poll for a drive holding PodBox, which becomes the
 *     configured player when the configured one is gone
 *   - the status line: the installed version against the release, with
 *     Update, and how many listed themes and games have newer versions
 *   - the installer's own update, from build-info's [installer] section
 *   - the H2 family's chores (podboxh2.cpp)
 ****************************************************************************/

#ifndef PODBOXMAIN_H
#define PODBOXMAIN_H

#include <QObject>
#include <QTimer>
#include <QDateTime>

class QDialog;
class QMainWindow;
class QLabel;
class QPushButton;

class PodboxMain : public QObject
{
    Q_OBJECT

    public:
        PodboxMain(QMainWindow* window);
        /* build-info has been read: the release is known. */
        void buildInfoReady(void);
        /* Trims the configuration dialog to what the installer uses. */
        static void trimConfig(QDialog* config);

    private:
        void brand(void);
        void poll(void);
        void pollPlayer(void);
        void refresh(void);
        void startUpdate(void);
        void checkLists(void);
        void checkSelf(void);
        void showExtras(void);
        QString fetch(const QString& url);

        QMainWindow* m_window;
        QTimer m_poll;
        QLabel* m_status;
        QPushButton* m_update;
        QPushButton* m_extras;
        bool m_info = false;
        bool m_busy = false;
        bool m_connected = false;
        QString m_mountpoint;
        QDateTime m_infoTime;   /* rockbox-info.txt's, to see an install */
        QString m_listsFor;     /* the mountpoint the lists were checked for */
        int m_themeUpdates = 0;
        int m_gameUpdates = 0;
};

#endif
