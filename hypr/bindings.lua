-- Keybindings & app rules
-- See https://wiki.hypr.land/configuring/core/binds/
--
-- This config is self-contained: it only uses programs that are actually
-- installed on this machine (no Omarchy helpers, xdg-terminal-exec, code,
-- brave, tmux, jq, grimblast, notify-send, ...).

local terminal    = "ghostty"
local browser     = "firefox"
local filemanager = "nautilus --new-window"

-- Toggle or restart the dynamic island (anchor with ^quickshell so pkill -f does not kill sh -c)
local island = "$HOME/.config/quickshell/dynamic_island"
local launcher       = 'qs ipc -p "' .. island .. '/shell.qml" call launcher toggle'
local island_launch  = 'QML2_IMPORT_PATH="' .. island .. '" quickshell -p "' .. island .. '/shell.qml"'
local island_toggle  = 'pkill -f "^quickshell .*dynamic_island/shell.qml" || (' .. island_launch .. ')'
local island_restart = 'pkill -f "^quickshell .*dynamic_island/shell.qml"; sleep 0.4; ' .. island_launch

-- Application bindings
hl.bind("SUPER + RETURN",             hl.dsp.exec_cmd(terminal), { description = "Terminal" })
hl.bind("SUPER + SHIFT + RETURN",     hl.dsp.exec_cmd(browser), { description = "Browser" })
hl.bind("SUPER + SPACE",              hl.dsp.exec_cmd(launcher), { description = "App launcher" })
hl.bind("SUPER + SHIFT + F",          hl.dsp.exec_cmd(filemanager), { description = "File manager" })
hl.bind("SUPER + ALT + SHIFT + F",    hl.dsp.exec_cmd("nautilus --new-window \"$HOME\""), { description = "File manager (home)" })
hl.bind("SUPER + X",                  hl.dsp.exec_cmd("antigravity"))
hl.bind("SUPER + A",                  hl.dsp.exec_cmd("antigravity"))
hl.bind("SUPER + B",                  hl.dsp.exec_cmd(browser))
hl.bind("SUPER + ALT + B",            hl.dsp.exec_cmd("firefox --private-window"))
hl.bind("SUPER + M",                  hl.dsp.exec_cmd("LD_PRELOAD=/usr/lib/spotify-adblock.so spotify --uri=%U"))

-- Web app bindings (open in Firefox instead of Omarchy web apps)
hl.bind("SUPER + SHIFT + A",          hl.dsp.exec_cmd('firefox --new-window "https://chatgpt.com"'), { description = "ChatGPT" })
hl.bind("SUPER + SHIFT + ALT + A",    hl.dsp.exec_cmd('firefox --new-window "https://grok.com"'), { description = "Grok" })
hl.bind("SUPER + SHIFT + C",          hl.dsp.exec_cmd('firefox --new-window "https://app.hey.com/calendar/weeks/"'), { description = "Calendar" })
hl.bind("SUPER + SHIFT + E",          hl.dsp.exec_cmd('firefox --new-window "https://app.hey.com"'), { description = "Email" })
hl.bind("SUPER + SHIFT + Y",          hl.dsp.exec_cmd('firefox --new-window "https://youtube.com/"'), { description = "YouTube" })
hl.bind("SUPER + SHIFT + ALT + G",    hl.dsp.exec_cmd("/opt/helium-browser-bin/helium-wrapper --profile-directory=Default --app-id=hnpfjngllnobngcgfapefoaidbinmjnm"), { description = "WhatsApp" })
hl.bind("SUPER + SHIFT + P",          hl.dsp.exec_cmd('firefox --new-window "https://photos.google.com/"'), { description = "Google Photos" })
hl.bind("SUPER + SHIFT + X",          hl.dsp.exec_cmd('firefox --new-window "https://x.com/"'), { description = "X" })
hl.bind("SUPER + SHIFT + ALT + X",    hl.dsp.exec_cmd('firefox --new-window "https://x.com/compose/post"'), { description = "X Post" })

-- Music control keybinds
hl.bind("CTRL + ALT + right",         hl.dsp.exec_cmd("playerctl next"), { locked = true })
hl.bind("CTRL + ALT + left",          hl.dsp.exec_cmd("playerctl previous"), { locked = true })
hl.bind("CTRL + ALT + up",            hl.dsp.exec_cmd("pactl set-sink-volume @DEFAULT_SINK@ +5%"), { locked = true, repeating = true })
hl.bind("CTRL + ALT + down",          hl.dsp.exec_cmd("pactl set-sink-volume @DEFAULT_SINK@ -5%"), { locked = true, repeating = true })
hl.bind("CTRL + ALT + M",             hl.dsp.exec_cmd("pactl set-sink-mute @DEFAULT_SINK@ toggle"), { locked = true })
hl.bind("CTRL + SPACE",               hl.dsp.exec_cmd("playerctl play-pause"), { locked = true })
hl.bind("SUPER + Z",                  hl.dsp.exec_cmd("playerctl play-pause"), { locked = true })

