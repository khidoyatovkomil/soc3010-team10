/* worker.c - runs jobs that the server sends.
 * Owner: Umarov Alisher (Worker & limits).
 *
 *   ./worker <server-host> <server-port> [K]
 *
 * Messages (docs/protocol.md):
 *   worker -> server   HELLO <K>            once, first
 *   server -> worker   RUN <id> <timeout> <command...>
 *   server -> worker   KILL <id>            (cancel)
 *   worker -> server   REPORT <id> <nbytes> <state text>   + nbytes of output
 *   worker -> server   BYE                  before exiting on SIGTERM
 *
 * HOW IT WORKS
 *   One process, one thread, one loop around poll(). poll() waits at the same
 *   time for a line from the server, output from any running job, and the
 *   nearest job deadline. After every wake-up the loop:
 *     1. reads job output from the pipes (keeps at most OUT_LIMIT bytes,
 *        but keeps draining, or the job would block on a full pipe);
 *     2. handles one server line: RUN -> run_job(), KILL -> kill_job(CANCEL);
 *     3. kills the jobs whose time is up: kill_job(TIMEOUT);
 *     4. reaps every finished child with waitpid(-1, WNOHANG): no zombies;
 *     5. sends REPORT for every reaped job and frees its slot.
 *
 *   Every job runs as  /bin/sh -c "<command>"  in a process group of its own
 *   (setpgid), so kill(-pid, SIGKILL) takes the shell AND everything it started.
 *   waitpid() cannot tell a timeout from a cancel (both are "killed by signal 9"),
 *   so the slot remembers WHY we killed it: slot->reason. See state_text().
 *
 *   SIGTERM / SIGINT only set a flag. The loop sees it, kills every running
 *   group, reaps them, reports each as KILLED SIGNAL 9, sends BYE and exits.
 *   If the server is gone, the reports simply fail: we still kill, reap, exit.
 *
 *   Only run_job() calls fork().
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "common.h"
#include "proto.h"

#define TICK_MS 100          /* poll() wakes up at least this often */

/* Why did WE kill a job? waitpid() only says "signal 9", so we remember it. */
enum reason { R_NONE, R_TIMEOUT, R_CANCEL };

typedef struct slot {
    int         used;        /* 1 = a job runs in this slot */
    char        id[ID_MAX];  /* "T10-7" */
    pid_t       pid;         /* pid of /bin/sh = id of its process group */
    int         timeout;     /* seconds, as the server sent it */
    double      deadline;    /* monotonic time when the timeout fires */
    int         out_fd;      /* read end of the job's pipe, -1 after EOF */
    char       *out;         /* captured stdout + stderr, at most OUT_LIMIT bytes */
    size_t      out_len, out_cap;
    enum reason reason;      /* R_NONE unless we killed it on purpose */
    int         exited;      /* 1 once waitpid() collected it */
    int         wstatus;     /* what waitpid() said */
} slot_t;

static slot_t slots[MAX_K];  /* K slots: at most K jobs at once */
static int    k = 1;
static int    srv = -1;      /* the connection to the server */
static volatile sig_atomic_t stop_requested = 0;

/* ------------------------------------------------------------------ helpers */

static double now(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);       /* not moved by clock changes */
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static slot_t *free_slot(void)
{
    int i;

    for (i = 0; i < k; i++)
        if (!slots[i].used)
            return &slots[i];
    return NULL;
}

static slot_t *find_slot(const char *id)
{
    int i;

    for (i = 0; i < k; i++)
        if (slots[i].used && strcmp(slots[i].id, id) == 0)
            return &slots[i];
    return NULL;
}

/* A job that could not even start still gets its one REPORT (the protocol
 * says every job is reported exactly once), like a shell that cannot run a
 * command: DONE 127, with the reason as its output. */
static void report_not_started(const char *id, const char *why)
{
    char msg[256];
    int n = snprintf(msg, sizeof msg, "worker: cannot start %s: %s\n", id, why);

    printf("%s", msg);
    if (send_line(srv, "REPORT %s %d DONE 127", id, n) == 0)
        write_all(srv, msg, (size_t)n);
}

