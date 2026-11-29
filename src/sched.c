/* sched.c - workers, free slots, the policy. See sched.h.
 * Owner: Xidoyatov Komil (Scheduler & policy, team leader).
 *
 * SKELETON. TODO(Komil):
 *   1. workers[] table: add / remove / slot_free / send_kill
 *   2. sched_pick: FIFO first (smallest num among QUEUED), then priority + aging
 *   3. sched_dispatch: loop over workers with free slots, one trace line per
 *      decision, e.g.
 *      "server: dispatch T10-5 prio=0 waited=15s eff=3 -> worker 1 (1/1 busy)"
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "proto.h"
#include "sched.h"

static worker_t workers[MAX_WORKERS];

int workers_add(int fd, int k, const char *name)
{
    (void)fd; (void)k; (void)name;
    (void)workers;
    return -1;                                  /* TODO */
}

void workers_remove(int w)
{
    (void)w;                                    /* TODO */
}

void workers_slot_free(int w)
{
    (void)w;                                    /* TODO */
}

int worker_send_kill(int w, const char *id)
{
    (void)w; (void)id;
    return -1;                                  /* TODO */
}

job_t *sched_pick(void)
{
    return NULL;                                /* TODO */
}

void sched_dispatch(void)
{
    /* TODO */
}
