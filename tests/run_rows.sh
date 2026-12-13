#!/bin/sh
# tests/run_rows.sh - the 13 rows of Details 1 §5.4 and Details 2 §4, on one machine.
# Owner: Xen Andrey (Operations, testing and load).
#
# Run from the repository root:   ./tests/run_rows.sh      (or: make test)
# Takes about 1 minute. Logs of every program are kept in tests/tmp/.
#
# Every row runs the commands exactly as the assistant's script writes them:
# $C is ./client 127.0.0.1 5000, and we compare the FIRST line of standard
# output and the exit code. Each command is run ONCE (a submit run twice would
# create two jobs).

PORT=5000
HOST=127.0.0.1
C="./client $HOST $PORT"
TMP=tests/tmp
PASS=0
FAIL=0
SPID=""
WPID=""

cd "$(dirname "$0")/.." || exit 1
mkdir -p "$TMP"

ok()  { PASS=$((PASS + 1)); echo "row $1: PASS"; }
bad() { FAIL=$((FAIL + 1)); echo "row $1: FAIL - $2"; }

# run <command...>: runs it once; sets FIRST (first line of stdout), OUT (all of
# stdout, without trailing newlines) and CODE (exit code).
run() {
    "$@" > "$TMP/out" 2> "$TMP/err"
    CODE=$?
    FIRST=$(head -n 1 "$TMP/out")
    OUT=$(cat "$TMP/out")
}

# alive <pid>: 0 if the process exists and is not a zombie.
alive() {
    [ -n "$1" ] || return 1
    st=$(ps -o stat= -p "$1" 2>/dev/null) || return 1
    case "$st" in Z*) return 1 ;; esac
    return 0
}

# wait_gone <pid> <tenths of a second>: 0 if the process is gone in time.
wait_gone() {
    n=0
    while alive "$1"; do
        [ "$n" -ge "$2" ] && return 1
        sleep 0.1
        n=$((n + 1))
    done
    return 0
}

# wait_state <id> <state> <seconds>: poll status until it says "<id> <state>".
wait_state() {
    n=0
    while [ "$n" -lt $(($3 * 5)) ]; do
        [ "$($C status "$1" 2>/dev/null | head -n 1)" = "$1 $2" ] && return 0
        sleep 0.2
        n=$((n + 1))
    done
    return 1
}

start_server() {
    ./server $PORT >> "$TMP/server.log" 2>&1 &
    SPID=$!
    sleep 0.5
}

start_worker() {        # start_worker <K>
    ./worker $HOST $PORT "$1" >> "$TMP/worker.log" 2>&1 &
    WPID=$!
    sleep 0.5
}

fds() { ls /proc/"$1"/fd 2>/dev/null | wc -l; }

cleanup() {
    [ -n "$WPID" ] && kill -TERM "$WPID" 2>/dev/null
    [ -n "$SPID" ] && kill -TERM "$SPID" 2>/dev/null
    [ -n "$NCPID" ] && kill "$NCPID" 2>/dev/null
    pkill -xf "sleep 100" 2>/dev/null
    pkill -xf "sleep 30" 2>/dev/null
    wait 2>/dev/null
}
trap cleanup EXIT
trap 'exit 1' INT TERM

if nc -z $HOST $PORT 2>/dev/null; then
    echo "port $PORT is already in use: stop the old server first (pkill -x server)"
    exit 1
