/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The thread every background task shares. See bg_task.h for what a task
 * is.
 *
 * Parts, in order:
 *   - the marks (what the last completed pass covered)
 *   - registration and ranking
 *   - the triggers
 *   - the tick, which is where all the policy is
 *   - the thread
 *   - the tag database's forwarding-only task
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "kernel.h"
#include "thread.h"
#include "file.h"
#include "usb.h"
#include "panic.h"
#include "database/tagcache.h"
#include "system/debug_log.h"
#include "shutdown.h"   /* usb_session_checks_pending */
#include "bg_task.h"

/* How long a task sleeps between checks. This is all deferred work with
 * nobody waiting on it, so the tick is slow deliberately. */
#define BG_TICK_PERIOD (HZ * 5)

/* How long to wait after a pass that did not finish. A pass fails either
 * because something interrupted it (USB, a database commit) or because the
 * memory it wanted was not free, and both are worth sitting out more than one
 * tick. The second especially: a failed core_alloc() is not a cheap no-op, it
 * compacts the whole pool and asks the audio buffer to shrink on the way. */
#define BG_RETRY_DELAY (HZ * 15)

/* Each further unfinished pass against the same library doubles the delay, up
 * to this. Trap: a pass that can never finish, retried every BG_RETRY_DELAY,
 * reaches the disk each time and so holds off the idle sleep for good. */
#define BG_RETRY_MAX (HZ * 30 * 60)

/* How many times a stale task may hold off one it outranks before giving way.
 * Without a limit, a task whose pass can never succeed -- not enough memory
 * for it, ever -- would starve everything below it for the whole session. */
#define BG_MAX_PREEMPT_FAILS 3

/* Registered tasks, kept only so ranks can be compared. This must be no
 * *smaller* than the number of ticked tasks, which is what bg_task_init()
 * panics about: a task that did not fit is invisible to bg_task_preempted(),
 * so ranking silently stops working for everything below it. */
#define BG_MAX_TASKS 4
static struct bg_task *bg_tasks[BG_MAX_TASKS];   /* kept in rank order */
static int bg_tasks_count;

/* .request-only tasks with a tick to take, in registration order. */
#define BG_MAX_STEPS 3
static struct bg_task *bg_steps[BG_MAX_STEPS];
static int bg_steps_count;

/* Counted by bg_task_halt() and bg_task_resume(): while it is not zero no work
 * starts, and a pass under way stops at its next check. bg_working is true
 * while the thread is doing anything but waiting, so the halt can tell when
 * the last file is closed. */
static volatile int bg_halts;
static volatile bool bg_working;

/* A task's events that arrived while halted, posted again by the last
 * resume. One of each (id, task): every poster keeps its work in its own
 * state, and some post only while no event of theirs is outstanding. */
#define BG_KEPT_MAX 16
static struct queue_event bg_kept[BG_KEPT_MAX];
static int bg_kept_count;

/* Sized for the deepest pass: the artwork cache's JPEG decoder and the album
 * index's builder each need DEFAULT_STACK_SIZE + 0x2000, and the file index's
 * recursive walk fits inside that. */
#define BG_STACK_SIZE (DEFAULT_STACK_SIZE + 0x2000)
static long bg_stack[BG_STACK_SIZE / sizeof(long)];
static const char bg_thread_name[] = "bgtask";
static struct event_queue bg_queue;

/* ---------------------------------------------------------------------------
 * The marks
 * ------------------------------------------------------------------------ */

/* Marks that match nothing, so a task holding them is stale. */
static void bg_marks_none(struct bg_marks *m)
{
    m->entries = -1;
    m->commitid = -1;
    m->deleted = -1;
}

static bool bg_marks_equal(const struct bg_marks *a, const struct bg_marks *b)
{
    return a->entries == b->entries
        && a->commitid == b->commitid
        && a->deleted == b->deleted;
}

