-- Window and layer rules
-- See https://wiki.hypr.land/configuring/core/window-rules/

-- Default & app-specific opacity
hl.window_rule({
    name    = "default-opacity",
    match   = { class = ".*" },
    opacity = "0.65 0.55",
})

hl.window_rule({
    name    = "spotify-opacity",
    match   = { class = "^([Ss]potify)$" },
    opacity = "0.60 0.60",
})

hl.window_rule({
    name    = "ghostty-opacity",
    match   = { class = "^com\\.mitchellh\\.ghostty$" },
    opacity = "1 0.70",
})

hl.window_rule({
    name    = "virtualbox-opacity",
    match   = { class = "^([Vv]irtual[Bb]ox.*|Oracle VirtualBox.*)$" },
    opacity = "1 1",
    opaque  = true,
    no_blur = true,
})

-- Floating & media viewer rules
hl.window_rule({
    name    = "loupe",
    match   = { class = "^org\\.gnome\\.Loupe$" },
    float   = true,
    opacity = "1 1",
})

hl.window_rule({
    name    = "celluloid",
    match   = { class = "^io\\.github\\.celluloid_player\\.Celluloid$" },
    float   = true,
    opacity = "1 1",
})

hl.window_rule({
    name    = "gthumb",
    match   = { class = "^org\\.gnome\\.gthumb$" },
    float   = true,
    opacity = "1 1",
})

hl.window_rule({
    name  = "walker-float",
    match = { title = "^Walker$" },
    float = true,
})

hl.window_rule({
    name   = "floating-size",
    match  = { float = true, class = "negative:^(ai-moeru-airi|org\\.gnome\\.NautilusPreviewer)$" },
    size   = "75% 75%",
    center = true,
})

hl.window_rule({
    name     = "sushi",
    match    = { class = "^org\\.gnome\\.NautilusPreviewer$" },
    float    = true,
    opacity  = "1 1",
    size     = "1024 576",
    min_size = "960 560",
    center   = true,
})

hl.window_rule({
    name    = "airi-companion",
    match   = { class = "^ai-moeru-airi$" },
    float   = true,
    pin     = true,
    opacity = "1 1",
    size    = "420 560",
})

-- Workspace assignments
hl.window_rule({
    name      = "spotify-workspace",
    match     = { class = "^([Ss]potify)$" },
    workspace = "10 silent",
})

hl.window_rule({
    name      = "whatsapp-workspace",
    match     = { class = "^(chrome-hnpfjngllnobngcgfapefoaidbinmjnm-Default|crx_hnpfjngllnobngcgfapefoaidbinmjnm)$" },
    workspace = "9 silent",
})

-- Touchpad scroll multipliers
hl.window_rule({
    name            = "scroll-touchpad-terminal",
    match           = { class = "^(Alacritty|kitty)$" },
    scroll_touchpad = 1.5,
})

hl.window_rule({
    name            = "scroll-touchpad-ghostty",
    match           = { class = "^com\\.mitchellh\\.ghostty$" },
    scroll_touchpad = 0.2,
})

-- Layer rules (No Man's Sky background & Walker)
hl.layer_rule({ name = "space-wall-noanim",     match = { namespace = "space-wall" },     no_anim = true })
hl.layer_rule({ name = "space-overview-noanim", match = { namespace = "space-overview" }, no_anim = true })
hl.layer_rule({ name = "walker-blur",           match = { namespace = "walker" },         blur = true, ignore_alpha = 0.2 })
hl.layer_rule({ name = "qs-overlay-blur",       match = { namespace = "qs-overlay" },     blur = true, ignore_alpha = 0.2 })
hl.layer_rule({ name = "quickshell-blur",       match = { namespace = "quickshell" },     blur = true, ignore_alpha = 0.2 })
hl.layer_rule({ name = "waybar-blur",           match = { namespace = "waybar" },         blur = true, ignore_alpha = 0.35 })
