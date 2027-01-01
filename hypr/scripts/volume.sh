#!/usr/bin/env bash
set -euo pipefail

# Always control the real hardware sink, even when easyeffects_sink is @DEFAULT_SINK@.
resolve_sink() {
    local def
    def="$(pactl get-default-sink 2>/dev/null || true)"
    if [[ "$def" == "easyeffects_sink" ]]; then
        local sinks
        sinks="$(pactl list sinks short 2>/dev/null | awk '{print $2}' || true)"

        # 1. Ground truth: whichever sink EasyEffects is actually linked to right now
        if command -v pw-link >/dev/null 2>&1; then
            local linked
            linked="$(pw-link -l 2>/dev/null | awk '
                /^ee_soe_output_level:output_(FL|FR|MONO)$/ { inside=1; next }
                /^[^[:space:]]/ { inside=0 }
                inside && /\|->/ {
                    sub(/^.*\|->[[:space:]]*/, "")
                    sub(/:playback_.*$/, "")
                    if ($0 != "" && $0 != "easyeffects_sink") { print; exit }
                }
            ' || true)"
            if [[ -n "$linked" ]] && printf '%s\n' "$sinks" | grep -qxF "$linked"; then
                printf '%s\n' "$linked"
                return 0
            fi
        fi

        # 2. Only trust outputDevice from easyeffectsrc when useDefaultOutputDevice=false
        local ee_cfg="$HOME/.config/easyeffects/db/easyeffectsrc"
        if [[ -f "$ee_cfg" ]]; then
            local use_def ee_dev
            use_def="$(grep -E '^\s*useDefaultOutputDevice\s*=' "$ee_cfg" | head -n1 | sed 's/^[^=]*=\s*//' | tr -d '\r' | xargs | tr '[:upper:]' '[:lower:]' || true)"
            if [[ "$use_def" == "false" ]]; then
                ee_dev="$(grep -E '^\s*outputDevice\s*=' "$ee_cfg" | head -n1 | sed 's/^[^=]*=\s*//' | tr -d '\r' | xargs || true)"
                if [[ -n "$ee_dev" ]] && printf '%s\n' "$sinks" | grep -qxF "$ee_dev"; then
                    printf '%s\n' "$ee_dev"
                    return 0
                fi
            fi
        fi

        # 3. Prefer connected Bluetooth output (matches WirePlumber priority rule)
        local bt_sink
        bt_sink="$(printf '%s\n' "$sinks" | grep '^bluez_output\.' | head -n1 || true)"
        if [[ -n "$bt_sink" ]]; then
            printf '%s\n' "$bt_sink"
            return 0
        fi

        # 4. Fallback to first non-easyeffects sink
        printf '%s\n' "$sinks" | awk '$1 != "" && $1 != "easyeffects_sink" {print $1; exit}'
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
