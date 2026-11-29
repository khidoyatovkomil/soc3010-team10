/* srv_client.h - the server's side of a client request.
 * Owner: Rustamova Feruzaxon (Protocol & client).
 */
#ifndef SRV_CLIENT_H
#define SRV_CLIENT_H

/* fd is a client connection whose first line was already read into line
 * (SUBMIT / STATUS / CANCEL / FETCH ...). Answer it as docs/protocol.md says.
 * Does not close fd: the caller does. */
void handle_client(int fd, char *line);

#endif
