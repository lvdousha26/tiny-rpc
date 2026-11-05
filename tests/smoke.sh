#!/usr/bin/env bash
# Full protocol self check against a real server process.

set -u
# shellcheck source=common.sh
. "$(dirname "$0")/common.sh"

if ! start_server calculator_server -w 8; then
    echo "smoke: FAILED"
    exit 1
fi

ok=1
runbin calculator_client -p "$PORT" || ok=0
runbin calculator_client -p "$PORT" -n 3 || ok=0
stop_server

if [ "$ok" != 1 ]; then
    echo "smoke: FAILED"
    exit 1
fi
echo "smoke: ok"
