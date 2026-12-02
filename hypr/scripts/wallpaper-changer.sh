#!/usr/bin/env bash
set -euo pipefail

SHELL_PATH="$HOME/.config/quickshell/wallpaper_changer/shell.qml"

if qs ipc -p "$SHELL_PATH" call wallpaper toggle >/dev/null 2>&1; then
    exit 0
fi

WALLPAPER_OPEN_ON_START=1 nohup quickshell -p "$SHELL_PATH" >/dev/null 2>&1 &
