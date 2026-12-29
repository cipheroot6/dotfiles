-- Extra autostart processes
-- See https://wiki.hypr.land/configuring/core/autostart/

hl.on("hyprland.start", function()
    -- Set cursor theme directly with Hyprland
    hl.exec_cmd("hyprctl setcursor catppuccin-mocha-dark-cursors 24")
    -- (Removed GTK_THEME propagation so GTK4/libadwaita honors ~/.config/gtk-4.0/gtk.css)
    hl.exec_cmd("hyprctl plugin load " .. (os.getenv("HOME") or "") .. "/Projects/dotfiles/hyprimate/build/hyprimate.so")

    -- Replaced by transparent event-driven hot corners in quickshell/quickbar/shell.qml
    -- hl.exec_cmd("$HOME/.config/hypr/scripts/hot-corners.sh")
    hl.exec_cmd("$HOME/.config/hypr/scripts/vpn.sh connect")
    hl.exec_cmd("systemctl --user start app-org.kde.kdeconnect.daemon@autostart.service || /usr/bin/kdeconnectd")
    hl.exec_cmd("sleep 3 && kdeconnect-indicator")
    hl.exec_cmd('quickshell -p "$HOME/.config/quickshell/quickbar/shell.qml"')
    hl.exec_cmd('QML2_IMPORT_PATH="$HOME/.config/quickshell/dynamic_island" quickshell -p "$HOME/.config/quickshell/dynamic_island/shell.qml"')
    hl.exec_cmd('quickshell -p "$HOME/.config/quickshell/sidenotch/shell.qml"')
    -- Wallpaper daemon (awww)
    hl.exec_cmd("awww-daemon")
    -- hl.exec_cmd("qs -c nms-sky")
    hl.exec_cmd("hypridle")
    hl.exec_cmd("walker --gapplication-service")
    hl.exec_cmd("$HOME/.local/bin/spotify-sandboxed")
end)
