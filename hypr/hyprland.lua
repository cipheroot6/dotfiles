-- Hyprland Lua configuration
-- See https://wiki.hypr.land/configuring/

-- Environment variables
hl.env("XCURSOR_THEME", "catppuccin-mocha-dark-cursors")
hl.env("XCURSOR_SIZE", "24")
hl.env("GTK_THEME", "Adwaita:dark")

-- Load modular configs
require("mocha")
require("monitors")
require("input")
require("looknfeel")
require("rules")
require("bindings")
require("autostart")
