#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
source_port=${TS_SOURCE_PORT:-9140}
viewer_port=${TS_VIEWER_PORT:-9141}
pids=()
shutdown() {
    kill "${pids[@]}" 2>/dev/null || true
    wait || true
}
trap shutdown EXIT
trap 'exit 0' INT TERM
./TickScopeArenaProfile --port "$source_port" &
pids+=("$!")
./TickScopeViewer --connect "$source_port" --port "$viewer_port" &
pids+=("$!")
echo "Open http://localhost:$viewer_port in your browser. Ctrl+C stops both processes."
wait -n
