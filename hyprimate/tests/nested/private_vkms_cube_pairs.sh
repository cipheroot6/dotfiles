#!/usr/bin/bash
# Private vkms guest only. The serial protocol retains raw observations even on failure.
set -eu
export PATH=/usr/bin HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/runtime
export XDG_CONFIG_HOME=/tmp/home/config XDG_CACHE_HOME=/tmp/home/cache
export XDG_DATA_HOME=/tmp/home/data XDG_STATE_HOME=/tmp/home/state
export LIBSEAT_BACKEND=noop AQ_BACKENDS=drm AQ_DRM_DEVICES=/dev/dri/card0
export LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
export HYPRLAND_NO_SD_VARS=1 HYPRLAND_NO_SD_NOTIFY=1 HYPRIMATE_COMPUTE_BACKEND=auto
compositor='' clients='' sampler=''
log_receipt() {
    # Retain actionable startup/plugin diagnostics without flooding the serial log.
    awk '/Renderer:|OpenGL ES 3\.0|DRM driver information: vkms|\[hyprimate\].*workspace/ {print; next}
         /Failed to update renderer state/ {renderer_errors++; if (renderer_errors <= 3) print; next}
         tolower($0) ~ /error|fail|not found|cannot|unable|denied/ {
             diagnostics++; if (diagnostics <= 30) print
         }
         END {printf "CUBE_RENDERER_STATE_ERRORS %d\nCUBE_OTHER_DIAGNOSTICS %d\n", renderer_errors, diagnostics}' \
        /tmp/hyprland.log "/tmp/runtime/hypr/${instance:-none}/hyprland.log" 2>/dev/null || :
}
cleanup() {
    local status=$?
    if [ "$status" -ne 0 ]; then
        echo CUBE_FAILURE_LOG_BEGIN
        log_receipt
        echo CUBE_FAILURE_LOG_END
    fi
    [ -z "$sampler" ] || { kill "$sampler" 2>/dev/null || :; wait "$sampler" 2>/dev/null || :; }
    for client in $clients; do kill "$client" 2>/dev/null || :; done
    [ -z "$compositor" ] || { kill "$compositor" 2>/dev/null || :; wait "$compositor" 2>/dev/null || :; }
}
trap cleanup EXIT
stamp() { read -r now _ < /proc/uptime; printf '%s' "$now"; }
command_trace() {
    local before after result
    before=$(stamp)
    result=$(hyprctl "$@")
    after=$(stamp)
    printf 'CUBE_COMMAND %s\n' "$(jq -cn --arg before "$before" --arg after "$after" --argjson args "$(printf '%s\n' "$@" | jq -R . | jq -sc .)" --arg result "$result" '{before_uptime_s:($before|tonumber),after_uptime_s:($after|tonumber),argv:$args,result:$result}')"
    [ "$result" = ok ] || { echo 'CUBE_ERROR command failed'; return 1; }
}
memory() {
    local phase=$1 rss pss now
    now=$(stamp)
    rss=$(awk '/^Rss:/{print $2}' "/proc/$compositor/smaps_rollup")
    pss=$(awk '/^Pss:/{print $2}' "/proc/$compositor/smaps_rollup")
    [ -n "$rss" ] && [ -n "$pss" ] || { echo 'CUBE_ERROR smaps_rollup unavailable'; return 1; }
    printf 'CUBE_MEMORY {"phase":"%s","uptime_s":%s,"pid":%s,"rss_bytes":%s,"pss_bytes":%s}\n' "$phase" "$now" "$compositor" "$((rss*1024))" "$((pss*1024))"
}
switch() {
    command_trace dispatch "hl.dsp.focus({workspace=\"$1\"})"
    if [ "$mode" = preflight ]; then
        active=$(hyprctl -j activeworkspace | jq -c '.')
        workspaces=$(hyprctl -j workspaces | jq -c '[.[] | {id,name,monitor,windows}]')
        printf 'CUBE_FOCUS %s\n' "$(jq -cn --arg requested "$1" --argjson active "$active" --argjson workspaces "$workspaces" --arg now "$(stamp)" '{requested:($requested|tonumber),active:$active,workspaces:$workspaces,uptime_s:($now|tonumber)}')"
    fi
}
turns() { for ((leg=0; leg<$1; ++leg)); do switch "$((leg%2+2-leg%2*2))"; sleep 1.65; done; }
read -r mode < /mnt/cube-mode
variant=$(cat /mnt/cube-variant 2>/dev/null || echo solid)
zoom=0.25; variant_index=0
[ "$variant" != inside_out ] || { zoom=0.45; variant_index=1; }
nm_version=$(/bin/sh -c 'nm --version') || { echo 'CUBE_ERROR guest shell or nm unavailable'; exit 1; }
case "$nm_version" in
    'GNU nm '*) printf 'CUBE_NM_VERSION %s\n' "${nm_version%%$'\n'*}" ;;
    *) echo 'CUBE_ERROR guest nm is not GNU nm'; exit 1 ;;
