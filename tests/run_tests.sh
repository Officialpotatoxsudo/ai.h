#!/bin/sh
set -eu
PORT="${1:-18080}"
python3 tests/mock_server.py "$PORT" &
PID=$!
trap 'kill "$PID" 2>/dev/null || true' EXIT INT TERM

i=0
while ! curl -s -o /dev/null "http://127.0.0.1:$PORT/"; do
    i=$((i + 1))
    if [ "$i" -gt 50 ]; then
        echo "mock server did not start" >&2
        exit 1
    fi
    sleep 0.1
done

./tests/test_ai "http://127.0.0.1:$PORT/v1"
