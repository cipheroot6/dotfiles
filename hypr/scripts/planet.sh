#!/usr/bin/env bash
set -euo pipefail

AUTOSTART="$HOME/.config/hypr/autostart.lua"
WALL_CHANGER="$HOME/.config/quickshell/wallpaper_changer/shell.qml"

is_running() {
    qs list -c nms-sky 2>/dev/null | grep -q '^Instance'
}

set_autostart() {
    local mode="$1"
    [[ -f "$AUTOSTART" ]] || return 0

    python3 - "$AUTOSTART" "$mode" <<'PY'
import pathlib, sys

path = pathlib.Path(sys.argv[1])
mode = sys.argv[2]
lines = path.read_text().splitlines()

nms_line = '    hl.exec_cmd("qs -c nms-sky")'
wall_line = '    hl.exec_cmd(\'quickshell -p "$HOME/.config/quickshell/wallpaper_changer/shell.qml"\')'

out = []
has_nms = False
for line in lines:
    stripped = line.strip()
    if 'qs -c nms-sky' in stripped:
        has_nms = True
        out.append(nms_line if mode == "on" else f"    -- {nms_line.strip()}")
    elif 'wallpaper_changer/shell.qml' in stripped:
        out.append(f"    -- {wall_line.strip()}" if mode == "on" else wall_line)
    else:
        out.append(line)

if mode == "on" and not has_nms:
    out.append(nms_line)

path.write_text("\n".join(out) + "\n")
PY
}

turn_on() {
    pkill -f "[q]uickshell/wallpaper_changer/shell.qml" 2>/dev/null || true
    set_autostart on
    if is_running; then
        echo "nms-sky is already running (autostart enabled)."
    else
        qs -c nms-sky --daemonize </dev/null >/dev/null 2>&1
        echo "nms-sky started and enabled in autostart."
    fi
}

turn_off() {
    qs kill -c nms-sky >/dev/null 2>&1 || true
    set_autostart off
    if ! pgrep -f "[q]uickshell/wallpaper_changer/shell.qml" >/dev/null 2>&1 && [[ -f "$WALL_CHANGER" ]]; then
        nohup quickshell -p "$WALL_CHANGER" </dev/null >/dev/null 2>&1 &
    fi
    echo "nms-sky stopped, removed from autostart, and wallpaper_changer restored."
}

case "${1:-toggle}" in
    on) turn_on ;;
    off) turn_off ;;
    toggle)
        if is_running; then turn_off; else turn_on; fi
        ;;
    status)
        if is_running; then echo "nms-sky: running"; else echo "nms-sky: stopped"; fi
        if grep -qE '^\s*hl\.exec_cmd\("qs -c nms-sky"\)' "$AUTOSTART" 2>/dev/null; then
            echo "autostart: enabled"
        else
            echo "autostart: disabled"
        fi
        ;;
    *)
        echo "Usage: planet [on|off|toggle|status]" >&2
        exit 1
        ;;
esac
