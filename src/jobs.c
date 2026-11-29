/* jobs.c - the job table, its states, and the journal. See jobs.h.
 * Owner: Usmanxodjayev Anvarxon (Durability & recovery).
 *
 * SKELETON. TODO(Anvarxon), in this order:
 *  [Phase 1]
 *   1. the table: a growing array of job_t (realloc), next_num starting at 1
 *   2. job_new, job_find, jobs_count, jobs_at, job_is_final
 *   3. state_text / state_parse (the five states, see jobs.h)
 *   4. job_set_state: for now only changes the table
 *   5. job_finish: write out/<id> (mkdir OUT_DIR first), then job_set_state
 *   6. job_cancel, jobs_requeue_worker
 *  [Part 2 - the journal, uses journal.h]
 *   7. job_new journals "SUBMIT <id> <timeout> <prio> <cmd>" BEFORE adding
 *   8. job_set_state journals "STATE <id> <state text>" BEFORE changing
 *   9. jobs_start: journal_read_open + journal_next loop -> apply(line)
 *      (apply NEVER writes the journal), then RUNNING -> QUEUED,
 *      next_num = largest num + 1, then journal_open for appending
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jobs.h"
#include "journal.h"
#include "scheduler.h"

pthread_mutex_t jobs_mx = PTHREAD_MUTEX_INITIALIZER;

int jobs_start(const char *journal_path)
{
    (void)journal_path;
    return 0;                                   /* TODO */
}

job_t *job_new(const char *cmd, int timeout, int prio)
{
    (void)cmd; (void)timeout; (void)prio;
    return NULL;                                /* TODO */
}

int job_set_state(job_t *j, state_t st, int code)
{
    (void)j; (void)st; (void)code;
    return -1;                                  /* TODO */
}

job_t *job_find(const char *id)
{
    (void)id;
    return NULL;                                /* TODO */
}

int jobs_count(void)
{
    return 0;                                   /* TODO */
}

job_t *jobs_at(int i)
{
    (void)i;
    return NULL;                                /* TODO */
}

int job_is_final(const job_t *j)
{
    return j->state == ST_DONE || j->state == ST_KILLED_TIMEOUT ||
           j->state == ST_KILLED_SIGNAL || j->state == ST_CANCELLED;
}

const char *state_text(state_t st, int code, char *buf, size_t size)
{
    (void)st; (void)code;
    snprintf(buf, size, "TODO");                /* TODO */
    return buf;
}

int state_parse(const char *text, state_t *st, int *code)
{
    (void)text; (void)st; (void)code;
    return -1;                                  /* TODO */
}

void job_output_path(const job_t *j, char *buf, size_t size)
{
    snprintf(buf, size, "%s/%s", OUT_DIR, j->id);
}

void job_finish(job_t *j, state_t st, int code, const char *out, size_t n)
{
    (void)j; (void)st; (void)code; (void)out; (void)n;   /* TODO */
}

int job_cancel(job_t *j)
{
    (void)j;
    return 1;                                   /* TODO */
}

void jobs_requeue_worker(int w)
{
    (void)w;                                    /* TODO */
}
