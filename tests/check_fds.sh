#!/bin/sh
# tests/check_fds.sh - no leaked file descriptors (Details 1 §4.4, row 11).
# Owner: Xen Andrey (Operations, testing and load).
#
#   ./tests/check_fds.sh [host] [port] [jobs]      defaults: 127.0.0.1 5000 100
#
# Counts the open descriptors of every ./server and ./worker running on THIS
# machine (ls /proc/<pid>/fd | wc -l), submits <jobs> "echo hi" jobs, waits
# until the last one is DONE, and counts again. The numbers must not grow.
# With two machines, run it on each: on the worker's machine give the
# server's address, and it checks the worker there.

HOST=${1:-127.0.0.1}
PORT=${2:-5000}
JOBS=${3:-100}
C="./client $HOST $PORT"

cd "$(dirname "$0")/.." || exit 1
[ -x client ] || { echo "check_fds: run make first"; exit 1; }

PIDS=$(pgrep -x server; pgrep -x worker)
[ -n "$PIDS" ] || { echo "check_fds: no server or worker runs on this machine"; exit 1; }

count() { ls /proc/"$1"/fd 2>/dev/null | wc -l; }
name()  { ps -o comm= -p "$1"; }

for p in $PIDS; do
    eval "BEFORE_$p=$(count "$p")"
done

echo "check_fds: $JOBS x echo hi to $HOST:$PORT"
i=1; LAST=""
while [ "$i" -le "$JOBS" ]; do
    LAST=$($C submit "echo hi" 10) || { echo "check_fds: submit failed"; exit 1; }
    i=$((i + 1))
done
n=0
until [ "$($C status "$LAST")" = "$LAST DONE 0" ]; do
    [ "$n" -ge 300 ] && { echo "check_fds: $LAST not DONE after 60 s"; exit 1; }
    sleep 0.2; n=$((n + 1))
done
sleep 0.5

ok=yes
for p in $PIDS; do
    eval "b=\$BEFORE_$p"
    a=$(count "$p")
    echo "check_fds: $(name "$p") pid $p: $b -> $a open descriptors"
    [ "$a" -le "$b" ] || ok=no
done
if [ "$ok" = yes ]; then echo "check_fds: PASS"; exit 0
else echo "check_fds: FAIL (ls -l /proc/<pid>/fd shows what is open)"; exit 1; fi