/* ---------------------------------------------- run_job: the ONLY fork() */

static int run_job(const char *id, int timeout, const char *cmd)
{
    slot_t *s = free_slot();
    int p[2];
    pid_t pid;

    if (s == NULL) {                           /* the server never does this */
        report_not_started(id, "no free slot");
        return -1;
    }
    if (pipe2(p, O_CLOEXEC) < 0) {             /* O_CLOEXEC: the NEXT job's child
                                                  must not inherit this pipe, or
                                                  EOF would never come here */
        report_not_started(id, strerror(errno));
        return -1;
    }

    pid = fork();
    if (pid < 0) {
        int e = errno;
        close(p[0]);
        close(p[1]);
        report_not_started(id, strerror(e));
        return -1;
    }

    if (pid == 0) {
        /* ---------------- child ---------------- */
        int nul;

        setpgid(0, 0);                 /* own process group, pgid = my pid:
                                          kill(-pid) reaches sh and its children */
        signal(SIGPIPE, SIG_DFL);      /* the worker ignores SIGPIPE, and an
                                          ignored signal survives exec: undo it */
        nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) {                /* stdin <- nothing (a job never reads   */
            dup2(nul, 0);              /* the worker's terminal)                */
            close(nul);
        }
        dup2(p[1], 1);                 /* stdout -> pipe */
        dup2(p[1], 2);                 /* stderr -> pipe (dup2 clears CLOEXEC) */
        close(p[0]);
        close(p[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);                    /* only if exec failed; _exit, not exit:
                                          never flush the parent's stdio copies */
    }

    /* ---------------- parent ---------------- */
    setpgid(pid, pid);                 /* the same call here: whoever runs first,
                                          the group exists before any kill(-pid) */
    close(p[1]);                       /* we only read; else EOF never comes */
    fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK);  /* never block the loop */

    memset(s, 0, sizeof *s);
    s->used = 1;
    snprintf(s->id, sizeof s->id, "%s", id);
    s->pid = pid;
    s->timeout = timeout;
    s->deadline = now() + timeout;
    s->out_fd = p[0];
    s->reason = R_NONE;

    printf("worker: %s started, pid %d, timeout %d s: %s\n", id, (int)pid, timeout, cmd);
    return 0;
}

/* Kill the job's whole process group and remember why. */
static void kill_job(slot_t *s, enum reason why)
{
    if (!s->used || s->exited)
        return;                        /* already gone: never signal a reaped pid */
    if (s->reason == R_NONE)
        s->reason = why;
    kill(-s->pid, SIGKILL);            /* minus = the whole group */
}

/* Read what the job has written so far. Never blocks (O_NONBLOCK). */
static void read_output(slot_t *s)
{
    char buf[4096];

    while (s->out_fd >= 0) {
        ssize_t r = read(s->out_fd, buf, sizeof buf);

        if (r > 0) {
            size_t n = (size_t)r;

            if (s->out_len + n > OUT_LIMIT)
                n = OUT_LIMIT - s->out_len;    /* over the limit: drop the rest,
                                                  but keep reading */
            if (n == 0)
                continue;
            if (s->out_len + n > s->out_cap) {
                size_t cap = s->out_cap ? s->out_cap : 4096;
                char *bigger;

                while (cap < s->out_len + n)
                    cap *= 2;
                if (cap > OUT_LIMIT)
                    cap = OUT_LIMIT;
                bigger = realloc(s->out, cap);
                if (bigger == NULL)
                    continue;                  /* no memory: drop this chunk */
                s->out = bigger;
                s->out_cap = cap;
            }
            memcpy(s->out + s->out_len, buf, n);
            s->out_len += n;
        } else if (r == 0) {                   /* EOF: every writer has closed it */
            close(s->out_fd);
            s->out_fd = -1;
        } else {
            if (errno == EINTR)
                continue;
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                close(s->out_fd);
                s->out_fd = -1;
            }
            return;                            /* nothing more for now */
        }
    }
}

/* Collect every child that has ended. Called on every turn of the loop. */
static void reap_children(void)
{
    int st, i;
    pid_t pid;

    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
        for (i = 0; i < k; i++) {
            if (slots[i].used && slots[i].pid == pid) {
                slots[i].exited = 1;
                slots[i].wstatus = st;
            }
        }
    }
}

