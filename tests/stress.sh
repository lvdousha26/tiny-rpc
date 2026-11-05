#!/usr/bin/env bash
# Several independent clients, each running the whole call set repeatedly.

set -u
# shellcheck source=common.sh
. "$(dirname "$0")/common.sh"

clients=8
rounds=8

if ! start_server calculator_server -w 8; then
    echo "stress: FAILED"
    exit 1
fi

pids=()
for i in $(seq 1 "$clients"); do
    runbin calculator_client -p "$PORT" -n "$rounds" >/dev/null 2>&1 &
    pids+=("$!")
done
bad=0
for pid in "${pids[@]}"; do
    if ! wait "$pid"; then bad=$((bad + 1)); fi
done
stop_server

if [ "$bad" != 0 ]; then
    echo "stress: $bad client(s) failed"
    exit 1
fi
echo "stress: ok ($clients clients x $rounds rounds)"
