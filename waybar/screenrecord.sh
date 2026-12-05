#!/usr/bin/env bash
if pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1; then
    echo '{"text": "󰑋 REC", "tooltip": "Recording screen (click or SUPER+CTRL+Print to stop)", "class": "active"}'
else
    echo '{"text": "", "class": "inactive"}'
fi
