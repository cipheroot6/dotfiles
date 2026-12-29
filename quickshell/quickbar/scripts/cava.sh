#!/usr/bin/env bash
# Zero-fork cava bar formatter for quickbar (started/stopped by QML MPRIS state)

glyphs=(▁ ▂ ▃ ▄ ▅ ▆ ▇ █)
prev=""

cava -p <(cat <<'CAVAEOF'
[general]
bars = 12
framerate = 60
sensitivity = 280

[smoothing]
monstercat = 0
gravity = 120
noise_reduction = 0.20

[output]
method = raw
raw_target = /dev/stdout
data_format = ascii
ascii_max_range = 7
CAVAEOF
) | while IFS=';' read -ra vals; do
    bars=""
    for v in "${vals[@]}"; do
        [[ -z "$v" ]] && continue
        idx=$((v))
        (( idx < 0 )) && idx=0
        (( idx > 7 )) && idx=7
        bars+="${glyphs[idx]} "
    done
    [[ -z "$bars" || "$bars" == "$prev" ]] && continue
    prev="$bars"
    printf '%s\n' "${bars% }"
done
