#!/usr/bin/env bash
set -euo pipefail

# Usage: unlock.sh <vid:pid> <once|always>
# Reads sudo password from stdin (your user password for sudo).

VIDPID="${1:-}"
MODE="${2:-once}"
IFS= read -r PW

if [ -z "$VIDPID" ] || [ -z "$PW" ]; then
    echo "Missing device ID or password" >&2
    exit 1
fi

printf '%s\n' "$PW" | sudo -S -k -p "" bash -c '
set -euo pipefail
VIDPID="$1"
MODE="$2"

IDS=$(usbguard list-devices | awk -v vp="$VIDPID" '\''$2 == "block" && index($0, "id " vp) > 0 { gsub(":", "", $1); print $1 }'\'')

if [ -z "$IDS" ]; then
    IDS=$(usbguard list-devices | awk '\''$2 == "block" { gsub(":", "", $1); print $1 }'\'' | tail -n 1)
fi

if [ -z "$IDS" ]; then
    echo "No blocked USB device found" >&2
    exit 3
fi

for id in $IDS; do
    if [ "$MODE" = "always" ]; then
        usbguard allow-device -p "$id"
    else
        usbguard allow-device "$id"
    fi
done
' _ "$VIDPID" "$MODE"
