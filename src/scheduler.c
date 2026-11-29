/* scheduler.c - workers, their free slots, and the scheduling policy. See scheduler.h.
 * Owner: Xidoyatov Komil (Scheduler & policy, team leader).
 *
 * Policy: PRIORITY WITH AGING.
 *   effective priority = prio + (seconds the job has been QUEUED) / AGING_SEC
 *   The QUEUED job with the highest effective priority runs next.
 *   A tie goes to the smaller job number, i.e. the older job (FIFO among equals).
 *   Why nobody starves: a priority-0 job gains +1 every AGING_SEC (5 s), so after
 *   45 s it is level with a brand-new priority-9 job, and wins the tie (older).
 *
 * For comparison (and for the question "switch the policy now") the server can be
 * started with plain FIFO:   SCHED_POLICY=fifo ./server 5000
 *
 * Which worker: the one with the most free slots (ties: the lowest index),
 * so with two workers the jobs are spread instead of piling onto worker 0.
 *
 * Locking: every function here is called with jobs_mx held (see scheduler.h).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "proto.h"
#include "scheduler.h"

static worker_t workers[MAX_WORKERS];

static int valid(int w)
{
    return w >= 0 && w < MAX_WORKERS && workers[w].used;
}

/* ------------------------------------------------------------------ workers */

int workers_add(int fd, int k, const char *name)
{
    int w;

    for (w = 0; w < MAX_WORKERS; w++) {
        if (!workers[w].used) {
            workers[w].used = 1;
            workers[w].fd = fd;
            workers[w].k = k;
            workers[w].busy = 0;
            snprintf(workers[w].name, sizeof workers[w].name, "%s", name);
            return w;
        }
    }
    return -1;                                   /* MAX_WORKERS already connected */
}

void workers_remove(int w)
{
    if (!valid(w))
        return;
    jobs_requeue_worker(w);                      /* its RUNNING jobs -> QUEUED (jobs.c) */
    workers[w].used = 0;
    workers[w].fd = -1;
    workers[w].busy = 0;
}

void workers_slot_free(int w)
{
    if (valid(w) && workers[w].busy > 0)
        workers[w].busy--;
}

int worker_send_kill(int w, const char *id)
{
    if (!valid(w))
        return -1;
    printf("server: KILL %s -> worker %d\n", id, w);
    return send_line(workers[w].fd, "KILL %s", id);
}

/* The worker with the most free slots, or -1 if every slot is taken. */
static int pick_worker(void)
{
    int w, best = -1, best_free = 0;

    for (w = 0; w < MAX_WORKERS; w++) {
        int free_slots;

        if (!workers[w].used)
            continue;
        free_slots = workers[w].k - workers[w].busy;
        if (free_slots > best_free) {
            best = w;
            best_free = free_slots;
        }
    }
    return best;
}

/* ------------------------------------------------------------------- policy */

static int use_fifo(void)
{
    static int fifo = -1;                        /* read the environment once */

    if (fifo < 0) {
        const char *p = getenv("SCHED_POLICY");
        fifo = (p != NULL && strcmp(p, "fifo") == 0);
    }
    return fifo;
}

static long waited_sec(const job_t *j, time_t now)
{
    long waited = (long)(now - j->queued_at);
    return waited > 0 ? waited : 0;
}

/* FIFO: everybody is equal, so the tie rule (oldest first) decides alone. */
static int effective_prio(const job_t *j, time_t now)
{
    if (use_fifo())
        return 0;
    return j->prio + (int)(waited_sec(j, now) / AGING_SEC);
}

job_t *sched_pick(void)
{
    time_t now = time(NULL);
    job_t *best = NULL;
    int best_eff = 0;
    int i;

    for (i = 0; i < jobs_count(); i++) {
        job_t *j = jobs_at(i);
        int eff;

        if (j == NULL || j->state != ST_QUEUED)
            continue;
        eff = effective_prio(j, now);
        if (best == NULL || eff > best_eff ||
            (eff == best_eff && j->num < best->num)) {
            best = j;
            best_eff = eff;
        }
    }
    return best;
}

/* ----------------------------------------------------------------- dispatch */

void sched_dispatch(void)
{
    for (;;) {
        time_t now = time(NULL);
        int w = pick_worker();
        job_t *j;
        long waited;
        int eff;

        if (w < 0)
            return;                              /* no free slot anywhere */
        j = sched_pick();
        if (j == NULL)
            return;                              /* nothing QUEUED */

        waited = waited_sec(j, now);             /* for the trace, before it changes */
        eff = effective_prio(j, now);

        if (job_set_state(j, ST_RUNNING, 0) < 0) {
            printf("server: journal write failed, %s stays QUEUED\n", j->id);
            return;                              /* do not loop on a broken disk */
        }
        j->worker = w;

        if (send_line(workers[w].fd, "RUN %s %d %s", j->id, j->timeout, j->cmd) < 0) {
            /* The worker is gone. Its connection thread will see EOF and call
             * workers_remove(), which puts this job back to QUEUED. Until then,
             * give it no more jobs. */
            printf("server: cannot send %s to worker %d, worker looks dead\n", j->id, w);
            workers[w].busy = workers[w].k;
            continue;
        }
        workers[w].busy++;

        /* The trace line: the report's proof that the policy does what we claim. */
        printf("server: dispatch %s prio=%d waited=%lds eff=%d policy=%s -> worker %d (%d/%d busy)\n",
               j->id, j->prio, waited, eff, use_fifo() ? "fifo" : "prio-aging",
               w, workers[w].busy, workers[w].k);
    }
}
