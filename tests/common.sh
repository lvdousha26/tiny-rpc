#!/usr/bin/env bash
# Shared helpers for the end-to-end scripts.

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
BIN="$ROOT/bin"

runbin() {
    local name=$1
    shift
    if [ -x "$BIN/$name" ]; then
        "$BIN/$name" "$@"
    else
        "$BIN/$name.exe" "$@"
    fi
}

start_server() {
    local name=$1
    shift
    SERVER_LOG=$(mktemp)
    runbin "$name" "$@" -p 0 >"$SERVER_LOG" 2>&1 &
    SERVER_PID=$!
    PORT=""
    local i
    for i in $(seq 1 50); do
        if grep -q '^PORT=' "$SERVER_LOG" 2>/dev/null; then
            PORT=$(sed -n 's/^PORT=//p' "$SERVER_LOG" | head -1)
            break
        fi
        if ! kill -0 "$SERVER_PID" 2>/dev/null; then break; fi
        sleep 0.1
    done
    if [ -z "$PORT" ]; then
        echo "  $name did not start; log:"
        cat "$SERVER_LOG"
        rm -f "$SERVER_LOG"
        return 1
    fi
    return 0
}

stop_server() {
    kill "$SERVER_PID" 2>/dev/null
    wait "$SERVER_PID" 2>/dev/null
    rm -f "$SERVER_LOG"
}
