/* server.c - the job runner's server: accepts clients and workers.
 * Owner: Xidoyatov Komil (Scheduler & policy, team leader).
 *
 *   ./server <port>
 *
 * One thread per connection, so a silent client never blocks anybody.
 * The first line of a connection says who it is:
 *   "HELLO <K>"                       -> a worker: handle_worker() below
 *   SUBMIT / STATUS / CANCEL / FETCH  -> a client: handle_client() in srv_client.c
 * The job table, the workers and the journal are shared and protected by jobs_mx.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net.h"
#include "common.h"
#include "proto.h"
#include "jobs.h"
#include "scheduler.h"
#include "srv_client.h"

static int listen_fd = -1;

/* SIGTERM: print one line, close the listening socket, exit at once.
 * Only async-signal-safe calls here (write, close, _exit). Every journal line
 * is already on the disk (journal_append fsyncs), so nothing is lost. */
static void on_sigterm(int sig)
{
    static const char msg[] = "server: SIGTERM, shutting down\n";

    (void)sig;
    if (write(STDOUT_FILENO, msg, sizeof msg - 1) < 0) {
        /* nothing we can do inside a signal handler */
    }
    close(listen_fd);
    _exit(0);
}

/* A worker's connection: register it, then read its reports until it leaves. */
static void handle_worker(int fd, char *line, const char *peer)
{
    int k = atoi(line + 6);                      /* "HELLO <K>" */
    int w;

    if (k < 1 || k > MAX_K) {
        send_line(fd, "ERR bad K");
        return;
    }
    pthread_mutex_lock(&jobs_mx);
    w = workers_add(fd, k, peer);
    if (w >= 0)
        sched_dispatch();                        /* new free slots: start jobs */
    pthread_mutex_unlock(&jobs_mx);
    if (w < 0) {
        send_line(fd, "ERR no room for another worker");
        return;
    }
    printf("server: worker %d connected from %s, K=%d\n", w, peer, k);

    while (recv_line(fd, line, MSG_MAX) == 1) {
        char id[ID_MAX];
        size_t n;
        int pos = 0;

        if (strcmp(line, "BYE") == 0)
            break;

        /* "REPORT <id> <nbytes> <state text>" followed by nbytes of output */
        if (sscanf(line, "REPORT %31s %zu %n", id, &n, &pos) == 2 && pos > 0 &&
            n <= OUT_LIMIT) {
            char *out = malloc(n > 0 ? n : 1);
            state_t st;
            int code;
            job_t *j;

            if (out == NULL || read_exact(fd, out, n) < 0) {
                free(out);
                break;                           /* the worker died mid-report */
            }
            pthread_mutex_lock(&jobs_mx);
            j = job_find(id);
            if (j != NULL && j->worker == w && state_parse(line + pos, &st, &code) == 0) {
                job_finish(j, st, code, out, n); /* output file first, then journal */
                printf("server: %s finished on worker %d: %s (%zu bytes)\n",
                       id, w, line + pos, n);
            } else {
                printf("server: worker %d reported unknown job: %s\n", w, line);
            }
            workers_slot_free(w);
            sched_dispatch();                    /* the slot is free again */
            pthread_mutex_unlock(&jobs_mx);
            free(out);
        } else {
            printf("server: worker %d sent a bad line: %s\n", w, line);
        }
    }

    pthread_mutex_lock(&jobs_mx);
    workers_remove(w);                           /* its RUNNING jobs -> QUEUED */
    sched_dispatch();
    pthread_mutex_unlock(&jobs_mx);
    printf("server: worker %d disconnected\n", w);
}

static void *conn_thread(void *arg)
{
    int fd = (int)(intptr_t)arg;
    char line[MSG_MAX];
    char peer[64] = "?";
    struct sockaddr_in a;
    socklen_t alen = sizeof a;

    if (getpeername(fd, (struct sockaddr *)&a, &alen) == 0) {
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip);
        snprintf(peer, sizeof peer, "%s:%d", ip, ntohs(a.sin_port));
    }

    if (recv_line(fd, line, sizeof line) == 1) {
        if (strncmp(line, "HELLO ", 6) == 0)
            handle_worker(fd, line, peer);
        else
            handle_client(fd, line);
    }
    close(fd);                                   /* every connection is closed: no fd leak */
    return NULL;
}

int main(int argc, char **argv)
{
    struct sigaction sa;
    pthread_attr_t attr;
    int port;

    if (argc != 2 || (port = atoi(argv[1])) <= 0 || port > 65535) {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);            /* one log line = one write, even into a file */
    signal(SIGPIPE, SIG_IGN);                    /* a vanished client must not kill us */

    if (jobs_start(JOURNAL_FILE) < 0) {          /* replay jobs.log, then open it for appending */
        fprintf(stderr, "server: cannot open %s\n", JOURNAL_FILE);
        return 1;
    }

    listen_fd = server_listen(port);             /* net.h: SO_REUSEADDR, bind, listen */

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigterm;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);

    printf("server: listening on port %d\n", port);

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);   /* no join, no leak */

    for (;;) {
        pthread_t t;
        int c = accept(listen_fd, NULL, NULL);   /* not server_accept(): it exits on any error */

        if (c < 0) {
            if (errno != EINTR)
                perror("server: accept");
            continue;
        }
        if (pthread_create(&t, &attr, conn_thread, (void *)(intptr_t)c) != 0) {
            perror("server: pthread_create");
            close(c);
        }
    }
}