esac
/bin/sh -c 'nm -D /usr/bin/Hyprland > /tmp/cube-nm-symbols' || { echo 'CUBE_ERROR guest nm cannot read Hyprland symbols'; exit 1; }
[ -s /tmp/cube-nm-symbols ] || { echo 'CUBE_ERROR guest nm returned no Hyprland symbols'; exit 1; }
pair_count=8
[ "$mode" != preflight ] || pair_count=1
for ((pair=0; pair<pair_count; ++pair)); do
    if [ "$mode" = preflight ]; then order='native package'
    elif ((pair%2==0)); then order='control_a control_b native package'
    else order='package native control_b control_a'; fi
    for name in $order; do
        route=native; [ "$name" != package ] || route=package
        printf 'CUBE_BEGIN {"pair":%s,"name":"%s","route":"%s","uptime_s":%s}\n' "$pair" "$name" "$route" "$(stamp)"
        Hyprland -c /mnt/hyprland.lua > /tmp/hyprland.log 2>&1 & compositor=$!
        instance=''
        for ((i=0; i<100; ++i)); do
            kill -0 "$compositor" 2>/dev/null || break
            instance=$(hyprctl instances -j 2>/dev/null | jq -r '.[0].instance // empty' 2>/dev/null || :)
            [ -z "$instance" ] || break; sleep .2
        done
        [ -n "$instance" ] || { echo 'CUBE_ERROR compositor unavailable'; exit 1; }
        export HYPRLAND_INSTANCE_SIGNATURE="$instance"
        export WAYLAND_DISPLAY="$(hyprctl instances -j | jq -r '.[0].wl_socket')"
        for ((i=0; i<100; ++i)); do
            monitor=$(hyprctl -j monitors 2>/dev/null || :)
            [ "$(printf '%s' "$monitor" | jq -r 'length == 1' 2>/dev/null || :)" != true ] || break
            sleep .2
        done
        printf 'CUBE_MONITORS %s\n' "$(printf '%s' "$monitor" | jq -c '.')"
        [ "$(printf '%s' "$monitor" | jq -r 'length == 1 and .[0].name == "Virtual-1" and .[0].width == 1024 and .[0].height == 768 and .[0].refreshRate > 60 and .[0].refreshRate < 60.01 and .[0].scale == 1 and .[0].vrr == false')" = true ] || { echo 'CUBE_ERROR output topology mismatch'; exit 1; }
        command_trace plugin load /mnt/artifacts/hyprimate.so
        command_trace eval 'hl.config({plugin={hyprimate={window={enabled=false,movement={enabled=false}},workspace={enabled=false}}}})'
        command_trace eval 'hl.animation({leaf="windowsIn",enabled=false}); hl.animation({leaf="windowsMove",enabled=false}); hl.animation({leaf="workspacesIn",enabled=true,speed=14,bezier="default"})'
        switch 2
        weston-simple-shm > /tmp/client2.log 2>&1 & clients="$!"
        sleep 1
        switch 1
        weston-simple-shm > /tmp/client1.log 2>&1 & clients="$clients $!"
        sleep 1
        scene=$(hyprctl -j clients | jq -c '[.[] | {mapped,class,workspace,monitor,at,size}]')
        printf 'CUBE_SCENE %s\n' "$scene"
        [ "$(printf '%s' "$scene" | jq '[.[] | select(.mapped and .monitor == 0 and .class == "org.freedesktop.weston.simple-shm")] | length == 2')" = true ] || { echo 'CUBE_ERROR fixture clients unavailable'; exit 1; }
        config="workspace={enabled=true,style=\"cube\",options={cube={duration=1400,curve=\"linear\",variant=\"$variant\",$variant={cube_tilt=-20,zoom=$zoom}}},effect=\"\"}"
        if [ "$route" = package ]; then
            config="workspace={enabled=true,style=\"cube\",options={cube={duration=1400,curve=\"linear\",variant=\"$variant\",$variant={cube_tilt=-20,zoom=$zoom}}},effect=\"/mnt/artifacts/cube/effect.json\",effect_duration=1400,effect_parameters=\"{\\\"variant\\\":$variant_index,\\\"tiltDegrees\\\":-20,\\\"zoom\\\":$zoom}\"}"
        fi
        command_trace eval "hl.config({plugin={hyprimate={$config}}})"
        [ -z "$(hyprctl configerrors)" ] || { echo 'CUBE_ERROR config errors'; exit 1; }
        if [ "$mode" = preflight ]; then
            for option in plugin:hyprimate:workspace:enabled plugin:hyprimate:workspace:style \
                plugin:hyprimate:workspace:effect plugin:hyprimate:workspace:effect_duration \
                plugin:hyprimate:workspace:options:cube:duration plugin:hyprimate:workspace:options:cube:curve \
                plugin:hyprimate:workspace:options:cube:variant; do
                value=$(hyprctl -j getoption "$option" 2>&1 || :)
                printf 'CUBE_CONFIG %s\n' "$(jq -cn --arg option "$option" --arg value "$value" '{option:$option,value:$value}')"
            done
        fi
        memory startup
        command_trace hyprimate:profile start
        turns 2
        warmup_profile=$(hyprctl hyprimate:profile stop)
        printf 'CUBE_WARMUP_PROFILE %s\n' "$warmup_profile"
        expected=cube; [ "$route" != package ] || expected=shader
        [ "$(printf '%s' "$warmup_profile" | jq --arg key "$expected" '[.styles[] | select(.domain == "workspace" and .style == $key and .operation == "transition" and .drawn_frames > 0)] | length == 1')" = true ] || { echo 'CUBE_ERROR warmup workspace route unavailable'; exit 1; }
        memory before
        command_trace hyprimate:profile start
        ( while :; do memory measured || exit 1; sleep .5; done ) & sampler=$!
        turns 4
        kill "$sampler" 2>/dev/null || :; wait "$sampler" 2>/dev/null || :; sampler=''
        memory after
        profile_before=$(stamp)
        profile=$(hyprctl hyprimate:profile stop)
        profile_after=$(stamp)
        printf 'CUBE_PROFILE_TIMING {"before_uptime_s":%s,"after_uptime_s":%s}\n' "$profile_before" "$profile_after"
        printf 'CUBE_PROFILE %s\n' "$profile"
        printf 'CUBE_ACTIVE %s\n' "$(hyprctl -j activeworkspace | jq -c '.')"
        printf 'CUBE_END {"uptime_s":%s}\n' "$(stamp)"
        echo CUBE_LOG_BEGIN
        log_receipt
        echo CUBE_LOG_END
        cleanup; compositor=''; clients=''
        unset HYPRLAND_INSTANCE_SIGNATURE WAYLAND_DISPLAY
        sleep 1
    done
done
echo CUBE_COMPLETE
