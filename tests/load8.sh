#!/bin/sh
# tests/load8.sh - N clients submit at the same moment (Details 1 §4.4, row 7).
# Owner: Xen Andrey (Operations, testing and load).
#
#   ./tests/load8.sh [host] [port] [N] [command] [timeout]
#   defaults:          127.0.0.1 5000 8 "sleep 2"  10
#
# The server and at least one worker must already be running; host may be
# the other machine (at the fair: ./tests/load8.sh 192.168.1.23 5000).
# Passes when N different ids arrive within 2 s and every job ends DONE 0
# within 25 s (row 7). Works for any K and any number of workers.

HOST=${1:-127.0.0.1}
PORT=${2:-5000}
N=${3:-8}
CMD=${4:-sleep 2}
TIMEOUT=${5:-10}
C="./client $HOST $PORT"
TMP=tests/tmp/load

cd "$(dirname "$0")/.." || exit 1
[ -x client ] || { echo "load8: run make first"; exit 1; }
rm -rf "$TMP"; mkdir -p "$TMP"

echo "load8: $N clients submit \"$CMD\" $TIMEOUT to $HOST:$PORT at once"
T0=$(date +%s)
i=1
while [ "$i" -le "$N" ]; do
    ( $C submit "$CMD" "$TIMEOUT" > "$TMP/id$i" 2> "$TMP/err$i"; echo $? > "$TMP/rc$i" ) &
    i=$((i + 1))
done
wait                                        # every client has its answer (or failed)
T1=$(date +%s)

IDS=$(cat "$TMP"/id* | grep '^T[0-9]*-[0-9]*$' | sort -u)
NIDS=$(echo "$IDS" | grep -c .)
echo "load8: $NIDS different ids in $((T1 - T0)) s:" $IDS
for f in "$TMP"/err*; do [ -s "$f" ] && echo "load8: client error: $(cat "$f")"; done

ok=yes
[ "$NIDS" -eq "$N" ] || ok=no
[ $((T1 - T0)) -le 2 ] || ok=no

# wait until every job has ended, at most 25 s after the submits
while :; do
    ndone=0; nend=0
    for id in $IDS; do
        s=$($C status "$id" 2>/dev/null)
        case "$s" in
            "$id DONE 0") ndone=$((ndone + 1)); nend=$((nend + 1)) ;;
            "$id QUEUED"|"$id RUNNING") ;;
            *) nend=$((nend + 1)) ;;        # ended, but not DONE 0
        esac
    done
    [ "$nend" -eq "$NIDS" ] && break
    [ $(($(date +%s) - T0)) -gt 25 ] && break
    sleep 0.5
done
T2=$(date +%s)
echo "load8: $ndone of $NIDS DONE 0 after $((T2 - T0)) s"
[ "$ndone" -eq "$N" ] || ok=no

if [ "$ok" = yes ]; then echo "load8: PASS"; exit 0
else echo "load8: FAIL"; exit 1; fi
