#!/bin/sh
# tests/run_rows.sh - the 13 rows of Details 1 §5.4 and Details 2 §4, on one machine.
# Owner: Xen Andrey (Operations, testing and load).
# Run from the repository root:  ./tests/run_rows.sh
#
# SKELETON: rows 1 and 9 are written as examples; TODO(Andrey): rows 2-8, 10-13.

PORT=5000
C="./client 127.0.0.1 $PORT"
TMP=tests/tmp
PASS=0
FAIL=0

mkdir -p "$TMP"

ok()   { PASS=$((PASS + 1)); echo "row $1: PASS"; }
bad()  { FAIL=$((FAIL + 1)); echo "row $1: FAIL - $2"; }

# expect <row> <expected first line> <expected exit code> <command...>
expect() {
    row=$1; want=$2; wantcode=$3; shift 3
    got=$("$@" 2>/dev/null | head -n 1)
    code=$("$@" >/dev/null 2>&1; echo $?)    # NOTE: runs the command twice; fine for status
    if [ "$got" = "$want" ] && [ "$code" = "$wantcode" ]; then ok "$row"
    else bad "$row" "got '$got' exit $code, want '$want' exit $wantcode"; fi
}

cleanup() {
    [ -n "$WPID" ] && kill -TERM "$WPID" 2>/dev/null
    [ -n "$SPID" ] && kill -TERM "$SPID" 2>/dev/null
    wait 2>/dev/null
}
trap cleanup EXIT

# ---- row 1: make; server; worker ------------------------------------------
rm -f jobs.log; rm -rf out
if make >/dev/null 2>&1 && [ -x server ] && [ -x worker ] && [ -x client ]; then
    ./server $PORT > "$TMP/server.log" 2>&1 & SPID=$!
    sleep 0.5
    ./worker 127.0.0.1 $PORT 1 > "$TMP/worker.log" 2>&1 & WPID=$!
    sleep 0.5
    if grep -q "server: listening on port $PORT" "$TMP/server.log" &&
       grep -q "worker: connected to 127.0.0.1:$PORT, K=1" "$TMP/worker.log"; then ok 1
    else bad 1 "start lines missing"; fi
else
    bad 1 "make failed"
fi

# ---- row 9: an id never issued ---------------------------------------------
expect 9 "T10-99999 UNKNOWN" 2 $C status T10-99999

# ---- TODO rows 2-8, 10-13 ---------------------------------------------------

echo "passed $PASS, failed $FAIL"
[ "$FAIL" -eq 0 ]
