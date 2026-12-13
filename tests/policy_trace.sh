#!/bin/sh
# tests/policy_trace.sh - a real run that shows the policy (report, section 3).
# Owner: Xen Andrey (Operations, testing and load).
#
#   ./tests/policy_trace.sh [port]          default port 5100
#   SCHED_POLICY=fifo ./tests/policy_trace.sh    the same run under FIFO
#
# Starts its own server and one worker with K = 1 in tests/tmp/trace/
# (so it never touches ./jobs.log), then:
#   t = 0   B  "sleep 4"  prio 0   takes the only slot
#           L  "echo low" prio 0   waits
#           H1 "sleep 4"  prio 3   waits
#   t = 4, 8, 12: one more "sleep 4" prio 3 (H2, H3, H4), always a fresh one.
# Without aging L would wait as long as prio-3 jobs keep coming.
# With aging (+1 every AGING_SEC = 5 s) L reaches effective 3 after 15 s,
# ties with the fresh prio-3 job and wins the tie because it is older.
# The server's "dispatch" lines are the trace; they are printed at the end.

PORT=${1:-5100}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIR=$ROOT/tests/tmp/trace
C="$ROOT/client 127.0.0.1 $PORT"

[ -x "$ROOT/server" ] || { echo "policy_trace: run make first"; exit 1; }
rm -rf "$DIR"; mkdir -p "$DIR"; cd "$DIR" || exit 1

"$ROOT/server" "$PORT" > server.log 2>&1 & SPID=$!
sleep 0.5
"$ROOT/worker" 127.0.0.1 "$PORT" 1 > worker.log 2>&1 & WPID=$!
trap 'kill -TERM $WPID $SPID 2>/dev/null; wait 2>/dev/null' EXIT
sleep 0.5

B=$($C submit "sleep 4" 20 0)
L=$($C submit "echo low" 10 0)
H1=$($C submit "sleep 4" 20 3)
echo "submitted: B=$B (prio 0) L=$L (prio 0) H1=$H1 (prio 3)"
for n in 2 3 4; do
    sleep 4
    H=$($C submit "sleep 4" 20 3)
    echo "submitted: H$n=$H (prio 3)"
done

i=0
until [ "$($C status "$L")" = "$L DONE 0" ] || [ "$i" -ge 60 ]; do sleep 0.5; i=$((i + 1)); done
sleep 5            # let the last jobs be dispatched too

echo "---- trace (server log, policy=${SCHED_POLICY:-prio-aging}) ----"
grep -E "dispatch|accepted" server.log
