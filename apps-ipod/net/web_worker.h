/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The web server's worker: a thread that runs, one at a time, the jobs
 * that wait on the audio thread or the disk for longer than the stack's
 * thread may.
 ****************************************************************************/
#ifndef NET_WEB_WORKER_H
#define NET_WEB_WORKER_H

#include <stdbool.h>
#include <stdint.h>
#include "net/api_source.h"

struct web_job {
    /* On the worker: 0 when done, otherwise the status it failed with,
     * having set detail */
    int (*run)(struct web_job *j);
    const char *kind;           /* "queue", "player", "playlist" */
    struct api_source source;
    uint64_t start;             /* the track to start from, or 0 */
    int a, b;
    bool flag;
    char path[MAX_PATH];
    const char *detail;         /* set by run when it fails */
    char result[128];           /* the href of what it makes, reported
                                 * when it succeeds */
};

struct web_job_state {
    int id;
    const char *kind;
    bool done;
    int status;                 /* 0 while running or when done well */
    const char *detail;
    char result[128];
};

void web_worker_init(void);
/* Runs a copy of `j`; its id, or 0 while another job runs. On the stack's
 * thread, as are the next two. */
int web_worker_start(const struct web_job *j);
/* The state of job `id`, while it is one of the last few */
bool web_worker_state(int id, struct web_job_state *out);
/* The id of a job finished since last asked, or 0 */
int web_worker_finished(void);

#endif
