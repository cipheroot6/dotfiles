#!/bin/bash
pkill -f "FocusTime" 2>/dev/null
sleep 0.5
quickshell -p "$HOME/.config/quickshell/focustime/shell.qml" &
sleep 1
ADDR=$(hyprctl clients -j | python3 -c 'import json,sys; print(next((c["address"] for c in json.load(sys.stdin) if c.get("title") == "FocusTime"), ""))' 2>/dev/null)
if [ -n "$ADDR" ]; then
    hyprctl dispatch togglefloating address:$ADDR
    hyprctl dispatch resizewindowpixel exact 900 720,address:$ADDR
    hyprctl dispatch movewindowpixel exact 510 180,address:$ADDR
fi
