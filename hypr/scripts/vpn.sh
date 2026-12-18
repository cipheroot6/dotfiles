#!/usr/bin/env bash
set -uo pipefail

MODE="${1:-toggle}" # connect | disconnect | toggle

LOCK_FILE="${XDG_RUNTIME_DIR:-/tmp}/hypr-vpn.lock"
exec 9>"$LOCK_FILE"
flock -n 9 || exit 0

ICON_ON="network-vpn-symbolic"
ICON_OFF="network-wireless-disconnected-symbolic"
ICON_ERR="dialog-error"

send_notif() {
    gdbus call --session \
        --dest org.freedesktop.Notifications \
        --object-path /org/freedesktop/Notifications \
        --method org.freedesktop.Notifications.Notify \
        "Proton VPN" "uint32 0" "$3" "$1" "$2" "[]" "{}" "int32 7000" >/dev/null 2>&1 || true
}

format_details() {
    local status_text="$1"
    local location proto
    location=$(printf '%s\n' "$status_text" | sed -n 's/.*Server:.* in //p' | head -n1)
    proto=$(printf '%s\n' "$status_text" | sed -n 's/.*Protocol: //p' | head -n1)
    if [[ -n "$location" && -n "$proto" ]]; then
        printf '%s (%s)' "$location" "$proto"
    elif [[ -n "$location" ]]; then
        printf '%s' "$location"
    else
        printf '%s' "${proto:-connected}"
    fi
}

is_connected() {
    printf '%s\n' "$1" | grep -qi "^Status: Connected"
}

VPN_STATUS=$(protonvpn status 2>/dev/null || true)

if is_connected "$VPN_STATUS"; then
    [[ "$MODE" == "connect" ]] && exit 0
    DETAILS=$(format_details "$VPN_STATUS")
    protonvpn disconnect >/dev/null 2>&1 || true
    send_notif "Disconnected" "$DETAILS" "$ICON_OFF"
    exit 0
fi

[[ "$MODE" == "disconnect" ]] && exit 0

# On session startup, wait briefly for NetworkManager before connecting
if [[ "$MODE" == "connect" ]] && command -v nm-online >/dev/null 2>&1; then
    nm-online -q -t 10 || true
fi

send_notif "Connecting..." "" "$ICON_ON"

if protonvpn connect >/dev/null 2>&1; then
    STATUS=""
    for _ in $(seq 1 12); do
        STATUS=$(protonvpn status 2>/dev/null || true)
        is_connected "$STATUS" && break
        sleep 1
    done

    # Lower MTU for compatibility with phone hotspots (4G/5G often has MTU 1280-1400)
    ip link set dev proton0 mtu 1280 2>/dev/null || true

    if is_connected "$STATUS"; then
        send_notif "Connected" "$(format_details "$STATUS")" "$ICON_ON"
    else
        send_notif "Connection pending" "VPN interface is still negotiating" "$ICON_ON"
    fi
else
    send_notif "Connection failed" "Failed to connect." "$ICON_ERR"
    exit 1
fi