/* THE line that turns a timeout kill into "KILLED TIMEOUT", not "DONE 0" or
 * "KILLED SIGNAL 9": what WE remembered comes before what waitpid() says. */
static void state_text(const slot_t *s, char *buf, size_t size)
{
    if (s->reason == R_TIMEOUT)
        snprintf(buf, size, "KILLED TIMEOUT");
    else if (s->reason == R_CANCEL)
        snprintf(buf, size, "CANCELLED");
    else if (WIFEXITED(s->wstatus))
        snprintf(buf, size, "DONE %d", WEXITSTATUS(s->wstatus));
    else if (WIFSIGNALED(s->wstatus))
        snprintf(buf, size, "KILLED SIGNAL %d", WTERMSIG(s->wstatus));
    else
        snprintf(buf, size, "KILLED SIGNAL 0");
}

/* The job's shell has been reaped: send its REPORT, free the slot. */
static void finish_job(slot_t *s)
{
    char state[64];

    read_output(s);                    /* the last bytes still in the pipe */
    if (s->out_fd >= 0) {              /* a background grandchild may still */
        close(s->out_fd);              /* hold the write end: stop waiting  */
        s->out_fd = -1;
    }

    state_text(s, state, sizeof state);
    printf("worker: %s finished: %s (%zu bytes of output)\n", s->id, state, s->out_len);

    /* the header line, then exactly out_len raw bytes (docs/protocol.md) */
    if (send_line(srv, "REPORT %s %zu %s", s->id, s->out_len, state) == 0 && s->out_len > 0)
        write_all(srv, s->out, s->out_len);

    free(s->out);
    memset(s, 0, sizeof *s);           /* the slot is free again */
    s->out_fd = -1;
}

static void check_timeouts(void)
{
    double t = now();
    int i;

    for (i = 0; i < k; i++) {
        slot_t *s = &slots[i];

        if (s->used && !s->exited && s->reason == R_NONE && t >= s->deadline) {
            printf("worker: %s timed out after %d s, killing group %d\n",
                   s->id, s->timeout, (int)s->pid);
            kill_job(s, R_TIMEOUT);
        }
    }
}

static void finish_exited_jobs(void)
{
    int i;

    for (i = 0; i < k; i++)
        if (slots[i].used && slots[i].exited)
            finish_job(&slots[i]);
}

/* -------------------------------------------------------- server messages */

static void handle_line(char *line)
{
    char id[ID_MAX];
    int timeout, pos = 0;

    if (strncmp(line, "RUN ", 4) == 0) {
        /* RUN <id> <timeout> <command...>: the command is the rest of the
           line and goes to sh -c as it is, never split into words */
        if (sscanf(line, "RUN %31s %d %n", id, &timeout, &pos) < 2 || pos == 0 ||
            line[pos] == '\0') {
            printf("worker: bad RUN line: %s\n", line);
            return;
        }
        if (timeout < 1)
            timeout = 1;
        run_job(id, timeout, line + pos);
    } else if (sscanf(line, "KILL %31s", id) == 1) {
        slot_t *s = find_slot(id);

        if (s == NULL) {               /* it already ended; its REPORT is sent */
            printf("worker: KILL %s: not running here\n", id);
            return;
        }
        printf("worker: KILL %s: killing group %d\n", id, (int)s->pid);
        kill_job(s, R_CANCEL);
    } else {
        printf("worker: unknown message: %s\n", line);
    }
}

/* ---------------------------------------------------------------- shutdown */

static void on_stop(int sig)
{
    (void)sig;
    stop_requested = 1;                /* nothing else is safe in a handler */
}

