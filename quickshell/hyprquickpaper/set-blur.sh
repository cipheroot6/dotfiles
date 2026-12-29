#!/usr/bin/env bash
# set-blur.sh <config-dir> <blur-0-to-100>
# Writes "wallpaper_blur" (clamped integer 0..100) to <config-dir>/config.json.
set -e

CONFIG_DIR="${1:-.}"
RAW_BLUR="${2:-0}"

if ! [[ "$RAW_BLUR" =~ ^-?[0-9]+$ ]]; then
    echo "Error: blur value must be an integer (got '$RAW_BLUR')" >&2
    exit 1
fi

BLUR="$RAW_BLUR"
(( BLUR < 0 )) && BLUR=0
(( BLUR > 100 )) && BLUR=100

CONFIG="$CONFIG_DIR/config.json"
if [ ! -f "$CONFIG" ]; then
    echo "Error: $CONFIG not found" >&2
    exit 1
fi

tmp=$(mktemp)
if jq --argjson b "$BLUR" '.wallpaper_blur = $b' "$CONFIG" > "$tmp"; then
    chmod --reference="$CONFIG" "$tmp" 2>/dev/null || true
    mv "$tmp" "$CONFIG"
else
    rm -f "$tmp"
    echo "Error: failed to update config.json" >&2
    exit 1
fi
