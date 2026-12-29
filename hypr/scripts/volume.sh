#!/usr/bin/env bash
set -euo pipefail

# Always control the real hardware sink, even when easyeffects_sink is @DEFAULT_SINK@.
resolve_sink() {
    local def
    def="$(pactl get-default-sink 2>/dev/null || true)"
    if [[ "$def" == "easyeffects_sink" ]]; then
        local ee_dev=""
        local ee_cfg="$HOME/.config/easyeffects/db/easyeffectsrc"
        if [[ -f "$ee_cfg" ]]; then
            ee_dev="$(grep -E '^\s*outputDevice\s*=' "$ee_cfg" | head -n1 | sed 's/^[^=]*=\s*//' | tr -d '\r' | xargs || true)"
        fi
        if [[ -n "$ee_dev" ]] && pactl list sinks short 2>/dev/null | awk '{print $2}' | grep -qxF "$ee_dev"; then
            printf '%s\n' "$ee_dev"
            return 0
        fi
        pactl list sinks short 2>/dev/null | awk '$2 != "easyeffects_sink" {print $2; exit}'
        return 0
    fi
    printf '%s\n' "${def:-@DEFAULT_SINK@}"
}

sink="$(resolve_sink)"
[[ -n "$sink" ]] || exit 0

# Keep EasyEffects virtual sink at unity gain and unmuted so it never clips or blocks mute.
if [[ "$(pactl get-default-sink 2>/dev/null || true)" == "easyeffects_sink" ]]; then
    pactl set-sink-volume easyeffects_sink 100% >/dev/null 2>&1 || true
    pactl set-sink-mute easyeffects_sink 0 >/dev/null 2>&1 || true
fi

action="${1:-}"
step="${2:-5}"

case "$action" in
    up)
        cur="$(pactl get-sink-volume "$sink" 2>/dev/null | grep -oP '\d+(?=%)' | head -n1 || echo 0)"
        next=$((cur + step))
        (( next > 100 )) && next=100
        pactl set-sink-volume "$sink" "${next}%"
        ;;
    down)
        cur="$(pactl get-sink-volume "$sink" 2>/dev/null | grep -oP '\d+(?=%)' | head -n1 || echo 0)"
        next=$((cur - step))
        (( next < 0 )) && next=0
        pactl set-sink-volume "$sink" "${next}%"
        ;;
    set)
        pct="${2:-0}"
        pct="${pct%.*}"
        (( pct < 0 )) && pct=0
        (( pct > 100 )) && pct=100
        pactl set-sink-volume "$sink" "${pct}%"
        ;;
    mute)
        pactl set-sink-mute "$sink" toggle
        ;;
    get)
        pct="$(pactl get-sink-volume "$sink" 2>/dev/null | grep -oP '\d+(?=%)' | head -n1 || echo 0)"
        muted="$(pactl get-sink-mute "$sink" 2>/dev/null | awk '{print $2}' || echo no)"
        vol="$(awk -v p="$pct" 'BEGIN { printf "%.2f", p / 100.0 }')"
        if [[ "$muted" == "yes" ]]; then
            printf 'Volume: %s [MUTED]\n' "$vol"
        else
            printf 'Volume: %s\n' "$vol"
        fi
        ;;
    *)
        echo "Usage: $0 {up|down|mute|get} [step]" >&2
        exit 1
        ;;
esac
