#!/usr/bin/env bash
# Two real processes over loopback: one hosts, two clients join in turn.
#
#  1. A watching client saves frames of the other player's body, so the
#     interpolation can be looked at rather than only asserted.
#  2. A walking client reports what client-side prediction and server
#     reconciliation did with its own body.
set -u

PORT=${1:-27560}
DIR=${2:-/tmp/net-two-process}
BIN=${BIN:-./build/STRIKEFORCE}

mkdir -p "$DIR"
rm -f "$DIR"/net-watch-*.png "$DIR"/server.log "$DIR"/client.log "$DIR"/predict.log

"$BIN" --server "$PORT" --preset LOW --bots 0 --net-demo-walk > "$DIR/server.log" 2>&1 &
SERVER_PID=$!
sleep 4

"$BIN" --connect "127.0.0.1:$PORT" --preset LOW --net-watch --capture-dir "$DIR" \
    > "$DIR/client.log" 2>&1
CLIENT_STATUS=$?

"$BIN" --connect "127.0.0.1:$PORT" --preset LOW --net-predict 4 > "$DIR/predict.log" 2>&1
PREDICT_STATUS=$?

sleep 1
kill "$SERVER_PID" 2>/dev/null
wait "$SERVER_PID" 2>/dev/null

failures=0
check() {
    if eval "$2"; then
        echo "TWOPROCESS PASS: $1"
    else
        echo "TWOPROCESS FAIL: $1"
        failures=$((failures + 1))
    fi
}

# field <name> <value> <file>: true when <name>=<value> in the file is < value.
# field <name> <value> <comparison> <file>
field_cmp() {
    awk -v want="$1" -v limit="$2" -v op="$3" '
        {
            for (i = 1; i <= NF; ++i) {
                if ($i ~ ("^" want "=")) {
                    split($i, p, "=");
                    seen = 1;
                    if (op == "above") ok = (p[2] + 0 > limit + 0);
                    else ok = (p[2] + 0 < limit + 0);
                }
            }
        }
        END { exit (seen && ok) ? 0 : 1 }' "$4"
}

field_below() { field_cmp "$1" "$2" below "$3"; }
field_above() { field_cmp "$1" "$2" above "$3"; }

check "the server accepted the connection" \
    "grep -q 'Network: player 1 joined' '$DIR/server.log'"
check "the watching client joined as player 1" \
    "grep -q 'joined the server as player 1' '$DIR/client.log'"
check "the watching client received snapshots and drew other bodies" \
    "grep -qE 'NETWATCH_OK frames=[1-9].*snapshots_received=[1-9][0-9]*.*remote_bodies=[1-9]' '$DIR/client.log'"
check "the client saved frames of the other player" \
    "ls '$DIR'/net-watch-*.png > /dev/null 2>&1"
# The body has to travel across a camera that does not move, or the frames prove
# nothing about interpolation.
check "the other player's body moved across the fixed camera" \
    "field_above drawn_span 0.5 '$DIR/client.log'"
# And it has to be drawn behind the newest snapshot, which is what a 100 ms
# interpolation delay looks like from outside.
check "the drawn body trails the newest snapshot" \
    "field_above lag_max 0.05 '$DIR/client.log'"
check "the watching client exited cleanly" "[ $CLIENT_STATUS -eq 0 ]"

# --- client-side prediction ------------------------------------------------
check "the walking client reported its prediction" \
    "grep -q 'NETPRED_OK' '$DIR/predict.log'"
check "the client moved its own body without waiting for the server" \
    "field_above predicted_move 3.0 '$DIR/predict.log'"
check "replaying unacknowledged input lands where prediction did" \
    "field_below replay_error 0.5 '$DIR/predict.log'"
check "the server never had to snap the client's body back" \
    "field_below snaps 0.5 '$DIR/predict.log'"
check "the client's body agrees with the server's newest snapshot" \
    "field_below server_gap 0.6 '$DIR/predict.log'"
check "the walking client exited cleanly" "[ $PREDICT_STATUS -eq 0 ]"

echo "TWOPROCESS_RESULT failures=$failures dir=$DIR"
exit $([ "$failures" -eq 0 ] && echo 0 || echo 1)
