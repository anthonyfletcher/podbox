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
 * The Library tab: runs the library jobs (podboxjobs.h) against the player,
 * each in a second copy of the installer, with their progress. Parts:
 *   - the page: one row per job, and Update All
 *   - running: the queue of jobs, and each run
 *   - progress: the jobs' "@progress" lines, shown as a bar and a file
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
class QToolButton;

class PodboxLibrary : public QWidget
{
    Q_OBJECT

    public:
        PodboxLibrary(QTabWidget* tabs);

    private:
        QString check(void);
        void start(const QStringList& jobs);
        void next(void);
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
        QStringList m_queue;
        QString m_job;
        QString m_stopFile;
        QByteArray m_pending;
        bool m_stopped = false;
};

#endif
