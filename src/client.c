/* client.c - one request, one answer, exit.
 * Owner: Rustamova Feruzaxon (Protocol & client).
 *
 *   ./client <host> <port> submit "<command>" <timeout> [priority]
 *   ./client <host> <port> status <id>
 *   ./client <host> <port> cancel <id>
 *   ./client <host> <port> fetch  <id>
 *
 * The test script reads ONLY the first line of stdout and the exit code:
 *   submit  -> "T10-7"                                         exit 0
 *   status  -> "T10-7 RUNNING" / "T10-7 DONE 0" / ...           exit 0
 *   cancel  -> "T10-7 CANCELLED" 0 | "T10-7 ALREADY FINISHED"   exit 1
 *   fetch   -> the output, byte for byte, exit 0 |
 *              nothing on stdout, "T10-7 NOT FINISHED" on stderr, exit 1
 *   an id the server never issued -> "T10-99 UNKNOWN"           exit 2
 *   cannot connect -> stderr "client: cannot connect to <host>:<port>"  exit 3
 *
 * WHAT WORKS NOW: argument check and the "cannot connect" rule.
 * TODO(Feruzaxon): build the request line (docs/protocol.md), send it,
 * read the answer with recv_line (+ read_exact for OUTPUT), print, exit.
 * A command containing '\n' or longer than CMD_MAX is refused (exit 1).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"
#include "proto.h"

static void usage(const char *me)
{
    fprintf(stderr,
            "usage: %s <host> <port> submit \"<command>\" <timeout> [priority]\n"
            "       %s <host> <port> status|cancel|fetch <id>\n", me, me);
    exit(1);
}

int main(int argc, char **argv)
{
    const char *host, *verb;
    int port, fd;

    if (argc < 5)
        usage(argv[0]);
    host = argv[1];
    port = atoi(argv[2]);
    verb = argv[3];
    if (strcmp(verb, "submit") == 0 ? (argc < 6 || argc > 7) : argc != 5)
        usage(argv[0]);

    fd = tcp_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "client: cannot connect to %s:%d\n", host, port);
        return 3;
    }

    /* TODO(Feruzaxon): the four verbs */
    fprintf(stderr, "client: %s is not implemented yet\n", verb);
    close(fd);
    return 1;
}
