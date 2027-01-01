-- Keybindings & gestures
-- See https://wiki.hypr.land/configuring/core/binds/
--
-- Self-contained config: only invokes programs installed on this machine.

local terminal    = "ghostty"
local browser     = "zen-browser"
local filemanager = "nautilus --new-window"

-- Dynamic Island paths & commands (exec avoids lingering wrapper sh -c process)
local island        = "$HOME/.config/quickshell/dynamic_island"
local launcher      = 'qs ipc -p "' .. island .. '/shell.qml" call launcher toggle'
local overview      = 'qs ipc -p "' .. island .. '/shell.qml" call overview toggle'
local aiprompt      = 'qs ipc -p "' .. island .. '/shell.qml" call aiprompt toggle'
local journal_toggle = 'qs ipc -p "' .. island .. '/shell.qml" call journal toggle'
local todo_toggle    = 'qs ipc -p "' .. island .. '/shell.qml" call todo toggle'
local island_launch = 'QML2_IMPORT_PATH="' .. island .. '" exec quickshell -p "' .. island .. '/shell.qml"'
local island_toggle = 'pkill -f "^quickshell .*dynamic_island/shell.qml" || (' .. island_launch .. ')'

local function notify_cmd(app, title, body, timeout_ms)
    return string.format(
        'gdbus call --session --dest org.freedesktop.Notifications --object-path /org/freedesktop/Notifications --method org.freedesktop.Notifications.Notify %q "uint32 0" "" %q %q "[]" "{}" "int32 %d" >/dev/null 2>&1 || true',
        app, title, body, timeout_ms or 3000
    )
end

-- Application bindings
hl.bind("SUPER + RETURN",             hl.dsp.exec_cmd(terminal), { description = "Terminal" })
hl.bind("SUPER + SHIFT + RETURN",     hl.dsp.exec_cmd("$HOME/.config/quickshell/quickbar/scripts/toggle-quickterm.sh"), { description = "Quick terminal" })
hl.bind("SUPER + SPACE",              hl.dsp.exec_cmd(launcher), { description = "App launcher" })
hl.bind("SUPER + SHIFT + F",          hl.dsp.exec_cmd(filemanager), { description = "File manager" })
hl.bind("SUPER + X",                  hl.dsp.exec_cmd("antigravity"))
hl.bind("SUPER + A",                  hl.dsp.exec_cmd("antigravity"))
hl.bind("SUPER + SHIFT + A",          hl.dsp.exec_cmd(aiprompt), { description = "AI prompt" })
hl.bind("SUPER + B",                  hl.dsp.exec_cmd(browser), { description = "Zen Browser" })
hl.bind("SUPER + ALT + B",            hl.dsp.exec_cmd("firefox --private-window"), { description = "Firefox (private)" })
hl.bind("SUPER + SHIFT + B",          hl.dsp.exec_cmd("brave"), { description = "Brave" })
hl.bind("SUPER + M",                  hl.dsp.exec_cmd("$HOME/.local/bin/spotify-sandboxed"), { description = "Spotify (sandboxed)" })