/* What the library looks like right now, as this task last understood it. */
static void bg_marks_now(const struct bg_task *task, struct bg_marks *m)
{
    struct tagcache_marks tm;

    tagcache_get_marks(&tm);
    m->entries = tagcache_get_stat()->total_entries;
    m->commitid = tm.commitid;

    /* -1 is "could not count", not a count, and the two must not be compared
     * as if they were. The database is only countable while it is held in
     * RAM, and a USB session drops it until something reloads it -- so a tick
     * landing in that window reads -1, which against a stored count reads as
     * a change and runs a pass; the next tick, with the cache back, reads the
     * real number and runs another. Carry the last real answer forward
     * instead. Never having had one (the cache is switched off) leaves this
     * -1 throughout, and deletions go unnoticed, which is the truth. */
    m->deleted = tm.deleted_ct < 0 ? task->done_marks.deleted : tm.deleted_ct;
}

/* Forget that any pass ever completed, so the next tick runs one. The marks
 * on disk go as well as the copy in RAM: a rebuild interrupted half way
 * through must not leave marks behind claiming the library is covered, and a
 * pass that purges its own artifacts partway through must not leave the copy
 * in RAM saying they are still there. */
void bg_task_forget(struct bg_task *task)
{
    task->write_marks(NULL);
    bg_marks_none(&task->done_marks);
    bg_marks_none(&task->prev_marks);
    task->retry_at = 0;
    task->fails = 0;
    task->stops = 0;
    task->gave_way = false;
    task->failed = false;
    task->verified = false;
}

/* ---------------------------------------------------------------------------
 * Registration and ranking
 * ------------------------------------------------------------------------ */

void bg_task_init(struct bg_task *task)
{
    int i;

    /* A .request-only task keeps none of the marks. It stays out of the rank
     * table, whose `running`/`wants_run` it would never set, and it has no
     * file to read them from. */
    if (task->request)
    {
        if (!task->tick)
            return;
        if (bg_steps_count >= BG_MAX_STEPS)
            panicf("bg_task: more than %d steps", BG_MAX_STEPS);
        bg_steps[bg_steps_count++] = task;
        return;
    }

    task->read_marks(&task->done_marks);
    bg_marks_none(&task->prev_marks);

    if (bg_tasks_count >= BG_MAX_TASKS)
        panicf("bg_task: more than %d tasks", BG_MAX_TASKS);

    /* Rank order is tick order: whoever outranks runs first. */
    for (i = bg_tasks_count; i > 0 && bg_tasks[i - 1]->rank > task->rank; i--)
        bg_tasks[i] = bg_tasks[i - 1];
    bg_tasks[i] = task;
    bg_tasks_count++;
}

size_t bg_task_reserve_bytes(void)
{
    size_t most = 0;
    int i;

    /* One thread runs them all, one at a time: the largest is the most any
     * holds at once */
    for (i = 0; i < bg_tasks_count; i++)
    {
        if (bg_tasks[i]->work_bytes > most)
            most = bg_tasks[i]->work_bytes;
    }
    for (i = 0; i < bg_steps_count; i++)
    {
        if (bg_steps[i]->work_bytes > most)
            most = bg_steps[i]->work_bytes;
    }

    return most;
}

static bool bg_task_stale(struct bg_task *task);

bool bg_task_preempted(const struct bg_task *task)
{
    int i;

    for (i = 0; i < bg_tasks_count; i++)
    {
        struct bg_task *other = bg_tasks[i];

        if (other == task || other->rank >= task->rank)
            continue;

        if (other->rebuild_req || other->update_req)
            return true;

        /* Trap: asking a task that gave way whether it is stale says yes
         * again once its back-off ends, and a pass that restarts from the
         * beginning, like the file walk, is then never let finish */
        if (other->gave_way)
            continue;

        /* The other task cannot tick while this pass holds the thread, so the
         * pass asks on its behalf, no more often than its own tick would. That
         * keeps the two-tick stability check meaningful and the deleted-count
         * walk to once a period. */
        if (!other->running && TIME_AFTER(current_tick, other->next_check))
        {
            other->next_check = current_tick + BG_TICK_PERIOD;
            bg_task_stale(other);
        }

        /* Waiting counts as much as running. A task that has found itself
         * stale but cannot start yet is exactly the one this pass has to get
         * out of the way of. */
        if (other->running || other->wants_run)
            return true;
    }
    return false;
}

/* Whether short work someone is waiting on is queued behind the pass */
static bool bg_prompt_waiting(void)
{
    return queue_peek_ex(&bg_queue, NULL, 0,
                         QPEEK_FILTER2(BG_EVENT_PROMPT, BG_EVENT_PROMPT_LAST));
}

