#!/usr/bin/env bash
# Two real processes over loopback: one hosts, one joins, and the joining client
# saves frames of the other player's body. The one-process check proves the
# protocol; this proves two executables find each other and that a remote body is
# drawn moving between snapshots.
set -u

PORT=${1:-27560}
DIR=${2:-/tmp/net-two-process}
BIN=${BIN:-./build/STRIKEFORCE}

mkdir -p "$DIR"
rm -f "$DIR"/net-watch-*.png "$DIR"/server.log "$DIR"/client.log

"$BIN" --server "$PORT" --preset LOW --bots 0 --net-demo-walk > "$DIR/server.log" 2>&1 &
SERVER_PID=$!
sleep 4

"$BIN" --connect "127.0.0.1:$PORT" --preset LOW --net-watch --capture-dir "$DIR" \
    > "$DIR/client.log" 2>&1
CLIENT_STATUS=$?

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

check "the server accepted the connection" \
    "grep -q 'Network: player 1 joined' '$DIR/server.log'"
check "the client joined as player 1" \
    "grep -q 'joined the server as player 1' '$DIR/client.log'"
check "the client received snapshots and drew other bodies" \
    "grep -qE 'NETWATCH_OK frames=[1-9].*snapshots_received=[1-9][0-9]*.*remote_bodies=[1-9]' '$DIR/client.log'"
check "the client saved frames of the other player" \
    "ls '$DIR'/net-watch-*.png > /dev/null 2>&1"
# The body has to travel across a camera that does not move, or the frames prove
# nothing about interpolation.
check "the other player's body moved across the fixed camera" \
    "awk '/NETWATCH_OK/ { for (i = 1; i <= NF; ++i) if (\$i ~ /^drawn_span=/) { split(\$i, p, \"=\"); exit !(p[2] > 0.5) } }' '$DIR/client.log'"
# And it has to be drawn behind the newest snapshot, which is what a 100 ms
# interpolation delay looks like from outside.
check "the drawn body trails the newest snapshot" \
    "awk '/NETWATCH_OK/ { for (i = 1; i <= NF; ++i) if (\$i ~ /^lag_max=/) { split(\$i, p, \"=\"); exit !(p[2] > 0.05) } }' '$DIR/client.log'"
check "the client exited cleanly" "[ $CLIENT_STATUS -eq 0 ]"

echo "TWOPROCESS_RESULT failures=$failures dir=$DIR"
exit $([ "$failures" -eq 0 ] && echo 0 || echo 1)
