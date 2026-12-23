#!/usr/bin/env bash
# Single-instance launcher for the QuickShell lock screen.
set -euo pipefail

LOCK_QML="$HOME/.config/quickshell/lockscreen/shell.qml"
TP_MAIN="dell0a36:00-0488:101a-touchpad"
TP_MOUSE="dell0a36:00-0488:101a-mouse"

if pgrep -f "quickshell.*lockscreen/shell\.qml" >/dev/null 2>&1; then
    exit 0
fi

restore_input() {
    hyprctl eval "hl.config({ cursor = { invisible = false }, device = { { name = \"$TP_MAIN\", enabled = true }, { name = \"$TP_MOUSE\", enabled = true } } })" >/dev/null 2>&1 || true
}
trap restore_input EXIT INT TERM

hyprctl eval "hl.config({ cursor = { invisible = true }, device = { { name = \"$TP_MAIN\", enabled = false }, { name = \"$TP_MOUSE\", enabled = false } } })" >/dev/null 2>&1 || true
QML2_IMPORT_PATH="$HOME/.config/quickshell/dynamic_island" quickshell -p "$LOCK_QML"
