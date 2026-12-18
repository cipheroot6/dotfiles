#!/usr/bin/env bash
# Kill all Antigravity processes completely (excluding this script itself).

list_pids() {
    pgrep -i -x "antigravity|antigravity-ide" 2>/dev/null | grep -vxE "$$|$PPID" || true
}

pids=$(list_pids)
if [[ -n "$pids" ]]; then
    kill -9 $pids 2>/dev/null || true
    sleep 0.1
fi

remaining=$(list_pids | wc -l)
if (( remaining == 0 )); then
    echo "All antigravity processes terminated."
else
    echo "Warning: $remaining antigravity process(es) may still be running."
    ps -fp $(list_pids)
fi
