-- Hyprland Lua configuration
-- See https://wiki.hypr.land/configuring/

-- Environment variables
hl.env("XCURSOR_THEME", "catppuccin-mocha-dark-cursors")
hl.env("XCURSOR_SIZE", "24")
-- Prevent GTK 4.24+ from suppressing Hyprland blur on Ghostty, Nautilus, and all GTK4 apps
hl.env("GDK_WAYLAND_DISABLE", "ext_background_effect_manager_v1")
-- Removed GTK_THEME=Adwaita:dark so GTK4/libadwaita loads ~/.config/gtk-4.0/gtk.css
-- Dark mode is already set via gsettings (color-scheme = 'prefer-dark').

-- Load modular configs
require("mocha")
require("monitors")
require("input")
require("looknfeel")
require("rules")
require("bindings")
require("autostart")
