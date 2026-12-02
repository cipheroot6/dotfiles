#!/bin/bash

get_focus_win() {
    hyprctl clients -j | python3 -c 'import json,sys; print(next((c["address"] for c in json.load(sys.stdin) if c.get("title") == "FocusTime"), ""))' 2>/dev/null
}

# Check if FocusTime is running
FOCUS_WIN=$(get_focus_win)

if [ -n "$FOCUS_WIN" ] && [ "$FOCUS_WIN" != "null" ]; then
    # Window exists - close it
    kill $(pgrep -f "quickshell.*focustime") 2>/dev/null
else
    # Start FocusTime
    quickshell -p "$HOME/.config/quickshell/focustime/shell.qml" &
    sleep 0.5
    
    # Wait for window to appear and resize
    for i in {1..10}; do
        FOCUS_WIN=$(get_focus_win)
        if [ -n "$FOCUS_WIN" ] && [ "$FOCUS_WIN" != "null" ]; then
            sleep 0.3
            hyprctl dispatch togglefloating address:$FOCUS_WIN
            hyprctl dispatch resizewindowpixel exact 900 720,address:$FOCUS_WIN
            hyprctl dispatch movewindowpixel exact 510 180,address:$FOCUS_WIN
            break
        fi
        sleep 0.2
    done
fi