-- Media / hardware keys
hl.bind("XF86AudioRaiseVolume",       hl.dsp.exec_cmd("pactl set-sink-volume @DEFAULT_SINK@ +5%"), { locked = true, repeating = true })
hl.bind("XF86AudioLowerVolume",       hl.dsp.exec_cmd("pactl set-sink-volume @DEFAULT_SINK@ -5%"), { locked = true, repeating = true })
hl.bind("XF86AudioMute",              hl.dsp.exec_cmd("pactl set-sink-mute @DEFAULT_SINK@ toggle"), { locked = true, repeating = true })
hl.bind("XF86AudioMicMute",           hl.dsp.exec_cmd("pactl set-source-mute @DEFAULT_SOURCE@ toggle"), { locked = true, repeating = true })
hl.bind("XF86AudioNext",              hl.dsp.exec_cmd("playerctl next"), { locked = true })
hl.bind("XF86AudioPrev",              hl.dsp.exec_cmd("playerctl previous"), { locked = true })
hl.bind("XF86AudioPlay",              hl.dsp.exec_cmd("playerctl play-pause"), { locked = true })
hl.bind("XF86AudioPause",             hl.dsp.exec_cmd("playerctl play-pause"), { locked = true })
hl.bind("XF86MonBrightnessUp",        hl.dsp.exec_cmd("brightnessctl -e4 -n2 set 5%+"), { locked = true, repeating = true })
hl.bind("XF86MonBrightnessDown",      hl.dsp.exec_cmd("brightnessctl -e4 -n2 set 5%-"), { locked = true, repeating = true })

-- Window management
hl.bind("SUPER + Q",                  hl.dsp.window.close())
hl.bind("SUPER + V",                  hl.dsp.window.float({ action = "toggle" }))
hl.bind("SUPER + F",                  hl.dsp.window.fullscreen())
hl.bind("SUPER + P",                  hl.dsp.window.pseudo())
hl.bind("SUPER + J",                  hl.dsp.layout("togglesplit")) -- dwindle only
hl.bind("SUPER + left",               hl.dsp.focus({ direction = "left" }))
hl.bind("SUPER + right",              hl.dsp.focus({ direction = "right" }))
hl.bind("SUPER + up",                 hl.dsp.focus({ direction = "up" }))
hl.bind("SUPER + down",               hl.dsp.focus({ direction = "down" }))
hl.bind("SUPER + SHIFT + left",       hl.dsp.window.move({ direction = "left" }))
hl.bind("SUPER + SHIFT + right",      hl.dsp.window.move({ direction = "right" }))
hl.bind("SUPER + SHIFT + up",         hl.dsp.window.move({ direction = "up" }))
hl.bind("SUPER + SHIFT + down",       hl.dsp.window.move({ direction = "down" }))
hl.bind("SUPER + mouse:272",          hl.dsp.window.drag(), { mouse = true })
hl.bind("SUPER + mouse:273",          hl.dsp.window.resize(), { mouse = true })
hl.bind("SUPER + mouse_down",         hl.dsp.focus({ workspace = "e+1" }))
hl.bind("SUPER + mouse_up",           hl.dsp.focus({ workspace = "e-1" }))

-- Reload config / toggle bars & dynamic island
hl.bind("SUPER + R",                  hl.dsp.exec_cmd(island_toggle), { description = "Toggle dynamic island" })
hl.bind("SUPER + SHIFT + SPACE",      hl.dsp.exec_cmd("pkill -x waybar || waybar"), { description = "Toggle waybar" })
hl.bind("SUPER + ALT + R",            hl.dsp.exec_cmd("hyprctl reload"), { description = "Reload config" })
hl.bind("SUPER + ALT + Q",            hl.dsp.exec_cmd(island_restart), { description = "Restart dynamic island" })
hl.bind("SUPER + SHIFT + R",          hl.dsp.exec_cmd('pkill -f "^quickshell -p"'), { description = "Stop quickshell" })

-- Spotify workspace rule
hl.window_rule({
    name      = "spotify-workspace",
    match     = { class = "^([Ss]potify)$" },
    workspace = "10 silent",
})

-- WhatsApp Web workspace rule
hl.window_rule({
    name      = "whatsapp-workspace",
    match     = { class = "^(crx_hnpfjngllnobngcgfapefoaidbinmjnm)$" },
    workspace = "9 silent",
})

-- Display off
hl.bind("SUPER + SHIFT + L",          hl.dsp.exec_cmd('sleep 1 && hyprctl \'dispatch hl.dsp.dpms({ state = "off" })\''), { description = "Display off" })

-- FocusTime (screen time tracker)
hl.bind("SUPER + T",                  hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/toggle-focus-time.sh"))

-- Caffeinate toggle (prevent lock & sleep, keep screen-off timeout)
hl.bind("SUPER + I",                  hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/toggle-caffeinate.sh"), { description = "Toggle Caffeinate" })

-- Screenshots (grim + slurp are installed; grimblast is not)
hl.bind("Print",                      hl.dsp.exec_cmd('mkdir -p "$HOME/Pictures" && grim -g "$(slurp)" "$HOME/Pictures/Screenshot-$(date +%Y%m%d-%H%M%S).png"'))
hl.bind("SUPER + Print",              hl.dsp.exec_cmd('mkdir -p "$HOME/Pictures" && grim "$HOME/Pictures/Screenshot-$(date +%Y%m%d-%H%M%S).png"'))

-- Dynamic Island overview
hl.bind("SUPER + TAB",                hl.dsp.exec_cmd('qs ipc -p "$HOME/.config/quickshell/dynamic_island/shell.qml" call overview toggle'))

-- Wallpaper changer (QuickShell) - disabled in favor of nms-sky
-- hl.bind("SUPER + CTRL + SPACE",       hl.dsp.exec_cmd("$HOME/.config/hypr/scripts/wallpaper-changer.sh"), { description = "Wallpaper changer" })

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
