#!/usr/bin/env bash
# Helper for hypridle's 30s empty-desktop DPMS-off listener.
# Modes:
#   --check      Exit 0 only when the active workspace has 0 windows and no
#                special workspace is open on the focused monitor.
#   (default)    Save brightness, mark state (and optionally screentime_idle),
#                turn DPMS off if --check passes, and watch for spurious wakes
#                that do not trigger hypridle's on-resume.
#   --watch      Internal: while STATE_FILE matches the given token, if DPMS
#                turns back on without an on-resume event, re-turn it off
#                after 30s (provided the workspace is still empty).
#   --resume     Restore brightness (and clear screentime_idle) only if this
#                script previously turned DPMS off.
# Flags:
#   --mark-idle  Touch/remove screentime_idle (for caffeinate mode).

set -euo pipefail

RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp}"
STATE_FILE="$RUNTIME_DIR/desktop_dpms_off"
IDLE_FILE="$RUNTIME_DIR/screentime_idle"
LOG_FILE="$RUNTIME_DIR/desktop-dpms-off.log"
MARK_IDLE=0
MODE="off"
WATCH_TOKEN=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --check)
            MODE="check"
            ;;
        --resume)
            MODE="resume"
            ;;
        --watch)
            MODE="watch"
            WATCH_TOKEN="${2:-}"
            shift || true
            ;;
        --mark-idle)
            MARK_IDLE=1
            ;;
    esac
    shift || true
done

log_msg() {
    if [[ -f "$LOG_FILE" ]] && [[ $(wc -l < "$LOG_FILE" 2>/dev/null || echo 0) -gt 200 ]]; then
        tail -n 100 "$LOG_FILE" > "$LOG_FILE.tmp" && mv -f "$LOG_FILE.tmp" "$LOG_FILE"
    fi
    printf '[%s] %s\n' "$(date +%H:%M:%S)" "$1" >> "$LOG_FILE" 2>/dev/null || true
}

is_empty_desktop() {
    local ws_json mon_json windows ws_id has_special
    ws_json="$(hyprctl activeworkspace -j 2>/dev/null)" || return 1
    windows="$(printf '%s' "$ws_json" | jq -r '.windows // 1' 2>/dev/null)" || return 1
    ws_id="$(printf '%s' "$ws_json" | jq -r '.name // .id // "?"' 2>/dev/null || echo "?")"
    if [[ "$windows" != "0" ]]; then
        return 1
    fi

    mon_json="$(hyprctl monitors -j 2>/dev/null)" || return 1
    has_special="$(printf '%s' "$mon_json" | jq -r '[.[] | select(.focused == true) | (.specialWorkspace.name // "")] | first // ""' 2>/dev/null)" || return 1
    if [[ -n "$has_special" ]]; then
        log_msg "skip: ws=$ws_id has special=$has_special"
        return 1
    fi

    return 0
}

is_dpms_on() {
    local p state
    for p in /sys/class/drm/card*-eDP-*/dpms; do
        [[ -r "$p" ]] || continue
        state="$(tr '[:upper:]' '[:lower:]' < "$p" 2>/dev/null | tr -d '[:space:]')"
        if [[ "$state" == "on" ]]; then
            return 0
        fi
    done
    return 1
}

if [[ "$MODE" == "check" ]]; then
    is_empty_desktop
    exit $?
fi

if [[ "$MODE" == "watch" ]]; then
    [[ -n "$WATCH_TOKEN" ]] || exit 0
    # Wait briefly for DPMS transition to settle.
    sleep 3
    while [[ -f "$STATE_FILE" ]] && [[ "$(cat "$STATE_FILE" 2>/dev/null || echo "")" == "$WATCH_TOKEN" ]]; do
        if is_dpms_on; then
            log_msg "wake without resume detected; re-checking in 30s"
            sleep 30
            if [[ -f "$STATE_FILE" ]] && [[ "$(cat "$STATE_FILE" 2>/dev/null || echo "")" == "$WATCH_TOKEN" ]]; then
                if is_dpms_on && is_empty_desktop; then
                    hyprctl 'dispatch hl.dsp.dpms({ state = "off" })' >/dev/null 2>&1 || true
                    log_msg "off: re-off after wake without resume"
                    sleep 3
                fi
            fi
        else
            sleep 5
        fi
    done
    exit 0
fi

if [[ "$MODE" == "resume" ]]; then
    if [[ -f "$STATE_FILE" ]]; then
        rm -f "$STATE_FILE"
        if [[ "$MARK_IDLE" -eq 1 ]]; then
            rm -f "$IDLE_FILE"
        fi
        brightnessctl -r 2>/dev/null || true
        log_msg "resume: restored brightness"
    fi
    exit 0
fi

if ! is_empty_desktop; then
    exit 0
fi

TOKEN="$(date +%s%N)-$$"
printf '%s' "$TOKEN" > "$STATE_FILE"
if [[ "$MARK_IDLE" -eq 1 ]]; then
    touch "$IDLE_FILE"
fi
brightnessctl -s 2>/dev/null || true
hyprctl 'dispatch hl.dsp.dpms({ state = "off" })' >/dev/null 2>&1 || true
log_msg "off: dpms off (empty desktop)"

# Spawn a lightweight self-terminating guard only while STATE_FILE is active.
setsid -f "$0" --watch "$TOKEN" </dev/null >/dev/null 2>&1 || true
