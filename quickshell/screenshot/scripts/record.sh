#!/usr/bin/env bash
# Backend for unified Quickshell screen recorder (gpu-screen-recorder).
# Actions: start | pause | save-replay | stop

set -uo pipefail

CACHE_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/quickshell/screenrecord"
STATE_FILE="$CACHE_DIR/active.state"
QS_STATE_DIR="$HOME/.local/state/quickshell"
REC_JSON="$QS_STATE_DIR/recording-state.json"
mkdir -p "$CACHE_DIR" "$QS_STATE_DIR"
find "$CACHE_DIR" -name 'thumb-*.png' -mmin +1440 -delete 2>/dev/null || true

write_rec_state() {
    local active="$1"
    local paused="$2"
    local mode="${3:-record}"
    local out_path="${4:-}"
    local started_at="${5:-0}"
    python3 -c '
import json, os, sys, tempfile
dst = sys.argv[1]
payload = {
    "active": sys.argv[2] == "true",
    "paused": sys.argv[3] == "true",
    "mode": sys.argv[4],
    "outputPath": sys.argv[5],
    "startedAt": int(sys.argv[6]) if sys.argv[6].isdigit() else 0,
}
d = os.path.dirname(dst)
os.makedirs(d, exist_ok=True)
fd, tmp = tempfile.mkstemp(dir=d, prefix=".rec-", suffix=".tmp")
with os.fdopen(fd, "w") as f:
    json.dump(payload, f)
os.replace(tmp, dst)
' "$REC_JSON" "$active" "$paused" "$mode" "$out_path" "$started_at" 2>/dev/null || true
}

unique_path() {
    local path="$1"
    local ext="${path##*.}"
    local base="${path%.*}"
    local i=1
    while [ -e "$path" ]; do
        path="${base}-${i}.${ext}"
        i=$((i + 1))
    done
    printf '%s' "$path"
}

resolve_folder() {
    local folder="$1"
    if [ -z "$folder" ]; then
        folder="$(xdg-user-dir VIDEOS 2>/dev/null || true)"
        { [ -n "$folder" ] && [ "$folder" != "$HOME" ]; } || folder="$HOME/Videos"
        folder="$folder/Recordings"
    fi
    case "$folder" in
        "~" | "~/"*) folder="$HOME${folder#\~}" ;;
    esac
    printf '%s' "$folder"
}

to_gif() {
    local src="$1"
    local dst
    dst="$(unique_path "${src%.*}.gif")"
    ffmpeg -y -i "$src" -vf "fps=15,scale='min(1280,iw)':-1:flags=lanczos,split[s0][s1];[s0]palettegen[p];[s1][p]paletteuse" "$dst" >/dev/null 2>&1 && printf '%s' "$dst"
}

