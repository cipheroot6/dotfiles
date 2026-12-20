#!/usr/bin/env bash

# Query battery percentage for a Bluetooth MAC address
get_bluetooth_battery() {
    local mac="$1"
    local pct=""

    # 1. Try bluetoothctl info
    local info
    info=$(bluetoothctl info "$mac" 2>/dev/null)
    if [[ -n "$info" ]]; then
        pct=$(echo "$info" | grep -i "Battery Percentage" | grep -oE '\([0-9]+\)|[0-9]+%' | tr -d '()% ' | head -n1)
        if [[ -n "$pct" && "$pct" =~ ^[0-9]+$ ]]; then
            echo "$pct"
            return 0
        fi
    fi

    # 2. Try busctl on BlueZ system bus
    local mac_formatted="${mac//:/_}"
    local bus_pct
    bus_pct=$(busctl get-property org.bluez "/org/bluez/hci0/dev_${mac_formatted}" org.bluez.Battery1 Percentage 2>/dev/null | awk '{print $2}')
    if [[ -n "$bus_pct" && "$bus_pct" =~ ^[0-9]+$ ]]; then
        echo "$bus_pct"
        return 0
    fi

    # 3. Try UPower device lookup
    if command -v upower &>/dev/null; then
        local up_dev
        up_dev=$(upower -e 2>/dev/null | grep -i "${mac_formatted}" | head -n1)
        if [[ -n "$up_dev" ]]; then
            pct=$(upower -i "$up_dev" 2>/dev/null | awk -F: '/percentage/ {gsub(/[^0-9.]/, "", $2); printf "%.0f", $2; exit}')
            if [[ -n "$pct" && "$pct" =~ ^[0-9]+$ ]]; then
                echo "$pct"
                return 0
            fi
        fi
    fi

    return 1
}

emit_json() {
    python3 -c '
import json, sys
text, tooltip, cls = sys.argv[1], sys.argv[2], sys.argv[3]
pct = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] != "" else None
obj = {"text": text, "tooltip": tooltip, "class": cls}
if pct is not None:
    obj["percentage"] = int(pct)
print(json.dumps(obj, ensure_ascii=False))
' "$@"
}

ACTION="${1:-status}"

if [[ "$ACTION" == "--disconnect" ]]; then
    connected=$(bluetoothctl devices Connected 2>/dev/null | head -n1)
    if [[ -n "$connected" ]]; then
        mac=$(echo "$connected" | awk '{print $2}')
        bluetoothctl disconnect "$mac" >/dev/null 2>&1
        notify-send -u low "Bluetooth" "Disconnected $mac" 2>/dev/null || true
    fi
    exit 0
fi

connected_devs=$(bluetoothctl devices Connected 2>/dev/null)

if [[ -z "$connected_devs" ]]; then
    emit_json "" "No Bluetooth device connected" "disconnected"
    exit 0
fi

target_name=""
target_pct=""
tooltip_lines=()

while IFS= read -r line; do
    [[ -z "$line" ]] && continue
    mac=$(echo "$line" | awk '{print $2}')
    name=$(echo "$line" | cut -d' ' -f3-)
    pct=$(get_bluetooth_battery "$mac" || true)

    if [[ -n "$pct" && "$pct" =~ ^[0-9]+$ ]]; then
        tooltip_lines+=("<b>${name}</b>: ${pct}%")
        if [[ -z "$target_pct" ]]; then
            target_name="$name"
            target_pct="$pct"
        fi
    else
        tooltip_lines+=("<b>${name}</b>: Connected (battery not reported)")
        if [[ -z "$target_name" ]]; then
            target_name="$name"
        fi
    fi
done <<< "$connected_devs"

if [[ -z "$target_name" ]]; then
    emit_json "" "No Bluetooth device connected" "disconnected"
    exit 0
fi

icon="󰥰"
tooltip_body=$(printf "%s\n" "${tooltip_lines[@]}")
tooltip="${tooltip_body}"$'\n'"Right-click: Disconnect"

if [[ -n "$target_pct" ]]; then
    if (( target_pct <= 15 )); then
        cls="critical"
    elif (( target_pct <= 20 )); then
        cls="warning"
    else
        cls="normal"
    fi
    emit_json "$icon $target_pct%" "$tooltip" "$cls" "$target_pct"
else
    emit_json "$icon" "$tooltip" "normal"
fi
