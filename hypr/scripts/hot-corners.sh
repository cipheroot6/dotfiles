#!/usr/bin/env bash

# Single-instance guard so reloads/re-launches do not stack polling loops
LOCK_FILE="${XDG_RUNTIME_DIR:-/tmp}/hypr-hot-corners.lock"
exec 9>"$LOCK_FILE"
flock -n 9 || exit 0

MARGIN=10
COOLDOWN=1
REFRESH_TICKS=20

prev_corner=""
last_trigger=0
tick=0
MON_BOUNDS=()

refresh_monitors() {
    mapfile -t MON_BOUNDS < <(python3 -c '
import json, subprocess
mons = json.loads(subprocess.check_output(["hyprctl", "monitors", "-j"]))
for m in mons:
    if m.get("disabled"):
        continue
    scale = m.get("scale") or 1
    w = int(m["width"] / scale)
    h = int(m["height"] / scale)
    if m.get("transform", 0) % 2 == 1:
        w, h = h, w
    print(int(m["x"]), int(m["y"]), w, h)
' 2>/dev/null)
}

refresh_monitors

while true; do
    if pgrep -f "quickshell.*lockscreen/shell\.qml" >/dev/null 2>&1 || pgrep -x hyprlock >/dev/null 2>&1; then
        prev_corner=""
        sleep 0.5
        continue
    fi

    if (( tick % REFRESH_TICKS == 0 )) || (( ${#MON_BOUNDS[@]} == 0 )); then
        refresh_monitors
    fi
    ((tick++))

    IFS=', ' read -r cx cy <<< "$(hyprctl cursorpos 2>/dev/null)"
    [[ -z "$cx" || -z "$cy" ]] && { sleep 0.1; continue; }

    mx=0 my=0 mw=0 mh=0
    for box in "${MON_BOUNDS[@]}"; do
        read -r bx by bw bh <<< "$box"
        if (( cx >= bx && cx < bx + bw && cy >= by && cy < by + bh )); then
            mx=$bx my=$by mw=$bw mh=$bh
            break
        fi
    done
    (( mw == 0 || mh == 0 )) && { sleep 0.1; continue; }

    lx=$(( cx - mx ))
    ly=$(( cy - my ))
    printf -v now '%(%s)T' -1
    corner=""

    if   (( lx <= MARGIN      && ly <= MARGIN      )); then corner="top-left"
    elif (( lx >= mw - MARGIN && ly <= MARGIN      )); then corner="top-right"
    elif (( lx <= MARGIN      && ly >= mh - MARGIN )); then corner="bottom-left"
    elif (( lx >= mw - MARGIN && ly >= mh - MARGIN )); then corner="bottom-right"
    fi

    if [[ -n "$corner" ]] && { [[ "$corner" != "$prev_corner" ]] || (( now - last_trigger >= COOLDOWN )); }; then
        case "$corner" in
            top-left)     hyprctl dispatch 'hl.dsp.focus({ workspace = 1 })' 2>/dev/null ;;
            top-right)    hyprctl dispatch 'hl.dsp.exec_cmd("geom=$(slurp) && grim -g \"$geom\" - | wl-copy")' 2>/dev/null ;;
            bottom-left)  hyprctl dispatch 'hl.dsp.exec_cmd("ghostty")' 2>/dev/null ;;
            bottom-right) hyprctl dispatch 'hl.dsp.exec_cmd("$HOME/.local/bin/claude-sandboxed")' 2>/dev/null ;;
        esac
        hyprctl dispatch "hl.dsp.cursor.move({ x = $(( mx + mw / 2 )), y = $(( my + mh / 2 )) })" 2>/dev/null
        last_trigger=$now
    fi

    prev_corner="$corner"
    sleep 0.1
done
