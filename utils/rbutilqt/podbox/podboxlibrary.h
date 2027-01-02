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
 * The Library tab: runs the player's own desktop tools against it, the
 * database, art cache and sound analysis, with their progress. The tools
 * ship in the player's .rockbox/tools/ with the firmware they match: the
 * Windows ones there, the Linux and macOS ones in linux/ and macos/ beside
 * them. Parts:
 *   - the page: one row per tool, and Update All
 *   - running: where a tool is, and the run itself
 *   - progress: the tools' "@progress" lines, shown as a bar and a file
 ****************************************************************************/

#ifndef PODBOXLIBRARY_H
#define PODBOXLIBRARY_H

#include <QWidget>
#include <QProcess>
#include <QStringList>

class QLabel;
class QProgressBar;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTemporaryDir;
class QToolButton;

class PodboxLibrary : public QWidget
{
    Q_OBJECT

    public:
        PodboxLibrary(QTabWidget* tabs);

    private:
        void start(const QStringList& tools);
        void next(void);
        bool locate(const QString& tool, QString* program);
        void readOutput(void);
        void progress(const QString& line);
        void finished(int code, QProcess::ExitStatus status);
        void setRunning(bool running);
        void showDetails(bool show);
        QString root(void);

        QTabWidget* m_tabs;
        QList<QPushButton*> m_buttons;
        QPushButton* m_stop;
        QLabel* m_stage;
        QLabel* m_file;
        QProgressBar* m_bar;
        QPlainTextEdit* m_log;
        QToolButton* m_details;
        QProcess m_process;
        QTemporaryDir* m_copy = nullptr;
        QStringList m_queue;
        QString m_tool;
        QByteArray m_pending;
        bool m_oldTools = false;
        bool m_stopped = false;
};

#endif
