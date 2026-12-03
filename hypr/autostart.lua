-- Extra autostart processes
-- See https://wiki.hypr.land/configuring/core/autostart/

hl.on("hyprland.start", function()
    -- Set cursor theme directly with Hyprland
    hl.exec_cmd("hyprctl setcursor catppuccin-mocha-dark-cursors 24")
    hl.exec_cmd("hyprpm reload -n")

    hl.exec_cmd('[ -x "$HOME/.scripts/hot-corners.sh" ] && "$HOME/.scripts/hot-corners.sh"')
    hl.exec_cmd("/usr/bin/kdeconnectd")
    hl.exec_cmd("sleep 3 && kdeconnect-indicator")
    hl.exec_cmd("waybar")
    hl.exec_cmd('QML2_IMPORT_PATH="$HOME/.config/quickshell/dynamic_island" quickshell -p "$HOME/.config/quickshell/dynamic_island/shell.qml"')
    -- Disabled in favor of nms-sky shader wallpaper
    hl.exec_cmd('quickshell -p "$HOME/.config/quickshell/wallpaper_changer/shell.qml"')
    -- hl.exec_cmd("qs -c nms-sky")
    hl.exec_cmd("hypridle")
    hl.exec_cmd("LD_PRELOAD=/usr/lib/spotify-adblock.so spotify --uri=%U")
    hl.exec_cmd("/opt/helium-browser-bin/helium-wrapper --profile-directory=Default --app-id=hnpfjngllnobngcgfapefoaidbinmjnm")
end)
