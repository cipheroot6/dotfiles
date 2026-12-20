#!/usr/bin/env bash
# Preview all 6 privacy indicators on the quickbar right vertical rail for 10 seconds.
# Usage: ./test-privacy.sh [clear]

QS_CONFIG="$HOME/.config/quickshell/quickbar/shell.qml"

if [ "${1:-}" = "clear" ]; then
    quickshell -p "$QS_CONFIG" ipc call privacy clear
    echo "Cleared privacy indicator preview."
else
    quickshell -p "$QS_CONFIG" ipc call privacy preview
    echo "Showing all 6 privacy indicators for 10s (run '$0 clear' to stop early)."
fi
