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
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QTimer>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include "podboxjobs.h"
#include "podboxlibrary.h"
#include "podboxstyle.h"
#include "rbsettings.h"

/* ---- the page ---------------------------------------------------------- */

PodboxLibrary::PodboxLibrary(QTabWidget* tabs)
    : QWidget(tabs), m_tabs(tabs)
{
    setObjectName("podboxLibrary");
    QVBoxLayout* page = new QVBoxLayout(this);

    QGroupBox* tools = new QGroupBox(tr("Bring the player's library up to "
                                        "date from this computer"), this);
    QGridLayout* grid = new QGridLayout(tools);
    grid->setColumnStretch(1, 1);
    QStringList all;
    int row = 0;
    for(const PodboxJob& job : podboxJobs()) {
        QLabel* title = new QLabel(job.title, tools);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        QLabel* about = new QLabel(job.about, tools);
        about->setWordWrap(true);
        QPushButton* go = new QPushButton(job.action, tools);
        QString name = job.name;
        all << name;
        connect(go, &QAbstractButton::clicked,
                this, [this, name]() { start({ name }); });
        grid->addWidget(title, row, 0, Qt::AlignTop);
        grid->addWidget(about, row, 1);
        grid->addWidget(go, row, 2, Qt::AlignTop);
        m_buttons << go;
        row++;
    }
    page->addWidget(tools);

    QGroupBox* run = new QGroupBox(tr("Progress"), this);
    QVBoxLayout* box = new QVBoxLayout(run);
    m_stage = new QLabel(tr("Connect the player, then choose what to bring "
                            "up to date."), run);
    m_bar = new QProgressBar(run);
    m_bar->setTextVisible(false);
    m_bar->setValue(0);
    m_file = new QLabel(run);
    m_file->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_log = new QPlainTextEdit(run);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    m_log->setMinimumHeight(m_log->fontMetrics().lineSpacing() * 6);
    box->addWidget(m_stage);
    box->addWidget(m_bar);
    box->addWidget(m_file);
    m_details = new QToolButton(run);
    m_details->setText(tr("Details"));
    m_details->setCheckable(true);
    m_details->setAutoRaise(true);
    m_details->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(m_details, &QAbstractButton::toggled,
            this, &PodboxLibrary::showDetails);
    box->addWidget(m_details);
    box->addWidget(m_log, 1);
    showDetails(false);
    page->addWidget(run);
    page->addStretch(1);

    QHBoxLayout* buttons = new QHBoxLayout;
    m_stop = new QPushButton(tr("&Stop"), this);
    m_stop->setEnabled(false);
    QPushButton* update = new QPushButton(tr("Update &All"), this);
    PodboxStyle::setPrimary(update);
    m_buttons << update;
    buttons->addWidget(m_stop);
    buttons->addStretch();
    buttons->addWidget(update);
    page->addLayout(buttons);

    connect(update, &QAbstractButton::clicked, this,
            [this, all]() { start(all); });
    /* The job finishes the file in hand, writes what it has done and ends
     * (pb_stop.h). The database is the one that cannot be stopped, and Stop
     * is off while it runs. A job that has not ended a minute later is
     * killed, so a hung one cannot hold the player. */
    m_stopFile = QDir::temp().filePath(
        QString("podbox-stop-%1").arg(QCoreApplication::applicationPid()));
    connect(m_stop, &QAbstractButton::clicked, this, [this]() {
        m_queue.clear();
        m_stopped = true;
        m_stop->setEnabled(false);
        QFile f(m_stopFile);
        f.open(QIODevice::WriteOnly);
        m_stage->setText(tr("Stopping after the file in hand…"));
        QTimer::singleShot(60000, this, [this]() {
            if(m_process.state() != QProcess::NotRunning)
                m_process.kill();
        });
    });
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyRead, this, &PodboxLibrary::readOutput);
    connect(&m_process, &QProcess::finished, this, &PodboxLibrary::finished);
    connect(&m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if(error != QProcess::FailedToStart)
            return;
        m_stage->setText(tr("%1 could not be started.")
                         .arg(podboxJob(m_job)->title));
        m_queue.clear();
        setRunning(false);
    });
}

/* ---- running ----------------------------------------------------------- */

QString PodboxLibrary::root(void)
{
    QString mount = RbSettings::value(RbSettings::Mountpoint).toString();
    if(mount.isEmpty() || !QDir(mount + "/.rockbox").exists())
        return QString();
    return mount;
}

/* Whether the player's library is in the layout this installer's jobs
 * write. Quick: it reads one file's header. */
QString PodboxLibrary::check(void)
{
    QProcess p;
    p.start(QCoreApplication::applicationFilePath(),
            { "--job", "database", "--check",
              QDir::toNativeSeparators(root()) });
    if(!p.waitForFinished(10000))
        return QString();
    for(const QString& line : QString::fromUtf8(p.readAll()).split('\n'))
        if(line.startsWith("@check "))
            return line.mid(7).trimmed();
    return QString();
}