/* The event is peeked, never taken. The queue is in the broadcast list, so the
 * storage handover counts an acknowledgement from it and hands the host the
 * disk only once every count is in -- and the thread loop is what sends it. A
 * pass that swallowed the event would leave the handover waiting for an
 * acknowledgement nobody can still send, and the player would report an empty
 * drive for as long as it stayed plugged in. */
bool bg_task_should_stop(const struct bg_task *task)
{
    /* Searched past the head: a broadcast the thread cannot drain mid-pass
     * can sit in front of these. */
    static const long stop_events[3][2] =
    {
        { SYS_USB_CONNECTED, SYS_USB_CONNECTED },
        { SYS_POWEROFF, SYS_POWEROFF },
        { SYS_REBOOT, SYS_REBOOT },
    };

    if (bg_halts || bg_task_preempted(task))
        return true;

    /* Only a pass: a fit run from an event is not taken up again */
    if (task->rank > 0 && bg_prompt_waiting())
        return true;

    /* Trap: the queue alone is too late for a host. Nothing arrives on it
     * until SET_CONFIGURATION, by which point a pass holding the CPU has
     * already cost the host SET_ADDRESS. usb_host_wants_storage() is true from
     * the moment the cable goes in. */
    if (usb_host_wants_storage() || usb_session_checks_pending())
        return true;

    /* Count field is filters minus one. */
    return queue_peek_ex(&bg_queue, NULL, 2, stop_events);
}

const char *bg_task_state(const struct bg_task *task)
{
    if (task->running)
        return "Running";
    /* Stale and would start, but something it does not outrank is still in
     * the way -- another task's pass, or a database that is busy. */
    if (task->wants_run)
        return "Waiting";
    if (task->failed)
        return "Failed";
    if (task->retry_at != 0)
        return "Backing off";
    return "Idle";
}

/* ---------------------------------------------------------------------------
 * The triggers
 * ------------------------------------------------------------------------ */

void bg_task_rebuild(struct bg_task *task)
{
    debug_log(DEBUG_LOG_TASKS, "%s: rebuild asked for", task->name);
    if (task->request)
    {
        task->request(true);
        return;
    }
    task->rebuild_req = true;
}

void bg_task_update(struct bg_task *task)
{
    debug_log(DEBUG_LOG_TASKS, "%s: update asked for", task->name);
    if (task->request)
    {
        task->request(false);
        return;
    }
    task->update_req = true;
}

/* ---------------------------------------------------------------------------
 * The tick
 * ------------------------------------------------------------------------ */

/* Whether the task has work it may start: past its back-off, the database
 * settled, and the library moved from what its last pass covered or the
 * output gone. Sets `wants_run` when so, which is what a pass it outranks
 * watches for. Asked from inside such a pass too -- see bg_task_preempted(). */
static bool bg_task_stale(struct bg_task *task)
{
    struct bg_marks now;

    /* Never begin anything while a host has hold of us, and ahead of the gates
     * below, which reach the disk to answer.
     *
     * Trap: acknowledging the connect is not the end of it. A host that
     * unconfigures us mid-session broadcasts a disconnect before re-requesting
     * the disk, so the thread's wait returns with the cable still in. */
    if (usb_host_wants_storage())
        return false;

    /* Only ever work against a database that is readable and holding still. */
    if (!tagcache_is_usable() || tagcache_is_busy())
    {
        bg_marks_none(&task->prev_marks);
        return false;
    }

    /* A library moved since cuts a doubled delay short. Below the gates:
     * the marks walk the RAM index, which is only whole while it is still. */
    if (task->retry_at != 0 && task->stops > 0)
    {
        bg_marks_now(task, &now);
        if (!bg_marks_equal(&now, &task->stopped_marks))
        {
            task->stops = 0;
            task->retry_at = 0;
        }
    }
    if (task->retry_at != 0)
    {
        if (!TIME_AFTER(current_tick, task->retry_at))
            return false;
        task->retry_at = 0;
    }

    /* Require the marks to be stable across two consecutive ticks, so a scan
     * still in flight is never mistaken for a settled library. */
    bg_marks_now(task, &now);
    if (task->gave_way && !bg_marks_equal(&now, &task->gave_way_marks))
        task->gave_way = false;
    if (!bg_marks_equal(&now, &task->prev_marks))
    {
        task->prev_marks = now;
        return false;
    }

    /* The same library will fail the same way, so a failed pass waits for
     * the marks to move rather than repeating every retry delay. */
    if (task->failed && bg_marks_equal(&now, &task->failed_marks))
        return false;

    if (bg_marks_equal(&now, &task->done_marks))
    {
        /* Already answered once, and only a USB session or a trigger can have
         * changed the answer -- both of which clear `verified`. Re-asking every
         * tick means a disk access every tick, forever, which on a player
         * without dircache is enough to keep ATA awake and hold off idle
         * poweroff for as long as the device is switched on. */
        if (task->verified)
            return false;

        if (!task->artifact_ok || task->artifact_ok())
        {
            task->verified = true;
            task->wants_run = false;
            return false;
        }
    }

    /* Stale. Announce that before the rank check rather than after: a task
     * kept waiting has to be visible to the pass it is waiting on, and that
     * visibility is the whole mechanism by which the other pass stands down. */
    task->wants_run = true;
    return true;
}

