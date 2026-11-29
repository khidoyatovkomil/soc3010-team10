/* proto.c - see proto.h.
 * Owner: Rustamova Feruzaxon (Protocol & client).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <netdb.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "common.h"
#include "proto.h"

int tcp_connect(const char *host, int port)
{
    char portstr[16];
    struct addrinfo hints, *res, *p;
    int fd = -1;

    snprintf(portstr, sizeof portstr, "%d", port);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, portstr, &hints, &res) != 0)
        return -1;

    for (p = res; p != NULL; p = p->ai_next) {
        /* SOCK_CLOEXEC: a child that execs a job does not inherit this socket */
        fd = socket(p->ai_family, p->ai_socktype | SOCK_CLOEXEC, p->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

int write_all(int fd, const void *buf, size_t n)
{
    const char *p = buf;

    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

int send_line(int fd, const char *fmt, ...)
{
    char buf[MSG_MAX];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf - 1, fmt, ap);   /* keep one byte for '\n' */
    va_end(ap);
    if (n < 0 || n >= (int)sizeof buf - 1)
        return -1;                                  /* too long: refuse, never cut */
    buf[n++] = '\n';
    return write_all(fd, buf, (size_t)n);
}

int recv_line(int fd, char *buf, size_t size)
{
    size_t n = 0;
    char c;

    for (;;) {
        ssize_t r = read(fd, &c, 1);
        if (r == 0) {                   /* closed half way: drop the half line */
            buf[n] = '\0';
            return 0;
        }
        if (r < 0) {
            buf[n] = '\0';
            return -1;
        }
        if (c == '\n') {
            buf[n] = '\0';
            return 1;
        }
        if (n + 1 < size)
            buf[n++] = c;
    }
}

int read_exact(int fd, void *buf, size_t n)
{
    char *p = buf;

    while (n > 0) {
        ssize_t r = read(fd, p, n);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}
