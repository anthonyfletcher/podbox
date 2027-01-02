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
 * The library jobs: one entry each, in the order Update Library runs them.
 * The Library tab draws its rows from this table, and a job runs in a second
 * copy of the installer, started as "--job <name> [options] <player root>",
 * which calls the job's entry point before any window exists. The entry
 * points are the desktop tools' main()s, built in by podboxlib.cmake.
 ****************************************************************************/

#ifndef PODBOXJOBS_H
#define PODBOXJOBS_H

#include <QList>
#include <QString>

struct PodboxJob
{
    QString name;        // as --job takes it
    QString title;
    QString about;
    QString action;      // the row's button
    bool stoppable;      // a database write must not be cut short
    int (*run)(int argc, char** argv);
};

const QList<PodboxJob>& podboxJobs(void);
const PodboxJob* podboxJob(const QString& name);

// argv as main() has it, with argv[1] "--job": runs the job and returns its
// exit code. argv[0] stays the installer's path, which is how soundscan
// finds the codecs beside it.
int podboxRunJob(int argc, char** argv);

// "--update-library [drive] [--jobs a,b] [--rebuild]": every job, or those
// named, with no window. Exits 0 when all finished, 1 when one failed, 2
// when no single player was found, 3 when the player's library is in a
// layout these jobs do not write.
int podboxUpdateLibrary(int argc, char** argv);

#endif
