#!/bin/sh
# tests/check_zombies.sh - zero zombies (Details 1 §4.4, row 10).
# Owner: Xen Andrey (Operations, testing and load).
#
#   ./tests/check_zombies.sh
#
# Lists the children of every ./worker and ./server on this machine with
#   ps -o pid,ppid,stat,comm --ppid <pid>
# and fails if any of them is in state Z (exited, but nobody called waitpid).
# Run it after a test, e.g. after ./tests/load8.sh.

PIDS=$(pgrep -x worker; pgrep -x server)
[ -n "$PIDS" ] || { echo "check_zombies: no server or worker runs on this machine"; exit 1; }

ok=yes
for p in $PIDS; do
    kids=$(ps -o pid,ppid,stat,comm --ppid "$p" | awk 'NR > 1')
    z=$(echo "$kids" | awk '$3 ~ /^Z/')
    echo "check_zombies: $(ps -o comm= -p "$p") pid $p has $(echo "$kids" | grep -c .) children, $(echo "$z" | grep -c .) zombies"
    if [ -n "$z" ]; then
        echo "$z"
        ok=no
    fi
done
if [ "$ok" = yes ]; then echo "check_zombies: PASS"; exit 0
else echo "check_zombies: FAIL"; exit 1; fi
