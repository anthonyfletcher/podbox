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
#include <QObject>
#include <QProcess>
#include <QStorageInfo>
#include <cstdio>
#include <cstring>
#include <vector>

#include "podboxjobs.h"

extern "C" {
int pb_job_database(int argc, char** argv);
int pb_job_artcache(int argc, char** argv);
int pb_job_soundscan(int argc, char** argv);
}

const QList<PodboxJob>& podboxJobs(void)
{
    static const QList<PodboxJob> jobs = {
        { "database", QObject::tr("Database"),
          QObject::tr("Adds new music, and what has changed, to the library. "
                      "The player restarts to load it when you eject it."),
          QObject::tr("Update"), false, pb_job_database },
        { "artcache", QObject::tr("Art cache"),
          QObject::tr("Makes the covers and artist pictures the player "
                      "shows, so it need not make them itself."),
          QObject::tr("Update"), true, pb_job_artcache },
        { "soundscan", QObject::tr("Sound analysis"),
          QObject::tr("Measures each new track's tempo and loudness, as "
                      "Analyse Library does on the player, about a hundred "
                      "times faster."),
          QObject::tr("Analyse"), true, pb_job_soundscan },
    };
    return jobs;
}

const PodboxJob* podboxJob(const QString& name)
{
    for(const PodboxJob& job : podboxJobs())
        if(job.name == name)
            return &job;
    return nullptr;
}

int podboxRunJob(int argc, char** argv)
{
    const PodboxJob* job = argc > 2 ? podboxJob(argv[2]) : nullptr;
    if(job == nullptr) {
        std::fprintf(stderr, "--job takes one of:");
        for(const PodboxJob& j : podboxJobs())
            std::fprintf(stderr, " %s", qPrintable(j.name));
        std::fprintf(stderr, "\n");
        return 2;
    }
    // The job's own argv: the installer's path, then what follows the name
    std::vector<char*> args;
    args.push_back(argv[0]);
    for(int i = 3; i < argc; i++)
        args.push_back(argv[i]);
    args.push_back(nullptr);
    return job->run(static_cast<int>(args.size()) - 1, args.data());
}

/* The mounted drives that hold a PodBox player */
static QStringList players(void)
{
    QStringList found;
    for(const QStorageInfo& v : QStorageInfo::mountedVolumes())
        if(v.isValid() && v.isReady()
           && QFile::exists(v.rootPath() + "/.rockbox/rockbox-info.txt"))
            found << v.rootPath();
    return found;
}

int podboxUpdateLibrary(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QString root;
    QStringList names;
    bool rebuild = false;

    for(int i = 2; i < argc; i++) {
        if(!std::strcmp(argv[i], "--jobs") && i + 1 < argc)
            names = QString(argv[++i]).split(',', Qt::SkipEmptyParts);
        else if(!std::strcmp(argv[i], "--rebuild"))
            rebuild = true;
        else if(argv[i][0] != '-')
            root = QString::fromLocal8Bit(argv[i]);
        else {
            std::fprintf(stderr, "Usage: %s --update-library [drive] "
                         "[--jobs a,b] [--rebuild]\n", argv[0]);
            return 2;
        }
    }
    if(root.isEmpty()) {
        QStringList found = players();
        if(found.size() != 1) {
            std::fprintf(stderr, found.isEmpty()
                ? "No PodBox player is connected.\n"
                : "More than one PodBox player is connected: name one.\n");
            return 2;
        }
        root = found.first();
    }
    if(!QDir(root + "/.rockbox").exists()) {
        std::fprintf(stderr, "No .rockbox in %s.\n", qPrintable(root));
        return 2;
    }
    if(names.isEmpty())
        for(const PodboxJob& job : podboxJobs())
            names << job.name;
    for(const QString& name : names)
        if(podboxJob(name) == nullptr) {
            std::fprintf(stderr, "No job called %s.\n", qPrintable(name));
            return 2;
        }

    const QString self = QCoreApplication::applicationFilePath();
    const QString player = QDir::toNativeSeparators(root);
    QProcess check;
    check.start(self, { "--job", "database", "--check", player });
    check.waitForFinished(-1);
    QString layout = QString::fromUtf8(check.readAll());
    if(layout.contains("@check firmware-older")) {
        std::fprintf(stderr, "This player's PodBox is older than this "
                     "installer, or has not started yet.\n");
        return 3;
    }
    if(layout.contains("@check firmware-newer")) {
        std::fprintf(stderr, "This player's PodBox is newer than this "
                     "installer. Update the installer.\n");
        return 3;
    }

    int failed = 0;
    for(const PodboxJob& job : podboxJobs()) {
        if(!names.contains(job.name))
            continue;
        QStringList args = { "--job", job.name };
        if(rebuild && job.name != "soundscan")
            args << "--rebuild";
        else if(rebuild)
            args << "-r";
        args << player;
        std::printf("== %s\n", qPrintable(job.title));
        std::fflush(stdout);
        if(QProcess::execute(self, args) != 0) {
            failed = 1;
            // Every job after it reads the database
            if(job.name == "database")
                break;
        }
    }
    return failed;
}
