/* srv_client.c - the server answers one client request. See docs/protocol.md
 * Owner: Rustamova Feruzaxon (Protocol & client)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "jobs.h"
#include "proto.h"
#include "scheduler.h"
#include "srv_client.h"

#define TIMEOUT_MAX 1000000     /* seconds; the client checks the same range */

static char *take_word(char **p)
{
    char *w = *p;
    char *sp;

    if (w == NULL || *w == '\0')
        return NULL;
    sp = strchr(w, ' ');
    if (sp != NULL) {
        *sp = '\0';
        *p = sp + 1;
    } else {
        *p = w + strlen(w);                      /* the empty rest */
    }
    return w;
}

static int parse_int(const char *s, long lo, long hi, int *out)
{
    char *end;
    long v;

    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < lo || v > hi)
        return -1;
    *out = (int)v;
    return 0;
}
static void do_submit(int fd, char *rest)
{
    char *tw = take_word(&rest);
    char *pw = take_word(&rest);
    const char *cmd = rest;                     
    int timeout, prio;
    char id[ID_MAX];
    job_t *j;

    if (tw == NULL || pw == NULL) {
        send_line(fd, "ERR bad request");
        return;
    }
    if (parse_int(tw, 1, TIMEOUT_MAX, &timeout) < 0) {
        send_line(fd, "ERR bad timeout");
        return;
    }
    if (parse_int(pw, 0, 9, &prio) < 0) {
        send_line(fd, "ERR bad priority");
        return;
    }
    if (cmd[0] == '\0') {
        send_line(fd, "ERR empty command");
        return;
    }
    if (strlen(cmd) > CMD_MAX) {
        send_line(fd, "ERR command too long");
        return;
    }

    pthread_mutex_lock(&jobs_mx);
    j = job_new(cmd, timeout, prio);             /* journals first, then the table */
    if (j != NULL) {
        snprintf(id, sizeof id, "%s", j->id);
        sched_dispatch();                        /* a free worker slot? start it now */
    }
    pthread_mutex_unlock(&jobs_mx);

    if (j == NULL) {
        send_line(fd, "ERR cannot accept the job");   /* the journal line was not written */
        return;
    }
    printf("server: job %s accepted (timeout %d, priority %d)\n", id, timeout, prio);
    send_line(fd, "OK %s", id);                  /* the id goes out only AFTER job_new */
}

static void do_status(int fd, const char *id)
{
    char text[64];
    job_t *j;

    pthread_mutex_lock(&jobs_mx);
    j = job_find(id);
    if (j != NULL)
        state_text(j->state, j->code, text, sizeof text);
    pthread_mutex_unlock(&jobs_mx);

    if (j == NULL)
        send_line(fd, "UNKNOWN %s", id);
    else
        send_line(fd, "STATE %s %s", id, text);
}

/* CANCEL <id> */
static void do_cancel(int fd, const char *id)
{
    job_t *j;
    int r = 0;

    pthread_mutex_lock(&jobs_mx);
    j = job_find(id);
    if (j != NULL) {
        r = job_cancel(j);                       /* also tells the worker to kill it */
        sched_dispatch();
    }
    pthread_mutex_unlock(&jobs_mx);

    if (j == NULL)
        send_line(fd, "UNKNOWN %s", id);
    else if (r == 0) {
        printf("server: job %s cancelled\n", id);
        send_line(fd, "CANCELLED %s", id);
    } else if (r == 1)
        send_line(fd, "FINISHED %s", id);
    else
        send_line(fd, "ERR cannot cancel the job");   /* the journal line was not written */
}

/* The job has ended: send "OUTPUT <id> <n>" and then the n bytes of its file.
 * A job that never produced an output file (cancelled before it ran) has no
 * file: that is an output of 0 bytes. */
static void send_output(int fd, const char *id, const char *path)
{
    char buf[4096];
    struct stat st;
    off_t left;
    int f;

    f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) {
        if (errno == ENOENT)
            send_line(fd, "OUTPUT %s 0", id);
        else
            send_line(fd, "ERR cannot read the output");
        return;
    }
    if (fstat(f, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(f);
        send_line(fd, "ERR cannot read the output");
        return;
    }

    left = st.st_size;                           /* the file is final: its size will not change */
    if (send_line(fd, "OUTPUT %s %lld", id, (long long)left) < 0) {
        close(f);
        return;                                  /* the client is gone */
    }
    while (left > 0) {
        size_t want = (size_t)left < sizeof buf ? (size_t)left : sizeof buf;
        ssize_t r = read(f, buf, want);

        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;                               /* file shorter than promised: the client sees EOF */
        if (write_all(fd, buf, (size_t)r) < 0)
            break;                               /* the client is gone */
        left -= r;
    }
    close(f);                                    /* no descriptor leak (row 11) */
}

/* FETCH <id> */
static void do_fetch(int fd, const char *id)
{
    char path[128];
    int final = 0;
    job_t *j;

    pthread_mutex_lock(&jobs_mx);
    j = job_find(id);
    if (j != NULL) {
        final = job_is_final(j);
        job_output_path(j, path, sizeof path);   /* copy what we need ... */
    }
    pthread_mutex_unlock(&jobs_mx);              /* ... and let go before any I/O */

    if (j == NULL)
        send_line(fd, "UNKNOWN %s", id);
    else if (!final)
        send_line(fd, "NOTFINISHED %s", id);
    else
        send_output(fd, id, path);
}

void handle_client(int fd, char *line)
{
    char *rest = line;
    char *verb = take_word(&rest);
    char *id;

    if (verb == NULL) {
        send_line(fd, "ERR bad request");
        return;
    }

    if (strcmp(verb, "SUBMIT") == 0) {
        do_submit(fd, rest);
        return;
    }

    if (strcmp(verb, "STATUS") == 0 || strcmp(verb, "CANCEL") == 0 ||
        strcmp(verb, "FETCH") == 0) {
        id = take_word(&rest);
        if (id == NULL || *rest != '\0') {       /* no id, or something after it */
            send_line(fd, "ERR bad request");
            return;
        }
        if (strcmp(verb, "STATUS") == 0)
            do_status(fd, id);
        else if (strcmp(verb, "CANCEL") == 0)
            do_cancel(fd, id);
        else
            do_fetch(fd, id);
        return;
    }

    send_line(fd, "ERR bad request");
}