-- Look and feel configuration
-- See https://wiki.hypr.land/configuring/core/config-options/

hl.config({
    general = {
        gaps_in = 3,
        gaps_out = 5,
    },
    decoration = {
        rounding = 35,
    },
    misc = {
        key_press_enables_dpms = true,
        mouse_move_enables_dpms = true,
    },
})

hl.window_rule({
    name    = "default-opacity",
    match   = { class = ".*" },
    opacity = "0.75 0.65",
})

hl.window_rule({
    name    = "spotify-opacity",
    match   = { class = "spotify" },
    opacity = "0.60 0.60",
})

hl.window_rule({
    name    = "ghostty-opacity",
    match   = { class = "com.mitchellh.ghostty" },
    opacity = "1 0.70",
})

hl.window_rule({
    name    = "loupe-opacity",
    match   = { class = "org.gnome.Loupe" },
    opacity = "1 1",
})

hl.window_rule({
    name    = "celluloid-opacity",
    match   = { class = "io.github.celluloid_player.Celluloid" },
    opacity = "1 1",
})

hl.window_rule({
    name   = "floating-size",
    match  = { float = true },
    size   = "75% 75%",
    center = true,
})
