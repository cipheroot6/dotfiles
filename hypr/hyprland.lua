-- Hyprland Lua configuration
-- See https://wiki.hypr.land/configuring/

-- Load modular configs
require("mocha")
require("monitors")
require("input")
require("bindings")
require("looknfeel")
require("autostart")

-- Environment variables
hl.env("XCURSOR_THEME", "catppuccin-mocha-dark-cursors")
hl.env("XCURSOR_SIZE", "24")

-- Personal window rules
hl.window_rule({
    name  = "loupe-float",
    match = { class = "org.gnome.Loupe" },
    float = true,
})

hl.window_rule({
    name  = "celluloid-float",
    match = { class = "io.github.celluloid_player.Celluloid" },
    float = true,
})
