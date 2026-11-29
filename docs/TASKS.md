# Team 10 — who does what, and when

**Upload: Friday 18 December 2026, 23:59** (repo URL + ZIP of the same commit + report.pdf).
Fair: 21–25 December, online, every member in the call **with camera on** (absent = 0).
Slot booking: 14–18 December on eClass.

Each file in `src/` starts with a TODO list for its owner. The interfaces between us are
fixed in the headers (`jobs.h`, `scheduler.h`, `proto.h`, `srv_client.h`) and in
`docs/protocol.md` — **do not change a header or the protocol without telling the team.**

## Milestones

| By | What works | Check |
|---|---|---|
| **Wed 2 Dec** | everybody cloned the repo and built it; worker says HELLO to server across **two VMs** | `./worker <ip of other VM> 5000` prints its line, server prints "worker 0 connected" |
| **Sun 6 Dec** | the vertical slice: submit → RUN on worker → REPORT → status → fetch | rows 1, 2, 3, 9 |
| **Thu 10 Dec** | timeout, cancel, K slots, policy, 8 clients, SIGTERM, no zombies, no fd leaks | rows 1–12 |
| **Mon 14 Dec** | the journal: kill -9 the server, nothing is lost | row 13; book the fair slot |
| **Wed 16 Dec** | report.pdf done; full run on two machines; trace of the policy | upload checklist |
| **Thu 17 Dec** | **code freeze**; fresh clone → make → rows 1–13 | |
| **Fri 18 Dec** | upload (one member) | |
| 19–20 Dec | each member rehearses: explain own code, change it live | |

## 1. Rustamova Feruzaxon — Protocol and client

Files: `docs/protocol.md`, `src/proto.c/.h` (done, read and own it), `src/client.c`, `src/srv_client.c`.

1. Read `docs/protocol.md` and `proto.c` until you can explain every line.
2. `client.c`: the four verbs; first line of stdout and exit codes **exactly** as in the table.
3. `srv_client.c`: `handle_client()` — parse the request, call `jobs`/`sched` under `jobs_mx`, answer.
   The id is sent **only after** `job_new()` returned (it journals first).
4. FETCH: decide under the lock, then send `OUTPUT <id> <n>` + the file **after** unlocking.

Rows: 2, 3, 8 (silent `nc`), 9.
Likely questions: *"A client dies half way through a submit — where does your read loop handle that?"*
(`recv_line` returns 0, the request is never executed, the thread closes the fd.)
*"How does the answer to fetch end?"* (length prefix.)

## 2. Xidoyatov Komil — Scheduler and policy (leader)

Files: `src/server.c` (skeleton works: threads, routing, reports, SIGTERM), `src/scheduler.c/.h`.

1. `scheduler.c`: worker table (`workers_add/remove/slot_free`, `worker_send_kill`).
2. `sched_pick()`: FIFO first, then **priority with aging** (see `scheduler.h`).
3. `sched_dispatch()`: fill free slots, one trace line per decision (it goes into the report).
4. Leader: merge PRs, run the weekly meeting, keep the milestones.

Rows: 6 (K = 1 never exceeded), 7 (8 clients), 12 (server SIGTERM part).
Likely questions: *"Switch to priority now. What starves, and what stops it?"* (low priority; aging).

## 3. Umarov Alisher — Worker and limits

File: `src/worker.c` (connect + HELLO already work; the TODO list in the file is the plan).

1. `run_job()`: `pipe2(O_CLOEXEC)`, `fork`, child `setpgid(0,0)` + `dup2` + `execl("/bin/sh","sh","-c",cmd)`.
2. Parent: read the pipe to EOF (cap at `OUT_LIMIT`, keep draining), `waitpid`, build the state text.
3. Timeout with `poll()`, then `kill(-pid, SIGKILL)` — the **whole group**; remember *why* it was killed.
4. K jobs at once (thread per job), `KILL <id>` for cancel.
5. SIGTERM: kill all, reap all, report `KILLED SIGNAL 9`, `BYE`, exit within 2 s.

Rows: 2, 3, 4 (timeout, `pgrep` finds nothing), 5 (cancel), 6, 10 (no zombies), 11 (no fd leaks), 12.
Likely question: *"Which line turns a timeout kill into KILLED, not DONE 0?"*

## 4. Usmanxodjayev Anvarxon — Durability and recovery

File: `src/jobs.c` (+ `jobs.h` is the contract everybody calls).

1. Phase 1: the table, `job_new`, `job_find`, `state_text`, `state_parse`, `job_set_state`,
   `job_finish` (output file **then** state), `job_cancel`, `jobs_requeue_worker`.
2. Part 2: the journal with `journal.h` (unchanged!). Write first, then change, then answer.
3. `jobs_start()`: replay with `apply()` (which never writes), RUNNING → QUEUED, ids continue.
4. Write down for the report: one command that must **not** run twice, and why
   (e.g. a command that appends to a file or sends money).

Rows: 5 (cancel), 9, 13.
Likely questions: *"Show the line written before the answer."* *"Why fsync? What does kill -9
not destroy, and a power cut does?"* *"I cancel a running job. Which processes notice, and how?"*

## 5. Xen Andrey — Operations, report, testing and load

Files: `Makefile`, `README.md`, `.gitignore`, `tests/`, `report.pdf`.

1. Two Ubuntu VMs with **bridged networking**; write the steps into `docs/vm-setup.md` for everybody.
2. `tests/run_rows.sh`: rows 1–13 exactly as written in Details 1 §5.4 and Details 2 §4.
3. `tests/load8.sh` (8 clients in the same second), fd count and zombie checks (rows 10, 11).
4. `report.pdf`: max 4 pages, the six headings of Details 2 §5, collect the parts from owners:
   diagram (you), protocol (Feruzaxon), policy + trace (Komil), journal (Anvarxon),
   one real failure with log lines (whoever had the best bug — keep your logs!), owners table.
5. Before upload: fresh clone on a clean Ubuntu → `make` → all rows.

Likely question: *"Show me a fresh clone building, and where the trace in your report came from."*

## Rules that save us

- Every state change goes through `job_set_state()`. Nobody writes `j->state =` anywhere else.
- Call `jobs_*` and `sched_*` only with `jobs_mx` locked.
- Only `run_job()` in the worker calls `fork`.
- Never commit `jobs.log`, `out/`, or the executables.
- Keep interesting log lines when something breaks — the report needs one real failure.