show_notification() {
    local out="$1"
    local copy_clip="$2"
    [ -f "$out" ] || return 0

    local thumb="$CACHE_DIR/thumb-$$.png"
    ffmpeg -y -ss 00:00:01 -i "$out" -vframes 1 "$thumb" >/dev/null 2>&1 ||
        ffmpeg -y -i "$out" -vframes 1 "$thumb" >/dev/null 2>&1 || true

    local icon_arg="video-x-generic"
    [ -f "$thumb" ] && icon_arg="$thumb"

    local dims dur size shown
    dims="$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=s=x:p=0 "$out" 2>/dev/null || true)"
    dur="$(ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 "$out" 2>/dev/null | awk '{printf "%d:%02d", int($1/60), int($1%60)}' || true)"
    size="$(du -h "$out" 2>/dev/null | cut -f1 || true)"
    shown="${out/#$HOME/\~}"

    local meta=""
    [ -n "$dims" ] && meta="$dims"
    [ -n "$dur" ] && meta="${meta:+$meta · }$dur"
    [ -n "$size" ] && meta="${meta:+$meta · }$size"
    [ "$copy_clip" = "1" ] && {
        printf 'file://%s\n' "$out" | wl-copy --type text/uri-list 2>/dev/null || true
        meta="${meta:+$meta · }copied"
    }

    local id="" reply choice
    while :; do
        local ext="${out##*.}"
        local gif_action=()
        [ "$ext" != "gif" ] && gif_action=(-A "gif=To GIF")

        reply="$(timeout 1h notify-send -p ${id:+-r "$id"} \
            -a "Screen Recorder" -i "$icon_arg" -h string:desktop-entry:org.xfce.screenshooter \
            -A "default=Open" -A "open=Open" "${gif_action[@]}" -A "folder=Folder" -A "delete=Delete" \
            "Recording saved" "${meta}
${shown}")" || break

        id="$(printf '%s\n' "$reply" | sed -n 1p)"
        choice="$(printf '%s\n' "$reply" | sed -n 2p)"

        case "$choice" in
            default | open)
                xdg-open "$out" >/dev/null 2>&1 &
                break
                ;;
            gif)
                notify-send -a "Screen Recorder" -i "$icon_arg" "Converting to GIF…" "$shown" >/dev/null 2>&1 || true
                local gif_out
                gif_out="$(to_gif "$out")"
                if [ -n "$gif_out" ] && [ -f "$gif_out" ]; then
                    out="$gif_out"
                    shown="${out/#$HOME/\~}"
                    size="$(du -h "$out" 2>/dev/null | cut -f1 || true)"
                    [ "$copy_clip" = "1" ] && printf 'file://%s\n' "$out" | wl-copy --type text/uri-list 2>/dev/null || true
                    meta="${dims:+$dims · }${dur:+$dur · }${size}"
                fi
                ;;
            folder)
                gdbus call --session --dest org.freedesktop.FileManager1 \
                    --object-path /org/freedesktop/FileManager1 \
                    --method org.freedesktop.FileManager1.ShowItems "['file://$out']" "" >/dev/null 2>&1 ||
                    xdg-open "$(dirname "$out")" >/dev/null 2>&1 &
                break
                ;;
            delete)
                rm -f "$out"
                break
                ;;
            *)
                break
                ;;
        esac
    done
    rm -f "$thumb"
}

case "${1:-}" in
    start)
        target="$2"
        geom="$3"
        fps="${4:-60}"
        quality="${5:-very_high}"
        codec="${6:-h264}"
        container="${7:-mp4}"
        audio="${8:-output}"
        cursor="${9:-yes}"
        folder="$(resolve_folder "${10:-}")"
        pattern="${11:-Recording_%Y-%m-%d_%H-%M-%S}"
        copy_clip="${12:-1}"
        replay_sec="${13:-0}"

        mkdir -p "$folder" || exit 1
        name="$(date +"$pattern" | tr '/' '-')"
        [ -n "$name" ] || name="$(date +%Y-%m-%d_%H-%M-%S)"

        raw_ext="$container"
        [ "$container" = "gif" ] && raw_ext="mp4"

        args=(-w "$target")
        [ "$target" = "region" ] && [ -n "$geom" ] && args+=(-region "$geom")
        case "$quality" in
            *x*) args+=(-s "$quality" -q very_high) ;;
            native | "") args+=(-q very_high) ;;
            *) args+=(-q "$quality") ;;
        esac
        args+=(-f "$fps" -k "$codec" -c "$raw_ext" -cursor "$cursor")

        case "$audio" in
            output) args+=(-a default_output) ;;
            input) args+=(-a default_input) ;;
            both) args+=(-a "default_output|default_input") ;;
            none | "") ;;
            *) args+=(-a "$audio") ;;
        esac

        out_file=""
        if [ "$replay_sec" -gt 0 ] 2>/dev/null; then
            args+=(-r "$replay_sec" -ro "$folder")
        else
            out_file="$(unique_path "$folder/$name.$raw_ext")"
            args+=(-o "$out_file")
        fi

        nohup gpu-screen-recorder "${args[@]}" >/dev/null 2>&1 &
        rec_pid=$!
        sleep 0.25

        if kill -0 "$rec_pid" 2>/dev/null; then
            started_at="$(date +%s)"
            rec_mode="record"
            [ "$replay_sec" -gt 0 ] 2>/dev/null && rec_mode="replay"
            cat >"$STATE_FILE" <<EOF
