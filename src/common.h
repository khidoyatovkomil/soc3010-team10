/* common.h - constants shared by server, worker and client.
 * Team 10. Change a number here, never copy it into a .c file.
 */
#ifndef COMMON_H
#define COMMON_H

#define TEAM_NO       10            /* job ids are T10-1, T10-2, ... */

#define MSG_MAX       4096          /* longest protocol line, with its '\n' */
#define CMD_MAX       3800          /* longest command: a journal line must stay < 4096 */
#define ID_MAX        32            /* "T10-123456" fits easily */

#define OUT_LIMIT     (1024 * 1024) /* we keep at most 1 MiB of a job's output
                                       (the spec asks for at least 64 KiB) */
#define OUT_DIR       "out"         /* out/T10-7 holds the output of T10-7 */
#define JOURNAL_FILE  "jobs.log"    /* in the directory the server was started from */

#define AGING_SEC     5             /* a QUEUED job gains +1 priority every 5 s */
#define MAX_WORKERS   64
#define MAX_K         64            /* most jobs one worker may run at once */

#endif
