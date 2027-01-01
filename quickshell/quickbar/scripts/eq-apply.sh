#!/usr/bin/env bash
set -euo pipefail

PRESET_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/easyeffects/output"
STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/quickbar"
STATE_FILE="$STATE_DIR/eq_state.json"

mkdir -p "$PRESET_DIR" "$STATE_DIR"

write_preset_json() {
    local name="$1"
    shift
    python3 - "$PRESET_DIR/${name}.json" "$@" <<'PY'
import json, sys

out_path = sys.argv[1]
freqs = [31.25, 62.5, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0]
gains = [max(-12.0, min(12.0, float(x))) for x in sys.argv[2:12]]

def make_band(i, freq, gain):
    return {
        "frequency": freq,
        "gain": gain,
        "mode": "RLC (BT)",
        "mute": False,
        "q": 1.41,
        "slope": "x1",
        "solo": False,
        "type": "Bell",
        "width": 4.0,
    }

bands = {f"band{i}": make_band(i, freqs[i], gains[i]) for i in range(10)}

preset = {
    "output": {
        "blocklist": [],
        "equalizer#0": {
            "balance": 0.0,
            "bypass": False,
            "input-gain": 0.0,
            "left": bands,
            "mode": "IIR",
            "num-bands": 10,
            "output-gain": 0.0,
            "pitch-left": 0.0,
            "pitch-right": 0.0,
            "right": bands,
            "split-channels": False,
        },
        "plugins_order": ["equalizer#0"],
    }
}

with open(out_path, "w") as f:
    json.dump(preset, f, indent=4)
    f.write("\n")
PY
}

ensure_easyeffects() {
    if ! pactl list short sinks 2>/dev/null | grep -q 'easyeffects_sink'; then
        if ! pgrep -x easyeffects >/dev/null 2>&1; then
            setsid -f easyeffects --service-mode --hide-window </dev/null >/tmp/easyeffects.log 2>&1
        fi
        for _ in $(seq 1 40); do
            if pactl list short sinks 2>/dev/null | grep -q 'easyeffects_sink'; then
                easyeffects --hide-window >/dev/null 2>&1 || true
                break
            fi
            sleep 0.15
        done
    fi
    if pactl list short sinks 2>/dev/null | grep -q 'easyeffects_sink'; then
        pactl set-default-sink easyeffects_sink >/dev/null 2>&1 || true
        pactl list sink-inputs 2>/dev/null | awk '
            /^Sink Input #/ { sid=substr($3, 2); is_ee=0 }
            /application\.(name|id) =/ && tolower($0) ~ /easy ?effects/ { is_ee=1 }
            /^$/ { if (sid != "" && !is_ee) print sid; sid="" }
            END { if (sid != "" && !is_ee) print sid }
        ' | while read -r sid; do
            [ -n "$sid" ] && pactl move-sink-input "$sid" easyeffects_sink >/dev/null 2>&1 || true
        done
    fi
    return 0
}

get_hw_sink() {
    # Prefer connected Bluetooth sink, else first real non-easyeffects sink
    pactl list short sinks 2>/dev/null | awk '$2 !~ /easyeffects/ && $2 ~ /bluez/ {print $2; found=1; exit} END{if(!found) exit 1}' && return 0
    pactl list short sinks 2>/dev/null | awk '$2 !~ /easyeffects/ {print $2; exit}'
}

print_device() {
    local hw desc icon
    hw=$(get_hw_sink || true)
    if [ -z "$hw" ]; then
        printf '󰓃\nSpeaker\n'
        return 0
    fi
    desc=$(pactl list sinks 2>/dev/null | awk -v s="$hw" '$1=="Name:" && $2==s{f=1; next} f && /^\s*Description:/{sub(/^\s*Description:\s*/, ""); print; exit}')
    icon='󰓃'
    case "$hw" in
        *bluez*) icon='󰂯' ;;
        *headset*|*headphone*) icon='󰋋' ;;
    esac
    printf '%s\n%s\n' "$icon" "${desc:-$hw}"
}

save_state() {
    local preset="${11:-Custom}"
    python3 -c '
import json, sys
bands = [max(-12, min(12, int(round(float(x))))) for x in sys.argv[1:11]]
preset = sys.argv[11]
with open(sys.argv[12], "w") as f:
    json.dump({"bands": bands, "preset": preset}, f)
    f.write("\n")
' "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}" "$preset" "$STATE_FILE"
}

init_presets() {
    write_preset_json "Flat"    0  0  0  0  0  0  0  0  0  0
    write_preset_json "Bass"    5  7  5  2  1  0  0  0  1  2
    write_preset_json "Treble" -2 -1  0  1  2  3  4  5  6  6
    write_preset_json "Vocal"  -2 -1  1  3  5  5  4  2  1  0
    write_preset_json "Pop"     2  4  2  0  1  2  4  2  1  2
    write_preset_json "Rock"    5  4  2 -1 -2 -1  2  4  5  6
    write_preset_json "Jazz"    3  3  1  1  1  1  2  1  2  3
    write_preset_json "Classic" 0  1  2  2  2  2  1  2  3  4
}

cmd="${1:-init}"
shift || true

case "$cmd" in
    device)
        print_device
        ;;

    init)
        init_presets
        ensure_easyeffects
        ;;

    apply)
        [ "$#" -ge 10 ] || { echo "Usage: $0 apply b1..b10 [preset]" >&2; exit 1; }
        preset="${11:-Custom}"
        save_state "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}" "$preset"
        if [ "$preset" = "Custom" ]; then
            write_preset_json "QuickbarCustom" "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}"
            load_name="QuickbarCustom"
        else
            if [ ! -f "$PRESET_DIR/${preset}.json" ]; then
                write_preset_json "$preset" "$1" "$2" "$3" "$4" "$5" "$6" "$7" "$8" "$9" "${10}"
            fi
            load_name="$preset"
        fi
        ensure_easyeffects
        easyeffects --hide-window -b 2 >/dev/null 2>&1 || true
        easyeffects --hide-window -l "$load_name" >/dev/null 2>&1 || true
        ;;
esac
