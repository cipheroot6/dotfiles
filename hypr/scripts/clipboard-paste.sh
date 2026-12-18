#!/bin/bash
wl-copy "$@"
(
    sleep 0.15
    hyprctl dispatch 'hl.dsp.send_shortcut({ mods = "SHIFT", key = "Insert" })' >/dev/null 2>&1
) &
