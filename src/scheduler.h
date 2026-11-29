/* scheduler.h - workers, their free slots, and the scheduling policy.
 * Owner: Xidoyatov Komil (Scheduler & policy, team leader).
 *
 * Policy: priority with aging.
 *   effective = prio + (seconds spent QUEUED) / AGING_SEC
 *   the QUEUED job with the highest effective priority runs next;
 *   a tie goes to the smaller job number (the older job): FIFO among equals.
 * A priority-0 job therefore cannot starve: after 45 s it ties with a fresh 9.
 *
 * Locking: every function below is called with jobs_mx held.
 * All messages to workers are sent with jobs_mx held, so two threads never
 * write to the same worker socket at the same time.
 */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "jobs.h"

typedef struct worker {
    int  used;            /* 1 while connected */
    int  fd;              /* the worker's socket */
    int  k;               /* the K it announced in HELLO */
    int  busy;            /* jobs it is running now; free slots = k - busy */
    char name[64];        /* "192.168.1.23:51234", for log lines */
} worker_t;

int  workers_add(int fd, int k, const char *name);   /* index, or -1 if full */
void workers_remove(int w);                          /* also requeues its jobs */
void workers_slot_free(int w);                       /* a job on w has ended */
int  worker_send_kill(int w, const char *id);        /* sends "KILL <id>" */

job_t *sched_pick(void);     /* the policy: the next QUEUED job, or NULL */

/* While some worker has a free slot and sched_pick() finds a job:
 * mark it RUNNING (job_set_state), send "RUN ..." to that worker,
 * and print one trace line. Call after every change that could start a job:
 * a submit, a report, a new worker, a cancel. */
void sched_dispatch(void);

#endif
