#!/bin/bash

claude_bin=$(which claude-desktop 2>/dev/null || echo "/tmp/.mount_claudeRXnase/usr/lib/node_modules/electron/dist/electron")

if [ ! -f "$claude_bin" ] && [ -f /tmp/.mount_claudeRXnase/usr/lib/node_modules/electron/dist/electron ]; then
    claude_bin="/tmp/.mount_claudeRXnase/usr/lib/node_modules/electron/dist/electron"
fi

if [ ! -f "$claude_bin" ]; then
    claude_bin=$(find /home/cipheroot -name "Claude*.AppImage" -type f 2>/dev/null | head -1)
fi

if [ -z "$claude_bin" ] || [ ! -f "$claude_bin" ]; then
    echo "Claude Desktop binary not found. Please update the script."
    exit 1
fi

"$claude_bin" "$@" &
claude_pid=$!

wait $claude_pid 2>/dev/null

pkill -9 -f "claude-desktop" 2>/dev/null
pkill -9 -f "/tmp/.mount_claude" 2>/dev/null
pkill -9 -f "Claude" 2>/dev/null
