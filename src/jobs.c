/* jobs.c - the job table, its states, and the journal. See jobs.h.
 * Owner: Usmanxodjayev Anvarxon (Durability & recovery).
 *
 * How it fits together
 * --------------------
 * The table is an array of POINTERS to job_t (each job malloc'ed once), so a
 * job_t * that another file holds stays valid when the array grows.
 *
 * Every change to the table is first written as ONE line of text into the
 * journal (jobs.log), and only then applied. There are two kinds of line:
 *
 *     SUBMIT T10-7 10 0 sort big.txt     id, timeout, priority, command
 *     STATE T10-7 DONE 0                 id, the new state as state_text() writes it
 *
 * apply(line) is the ONLY function that changes the table, and it NEVER writes
 * the journal. The two writers do "journal first, then apply":
 *
 *     job_new()       -> journal_append("SUBMIT ...") -> apply()
 *     job_set_state() -> journal_append("STATE ...")  -> apply()
 *
 * and at start, jobs_start() replays jobs.log by calling apply() on every line.
 * So the table after a restart is built by exactly the same code that built it
 * the first time.
 *
 * The caller answers the client only after job_new / job_set_state returned:
 * by then the line is on the disk (journal_append fsyncs), so a job id that the
 * client has printed can never be lost, even with kill -9 at any moment.
 *
 * Locking: every function here is called with jobs_mx held (see jobs.h), so the
 * order of the lines in jobs.log is the order of the changes in the table.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "jobs.h"
#include "journal.h"
#include "scheduler.h"

pthread_mutex_t jobs_mx = PTHREAD_MUTEX_INITIALIZER;

static job_t **table = NULL;   /* table[0 .. njobs-1] */
static int     njobs = 0;
static int     cap   = 0;
static int     next_num = 1;   /* the number of the next id we issue: T10-<next_num> */
static int     jfd = -1;       /* the journal, open for appending (after jobs_start) */

/* ------------------------------------------------------------ state text */

const char *state_text(state_t st, int code, char *buf, size_t size)
{
    switch (st) {
    case ST_QUEUED:         snprintf(buf, size, "QUEUED");                 break;
    case ST_RUNNING:        snprintf(buf, size, "RUNNING");                break;
    case ST_DONE:           snprintf(buf, size, "DONE %d", code);          break;
    case ST_KILLED_TIMEOUT: snprintf(buf, size, "KILLED TIMEOUT");         break;
    case ST_KILLED_SIGNAL:  snprintf(buf, size, "KILLED SIGNAL %d", code); break;
    case ST_CANCELLED:      snprintf(buf, size, "CANCELLED");              break;
    default:                snprintf(buf, size, "?");                      break;
    }
    return buf;
}

int state_parse(const char *text, state_t *st, int *code)
{
    int n = 0;

    *code = 0;
    if (strcmp(text, "QUEUED") == 0)         { *st = ST_QUEUED;         return 0; }
    if (strcmp(text, "RUNNING") == 0)        { *st = ST_RUNNING;        return 0; }
    if (strcmp(text, "KILLED TIMEOUT") == 0) { *st = ST_KILLED_TIMEOUT; return 0; }
    if (strcmp(text, "CANCELLED") == 0)      { *st = ST_CANCELLED;      return 0; }
    /* %n checks that nothing follows the number ("DONE 3x" is not a state) */
    if (sscanf(text, "DONE %d%n", code, &n) == 1 && text[n] == '\0') {
        *st = ST_DONE;
        return 0;
    }
    if (sscanf(text, "KILLED SIGNAL %d%n", code, &n) == 1 && text[n] == '\0') {
        *st = ST_KILLED_SIGNAL;
        return 0;
    }
    return -1;
}

int job_is_final(const job_t *j)
{
    return j->state == ST_DONE || j->state == ST_KILLED_TIMEOUT ||
           j->state == ST_KILLED_SIGNAL || j->state == ST_CANCELLED;
}

/* ----------------------------------------------------------------- table */

