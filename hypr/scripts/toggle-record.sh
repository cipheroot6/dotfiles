#!/usr/bin/env bash
# Toggle screen recording via unified Quickshell capture overlay + gpu-screen-recorder.
# If already recording, stops and triggers the interactive post-recording notification.

set -euo pipefail

RECORD_SH="$HOME/.config/quickshell/screenshot/record.sh"
OVERLAY_QML="$HOME/.config/quickshell/screenshot/shell.qml"

if pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1; then
    exec "$RECORD_SH" stop
fi

# Toggle off if overlay is already open
if pgrep -f "quickshell -p $OVERLAY_QML" >/dev/null 2>&1; then
    pkill -f "quickshell -p $OVERLAY_QML" || true
    exit 0
fi

LYNE_CAPTURE_TYPE="${LYNE_CAPTURE_TYPE:-record}" exec quickshell -p "$OVERLAY_QML" >/dev/null 2>&1 &
