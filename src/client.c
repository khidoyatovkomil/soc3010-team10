/* client.c - one request, one answer, exit
 * Owner: Rustamova Feruzaxon u2410213 (Protocol & client)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"
#include "proto.h"

#define TIMEOUT_MAX 1000000     /* seconds; the server accepts the same range */
#define EXIT_OK        0
#define EXIT_FAIL      1        /* ERR, bad arguments, NOT FINISHED, ALREADY FINISHED */
#define EXIT_UNKNOWN   2        /* an id the server never issued */
#define EXIT_NOCONNECT 3

static void usage(const char *me)
{
    fprintf(stderr,
            "usage: %s <host> <port> submit \"<command>\" <timeout> [priority]\n"
            "       %s <host> <port> status|cancel|fetch <id>\n", me, me);
    exit(EXIT_FAIL);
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

static int id_ok(const char *id)
{
    size_t i, n = strlen(id);

    if (n == 0 || n >= ID_MAX)
        return 0;
    for (i = 0; i < n; i++)
        if (id[i] <= ' ' || id[i] == 0x7f)      
            return 0;
    return 1;
}

static int bad_answer(const char *line)
{
    if (strncmp(line, "ERR ", 4) == 0)
        fprintf(stderr, "client: %s\n", line + 4);
    else
        fprintf(stderr, "client: unexpected answer from the server: %s\n", line);
    return EXIT_FAIL;
}

static int copy_output(int fd, size_t n)
{
    char buf[4096];

    while (n > 0) {
        size_t chunk = n < sizeof buf ? n : sizeof buf;

        if (read_exact(fd, buf, chunk) < 0) {
            fprintf(stderr, "client: the connection closed before all the output arrived\n");
            return EXIT_FAIL;
        }
        if (write_all(STDOUT_FILENO, buf, chunk) < 0) {
            fprintf(stderr, "client: cannot write the output\n");
            return EXIT_FAIL;
        }
        n -= chunk;
    }
    return EXIT_OK;
}

int main(int argc, char **argv)
{
    const char *host, *verb;
    char line[MSG_MAX];
    char id[ID_MAX];
    int port, fd, rc = EXIT_FAIL;
    int timeout = 0, prio = 0;

    if (argc < 5)
        usage(argv[0]);
    host = argv[1];
    port = atoi(argv[2]);
    verb = argv[3];
    if (strcmp(verb, "submit") == 0 ? (argc < 6 || argc > 7) : argc != 5)
        usage(argv[0]);

    /* ---- check the arguments before we touch the network ---- */
    if (strcmp(verb, "submit") == 0) {
        const char *cmd = argv[4];

        if (cmd[0] == '\0' || strlen(cmd) > CMD_MAX || strchr(cmd, '\n') != NULL) {
            fprintf(stderr, "client: the command must be 1..%d characters, on one line\n", CMD_MAX);
            return EXIT_FAIL;
        }
        if (parse_int(argv[5], 1, TIMEOUT_MAX, &timeout) < 0) {
            fprintf(stderr, "client: timeout must be a whole number of seconds, 1..%d\n", TIMEOUT_MAX);
            return EXIT_FAIL;
        }
        if (argc == 7 && parse_int(argv[6], 0, 9, &prio) < 0) {
            fprintf(stderr, "client: priority must be 0..9\n");
            return EXIT_FAIL;
        }
    } else if (strcmp(verb, "status") == 0 || strcmp(verb, "cancel") == 0 ||
               strcmp(verb, "fetch") == 0) {
        if (!id_ok(argv[4])) {
            fprintf(stderr, "client: bad job id\n");
            return EXIT_FAIL;
        }
        snprintf(id, sizeof id, "%s", argv[4]);
    } else {
        usage(argv[0]);
    }
    signal(SIGPIPE, SIG_IGN);

    /* ---- connect ---- */
    fd = tcp_connect(host, port);
    if (fd < 0) {
        fprintf(stderr, "client: cannot connect to %s:%d\n", host, port);
        return EXIT_NOCONNECT;
    }

    /* ---- one request ---- */
    if (strcmp(verb, "submit") == 0)
        rc = send_line(fd, "SUBMIT %d %d %s", timeout, prio, argv[4]);
    else if (strcmp(verb, "status") == 0)
        rc = send_line(fd, "STATUS %s", id);
    else if (strcmp(verb, "cancel") == 0)
        rc = send_line(fd, "CANCEL %s", id);
    else
        rc = send_line(fd, "FETCH %s", id);
    if (rc < 0) {
        fprintf(stderr, "client: cannot send the request\n");
        close(fd);
        return EXIT_FAIL;
    }

    /* ----  one answer ---- */
    if (recv_line(fd, line, sizeof line) != 1) {
        fprintf(stderr, "client: the server closed the connection without an answer\n");
        close(fd);
        return EXIT_FAIL;
    }

    /*  print and exit as the table says  */
    rc = EXIT_FAIL;

    if (strncmp(line, "UNKNOWN ", 8) == 0 && strcmp(verb, "submit") != 0) {
        printf("%s UNKNOWN\n", line + 8);               /* any verb with an unissued id */
        rc = EXIT_UNKNOWN;
    } else if (strcmp(verb, "submit") == 0) {
        if (strncmp(line, "OK ", 3) == 0) {             /* OK <id> */
            printf("%s\n", line + 3);
            rc = EXIT_OK;
        } else {
            rc = bad_answer(line);                      /* ERR <text> */
        }
    } else if (strcmp(verb, "status") == 0) {
        if (strncmp(line, "STATE ", 6) == 0) {          /* STATE <id> <state...> */
            printf("%s\n", line + 6);                   /* "T10-7 RUNNING" */
            rc = EXIT_OK;
        } else {
            rc = bad_answer(line);
        }
    } else if (strcmp(verb, "cancel") == 0) {
        if (strncmp(line, "CANCELLED ", 10) == 0) {
            printf("%s CANCELLED\n", line + 10);
            rc = EXIT_OK;
        } else if (strncmp(line, "FINISHED ", 9) == 0) {
            printf("%s ALREADY FINISHED\n", line + 9);
            rc = EXIT_FAIL;
        } else {
            rc = bad_answer(line);
        }
    } else {                                            
        char oid[ID_MAX];
        size_t n;

        if (sscanf(line, "OUTPUT %31s %zu", oid, &n) == 2) {
            rc = copy_output(fd, n);                    
        } else if (strncmp(line, "NOTFINISHED ", 12) == 0) {
            fprintf(stderr, "%s NOT FINISHED\n", line + 12);
            rc = EXIT_FAIL;
        } else {
            rc = bad_answer(line);
        }
    }
    close(fd);
    return rc;      
}