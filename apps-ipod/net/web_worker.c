/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The web server's worker: a thread of its own, started for each job and
 * gone when it ends, so it holds a thread slot only while it works. It runs
 * the jobs that wait on the audio thread or the disk: replacing and
 * editing the queue, and writing playlists. The stack's thread answers the
 * request at once with the job's id, and tells the page when it is done.
 *
 * It never touches lwIP: a job leaves its result here, and the stack's
 * thread reads it, as it does everything else, without a lock, since
 * threads switch only where they yield.
 *
 * Parts: the jobs' states; the thread.
 ****************************************************************************/
#include "string-extra.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "system/debug_log.h"
#include "net/web_worker.h"

#define WORKER_STACK_SIZE       (DEFAULT_STACK_SIZE + 0x1800)
#define STATES_KEPT             4
#define Q_JOB                   1

static long worker_stack[WORKER_STACK_SIZE / sizeof(long)];
static const char worker_name[] = "web worker";
static struct event_queue worker_queue;
static bool worker_up;

static struct web_job job;
static bool running;
static int next_id = 1;
static int finished_id;
static long job_start;
static struct web_job_state states[STATES_KEPT];

/* The jobs' states */

static struct web_job_state *state_slot(int id)
{
    return &states[id % STATES_KEPT];
}

static void NORETURN_ATTR worker(void);

int web_worker_start(const struct web_job *j)
{
    struct web_job_state *s;

    if(running)
        return 0;
    if(!worker_up)
        worker_up = create_thread(worker, worker_stack, sizeof(worker_stack),
                                  0, worker_name
                                  IF_PRIO(, PRIORITY_USER_INTERFACE)
                                  IF_COP(, CPU)) != 0;
    if(!worker_up)
        return 0;
    job = *j;
    job.detail = NULL;
    s = state_slot(next_id);
    memset(s, 0, sizeof(*s));
    s->id = next_id;
    s->kind = job.kind;
    job_start = current_tick;
    running = true;
    queue_post(&worker_queue, Q_JOB, next_id);
    return next_id++;
}

bool web_worker_state(int id, struct web_job_state *out)
{
    struct web_job_state *s = state_slot(id);

    if(id <= 0 || s->id != id)
        return false;
    *out = *s;
    return true;
}

int web_worker_finished(void)
{
    int id = finished_id;

    finished_id = 0;
    return id;
}

/* The thread */

static void NORETURN_ATTR worker(void)
{
    struct queue_event ev;

    while(1) {
        struct web_job_state *s;
        int status;

        queue_wait(&worker_queue, &ev);
        if(ev.id != Q_JOB)
            continue;
        status = job.run(&job);
        s = state_slot(ev.data);
        s->status = status;
        s->detail = job.detail;
        if(!status)
            strlcpy(s->result, job.result, sizeof(s->result));
        s->done = true;
        debug_log(DEBUG_LOG_NETWORK, "job %ld (%s) ended in %ld ms, "
                  "status %d%s%s", (long)ev.data, job.kind,
                  (current_tick - job_start) * 1000 / HZ, status,
                  status && job.detail ? ": " : "",
                  status && job.detail ? job.detail : "");
        running = false;
        finished_id = ev.data;
        /* One job a thread: the slot back until the next */
        worker_up = false;
        thread_exit();
    }
}

void web_worker_init(void)
{
    queue_init(&worker_queue, false);
}
