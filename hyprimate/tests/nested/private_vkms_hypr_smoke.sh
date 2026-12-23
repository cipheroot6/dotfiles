#!/usr/bin/bash
# Executed only inside the disposable guest. All paths refer to guest files.
set -eu
export PATH=/usr/bin HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/runtime
export XDG_CONFIG_HOME=/tmp/home/config XDG_CACHE_HOME=/tmp/home/cache
export XDG_DATA_HOME=/tmp/home/data XDG_STATE_HOME=/tmp/home/state
export LIBSEAT_BACKEND=noop AQ_BACKENDS=drm AQ_DRM_DEVICES=/dev/dri/card0
export LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
export HYPRLAND_NO_SD_VARS=1 HYPRLAND_NO_SD_NOTIFY=1
export HYPRIMATE_COMPUTE_BACKEND=auto
Hyprland -c /mnt/hyprland.lua > /tmp/hyprland.log 2>&1 &
compositor=$!
cleanup() {
    status=$?
    if [ -n "${client:-}" ]; then kill "$client" 2>/dev/null || :; fi
    kill "$compositor" 2>/dev/null || :
    wait "$compositor" 2>/dev/null || :
    echo HYPR_LOG_BEGIN
    cat /tmp/hyprland.log
    cat /tmp/runtime/hypr/*/hyprland.log 2>/dev/null || :
    echo HYPR_LOG_END
    exit "$status"
}
trap cleanup EXIT
instance=''
for ((i=0; i<100; ++i)); do
    kill -0 "$compositor" 2>/dev/null || break
    instance=$(hyprctl instances -j 2>/dev/null | jq -r '.[0].instance // empty' 2>/dev/null || :)
    [ -z "$instance" ] || break
    sleep .2
done
[ -n "$instance" ] || { echo 'HYPR_ERROR compositor instance unavailable'; exit 1; }
export HYPRLAND_INSTANCE_SIGNATURE="$instance"
export WAYLAND_DISPLAY="$(hyprctl instances -j | jq -r '.[0].wl_socket')"
for ((i=0; i<100; ++i)); do
    monitor=$(hyprctl -j monitors 2>/dev/null | jq -r '.[0].name // empty' 2>/dev/null || :)
    [ -z "$monitor" ] || break
    sleep .2
done
[ -n "${monitor:-}" ] || { echo 'HYPR_ERROR virtual DRM monitor unavailable'; exit 1; }
[ "$(hyprctl -j monitors | jq -r 'length == 1 and .[0].name == "Virtual-1"')" = true ]
echo "HYPR_MONITORS $(hyprctl -j monitors | jq -c '.')"
[ "$(hyprctl plugin load /mnt/artifacts/hyprimate.so)" = ok ]
[ "$(hyprctl eval 'hl.config({plugin={hyprimate={window={enabled=true,style="liquid",movement={enabled=false},open={enabled=true,effect="/mnt/artifacts/diffusion/effect.json",effect_duration=12000},close={enabled=false}}}}})')" = ok ]
[ -z "$(hyprctl configerrors)" ]
effect=$(hyprctl -j getoption plugin:hyprimate:window:open:effect)
[ "$(printf '%s' "$effect" | jq -r '.str')" = /mnt/artifacts/diffusion/effect.json ]
echo "HYPR_EFFECT $effect"
[ "$(hyprctl hyprimate:profile start)" = ok ]
weston-simple-shm > /tmp/client.log 2>&1 &
client=$!
sleep 6
kill -0 "$client"
clients=$(hyprctl -j clients)
[ "$(printf '%s' "$clients" | jq -r 'map(select(.mapped and .monitor == 0 and .class == "org.freedesktop.weston.simple-shm")) | length == 1')" = true ]
echo "HYPR_CLIENTS $(printf '%s' "$clients" | jq -c '.')"
profile=$(hyprctl hyprimate:profile stop)
printf 'HYPR_PROFILE %s\n' "$profile"
echo HYPR_SMOKE_COMPLETE