fi
rm -f jobs.log "$TMP"/*.log
rm -rf out

# ---- row 1: make; ./server 5000 &; ./worker 127.0.0.1 5000 1 & -------------------
if make > "$TMP/make.log" 2>&1 && [ -x server ] && [ -x worker ] && [ -x client ]; then
    start_server
    start_worker 1
    if grep -q "^server: listening on port $PORT$" "$TMP/server.log" &&
       grep -q "^worker: connected to $HOST:$PORT, K=1$" "$TMP/worker.log"; then ok 1
    else bad 1 "start lines missing (see $TMP/server.log, $TMP/worker.log)"; fi
else
    bad 1 "make failed (see $TMP/make.log)"
    echo "passed $PASS, failed $FAIL"
    exit 1
fi

# ---- row 2: submit "echo hello" 10; 2 s later status; fetch -----------------------
run $C submit "echo hello" 10
ID=$FIRST
if [ "$CODE" = 0 ] && [ -n "$ID" ]; then
    sleep 2
    run $C status "$ID";  S=$FIRST; SC=$CODE
    run $C fetch "$ID";   F=$OUT;   FC=$CODE
    if [ "$S" = "$ID DONE 0" ] && [ "$SC" = 0 ] && [ "$F" = "hello" ] && [ "$FC" = 0 ]; then ok 2
    else bad 2 "status '$S' ($SC), fetch '$F' ($FC)"; fi
else
    bad 2 "submit printed '$ID', exit $CODE"
fi

# ---- row 3: exit 3 and ls /nonexistent: status and fetch of both -----------------
run $C submit "exit 3" 10;          A=$FIRST
run $C submit "ls /nonexistent" 10; B=$FIRST
wait_state "$A" "DONE 3" 5
wait_state "$B" "DONE 2" 5
run $C status "$A"; SA=$FIRST
run $C status "$B"; SB=$FIRST
run $C fetch "$A";  FA=$CODE
run $C fetch "$B";  FB=$OUT; FBC=$CODE
if [ "$SA" = "$A DONE 3" ] && [ "$SB" = "$B DONE 2" ] && [ "$FA" = 0 ] && [ "$FBC" = 0 ] &&
   echo "$FB" | grep -q "No such file"; then ok 3
else bad 3 "status '$SA' '$SB', fetch of B '$FB'"; fi

# ---- row 4: sleep 100 with timeout 2: 4 s later KILLED TIMEOUT, pgrep finds nothing
run $C submit "sleep 100" 2; ID=$FIRST
sleep 4
run $C status "$ID"
if [ "$FIRST" = "$ID KILLED TIMEOUT" ] && [ "$CODE" = 0 ] && ! pgrep -xf "sleep 100" > /dev/null; then ok 4
else bad 4 "status '$FIRST', pgrep: $(pgrep -xf 'sleep 100' | tr '\n' ' ')"; fi

# ---- row 5: sleep 30; 1 s later RUNNING; cancel; status; pgrep finds nothing -------
run $C submit "sleep 30" 60; ID=$FIRST
sleep 1
run $C status "$ID"; S1=$FIRST
run $C cancel "$ID"; S2=$FIRST; C2=$CODE
run $C status "$ID"; S3=$FIRST
sleep 0.5
if [ "$S1" = "$ID RUNNING" ] && [ "$S2" = "$ID CANCELLED" ] && [ "$C2" = 0 ] &&
   [ "$S3" = "$ID CANCELLED" ] && ! pgrep -xf "sleep 30" > /dev/null; then ok 5
else bad 5 "'$S1' / '$S2' ($C2) / '$S3', pgrep: $(pgrep -xf 'sleep 30' | tr '\n' ' ')"; fi

# ---- row 6: K = 1, three sleep 3 back to back: never more than 1 at once ----------
run $C submit "sleep 3" 10; I1=$FIRST
run $C submit "sleep 3" 10; I2=$FIRST
run $C submit "sleep 3" 10; I3=$FIRST
MAXC=0; n=0; ALL=no
while [ "$n" -lt 24 ]; do                       # 24 x 0.5 s = 12 s
    cnt=$(pgrep -xfc "sleep 3")
    [ "$cnt" -gt "$MAXC" ] && MAXC=$cnt
    if [ "$($C status "$I1")" = "$I1 DONE 0" ] && [ "$($C status "$I2")" = "$I2 DONE 0" ] &&
       [ "$($C status "$I3")" = "$I3 DONE 0" ]; then ALL=yes; break; fi
    sleep 0.5
    n=$((n + 1))
done
if [ "$ALL" = yes ] && [ "$MAXC" -le 1 ]; then ok 6
else bad 6 "all DONE 0: $ALL, most running at once: $MAXC"; fi

# ---- row 7: eight clients in the same second, each submit "sleep 2" 10 ------------
i=1
while [ "$i" -le 8 ]; do
    ( $C submit "sleep 2" 10 > "$TMP/id$i" 2>&1 ) &
    i=$((i + 1))
done
sleep 2
IDS=$(cat "$TMP"/id[1-8] | sort -u)
NIDS=$(echo "$IDS" | grep -c '^T10-[0-9]*$')
ALL=no
n=0
while [ "$n" -lt 23 ] && [ "$NIDS" = 8 ]; do   # within 25 s of the submits
    ndone=0
    for id in $IDS; do
        [ "$($C status "$id")" = "$id DONE 0" ] && ndone=$((ndone + 1))
    done
    [ "$ndone" = 8 ] && { ALL=yes; break; }
    sleep 1
    n=$((n + 1))
done
if [ "$NIDS" = 8 ] && [ "$ALL" = yes ]; then ok 7
else bad 7 "$NIDS different ids within 2 s, all DONE 0: $ALL"; fi

# ---- row 8: a silent nc connection; meanwhile a submit gets its id within 2 s -----
sleep 20 | nc $HOST $PORT > /dev/null 2>&1 &
NCPID=$!
sleep 0.3
T0=$(date +%s)
run timeout 2 $C submit "echo x" 10
T1=$(date +%s)
if [ "$CODE" = 0 ] && echo "$FIRST" | grep -q '^T10-[0-9]*$' && [ $((T1 - T0)) -le 2 ]; then ok 8
else bad 8 "got '$FIRST' exit $CODE in $((T1 - T0)) s"; fi
pkill -P "$NCPID" 2>/dev/null; kill "$NCPID" 2>/dev/null; pkill -f "nc $HOST $PORT" 2>/dev/null
NCPID=""

# ---- row 9: an id never issued -------------------------------------------------
run $C status T10-99999
if [ "$FIRST" = "T10-99999 UNKNOWN" ] && [ "$CODE" = 2 ]; then ok 9
else bad 9 "got '$FIRST' exit $CODE"; fi

# ---- row 10: no zombie among the worker's children, after all of the above -------
sleep 0.5
Z=$(ps -o pid,ppid,stat,comm --ppid "$WPID" | awk 'NR > 1 && $3 ~ /^Z/')
if [ -z "$Z" ]; then ok 10
else bad 10 "zombies: $Z"; fi

# ---- row 11: open files of server and worker, before and after 100 echo hi jobs --
S_BEFORE=$(fds "$SPID"); W_BEFORE=$(fds "$WPID")
i=1; LAST=""
while [ "$i" -le 100 ]; do
    LAST=$($C submit "echo hi" 10)
    i=$((i + 1))
done
wait_state "$LAST" "DONE 0" 30
sleep 0.5
S_AFTER=$(fds "$SPID"); W_AFTER=$(fds "$WPID")
if [ "$S_BEFORE" = "$S_AFTER" ] && [ "$W_BEFORE" = "$W_AFTER" ]; then ok 11
else bad 11 "server $S_BEFORE -> $S_AFTER, worker $W_BEFORE -> $W_AFTER"; fi

# ---- row 12: SIGTERM to a busy worker, then SIGTERM to the server and restart -----
run $C submit "sleep 30" 60; ID=$FIRST
sleep 1
kill -TERM "$WPID"
sleep 2
run $C status "$ID"; S=$FIRST
R12=""
[ "$S" = "$ID KILLED SIGNAL 9" ] || R12="$R12 status '$S';"
pgrep -xf "sleep 30" > /dev/null && R12="$R12 sleep 30 still running;"
alive "$WPID" && R12="$R12 worker still alive;"
ps -o stat= --ppid "$WPID" 2>/dev/null | grep -q '^Z' && R12="$R12 zombies;"
wait "$WPID" 2>/dev/null
WPID=""
OLD=$SPID
kill -TERM "$OLD"
./server $PORT > "$TMP/server12.log" 2>&1 &
SPID=$!
wait_gone "$OLD" 20 || R12="$R12 old server alive after 2 s;"
sleep 0.5
grep -q "Address already in use" "$TMP/server12.log" && R12="$R12 Address already in use;"
alive "$SPID" || R12="$R12 new server did not start;"
grep -q "^server: listening on port $PORT$" "$TMP/server12.log" || R12="$R12 no start line;"
if [ -z "$R12" ]; then ok 12
else bad 12 "$R12"; fi
cat "$TMP/server12.log" >> "$TMP/server.log"

# ---- row 13: kill -9 the server in the middle, start again: nothing is lost --------
kill -TERM "$SPID" 2>/dev/null; wait "$SPID" 2>/dev/null; SPID=""
rm -f jobs.log
start_server
start_worker 1
run $C submit "echo a" 10;   A=$FIRST
sleep 2
run $C submit "sleep 4" 20;  B=$FIRST
run $C submit "echo c" 10;   C13=$FIRST
sleep 1
kill -9 "$SPID"
kill -TERM "$WPID"
wait "$SPID" 2>/dev/null
wait "$WPID" 2>/dev/null
echo "---- kill -9, restart ----" >> "$TMP/server.log"
start_server
start_worker 1
sleep 12
run $C status "$A";   SA=$FIRST
run $C status "$B";   SB=$FIRST
run $C status "$C13"; SC=$FIRST
run $C fetch "$A";    FA=$OUT
run $C fetch "$C13";  FC=$OUT
run $C submit "echo d" 10; D=$FIRST
if [ "$SA" = "$A DONE 0" ] && [ "$SB" = "$B DONE 0" ] && [ "$SC" = "$C13 DONE 0" ] &&
   [ "$FA" = a ] && [ "$FC" = c ] && [ -n "$D" ] &&
   [ "$D" != "$A" ] && [ "$D" != "$B" ] && [ "$D" != "$C13" ]; then ok 13
else bad 13 "'$SA' '$SB' '$SC', fetch '$FA' '$FC', D '$D'"; fi

echo "passed $PASS, failed $FAIL"
[ "$FAIL" -eq 0 ]