OUT_FILE=$(printf '%q' "$out_file")
FINAL_EXT=$(printf '%q' "$container")
COPY_CLIP=$(printf '%q' "$copy_clip")
REPLAY_SEC=$(printf '%q' "$replay_sec")
FOLDER=$(printf '%q' "$folder")
PAUSED=0
STARTED_AT=$started_at
MODE=$(printf '%q' "$rec_mode")
EOF
            write_rec_state true false "$rec_mode" "$out_file" "$started_at"
            pkill -SIGRTMIN+8 waybar 2>/dev/null || true
            exit 0
        else
            write_rec_state false false "idle" "" 0
            pkill -SIGRTMIN+8 waybar 2>/dev/null || true
            notify-send -a "Screen Recorder" "Recording failed" "gpu-screen-recorder exited on startup"
            exit 1
        fi
        ;;

    pause)
        if ! pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1; then
            rm -f "$STATE_FILE"
            write_rec_state false false "idle" "" 0
            exit 0
        fi
        pkill -SIGUSR2 -f "^gpu-screen-recorder " 2>/dev/null || true
        if [ -f "$STATE_FILE" ]; then
            OUT_FILE=""
            PAUSED=0
            STARTED_AT=0
            MODE="record"
            # shellcheck disable=SC1090
            source "$STATE_FILE"
            if [ "${PAUSED:-0}" = "1" ]; then
                PAUSED=0
                paused_json="false"
            else
                PAUSED=1
                paused_json="true"
            fi
            cat >"$STATE_FILE" <<EOF
OUT_FILE=$(printf '%q' "${OUT_FILE:-}")
FINAL_EXT=$(printf '%q' "${FINAL_EXT:-mp4}")
COPY_CLIP=$(printf '%q' "${COPY_CLIP:-1}")
REPLAY_SEC=$(printf '%q' "${REPLAY_SEC:-0}")
FOLDER=$(printf '%q' "${FOLDER:-}")
PAUSED=$PAUSED
STARTED_AT=${STARTED_AT:-0}
MODE=$(printf '%q' "${MODE:-record}")
EOF
            write_rec_state true "$paused_json" "${MODE:-record}" "${OUT_FILE:-}" "${STARTED_AT:-0}"
        fi
        ;;

    save-replay)
        pkill -SIGUSR1 -f "^gpu-screen-recorder " 2>/dev/null || true
        notify-send -a "Screen Recorder" "Replay saved" "Saved replay buffer"
        ;;

    stop)
        if pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1; then
            pkill -SIGINT -f "^gpu-screen-recorder "
            for _ in $(seq 1 25); do
                pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1 || break
                sleep 0.2
            done
        fi
        write_rec_state false false "idle" "" 0
        pkill -SIGRTMIN+8 waybar 2>/dev/null || true

        OUT_FILE=""
        FINAL_EXT="mp4"
        COPY_CLIP="1"
        REPLAY_SEC="0"
        if [ -f "$STATE_FILE" ]; then
            # shellcheck disable=SC1090
            source "$STATE_FILE"
            rm -f "$STATE_FILE"
        fi

        if [ -n "$OUT_FILE" ] && [ -f "$OUT_FILE" ]; then
            if [ "$FINAL_EXT" = "gif" ]; then
                gif_file="$(to_gif "$OUT_FILE")"
                if [ -n "$gif_file" ] && [ -f "$gif_file" ]; then
                    rm -f "$OUT_FILE"
                    OUT_FILE="$gif_file"
                fi
            fi
            show_notification "$OUT_FILE" "$COPY_CLIP" &
        elif [ "${REPLAY_SEC:-0}" -gt 0 ] 2>/dev/null; then
            notify-send -a "Screen Recorder" "Replay buffer stopped" "Saved replays are in ${FOLDER:-~/Videos/Recordings}"
        else
            notify-send -a "Screen Recorder" "Recording stopped" "Saved in ~/Videos/Recordings"
        fi
        ;;

    status)
        if pgrep -f "^gpu-screen-recorder " >/dev/null 2>&1; then
            echo "active"
            exit 0
        fi
        rm -f "$STATE_FILE"
        write_rec_state false false "idle" "" 0
        echo "idle"
        ;;
esac