/* One ranked task's turn on the thread. */
static void bg_task_tick(struct bg_task *task)
{
    struct bg_marks covered;
    enum bg_result result;
    long started;

    /* A rebuild throws the artifacts away first; an update keeps them and
     * lets the pass fill in what is missing. Either way the task is stale
     * afterwards, which is what actually starts the work below. */
    if (task->rebuild_req)
    {
        task->rebuild_req = false;
        task->update_req = false;
        if (task->purge)
            task->purge();
        bg_task_forget(task);
    }
    else if (task->update_req)
    {
        task->update_req = false;
        bg_task_forget(task);
    }

    task->next_check = current_tick + BG_TICK_PERIOD;
    if (!bg_task_stale(task) || bg_task_preempted(task))
        return;

    /* The marks the stale check settled on, and so the ones the pass ran
     * against. */
    covered = task->prev_marks;

    debug_log(DEBUG_LOG_TASKS, "%s: pass started, %d entries, commit %d",
              task->name, covered.entries, covered.commitid);
    started = current_tick;
    task->running = true;
    result = task->run();
    task->running = false;
    debug_log(DEBUG_LOG_TASKS, "%s: pass %s after %ld s", task->name,
              result == BG_DONE ? "done" : result == BG_FAILED ? "FAILED"
                                                             : "interrupted",
              (long)(current_tick - started) / HZ);

    if (result == BG_DONE)
    {
        task->done_marks = covered;
        task->prev_marks = covered;
        task->wants_run = false;
        task->fails = 0;
        task->stops = 0;
        task->gave_way = false;
        task->failed = false;
        task->write_marks(&covered);
        return;
    }

    if (result == BG_FAILED)
    {
        task->wants_run = false;
        task->fails = 0;
        task->stops = 0;
        task->failed = true;
        task->failed_marks = covered;
        return;
    }

    /* Stood down for a prompt event: taken up again once it is handled */
    if (bg_prompt_waiting())
        return;

    /* Keep announcing the intent while the failure might still be someone
     * else's doing -- the likeliest reason a pass fails outright is that it
     * wanted memory a lower-ranked task has pinned, and that task only lets go
     * once it can see this. Give way after a few tries so a pass that can
     * never succeed does not starve everything below it. */
    if (++task->fails >= BG_MAX_PREEMPT_FAILS)
    {
        debug_log(DEBUG_LOG_TASKS, "%s: gives way after %d tries", task->name,
                  task->fails);
        task->wants_run = false;
        task->fails = 0;
        task->gave_way = true;
        task->gave_way_marks = covered;
    }
    if (task->stops == 0 || !bg_marks_equal(&covered, &task->stopped_marks))
    {
        task->stops = 0;
        task->stopped_marks = covered;
    }
    long delay = BG_RETRY_DELAY << MIN(task->stops, 7);
    if (delay > BG_RETRY_MAX)
        delay = BG_RETRY_MAX;
    task->stops++;
    task->retry_at = current_tick + delay;
}

/* ---------------------------------------------------------------------------
 * The thread
 * ------------------------------------------------------------------------ */

