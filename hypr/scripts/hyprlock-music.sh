#!/usr/bin/env bash
# Helper for hyprlock music widget (album art, card visibility, metadata, volume)

set -euo pipefail

CACHE_DIR="$HOME/.cache/hyprlock"
FALLBACK_SVG="$CACHE_DIR/music-fallback.svg"
FALLBACK_PNG="$CACHE_DIR/music-fallback.png"
EMPTY_SVG="$CACHE_DIR/empty.svg"
EMPTY_PNG="$CACHE_DIR/empty.png"
CARD_SVG="$CACHE_DIR/music-card.svg"
CARD_PNG="$CACHE_DIR/music-card.png"
mkdir -p "$CACHE_DIR"

# Prefer a Playing player; fall back to the first Paused player.
pick_player() {
    local playing paused
    playing=$(playerctl -a -f '{{playerName}} {{status}}' status 2>/dev/null | awk '$2=="Playing"{print $1; exit}' || true)
    if [[ -n "$playing" ]]; then
        printf '%s' "$playing"
        return 0
    fi
    paused=$(playerctl -a -f '{{playerName}} {{status}}' status 2>/dev/null | awk '$2=="Paused"{print $1; exit}' || true)
    if [[ -n "$paused" ]]; then
        printf '%s' "$paused"
        return 0
    fi
    return 1
}

ensure_empty() {
    if [[ ! -f "$EMPTY_PNG" ]]; then
        printf '<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1"/>\n' > "$EMPTY_SVG"
        rsvg-convert -o "$EMPTY_PNG" "$EMPTY_SVG" 2>/dev/null || true
    fi
    echo "$EMPTY_PNG"
}

ensure_card() {
    if [[ ! -f "$CARD_PNG" ]]; then
        cat > "$CARD_SVG" << 'EOF'
<svg xmlns="http://www.w3.org/2000/svg" width="380" height="132" viewBox="0 0 380 132">
  <rect x="1" y="1" width="378" height="130" rx="22" ry="22"
        fill="#11111b" fill-opacity="0.85"
        stroke="#cba6f7" stroke-opacity="0.75" stroke-width="2"/>
</svg>
EOF
        rsvg-convert -o "$CARD_PNG" "$CARD_SVG" 2>/dev/null || true
    fi
    echo "$CARD_PNG"
}

ensure_fallback() {
    if [[ ! -f "$FALLBACK_PNG" ]]; then
        cat > "$FALLBACK_SVG" << 'EOF'
<svg xmlns="http://www.w3.org/2000/svg" width="80" height="80" viewBox="0 0 80 80">
  <rect width="80" height="80" rx="12" fill="#313244"/>
  <path d="M50 22v26.2a7.5 7.5 0 1 1-4-6.6V29l-14 3.5v20.7a7.5 7.5 0 1 1-4-6.6V26.5L50 22z" fill="#cba6f7"/>
</svg>
EOF
        rsvg-convert -o "$FALLBACK_PNG" "$FALLBACK_SVG" 2>/dev/null || true
    fi
    echo "$FALLBACK_PNG"
}

pango_escape() {
    local s="$1"
    s="${s//&/&amp;}"
    s="${s//</&lt;}"
    s="${s//>/&gt;}"
    printf '%s' "$s"
}

truncate_str() {
    local s="$1"
    local max="$2"
    if (( ${#s} > max )); then
        printf '%s…' "${s:0:$((max - 1))}"
    else
        printf '%s' "$s"
    fi
}

cmd="${1:-title}"
player=$(pick_player || true)

if [[ -z "$player" ]]; then
    case "$cmd" in
        card|art) ensure_empty ;;
        *) echo "" ;;
    esac
    exit 0
fi

case "$cmd" in
    card)
        ensure_card
        ;;

    art)
        art_url=$(playerctl -p "$player" metadata --format '{{mpris:artUrl}}' 2>/dev/null || true)
        if [[ -z "$art_url" ]]; then
            ensure_fallback
            exit 0
        fi

        if [[ "$art_url" == file://* ]]; then
            local_path=$(python3 -c 'import sys, urllib.parse; print(urllib.parse.unquote(sys.argv[1].removeprefix("file://")))' "$art_url" 2>/dev/null || printf '%s' "${art_url#file://}")
            if [[ -f "$local_path" ]]; then
                echo "$local_path"
            else
                ensure_fallback
            fi
        elif [[ "$art_url" == http://* || "$art_url" == https://* ]]; then
            hash=$(printf '%s' "$art_url" | sha256sum | cut -d' ' -f1)
            tmp="$CACHE_DIR/art-${hash}.tmp"
            out=""
            for ext in jpg png webp; do
                if [[ -s "$CACHE_DIR/art-${hash}.${ext}" ]]; then
                    out="$CACHE_DIR/art-${hash}.${ext}"
                    break
                fi
            done
            if [[ -z "$out" ]]; then
                if curl -fsSL --max-time 5 -o "$tmp" "$art_url" 2>/dev/null; then
                    mime=$(file -b --mime-type "$tmp" 2>/dev/null || true)
                    case "$mime" in
                        image/png) ext="png" ;;
                        image/webp) ext="webp" ;;
                        *) ext="jpg" ;;
                    esac
                    out="$CACHE_DIR/art-${hash}.${ext}"
                    mv -f "$tmp" "$out"
                else
                    rm -f "$tmp"
                fi
            fi
            if [[ -s "$out" ]]; then
                echo "$out"
            else
                ensure_fallback
            fi
        else
            ensure_fallback
        fi
        ;;

    title)
        title=$(playerctl -p "$player" metadata --format '{{title}}' 2>/dev/null || true)
        if [[ -z "$title" ]]; then
            echo ""
        else
            pango_escape "$(truncate_str "$title" 17)"
        fi
        ;;

    artist)
        artist=$(playerctl -p "$player" metadata --format '{{artist}}' 2>/dev/null || true)
        if [[ -z "$artist" ]]; then
            echo ""
        else
            pango_escape "$(truncate_str "$artist" 22)"
        fi
        ;;

    prev-icon)
        echo "󰒮"
        ;;

    next-icon)
        echo "󰒭"
        ;;

    play-icon)
        if [[ "$(playerctl -p "$player" status 2>/dev/null || true)" == "Playing" ]]; then
            echo "󰏤"
        else
            echo "󰐊"
        fi
        ;;

    volume)
        mute=$(pactl get-sink-mute @DEFAULT_SINK@ 2>/dev/null | awk '{print $2}')
        if [[ "$mute" == "yes" ]]; then
            echo '<span foreground="#f38ba8">󰖁 Mute</span>'
        else
            vol=$(pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null | grep -oE '[0-9]+%' | head -n1 || echo "0%")
            num="${vol%\%}"
            if (( num == 0 )); then
                icon="󰕿"
            elif (( num < 50 )); then
                icon="󰖀"
            else
                icon="󰕾"
            fi
            echo "<span foreground=\"#cba6f7\">${icon}</span> <span foreground=\"#cdd6f4\">${vol}</span>"
        fi
        ;;
esac
