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
 * WHAT WORKS NOW: connect, HELLO, the start line, printing what the server sends.
 * TODO(Alisher), in this order:
 *   1. run_job(): the ONLY function that forks.
 *        pipe2(p, O_CLOEXEC)  - O_CLOEXEC matters: with K > 1, another job's child
 *                               must not inherit this pipe, or EOF never comes
 *        child:  setpgid(0, 0); dup2(p[1], 1); dup2(p[1], 2);
 *                execl("/bin/sh", "sh", "-c", cmd, (char *)NULL); _exit(127);
 *        parent: close(p[1]); read p[0] until EOF (keep at most OUT_LIMIT bytes,
 *                but keep READING after that, or the job blocks on a full pipe);
 *                waitpid(pid) -> state text:
 *                  reason TIMEOUT   -> "KILLED TIMEOUT"
 *                  reason CANCEL    -> "CANCELLED"
 *                  WIFEXITED        -> "DONE <WEXITSTATUS>"
 *                  WIFSIGNALED      -> "KILLED SIGNAL <WTERMSIG>"
 *   2. timeout: poll() on p[0] with the time left; when it runs out,
 *      remember reason = TIMEOUT, then kill(-pid, SIGKILL) (minus: the whole group)
 *   3. K jobs at once: e.g. one thread per job running run_job(); the main
 *      thread keeps reading RUN / KILL. Send each REPORT under a send mutex.
 *   4. KILL <id>: remember reason = CANCEL for that slot, kill(-pid, SIGKILL)
 *   5. SIGTERM: kill every running job's group, reap them, report each as
 *      "KILLED SIGNAL 9", send BYE, exit - within 2 s, even if the server is gone.
 *      Block SIGTERM in job threads (pthread_sigmask) so the MAIN thread gets it.
 *   6. zero zombies (every pid is waitpid'ed), zero leaked fds (row 11).
 */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"
#include "proto.h"

int main(int argc, char **argv)
{
    const char *host;
    int port, k = 1, fd;
    char line[MSG_MAX];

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

    fd = tcp_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "worker: cannot connect to %s:%d\n", host, port);
        return 1;
    }
    if (send_line(fd, "HELLO %d", k) < 0) {
        fprintf(stderr, "worker: cannot send HELLO\n");
        return 1;
    }
    printf("worker: connected to %s:%d, K=%d\n", host, port, k);

    while (recv_line(fd, line, sizeof line) == 1) {
        printf("worker: got: %s\n", line);       /* TODO: RUN -> run_job, KILL -> cancel */
    }
    printf("worker: server closed the connection\n");
    close(fd);
    return 0;
}
