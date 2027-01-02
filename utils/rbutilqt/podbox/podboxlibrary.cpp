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

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QVBoxLayout>

#include "podboxlibrary.h"
#include "podboxstyle.h"
#include "rbsettings.h"

static const char database[] = "database_pb";
static const char artcache[] = "artcache_pb";
static const char soundscan[] = "soundscan";

static QString toolName(const QString& tool)
{
    if(tool == database)
        return QObject::tr("The database update");
    if(tool == artcache)
        return QObject::tr("The art cache update");
    return QObject::tr("The sound analysis");
}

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
    struct { const char* tool; QString title; QString about; QString go; }
    rows[] = {
        { database, tr("Database"),
          tr("Adds new music, and what has changed, to the library. The "
             "player restarts to load it when you eject it."),
          tr("Update") },
        { artcache, tr("Art cache"),
          tr("Makes the covers and artist pictures the player shows, so it "
             "need not make them itself."),
          tr("Update") },
        { soundscan, tr("Sound analysis"),
          tr("Measures each new track's tempo and loudness, as Analyse "
             "Library does on the player, about a hundred times faster."),
          tr("Analyse") },
    };
    int row = 0;
    for(const auto& r : rows) {
        QLabel* title = new QLabel(r.title, tools);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        QLabel* about = new QLabel(r.about, tools);
        about->setWordWrap(true);
        QPushButton* go = new QPushButton(r.go, tools);
        QString tool = r.tool;
        connect(go, &QAbstractButton::clicked,
                this, [this, tool]() { start({ tool }); });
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
    QPushButton* all = new QPushButton(tr("Update &All"), this);
    PodboxStyle::setPrimary(all);
    m_buttons << all;
    buttons->addWidget(m_stop);
    buttons->addStretch();
    buttons->addWidget(all);
    page->addLayout(buttons);

    connect(all, &QAbstractButton::clicked, this,
            [this]() { start({ database, artcache, soundscan }); });
    /* Stopping a tool part-way loses nothing: the database is the one that
     * cannot be stopped, and Stop is off while it runs */
    connect(m_stop, &QAbstractButton::clicked, this, [this]() {
        m_queue.clear();
        m_stopped = true;
        m_process.kill();
    });
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyRead, this, &PodboxLibrary::readOutput);
    connect(&m_process, &QProcess::finished, this, &PodboxLibrary::finished);
    connect(&m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if(error != QProcess::FailedToStart)
            return;
        m_stage->setText(tr("%1 could not be started.").arg(toolName(m_tool)));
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

#ifndef Q_OS_WIN
static bool copyTree(const QString& from, const QString& to)
{
    if(!QDir().mkpath(to))
        return false;
    const QFileInfoList entries = QDir(from).entryInfoList(
        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for(const QFileInfo& f : entries) {
        QString dest = to + "/" + f.fileName();
        if(f.isDir() ? !copyTree(f.filePath(), dest)
                     : !QFile::copy(f.filePath(), dest))
            return false;
    }
    return true;
}
#endif

/* On Windows the tools run where they are. Elsewhere a player's FAT drive
 * is usually mounted without execute permission, so its folder of tools
 * (soundscan needs its codecs beside it) is copied off and run from the
 * copy. */
bool PodboxLibrary::locate(const QString& tool, QString* program)
{
    QString tools = root() + "/.rockbox/tools";
#if defined(Q_OS_WIN)
    *program = tools + "/" + tool + ".exe";
    return QFileInfo(*program).isFile();
#else
#if defined(Q_OS_MACOS)
    tools += "/macos";
#else
    tools += "/linux";
#endif
    if(!QFileInfo(tools + "/" + tool).isFile())
        return false;
    if(!m_copy) {
        m_copy = new QTemporaryDir;
        if(!m_copy->isValid() || !copyTree(tools, m_copy->path()))
            return false;
    }
    *program = m_copy->path() + "/" + tool;
    QFile::setPermissions(*program, QFile::permissions(*program)
                          | QFile::ExeOwner | QFile::ReadOwner);
    return true;
#endif
}

void PodboxLibrary::start(const QStringList& tools)
{
    if(root().isEmpty()) {
        QMessageBox::information(this, tr("Library"),
            tr("Connect a player with PodBox installed first."));
        return;
    }
    delete m_copy;
    m_copy = nullptr;
    m_log->clear();
    m_queue = tools;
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
    m_tool = m_queue.takeFirst();
    QString program;
    if(!locate(m_tool, &program)) {
        m_queue.clear();
        setRunning(false);
        m_stage->setText(tr("%1 is not on the player.").arg(toolName(m_tool)));
        QMessageBox::information(this, tr("Library"),
            tr("This player's PodBox has no library tools for this "
               "computer. Update PodBox, then try again."));
        return;
    }
    m_oldTools = false;
    m_stopped = false;
    m_pending.clear();
    m_stage->setText(tr("Starting…"));
    m_bar->setRange(0, 0);
    m_file->clear();
    m_stop->setEnabled(m_tool != database);
    m_log->appendPlainText(QString("== %1 ==").arg(toolName(m_tool)));
    m_process.start(program, { "--progress", QDir::toNativeSeparators(root()) });
}

void PodboxLibrary::finished(int code, QProcess::ExitStatus status)
{
    readOutput();
    /* A last line without its newline */
    if(!m_pending.isEmpty()) {
        m_pending += '\n';
        readOutput();
    }
    if(status == QProcess::NormalExit && code == 0) {
        next();
        return;
    }
    m_queue.clear();
    setRunning(false);
    m_bar->setRange(0, 1);
    m_bar->setValue(0);
    if(!m_stopped && !m_oldTools)
        m_details->setChecked(true);
    if(m_stopped)
        m_stage->setText(tr("Stopped. Run it again to carry on."));
    else if(m_oldTools)
        m_stage->setText(tr("This player's tools are older than the "
                            "installer. Update PodBox, then try again."));
    else
        m_stage->setText(tr("%1 stopped with an error: see below.")
                         .arg(toolName(m_tool)));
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
        else if(!line.isEmpty()) {
            if(line.contains("[player root]") && !line.contains("--progress"))
                m_oldTools = true;
            m_log->appendPlainText(line);
        }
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