void PodboxLibrary::start(const QStringList& jobs)
{
    if(root().isEmpty()) {
        QMessageBox::information(this, tr("Library"),
            tr("Connect a player with PodBox installed first."));
        return;
    }
    QString layout = check();
    if(layout == "firmware-older") {
        QMessageBox::information(this, tr("Library"),
            tr("This player's PodBox is older than this installer, or has "
               "not started yet. Update PodBox, start the player once, then "
               "try again."));
        return;
    }
    if(layout == "firmware-newer") {
        QMessageBox::information(this, tr("Library"),
            tr("This player's PodBox is newer than this installer. Update "
               "the installer, then try again."));
        return;
    }
    m_log->clear();
    m_queue = jobs;
    setRunning(true);
    next();
}

void PodboxLibrary::next(void)
{
    if(m_queue.isEmpty()) {
        m_stage->setText(tr("Done."));
        m_bar->setRange(0, 1);
        m_bar->setValue(1);
        m_file->clear();
        setRunning(false);
        return;
    }
    m_job = m_queue.takeFirst();
    const PodboxJob* job = podboxJob(m_job);
    m_stopped = false;
    m_pending.clear();
    m_stage->setText(tr("Starting…"));
    m_bar->setRange(0, 0);
    m_file->clear();
    m_stop->setEnabled(job->stoppable);
    m_log->appendPlainText(QString("== %1 ==").arg(job->title));
    QFile::remove(m_stopFile);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PODBOX_STOP", m_stopFile);
    m_process.setProcessEnvironment(env);
    m_process.start(QCoreApplication::applicationFilePath(),
                    { "--job", m_job, "--progress",
                      QDir::toNativeSeparators(root()) });
}

void PodboxLibrary::finished(int code, QProcess::ExitStatus status)
{
    readOutput();
    /* A last line without its newline */
    if(!m_pending.isEmpty()) {
        m_pending += '\n';
        readOutput();
    }
    QFile::remove(m_stopFile);
    if(status == QProcess::NormalExit && code == 0 && !m_stopped) {
        next();
        return;
    }
    m_queue.clear();
    setRunning(false);
    m_bar->setRange(0, 1);
    m_bar->setValue(0);
    if(!m_stopped)
        m_details->setChecked(true);
    if(m_stopped)
        m_stage->setText(tr("Stopped. Run it again to carry on."));
    else
        m_stage->setText(tr("%1 stopped with an error: see below.")
                         .arg(podboxJob(m_job)->title));
}

void PodboxLibrary::showDetails(bool show)
{
    m_log->setVisible(show);
    m_details->setArrowType(show ? Qt::DownArrow : Qt::RightArrow);
}

void PodboxLibrary::setRunning(bool running)
{
    for(QPushButton* b : m_buttons)
        b->setEnabled(!running);
    if(!running)
        m_stop->setEnabled(false);
    /* Nothing else may write to the player meanwhile */
    for(int i = 0; i < m_tabs->count(); i++)
        if(m_tabs->widget(i) != this)
            m_tabs->setTabEnabled(i, !running);
}

/* ---- progress ---------------------------------------------------------- */

void PodboxLibrary::readOutput(void)
{
    m_pending += m_process.readAll();
    int end;
    while((end = m_pending.indexOf('\n')) >= 0) {
        /* Trimmed first: Windows ends every line with \r\n */
        QString line = QString::fromUtf8(m_pending.left(end)).trimmed();
        m_pending.remove(0, end + 1);
        /* A line redrawn in place keeps only its last drawing */
        line = line.section('\r', -1).trimmed();
        if(line.startsWith("@progress "))
            progress(line);
        else if(!line.isEmpty() && !line.startsWith("@summary "))
            m_log->appendPlainText(line);
    }
}

void PodboxLibrary::progress(const QString& line)
{
    QString stage = line.section(' ', 1, 1);
    int done = line.section(' ', 2, 2).toInt();
    int total = line.section(' ', 3, 3).toInt();
    QString file = line.section(' ', 4);

    QString text;
    if(stage == "check")
        text = tr("Checking the database");
    else if(stage == "read")
        text = total > 0 ? tr("Reading the music: %1 of about %2 files")
                               .arg(done).arg(total)
                         : tr("Reading the music: %1 files").arg(done);
    else if(stage == "write")
        text = tr("Writing the database: step %1 of %2").arg(done).arg(total);
    else if(stage == "finish")
        text = tr("Finishing");
    else if(stage == "save")
        text = tr("Saving play counts");
    else if(stage == "art")
        text = tr("Making pictures: %1 albums").arg(done);
    else if(stage == "analyse")
        text = tr("Analysing: track %1 of %2").arg(done).arg(total);
    else
        text = stage;
    m_stage->setText(text);

    if(total > 0) {
        m_bar->setRange(0, total);
        m_bar->setValue(qMin(done, total));
    }
    else
        m_bar->setRange(0, 0);
    m_file->setText(m_file->fontMetrics().elidedText(
        file, Qt::ElideMiddle, m_file->width()));
    m_file->setToolTip(file);
}