-- Music control keybinds
hl.bind("CTRL + ALT + right",         hl.dsp.exec_cmd("$HOME/.local/bin/playerctl next"), { locked = true })
hl.bind("CTRL + ALT + left",          hl.dsp.exec_cmd("$HOME/.local/bin/playerctl previous"), { locked = true })
hl.bind("CTRL + ALT + up",            hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/volume.sh up 5"), { locked = true, repeating = true })
hl.bind("CTRL + ALT + down",          hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/volume.sh down 5"), { locked = true, repeating = true })
hl.bind("CTRL + ALT + M",             hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/volume.sh mute"), { locked = true })
hl.bind("CTRL + SPACE",               hl.dsp.exec_cmd("$HOME/.local/bin/playerctl play-pause"), { locked = true })
hl.bind("SUPER + Z",                  hl.dsp.exec_cmd("$HOME/.local/bin/playerctl play-pause"), { locked = true })

-- 3-finger touchpad gestures (music, volume & Super+Shift workspace swipe)
hl.gesture({
    fingers = 3,
    direction = "right",
    action = function()
        hl.exec_cmd("$HOME/.local/bin/playerctl next")
    end,
})
hl.gesture({
    fingers = 3,
    direction = "left",
    action = function()
        hl.exec_cmd("$HOME/.local/bin/playerctl previous")
    end,
})
local vol_acc = 0
local vol_sensitivity = 0.08
hl.gesture({
    fingers = 3,
    direction = "vertical",
    action = {
        start = function()
            vol_acc = 0
        end,
        update = function(e)
            local dy = -(e and e.delta and e.delta.y or 0)
            vol_acc = vol_acc + dy * vol_sensitivity
            local step = vol_acc >= 0 and math.floor(vol_acc) or math.ceil(vol_acc)
            if step ~= 0 then
                vol_acc = vol_acc - step
                if step > 0 then
                    hl.exec_cmd("$HOME/.config/hypr/scripts/volume.sh up " .. step)
                else
                    hl.exec_cmd("$HOME/.config/hypr/scripts/volume.sh down " .. (-step))
                end
            end
        end,
        finish = function()
            vol_acc = 0
        end,
    },
})
hl.gesture({
    fingers = 3,
    direction = "vertical",
    mods = "SUPER SHIFT",
    action = "workspace",
})
hl.bind("mouse:274", hl.dsp.exec_cmd("$HOME/.local/bin/playerctl play-pause"), {
    locked = true,
    device = { inclusive = true, list = { "dell0a36:00-0488:101a-touchpad" } },
    description = "3-finger tap: Play/Pause music",
})

-- 4-finger touchpad gestures (app switching & overview)
hl.gesture({
    fingers = 4,
    direction = "right",
    action = function()
        hl.dispatch(hl.dsp.window.cycle_next())
    end,
})
hl.gesture({
    fingers = 4,
    direction = "left",
    action = function()
        hl.dispatch(hl.dsp.window.cycle_next({ prev = true }))
    end,
})
hl.gesture({
    fingers = 4,
    direction = "up",
    action = function()
        hl.exec_cmd(overview)
    end,
})
hl.gesture({
    fingers = 4,
    direction = "down",
    action = function()
        hl.exec_cmd(overview)
    end,
})

-- 5-finger touchpad gesture (switch workspaces)
hl.gesture({
    fingers = 5,
    direction = "horizontal",
    action = "workspace",
})

-- Media / hardware keys
hl.bind("XF86AudioRaiseVolume",       hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/volume.sh up 5"), { locked = true, repeating = true })
hl.bind("XF86AudioLowerVolume",       hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/volume.sh down 5"), { locked = true, repeating = true })
hl.bind("XF86AudioMute",              hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/volume.sh mute"), { locked = true, repeating = true })
hl.bind("XF86AudioMicMute",           hl.dsp.exec_cmd("pactl set-source-mute @DEFAULT_SOURCE@ toggle"), { locked = true, repeating = true })
hl.bind("XF86AudioNext",              hl.dsp.exec_cmd("$HOME/.local/bin/playerctl next"), { locked = true })
hl.bind("XF86AudioPrev",              hl.dsp.exec_cmd("$HOME/.local/bin/playerctl previous"), { locked = true })
hl.bind("XF86AudioPlay",              hl.dsp.exec_cmd("$HOME/.local/bin/playerctl play-pause"), { locked = true })
hl.bind("XF86AudioPause",             hl.dsp.exec_cmd("$HOME/.local/bin/playerctl play-pause"), { locked = true })
hl.bind("XF86MonBrightnessUp",        hl.dsp.exec_cmd("brightnessctl -e4 -n2 set 5%+"), { locked = true, repeating = true })
hl.bind("XF86MonBrightnessDown",      hl.dsp.exec_cmd("brightnessctl -e4 -n2 set 5%-"), { locked = true, repeating = true })

-- Window management
hl.bind("SUPER + Q",                  hl.dsp.window.close())
hl.bind("SUPER + T", function()
    local win = hl.get_active_window()
    if not win then return end
    local was_tiled = not win.floating
    hl.dispatch(hl.dsp.window.float({ action = "toggle" }))
    if was_tiled then
        local mon = hl.get_active_monitor()
        if mon then
            local scale = (mon.scale and mon.scale > 0) and mon.scale or 1
            local w = math.floor((mon.width / scale) * 0.75)
            local h = math.floor((mon.height / scale) * 0.75)
            hl.dispatch(hl.dsp.window.resize({ x = w, y = h, relative = false }))
            hl.dispatch(hl.dsp.window.center())
        end
    end
end, { description = "Toggle floating (75% centered)" })
hl.bind("SUPER + F",                  hl.dsp.window.fullscreen())
hl.bind("SUPER + P",                  hl.dsp.window.pseudo())
hl.bind("SUPER + J",                  hl.dsp.layout("togglesplit")) -- dwindle only
hl.bind("SUPER + BackSpace",          hl.dsp.exec_cmd('hyprctl dispatch \'hl.dsp.window.set_prop({ prop = "opaque", value = "toggle" })\' && hyprctl dispatch \'hl.dsp.window.set_prop({ prop = "force_rgbx", value = "toggle" })\''), { description = "Toggle window opaque" })

local layouts = { "dwindle", "master", "scrolling", "scrollf" }
hl.bind("SUPER + L", function()
    local layout_file = (os.getenv("HOME") or "") .. "/.local/state/quickshell/hypr-layout.txt"
    local current = hl.get_config("general.layout")
    local rf = io.open(layout_file, "r")
    if rf then
        local saved = (rf:read("*a") or ""):match("^%s*(%a+)%s*$")
        rf:close()
        if saved and saved ~= "" then current = saved end
    end
    local next_idx = 1
    for i, name in ipairs(layouts) do
        if name == current then
            next_idx = (i % #layouts) + 1
            break
        end
    end
    local next_layout = layouts[next_idx]
    if next_layout == "scrollf" then
        hl.config({ general = { layout = "scrolling" }, scrolling = { column_width = 1.0 } })
    elseif next_layout == "scrolling" then
        hl.config({ general = { layout = "scrolling" }, scrolling = { column_width = 0.5 } })
    else
        hl.config({ general = { layout = next_layout } })
    end
    local lf = io.open(layout_file, "w")
    if lf then lf:write(next_layout) lf:close() end
    hl.exec_cmd(notify_cmd("Hyprland", "Layout", next_layout, 2000))
end, { description = "Cycle desktop layout" })

local function focus_cycle(dir)
    local active = hl.get_active_window()
    local ws = hl.get_active_workspace()
    if not active or not ws then
        hl.dispatch(hl.dsp.focus({ direction = dir }))
        return
    end

    local function center(w)
        local x = w.at.x or w.at[1] or 0
        local y = w.at.y or w.at[2] or 0
        local sw = w.size.x or w.size.width or w.size[1] or 0
        local sh = w.size.y or w.size.height or w.size[2] or 0
        return x + sw / 2, y + sh / 2
    end

    local ax, ay = center(active)
    local wins = hl.get_workspace_windows(ws.id)
    local horiz = (dir == "left" or dir == "right")
    local sign = (dir == "right" or dir == "down") and 1 or -1

    local best_near, best_near_primary, best_near_secondary
    local best_wrap, best_wrap_primary, best_wrap_secondary

    for _, w in ipairs(wins) do
        if w.mapped and not w.hidden and w.address ~= active.address then
            local wx, wy = center(w)
            local dp = horiz and ((wx - ax) * sign) or ((wy - ay) * sign)
            local ds = horiz and math.abs(wy - ay) or math.abs(wx - ax)
            local wrap_p = horiz and (wx * sign) or (wy * sign)

            if dp > 5 then
                if not best_near or dp < best_near_primary or (dp == best_near_primary and ds < best_near_secondary) then
                    best_near, best_near_primary, best_near_secondary = w, dp, ds
                end
            end
            if not best_wrap or wrap_p < best_wrap_primary or (wrap_p == best_wrap_primary and ds < best_wrap_secondary) then
                best_wrap, best_wrap_primary, best_wrap_secondary = w, wrap_p, ds
            end
        end
    end

    local target = best_near or best_wrap
    if target then
        hl.dispatch(hl.dsp.focus({ window = "address:" .. target.address }))
    else
        hl.dispatch(hl.dsp.window.cycle_next({ prev = (sign < 0) }))
    end
end

hl.bind("ALT + Tab",                  hl.dsp.window.cycle_next({ tiled = true }), { description = "Cycle tiled windows" })
hl.bind("SUPER + left",               function() focus_cycle("left") end, { description = "Focus left (cyclic)" })
hl.bind("SUPER + right",              function() focus_cycle("right") end, { description = "Focus right (cyclic)" })
hl.bind("SUPER + up",                 function() focus_cycle("up") end, { description = "Focus up (cyclic)" })
hl.bind("SUPER + down",               function() focus_cycle("down") end, { description = "Focus down (cyclic)" })
hl.bind("SUPER + SHIFT + left",       hl.dsp.window.move({ direction = "left" }))
hl.bind("SUPER + SHIFT + right",      hl.dsp.window.move({ direction = "right" }))
hl.bind("SUPER + SHIFT + up",         hl.dsp.window.move({ direction = "up" }))
hl.bind("SUPER + SHIFT + down",       hl.dsp.window.move({ direction = "down" }))
hl.bind("SUPER + mouse:272",          hl.dsp.window.drag(), { mouse = true })
hl.bind("SUPER + mouse_down",         hl.dsp.focus({ workspace = "e+1" }))
hl.bind("SUPER + mouse_up",           hl.dsp.focus({ workspace = "e-1" }))
hl.bind("SUPER + SHIFT + mouse_down", hl.dsp.focus({ workspace = "e+1" }))
hl.bind("SUPER + SHIFT + mouse_up",   hl.dsp.focus({ workspace = "e-1" }))

-- Reload config / toggle bars & dynamic island
hl.bind("SUPER + R",                  hl.dsp.exec_cmd(island_toggle), { description = "Toggle dynamic island" })
hl.bind("SUPER + SHIFT + SPACE",      hl.dsp.exec_cmd('pkill -f "^quickshell -p .*/quickbar/shell\\.qml$" || exec quickshell -p "$HOME/.config/quickshell/quickbar/shell.qml"'), { description = "Toggle quickbar" })
hl.bind("SUPER + ALT + R",            hl.dsp.exec_cmd("hyprctl reload"), { description = "Reload config" })

-- Display, system toggles & clipboard
hl.bind("SUPER + CTRL + L",           hl.dsp.exec_cmd("$HOME/.config/quickshell/lockscreen/lock.sh"), { description = "Lock screen" })
hl.bind("SUPER + SHIFT + L",          hl.dsp.exec_cmd('sleep 1 && hyprctl \'dispatch hl.dsp.dpms({ state = "off" })\''), { description = "Display off" })
hl.bind("SUPER + I",                  hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/toggle-caffeinate.sh"), { description = "Toggle Caffeinate" })
hl.bind("SUPER + Y",                  hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/vpn.sh"), { description = "Toggle Proton VPN" })
hl.bind("SUPER + CTRL + V",           hl.dsp.exec_cmd("$HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/clipboard/shell.qml"), { description = "Clipboard history" })
hl.bind("SUPER + CTRL + E",           hl.dsp.exec_cmd("$HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/emoji/shell.qml"), { description = "Emoji picker" })
hl.bind("SUPER + SHIFT + CTRL + ALT + J", hl.dsp.exec_cmd(journal_toggle), { description = "Toggle journal vault" })
hl.bind("SUPER + CTRL + T",           hl.dsp.exec_cmd(todo_toggle), { description = "Toggle todo list" })
hl.bind("SUPER + C",                  hl.dsp.send_shortcut({ mods = "CTRL", key = "Insert", window = "activewindow" }), { description = "Universal copy" })
hl.bind("SUPER + V",                  hl.dsp.send_shortcut({ mods = "SHIFT", key = "Insert", window = "activewindow" }), { description = "Universal paste" })

-- Screenshot (QuickShell overlay from lyne-dots) & screen recording
hl.bind("Print",                      hl.dsp.exec_cmd('quickshell -p "$HOME/.config/quickshell/screenshot/shell.qml"'), { description = "Screenshot" })
hl.bind("SUPER + CTRL + Print",       hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/toggle-record.sh"), { description = "Toggle screen recording" })

-- Dynamic Island overview
hl.bind("SUPER + TAB",                hl.dsp.exec_cmd(overview), { description = "Dynamic Island overview" })

-- Wallpaper changer (hyprquickpaper)
hl.bind("SUPER + CTRL + SPACE",       hl.dsp.exec_cmd("$HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/hyprquickpaper/shell.qml"), { description = "Wallpaper changer" })
hl.bind("SUPER + ALT + SPACE",        hl.dsp.exec_cmd("$HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/hyprquickpaper/settings.qml"), { description = "Wallpaper layout settings" })
-- Screen Time manager (serpantinum-core)
hl.bind("SUPER + SHIFT + T",          hl.dsp.exec_cmd("$HOME/.config/quickshell/hyprquickpaper/toggle.sh $HOME/.config/quickshell/screentime/shell.qml"), { description = "Screen time manager" })
-- Side notch toggle
hl.bind("ALT + slash",                hl.dsp.exec_cmd('quickshell -p "$HOME/.config/quickshell/sidenotch/shell.qml" ipc call sidenotch toggle'), { description = "Toggle side notch" })
-- Notification center toggle
hl.bind("SUPER + slash",              hl.dsp.exec_cmd('qs ipc -p "$HOME/.config/quickshell/notifcenter/shell.qml" call notifcenter toggle || (quickshell -p "$HOME/.config/quickshell/notifcenter/shell.qml" >/dev/null 2>&1 &)'), { description = "Toggle notification center" })

-- No Man's Sky shader background & star map
hl.bind("SUPER + ALT + TAB",          hl.dsp.exec_cmd("qs -c nms-sky ipc call space toggle overview"), { description = "NMS Star Map" })
hl.bind("ALT + W",                    hl.dsp.exec_cmd("qs -c nms-sky ipc call space toggle world"), { description = "NMS New Planet" })

-- Switch workspaces with SUPER + [0-9]
-- Move active window to a workspace with SUPER + SHIFT + [0-9]
for i = 1, 10 do
    local key = i % 10 -- 10 maps to key 0
    hl.bind("SUPER + " .. key,         hl.dsp.focus({ workspace = i }))
    hl.bind("SUPER + SHIFT + " .. key, hl.dsp.window.move({ workspace = i }))
end
