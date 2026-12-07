/* jobs.h - the job table, its states, and the journal.
 * Owner: Usmanxodjayev Anvarxon (Durability & recovery).
 *
 * Three rules hold the whole server together:
 *  1. All job records live in ONE table, here.
 *  2. A job's state changes ONLY in job_set_state(). Nobody else writes j->state.
 *  3. job_set_state() writes the journal line FIRST, then changes the table.
 *
 * Locking: every function below is called with jobs_mx held
 * (the server is threaded; the order of journal lines = the order of changes).
 */
#ifndef JOBS_H
#define JOBS_H

#include <pthread.h>
#include <stddef.h>
#include <time.h>

#include "common.h"

typedef enum {
    ST_QUEUED,
    ST_RUNNING,
    ST_DONE,              /* code = exit code            -> "DONE 3"          */
    ST_KILLED_TIMEOUT,    /*                             -> "KILLED TIMEOUT"  */
    ST_KILLED_SIGNAL,     /* code = signal number        -> "KILLED SIGNAL 9" */
    ST_CANCELLED          /*                             -> "CANCELLED"       */
} state_t;

typedef struct job {
    int     num;          /* 7 for T10-7 */
    char    id[ID_MAX];   /* "T10-7" */
    char   *cmd;          /* the shell command, malloc'ed */
    int     timeout;      /* seconds, >= 1 */
    int     prio;         /* 0..9, 9 is the highest */
    time_t  queued_at;    /* when it last became QUEUED: the scheduler ages from here */
    state_t state;
    int     code;         /* exit code or signal number, see state_t */
    int     worker;       /* index of the worker running it, -1 if none */
} job_t;

extern pthread_mutex_t jobs_mx;

/* At server start, once: replay the journal (if any), then open it for appending.
 * After the replay a RUNNING job becomes QUEUED, and new ids continue after
 * the largest old one. 0 = ok, -1 = the journal cannot be opened for writing. */
int jobs_start(const char *journal_path);

/* A new QUEUED job: journal "SUBMIT ..." first, then add it to the table.
 * Returns the job, or NULL if the journal line could not be written
 * (then no id may be sent to the client). */
job_t *job_new(const char *cmd, int timeout, int prio);

/* THE only place where a state changes. Journals "STATE <id> <state>" first.
 * 0 = ok, -1 = journal write failed (the table is left unchanged). */
int job_set_state(job_t *j, state_t st, int code);

job_t *job_find(const char *id);     /* NULL if this server never issued it */
int    jobs_count(void);             /* for the scheduler: walk the table with */
job_t *jobs_at(int i);               /* for (i = 0; i < jobs_count(); i++)     */

int job_is_final(const job_t *j);    /* DONE, KILLED or CANCELLED */

/* "QUEUED", "DONE 0", "KILLED SIGNAL 9", ... into buf; returns buf. */
const char *state_text(state_t st, int code, char *buf, size_t size);

/* The other way round, for journal lines and worker reports:
 * "DONE 3" -> ST_DONE, 3.  0 = ok, -1 = not a state. */
int state_parse(const char *text, state_t *st, int *code);

/* "out/T10-7" into buf. */
void job_output_path(const job_t *j, char *buf, size_t size);

/* A worker reported the end of j: write its output to out/<id> (and fsync)
 * FIRST, then job_set_state() the final state. If j is already final
 * (it was cancelled), nothing changes. */
void job_finish(job_t *j, state_t st, int code, const char *out, size_t n);

/* cancel: QUEUED -> CANCELLED; RUNNING -> CANCELLED and its worker is told
 * to kill it (worker_send_kill). Returns 0 = now CANCELLED, 1 = already final,
 * -1 = the journal line could not be written (nothing changed). */
int job_cancel(job_t *j);

/* Worker w is gone: every job RUNNING on it goes back to QUEUED. */
void jobs_requeue_worker(int w);

#endif
