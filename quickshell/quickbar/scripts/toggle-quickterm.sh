#!/usr/bin/env bash
# Toggle a persistent interactive Ghostty scratchpad terminal WITHOUT switching workspaces
# (uses follow = false so Hyprland never opens special:quickterm or triggers hyprimate's ws animation).
set -euo pipefail

CLASS="com.quickbar.term"

state=$(hyprctl clients -j | python3 -c "
import json, sys
cls = sys.argv[1]
for c in json.load(sys.stdin):
    if c.get('class') == cls:
        ws = c.get('workspace') or {}
        print(c.get('address',''), ws.get('name',''), ws.get('id',''))
        break
" "$CLASS")

if [ -z "$state" ]; then
    ghostty --class="$CLASS" --title="Quick Terminal" >/dev/null 2>&1 &
    exit 0
fi

read -r addr ws_name ws_id <<< "$state"
active_ws=$(hyprctl activeworkspace -j | python3 -c "import json,sys; print(json.load(sys.stdin).get('id',''))")

if [ "$ws_name" = "special:quickterm" ]; then
    # Bring onto the active workspace without switching workspaces
    hyprctl "dispatch hl.dsp.window.move({ workspace = $active_ws, follow = false, window = \"address:$addr\" })" >/dev/null 2>&1 || true
    hyprctl "dispatch hl.dsp.focus({ window = \"address:$addr\" })" >/dev/null 2>&1 || true
elif [ "$ws_id" = "$active_ws" ]; then
    # Hide silently in special:quickterm without following it
    hyprctl "dispatch hl.dsp.window.move({ workspace = \"special:quickterm\", follow = false, window = \"address:$addr\" })" >/dev/null 2>&1 || true
else
    # Pull from another normal workspace onto the active one
    hyprctl "dispatch hl.dsp.window.move({ workspace = $active_ws, follow = false, window = \"address:$addr\" })" >/dev/null 2>&1 || true
    hyprctl "dispatch hl.dsp.focus({ window = \"address:$addr\" })" >/dev/null 2>&1 || true
fi
