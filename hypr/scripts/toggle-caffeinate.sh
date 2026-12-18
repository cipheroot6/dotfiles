#!/usr/bin/env bash
# Toggle caffeinate mode: disable lock & sleep while keeping default screen-off timeout.

CAFFEINATE_CONF="$HOME/.config/hypr/hypridle-caffeinate.conf"

notify() {
    gdbus call --session \
        --dest org.freedesktop.Notifications \
        --object-path /org/freedesktop/Notifications \
        --method org.freedesktop.Notifications.Notify \
        "Caffeinate" "uint32 0" "" "$1" "$2" "[]" "{}" "int32 3000" >/dev/null 2>&1 || true
}

stop_hypridle() {
    pkill -x hypridle 2>/dev/null || true
    for _ in {1..10}; do
        pgrep -x hypridle >/dev/null 2>&1 || return 0
        sleep 0.1
    done
}

if pgrep -f "hypridle -c .*hypridle-caffeinate\.conf" >/dev/null 2>&1; then
    stop_hypridle
    nohup hypridle </dev/null >/dev/null 2>&1 &
    notify "Decaffeinated" ""
else
    stop_hypridle
    nohup hypridle -c "$CAFFEINATE_CONF" </dev/null >/dev/null 2>&1 &
    notify "Caffeinated" ""
fi