/* SIGTERM, Ctrl+C or the server went away: kill, reap, report, BYE, exit. */
static void shutdown_worker(int server_alive)
{
    struct timeval half = { 0, 500000 };
    int i, running = 0;

    for (i = 0; i < k; i++)
        if (slots[i].used && !slots[i].exited) {
            kill(-slots[i].pid, SIGKILL);  /* reason stays R_NONE, so the */
            running++;                     /* REPORT says KILLED SIGNAL 9 */
        }
    printf("worker: shutting down, killed %d running job(s)\n", running);

    for (i = 0; i < k; i++) {
        slot_t *s = &slots[i];

        if (s->used && !s->exited) {
            while (waitpid(s->pid, &s->wstatus, 0) < 0 && errno == EINTR)
                ;                          /* SIGKILL cannot be caught: quick */
            s->exited = 1;
        }
    }

    /* Reports are best effort: a write to a dead or stuck server gives up
       after half a second instead of hanging the exit. */
    setsockopt(srv, SOL_SOCKET, SO_SNDTIMEO, &half, sizeof half);
    finish_exited_jobs();
    if (server_alive)
        send_line(srv, "BYE");
    close(srv);
    srv = -1;
    printf("worker: bye\n");
}

/* -------------------------------------------------------------------- main */

int main(int argc, char **argv)
{
    const char *host;
    int port, i, server_alive = 1;
    char line[MSG_MAX];
    struct sigaction sa;

    if (argc < 3 || argc > 4) {
        fprintf(stderr, "usage: %s <server-host> <server-port> [K]\n", argv[0]);
        return 1;
    }
    host = argv[1];
    port = atoi(argv[2]);
    if (argc == 4)
        k = atoi(argv[3]);
    if (port <= 0 || port > 65535 || k < 1 || k > MAX_K) {
        fprintf(stderr, "worker: bad port or K\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);                     /* a dead server must not kill us */

    memset(&sa, 0, sizeof sa);                    /* no SA_RESTART: poll() and */
    sa.sa_handler = on_stop;                      /* read() return EINTR       */
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);                 /* Ctrl+C: the same clean exit */

    for (i = 0; i < MAX_K; i++)
        slots[i].out_fd = -1;

    srv = tcp_connect(host, port);                /* SOCK_CLOEXEC: jobs don't inherit it */
    if (srv < 0) {
        fprintf(stderr, "worker: cannot connect to %s:%d\n", host, port);
        return 1;
    }
    if (send_line(srv, "HELLO %d", k) < 0) {
        fprintf(stderr, "worker: cannot send HELLO\n");
        return 1;
    }
    printf("worker: connected to %s:%d, K=%d\n", host, port, k);

    while (!stop_requested) {
        struct pollfd pfd[MAX_K + 1];
        slot_t *owner[MAX_K + 1];
        int n = 0, wait_ms = TICK_MS, r;
        double t = now();

        pfd[n].fd = srv;                          /* [0] = the server */
        pfd[n].events = POLLIN;
        owner[n++] = NULL;
        for (i = 0; i < k; i++) {
            slot_t *s = &slots[i];

            if (s->used && s->out_fd >= 0) {      /* [1..] = the jobs' pipes */
                pfd[n].fd = s->out_fd;
                pfd[n].events = POLLIN;
                owner[n++] = s;
            }
            if (s->used && !s->exited && s->reason == R_NONE) {
                int ms = (int)((s->deadline - t) * 1000) + 1;   /* nearest deadline */
                if (ms < 0)
                    ms = 0;
                if (ms < wait_ms)
                    wait_ms = ms;
            }
        }

        r = poll(pfd, n, wait_ms);
        if (r < 0 && errno != EINTR) {
            perror("worker: poll");
            break;
        }
        if (r > 0) {
            for (i = 1; i < n; i++)               /* 1. job output */
                if (pfd[i].revents)
                    read_output(owner[i]);

            if (pfd[0].revents) {                 /* 2. one line from the server */
                int got = recv_line(srv, line, sizeof line);

                if (got == 1) {
                    handle_line(line);
                } else if (got == 0 || errno != EINTR) {
                    printf("worker: server closed the connection\n");
                    server_alive = 0;
                    break;
                }                                 /* EINTR: SIGTERM, loop checks it */
            }
        }
        check_timeouts();                         /* 3. */
        reap_children();                          /* 4. */
        finish_exited_jobs();                     /* 5. */
    }

    shutdown_worker(server_alive);
    return 0;
}