job_t *job_find(const char *id)
{
    int i;

    for (i = 0; i < njobs; i++)
        if (strcmp(table[i]->id, id) == 0)
            return table[i];
    return NULL;
}

int jobs_count(void)
{
    return njobs;
}

job_t *jobs_at(int i)
{
    return (i >= 0 && i < njobs) ? table[i] : NULL;
}

void job_output_path(const job_t *j, char *buf, size_t size)
{
    snprintf(buf, size, "%s/%s", OUT_DIR, j->id);
}

/* Add a new QUEUED job to the table. Used only by apply(). */
static job_t *table_add(int num, const char *id, int timeout, int prio, const char *cmd)
{
    job_t *j;

    if (njobs == cap) {
        int newcap = cap ? cap * 2 : 64;
        job_t **t = realloc(table, (size_t)newcap * sizeof *t);
        if (t == NULL)
            return NULL;
        table = t;
        cap = newcap;
    }
    j = calloc(1, sizeof *j);
    if (j == NULL || (j->cmd = strdup(cmd)) == NULL) {
        free(j);
        return NULL;
    }
    j->num = num;
    snprintf(j->id, sizeof j->id, "%s", id);
    j->timeout = timeout;
    j->prio = prio;
    j->queued_at = time(NULL);
    j->state = ST_QUEUED;
    j->code = 0;
    j->worker = -1;
    table[njobs++] = j;
    if (num >= next_num)
        next_num = num + 1;              /* ids continue after the largest one seen */
    return j;
}

/* ----------------------------------------------------------------- apply */

/* Change the table as one journal line says. NEVER writes the journal:
 * it is called by the two writers below (after they journalled the line)
 * and by the replay in jobs_start() (where the line is already in the file).
 * A line it does not understand is skipped. Returns the job, or NULL. */
static job_t *apply(const char *line)
{
    char id[ID_MAX];
    int timeout, prio, num, pos = 0;
    job_t *j;

    /* SUBMIT <id> <timeout> <prio> <command...> */
    if (sscanf(line, "SUBMIT %31s %d %d %n", id, &timeout, &prio, &pos) == 3 && pos > 0) {
        if (sscanf(id, "T%*d-%d", &num) != 1 || num < 1)
            return NULL;
        if (job_find(id) != NULL)
            return NULL;                 /* already there: never twice */
        return table_add(num, id, timeout, prio, line + pos);
    }

    /* STATE <id> <state text> */
    if (sscanf(line, "STATE %31s %n", id, &pos) == 1 && pos > 0) {
        state_t st;
        int code;

        j = job_find(id);
        if (j == NULL || state_parse(line + pos, &st, &code) < 0)
            return NULL;
        j->state = st;                   /* the ONLY place in the server that writes it */
        j->code = code;
        if (st == ST_QUEUED) {
            j->queued_at = time(NULL);   /* the scheduler ages it from now */
            j->worker = -1;
        }
        return j;
    }
    return NULL;
}

/* ---------------------------------------------- the two journal writers */

job_t *job_new(const char *cmd, int timeout, int prio)
{
    char line[JOURNAL_LINE];
    char id[ID_MAX];
    job_t *j;
    int n;

    if (strchr(cmd, '\n') != NULL || strlen(cmd) > CMD_MAX)
        return NULL;
    snprintf(id, sizeof id, "T%d-%d", TEAM_NO, next_num);
    n = snprintf(line, sizeof line, "SUBMIT %s %d %d %s", id, timeout, prio, cmd);
    if (n < 0 || n >= (int)sizeof line)
        return NULL;

    if (journal_append(jfd, line) != 0) {         /* 1. FIRST the line is on the disk */
        printf("server: journal write failed (%s), %s not accepted\n", strerror(errno), id);
        return NULL;                              /*    no line -> no job -> no id    */
    }
    j = apply(line);                              /* 2. THEN the table changes        */
    if (j != NULL) {                              /* an out/<id> left by an older run  */
        char path[128];                           /* (jobs.log deleted, out/ not) must */
        job_output_path(j, path, sizeof path);    /* never be fetched for this new job */
        unlink(path);
    }
    return j;                                     /* 3. the caller answers "OK <id>"  */
}

