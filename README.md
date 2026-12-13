# SOC 3010 Operating Systems — Term Project — Team 10

A small **job runner**: a client submits shell commands, the server queues them and
picks the next one with its scheduling policy, and workers on other machines run them.

**Team number:** 10 (job ids: `T10-1`, `T10-2`, …)
**Team leader:** Xidoyatov Komil (U2410278)

## Who owns what

| # | Component | Owner | Student ID | Files |
|---|---|---|---|---|
| 1 | Protocol and client | Rustamova Feruzaxon | U2410213 | `docs/protocol.md`, `src/proto.c/.h`, `src/client.c`, `src/srv_client.c/.h` |
| 2 | Scheduler and policy | Xidoyatov Komil | U2410278 | `src/server.c`, `src/scheduler.c/.h` |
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

## Tests

Run from the repository root, on one machine (rows 1-13 use port 5000):

```sh
make test                          # = ./tests/run_rows.sh: rows 1-13, about 1 minute
```

With a server and a worker already running (also across two machines):

```sh
./tests/load8.sh [host] [port]       # 8 clients submit at the same moment (row 7)
./tests/check_fds.sh [host] [port]   # open descriptors before/after 100 jobs (row 11)
./tests/check_zombies.sh             # no worker child in state Z (row 10)
./tests/policy_trace.sh              # the policy trace used in the report (own port 5100)
```

Logs of every test run are kept in `tests/tmp/` (not in the repository).
How to set up two machines: [`docs/vm-setup.md`](docs/vm-setup.md).

## Layout

```
Makefile  README.md  report.pdf
docs/protocol.md    the wire format (read this first)
docs/TASKS.md       who does what, in which order
docs/vm-setup.md    two VMs / two laptops, bridged networking, the kill -9 demo
docs/report/        report.html (source of report.pdf) and build.sh
src/                server, worker, client and their shared headers
                    net.h and journal.h are the course's files, unchanged
tests/              run_rows.sh (rows 1-13), load8.sh, check_fds.sh,
                    check_zombies.sh, policy_trace.sh
```

## Upload (Friday 18 December, 23:59, one member)

```sh
git clone <this repository> team10 && cd team10 && make && make test   # a fresh clone passes
git archive --format=zip -o team10.zip HEAD                            # the ZIP of the same commit
git log -1                                                             # the commit to name
```

On eClass: the repository URL, `team10.zip` and `report.pdf`.

## How we work with git

- `main` always builds. Nobody pushes to `main` directly.
- Each owner works on a branch: `feat/client`, `feat/sched`, `feat/worker`,
  `feat/jobs`, `feat/ops`; small commits, under your own GitHub account.
- When a piece works, open a Pull Request; the leader merges it.
- Before every PR: `make` with no errors, and your part of the tests passes.
