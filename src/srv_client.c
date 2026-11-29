/* srv_client.c - the server answers one client request. See docs/protocol.md.
 * Owner: Rustamova Feruzaxon (Protocol & client).
 *
 * SKELETON. TODO(Feruzaxon):
 *   SUBMIT <timeout> <prio> <command...>
 *       check timeout >= 1, prio 0..9, command not empty
 *       lock; j = job_new(...); if (j) sched_dispatch(); unlock
 *       j ? "OK <id>" : "ERR journal"   (the id is sent only AFTER job_new journalled it)
 *   STATUS <id>   -> "STATE <id> <state text>" | "UNKNOWN <id>"
 *   CANCEL <id>   -> "CANCELLED <id>" | "FINISHED <id>" | "UNKNOWN <id>"
 *                    (lock; job_cancel; sched_dispatch; unlock)
 *   FETCH <id>    -> "OUTPUT <id> <nbytes>" + the bytes of out/<id>
 *                    | "NOTFINISHED <id>" | "UNKNOWN <id>"
 *                    (decide under the lock, send the file after unlocking)
 *   anything else -> "ERR bad request"
 * Remember: the client may vanish at any moment; a failed send is not a crash.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>

#include "jobs.h"
#include "proto.h"
#include "scheduler.h"
#include "srv_client.h"

void handle_client(int fd, char *line)
{
    (void)line;
    send_line(fd, "ERR not implemented yet");   /* TODO */
}