int job_set_state(job_t *j, state_t st, int code)
{
    char line[JOURNAL_LINE];
    char text[64];

    snprintf(line, sizeof line, "STATE %s %s", j->id, state_text(st, code, text, sizeof text));

    if (journal_append(jfd, line) != 0) {         /* 1. FIRST the line is on the disk */
        printf("server: journal write failed (%s), %s stays as it was\n",
               strerror(errno), j->id);
        return -1;                                /*    the table is left unchanged   */
    }
    apply(line);                                  /* 2. THEN the table changes        */
    return 0;
}

/* --------------------------------------------------- finish, cancel, requeue */

/* Write the whole output into out/<id> and fsync it. 0 = ok, -1 = error. */
static int save_output(const job_t *j, const char *out, size_t n)
{
    char path[128];
    size_t done = 0;
    int fd;

    mkdir(OUT_DIR, 0755);                         /* EEXIST is fine */
    job_output_path(j, path, sizeof path);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return -1;
    while (done < n) {
        ssize_t w = write(fd, out + done, n - done);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            close(fd);
            return -1;
        }
        done += (size_t)w;
    }
    if (fsync(fd) == -1) {                        /* on the disk before "DONE" is */
        close(fd);
        return -1;
    }
    return close(fd);
}

void job_finish(job_t *j, state_t st, int code, const char *out, size_t n)
{
    if (job_is_final(j))
        return;                                   /* e.g. cancelled: keep CANCELLED */

    /* Output FIRST: once "STATE ... DONE" is in the journal, fetch must find it. */
    if (save_output(j, out, n) < 0)
        printf("server: cannot save output of %s: %s\n", j->id, strerror(errno));
    job_set_state(j, st, code);
}

int job_cancel(job_t *j)
{
    int w = j->worker;
    state_t was = j->state;

    if (job_is_final(j))
        return 1;                                 /* "ALREADY FINISHED" */
    if (job_set_state(j, ST_CANCELLED, 0) < 0)
        return -1;                                /* journal broken: nothing changed */
    if (was == ST_RUNNING)
        worker_send_kill(w, j->id);               /* the worker kills the process group;
                                                     its REPORT then changes nothing */
    return 0;
}

void jobs_requeue_worker(int w)
{
    int i;

    for (i = 0; i < njobs; i++) {
        job_t *j = table[i];
        if (j->state == ST_RUNNING && j->worker == w) {
            printf("server: %s was running on worker %d, back to QUEUED\n", j->id, w);
            job_set_state(j, ST_QUEUED, 0);
        }
    }
}

/* ----------------------------------------------------------------- start */

int jobs_start(const char *journal_path)
{
    char line[JOURNAL_LINE];
    int r, i, lines = 0, requeued = 0;

    /* 1. Replay: every complete line, in order, through apply() alone.
     *    No journal yet (first start) -> r = -1 and journal_next returns 0. */
    r = journal_read_open(journal_path);
    while (journal_next(r, line, sizeof line) == 1) {
        apply(line);
        lines++;
    }
    journal_read_close(r);

    /* 2. Open it for appending (this also cuts a torn last line). */
    jfd = journal_open(journal_path);
    if (jfd < 0)
        return -1;

    /* 3. A job that was RUNNING when the server died is not running any more
     *    (the worker was stopped too): back to QUEUED, journalled like any
     *    other change, so it runs again from the start. */
    for (i = 0; i < njobs; i++) {
        if (table[i]->state == ST_RUNNING) {
            job_set_state(table[i], ST_QUEUED, 0);
            requeued++;
        }
    }

    mkdir(OUT_DIR, 0755);
    /* on stderr: stdout's first line must stay "server: listening on port ..." */
    fprintf(stderr, "server: journal %s: %d lines replayed, %d jobs, %d requeued, next id T%d-%d\n",
           journal_path, lines, njobs, requeued, TEAM_NO, next_num);
    return 0;
}
