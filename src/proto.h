/* proto.h - reading and writing protocol messages.
 * Owner: Rustamova Feruzaxon (Protocol & client).  The wire format: docs/protocol.md
 *
 * Every program uses these five calls and nothing else to talk over a socket.
 * One message = one line ending in '\n'. One write is not one read, so a line
 * is always read in a loop, one byte at a time: then nothing after the '\n'
 * is swallowed, and read_exact() can safely read the raw bytes that follow
 * an OUTPUT or REPORT header.
 */
#ifndef PROTO_H
#define PROTO_H

#include <stddef.h>

/* Connect to host:port. Returns a descriptor, or -1. Never exits
 * (the client must print its own "cannot connect" line and exit 3). */
int tcp_connect(const char *host, int port);

/* Write all n bytes, retrying short writes. 0 = ok, -1 = error. */
int write_all(int fd, const void *buf, size_t n);

/* printf-style: format one message, add '\n', send it with one write_all.
 * 0 = ok, -1 = error or the message is longer than MSG_MAX - 1. */
int send_line(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Read one line into buf, without its '\n'.
 *  1 = a whole line;  0 = the other side closed first (a half line is dropped);
 * -1 = error (errno is set; EINTR when a signal arrived).
 * A line longer than size-1 is cut; the rest of it is read and thrown away. */
int recv_line(int fd, char *buf, size_t size);

/* Read exactly n bytes. 0 = ok, -1 = closed or error before n bytes. */
int read_exact(int fd, void *buf, size_t n);

#endif
