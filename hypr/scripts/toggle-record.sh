#!/usr/bin/env bash
# Toggle fullscreen screen recording with gpu-screen-recorder.
# Press again (or click the Waybar indicator) to stop and save to ~/Videos/recordings/.

set -euo pipefail

OUT_DIR="$HOME/Videos/recordings"

notify() {
    gdbus call --session \
        --dest org.freedesktop.Notifications \
        --object-path /org/freedesktop/Notifications \
        --method org.freedesktop.Notifications.Notify \
        "Screen Recorder" "uint32 0" "" "$1" "$2" "[]" "{}" "int32 3000" >/dev/null 2>&1 || true
}

if pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1; then
    pkill -SIGINT -f "^gpu-screen-recorder "
    for _ in {1..15}; do
        pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1 || break
        sleep 0.2
    done
    pkill -SIGRTMIN+8 waybar 2>/dev/null || true
    notify "Recording stopped" "Saved in $OUT_DIR"
    exit 0
fi

MON_NAME=$(python3 -c '
import json, subprocess
mons = json.loads(subprocess.check_output(["hyprctl", "monitors", "-j"]))
m = next((m for m in mons if m.get("focused")), mons[0])
print(m["name"])
')

mkdir -p "$OUT_DIR"
OUT_FILE="$OUT_DIR/Recording-$(date +%Y%m%d-%H%M%S).mp4"

nohup gpu-screen-recorder -w "$MON_NAME" -f 60 -q very_high -a default_output -c mp4 -o "$OUT_FILE" >/dev/null 2>&1 &
rec_pid=$!
sleep 0.2

if kill -0 "$rec_pid" 2>/dev/null; then
    pkill -SIGRTMIN+8 waybar 2>/dev/null || true
    notify "Recording started" ""
else
    pkill -SIGRTMIN+8 waybar 2>/dev/null || true
    notify "Recording failed" "gpu-screen-recorder exited on startup"
    exit 1
fi