static void bg_keep(const struct queue_event *ev)
{
    int i;

    for (i = 0; i < bg_kept_count; i++)
    {
        if (bg_kept[i].id == ev->id && bg_kept[i].data == ev->data)
            return;
    }
    if (bg_kept_count < BG_KEPT_MAX)
        bg_kept[bg_kept_count++] = *ev;
    else
        debug_log(DEBUG_LOG_TASKS, "bg: event %ld lost while halted", ev->id);
}

static void bg_thread(void)
{
    struct queue_event ev;
    int i;

    while (1)
    {
        queue_wait_w_tmo(&bg_queue, &ev, BG_TICK_PERIOD);

        switch (ev.id)
        {
            case SYS_USB_CONNECTED:
                usb_acknowledge(SYS_USB_CONNECTED_ACK, ev.data);
                usb_wait_for_disconnect(&bg_queue);
                /* The library may have changed while we were a disk, and so
                 * may the artifacts -- this is the one way they go missing
                 * without a trigger, so it is also the one place worth
                 * re-checking. A failed pass gets another go too: the host
                 * may have repaired whatever it could not read. */
                for (i = 0; i < bg_tasks_count; i++)
                {
                    bg_marks_none(&bg_tasks[i]->prev_marks);
                    bg_tasks[i]->verified = false;
                    bg_tasks[i]->failed = false;
                    bg_tasks[i]->stops = 0;
                }
                for (i = 0; i < bg_steps_count; i++)
                    bg_steps[i]->request(false);
                break;

            case SYS_TIMEOUT:
                /* Trap: the checks after a host's eject can reload the
                 * firmware (Boot changed, or a database it replaced), which
                 * halts whatever is running, so no work starts before they
                 * have run. */
                if (usb_session_checks_pending())
                    break;
                bg_working = true;
                for (i = 0; i < bg_tasks_count && !bg_halts
                            && !bg_prompt_waiting(); i++)
                    bg_task_tick(bg_tasks[i]);
                for (i = 0; i < bg_steps_count && !bg_halts
                            && !bg_prompt_waiting(); i++)
                    bg_steps[i]->tick();
                bg_working = false;
                break;

            default:
                /* bg_task_post() carries the task in the data word. A
                 * broadcast has SYS_EVENT set and is nobody's here. */
                if (ev.id & SYS_EVENT)
                    break;
                if (bg_halts)
                {
                    bg_keep(&ev);
                    break;
                }
                bg_working = true;
                ((struct bg_task *)ev.data)->handle_event(&ev);
                bg_working = false;
                break;
        }
    }
}

bool bg_task_halt(long timeout)
{
    long end = current_tick + timeout;

    bg_halts++;
    while (bg_working && TIME_BEFORE(current_tick, end))
        sleep(HZ / 20);
    return !bg_working;
}

void bg_task_resume(void)
{
    int i;

    if (bg_halts == 0 || --bg_halts > 0)
        return;
    for (i = 0; i < bg_kept_count; i++)
        queue_post(&bg_queue, bg_kept[i].id, bg_kept[i].data);
    bg_kept_count = 0;
}

void bg_task_start(void)
{
    queue_init(&bg_queue, true);
    create_thread(bg_thread, bg_stack, sizeof(bg_stack), 0,
                  bg_thread_name IF_PRIO(, PRIORITY_BACKGROUND)
                  IF_COP(, CPU));
}

void bg_task_post(struct bg_task *task, long id)
{
    queue_post(&bg_queue, id, (intptr_t)task);
}

bool bg_task_queued(const struct bg_task *task, long id)
{
    struct queue_event ev;

    return queue_peek_ex(&bg_queue, &ev, 0, QPEEK_FILTER1(id))
           && ev.data == (intptr_t)task;
}

/* ---------------------------------------------------------------------------
 * The tag database
 *
 * It has no marker, no rank and no pass here, and nothing ticks it: it owns a
 * thread and a command queue of its own and needs neither. All it takes from
 * this file is the shape of the two triggers, so that a settings menu can
 * drive all three background tasks the same way.
 * ------------------------------------------------------------------------ */

static void tagcache_request(bool rebuild)
{
    if (rebuild)
        tagcache_rebuild();
    else
        tagcache_update();
}

struct bg_task tagcache_task =
{
    .name    = "database",
    .request = tagcache_request,
};
