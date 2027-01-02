/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Shared between database_pb.c and its stubs.
 ****************************************************************************/
#ifndef _DATABASE_PB_H
#define _DATABASE_PB_H

#include <stdbool.h>

/* -v given */
extern int database_pb_verbose;

/* --rebuild given */
extern bool database_pb_rebuild;

/* --progress given: progress as lines for a program, not one redrawn line */
extern bool database_pb_progress_lines;

/* Ends the progress line the stubs keep up to date during a scan */
void database_pb_progress_end(void);

#endif /* _DATABASE_PB_H */
