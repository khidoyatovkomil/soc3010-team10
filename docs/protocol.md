# Team 10 — the wire protocol

Owner: **Rustamova Feruzaxon** (Protocol & client). Everybody agreed on this page
before writing code; a change here is announced to the whole team first.

## Rules for every message

- One message = **one line of text ending in `\n`**, at most 4095 bytes before the `\n`.
- Fields are separated by **one space**. The command is always the **last** field and
  is "the rest of the line", so it may contain spaces, quotes and pipes (never `\n`).
- A line is read **in a loop, one byte at a time** (`recv_line` in `src/proto.c`),
  because one `write` is not one `read`.
- Two answers carry raw bytes after the line (`OUTPUT`, `REPORT`): the line says how
  many (`<nbytes>`), and exactly that many bytes follow — so the output may contain
  anything, including `\n` or no final `\n`. They are read with `read_exact`.
- Job ids look like `T10-<n>`, n = 1, 2, 3, … and never repeat (not even after a restart).

## Client ↔ server

The client connects, sends **one request**, reads **one answer**, and both sides close.

| Request (client → server) | Answer (server → client) | Client prints (first line of stdout) | Exit |
|---|---|---|---|
| `SUBMIT <timeout> <prio> <command…>` | `OK <id>` | `T10-7` | 0 |
| | `ERR <text>` (bad timeout/prio, journal failed) | (stderr: the text) | 1 |
| `STATUS <id>` | `STATE <id> <state…>` | `T10-7 RUNNING` | 0 |
| `CANCEL <id>` | `CANCELLED <id>` | `T10-7 CANCELLED` | 0 |
| | `FINISHED <id>` | `T10-7 ALREADY FINISHED` | 1 |
| `FETCH <id>` | `OUTPUT <id> <nbytes>` + nbytes raw bytes | the bytes, unchanged | 0 |
| | `NOTFINISHED <id>` | nothing (stderr: `T10-7 NOT FINISHED`) | 1 |
| `STATUS` / `CANCEL` / `FETCH` of an id never issued | `UNKNOWN <id>` | `T10-99 UNKNOWN` | 2 |
| anything else | `ERR bad request` | (stderr) | 1 |
| server not reachable | — | (stderr: `client: cannot connect to <host>:<port>`) | 3 |

`<timeout>` is an integer ≥ 1 (seconds). `<prio>` is 0–9, 9 the highest; the client
sends `0` when no priority was given.

`<state…>` is one of: `QUEUED`, `RUNNING`, `DONE <exit code>`, `KILLED TIMEOUT`,
`KILLED SIGNAL <n>`, `CANCELLED`.

Example:

```
client → server   SUBMIT 10 0 ls /nonexistent | wc -l
server → client   OK T10-3
--- later, a new connection ---
client → server   FETCH T10-3
server → client   OUTPUT T10-3 2
server → client   2\n                 (2 raw bytes: '2' and '\n')
```

## Worker ↔ server

The **worker connects to the server** and keeps the connection open.

| Message | Direction | Meaning |
|---|---|---|
| `HELLO <K>` | worker → server | first line: "I am a worker and run up to K jobs at once" |
| `RUN <id> <timeout> <command…>` | server → worker | start this job now (the server only sends it when a slot is free) |
| `KILL <id>` | server → worker | the job was cancelled: kill its process group |
| `REPORT <id> <nbytes> <state…>` + nbytes raw bytes | worker → server | the job ended: its final state and its output (stdout and stderr together, at most 1 MiB) |
| `BYE` | worker → server | last line before the worker exits on SIGTERM |

The worker reports **every** job it was given exactly once: `DONE <code>`,
`KILLED TIMEOUT`, `KILLED SIGNAL <n>` or `CANCELLED`.
The server frees one slot of that worker for every `REPORT`.

If the connection closes without `BYE` (the worker crashed), every job RUNNING on that
worker goes back to `QUEUED`.

## The journal (`jobs.log`, server only)

Not part of the wire, but written in the same style. Owner: Usmanxodjayev Anvarxon.

```
SUBMIT T10-7 10 0 sort big.txt         id, timeout, priority, command
STATE T10-7 RUNNING
STATE T10-7 DONE 0
```
