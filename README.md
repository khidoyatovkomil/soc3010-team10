# SOC 3010 Operating Systems — Term Project — Team 10

A small **job runner**: a client submits shell commands, the server queues them and
picks the next one with its scheduling policy, and workers on other machines run them.

**Team number:** 10 (job ids: `T10-1`, `T10-2`, …)
**Team leader:** Xidoyatov Komil (U2410278)

## Who owns what

| # | Component | Owner | Student ID | Files |
|---|---|---|---|---|
| 1 | Protocol and client | Rustamova Feruzaxon | U2410213 | `docs/protocol.md`, `src/proto.c/.h`, `src/client.c`, `src/srv_client.c/.h` |
| 2 | Scheduler and policy | Xidoyatov Komil (leader) | U2410278 | `src/server.c`, `src/scheduler.c/.h` |
| 3 | Worker and limits | Umarov Alisher | U2410258 | `src/worker.c` |
| 4 | Durability and recovery | Usmanxodjayev Anvarxon | U2410260 | `src/jobs.c/.h` (job table, states, cancel, journal) |
| 5 | Operations and report (with testing and load) | Xen Andrey | U2410277 | `Makefile`, `README.md`, `.gitignore`, `tests/`, `report.pdf` |

Anyone may touch any file, but the owner explains and changes it at the fair.

## Build

On Ubuntu 22.04 / 24.04 with `build-essential`:

```sh
git clone <this repository> team10 && cd team10
make            # produces ./server ./worker ./client in the root
make clean
```

## Run

```sh
./server 5000                              # machine A
./worker <address of A> 5000 1             # machine B (K = 1 job at a time)
./client <address of A> 5000 submit "echo hello" 10
./client <address of A> 5000 status T10-1
./client <address of A> 5000 fetch  T10-1
./client <address of A> 5000 cancel T10-1
```

The server keeps its journal in `jobs.log` and job outputs in `out/`, both in the
directory it was started from (neither is in the repository).

## Layout

```
Makefile  README.md  report.pdf
docs/protocol.md    the wire format (read this first)
docs/TASKS.md       who does what, in which order
src/                server, worker, client and their shared headers
                    net.h and journal.h are the course's files, unchanged
tests/              test scripts (rows 1-13, eight clients, fd and zombie checks)
```

## How we work with git

- `main` always builds. Nobody pushes to `main` directly.
- Each owner works on a branch: `feat/client`, `feat/sched`, `feat/worker`,
  `feat/jobs`, `feat/ops`; small commits, under your own GitHub account.
- When a piece works, open a Pull Request; the leader merges it.
- Before every PR: `make` with no errors, and your part of the tests passes.
