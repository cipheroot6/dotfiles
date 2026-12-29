-- Window and layer rules
-- Pulls opacity and blur settings from ~/.config/theme/generated/hypr-theme.lua

local theme_path = (os.getenv("HOME") or "") .. "/.config/theme/generated/hypr-theme.lua"
local ok, theme = pcall(dofile, theme_path)
if not ok or type(theme) ~= "table" then
    theme = {
        opacity_default = "0.78 0.68",
        opacity_ghostty = "1 0.87",
        ignore_alpha = 0.20,
        bar_ignore_alpha = 0.25,
    }
end

-- Default & app-specific opacity (Ghostty matches all other windows via scaled multiplier)
hl.window_rule({
    name    = "default-opacity",
    match   = { class = ".*" },
    opacity = theme.opacity_default,
})

hl.window_rule({
    name    = "spotify-opacity",
    match   = { class = "^([Ss]potify)$" },
    opacity = theme.opacity_default,
})

hl.window_rule({
    name    = "ghostty-opacity",
    match   = { class = "^com\\.mitchellh\\.ghostty$" },
    opacity = theme.opacity_ghostty,
})

-- Nautilus gets its frosted background directly from theme/generated/gtk.css,
-- so keep Hyprland opacity at 1 when active so icons & text stay crisp (no double-opacity).
hl.window_rule({
    name    = "nautilus-opacity",
    match   = { class = "^org\\.gnome\\.Nautilus$" },
    opacity = theme.opacity_ghostty,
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
    name       = "celluloid",
    match      = { class = "^io\\.github\\.celluloid_player\\.Celluloid$" },
    float      = true,
    opacity    = "1 1",
    opaque     = true,
    no_blur    = true,
    force_rgbx = true,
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
    match  = { float = true, class = "negative:^(ai-moeru-airi|org\\.gnome\\.NautilusPreviewer|scrcpy|com\\.quickbar\\.term)$" },
    size   = "75% 75%",
    center = true,
})

hl.window_rule({
    name    = "quickbar-term",
    match   = { class = "^com\\.quickbar\\.term$" },
    float   = true,
    size    = "760 420",
    move    = "44 (monitor_h-window_h-24)",
})

hl.window_rule({
    name    = "scrcpy-phone",
    match   = { class = "^scrcpy$" },
    float   = true,
    move    = "(monitor_w-window_w-48) ((monitor_h-window_h)/2+11)",
    opacity = "1 1",
    no_blur = true,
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

-- Satty (screenshot annotation)
hl.window_rule({
    name   = "satty-float",
    match  = { class = "^(com\\.gabm\\.satty)$" },
    float  = true,
    center = true,
})

-- Layer rules (No Man's Sky background & Walker)
hl.layer_rule({ name = "space-wall-noanim",     match = { namespace = "space-wall" },     no_anim = true })
hl.layer_rule({ name = "space-overview-noanim", match = { namespace = "space-overview" }, no_anim = true })
hl.layer_rule({ name = "qs-screenshot-noanim",  match = { namespace = "qs_screenshot" },  no_anim = true })
hl.layer_rule({ name = "walker-blur",           match = { namespace = "walker" },                       blur = true, ignore_alpha = theme.ignore_alpha })
hl.layer_rule({ name = "qs-overlay-blur",       match = { namespace = "qs-overlay" },                   blur = true, ignore_alpha = theme.ignore_alpha })
hl.layer_rule({ name = "quickshell-blur",       match = { namespace = "^quickshell$" },                 blur = true, ignore_alpha = theme.ignore_alpha })
hl.layer_rule({ name = "quickbar-blur",         match = { namespace = "^quickshell:quickbar$" },        blur = true, ignore_alpha = theme.bar_ignore_alpha })
hl.layer_rule({ name = "quickbar-popup-blur",       match = { namespace = "^quickshell:quickbar-popup$" },       blur = true, ignore_alpha = theme.ignore_alpha, no_anim = true })
hl.layer_rule({ name = "quickbar-right-popup-blur", match = { namespace = "^quickshell:quickbar-right-popup$" }, blur = true, ignore_alpha = theme.ignore_alpha, no_anim = true })
hl.layer_rule({ name = "quickbar-stats-blur",   match = { namespace = "^quickshell:quickbar-stats$" },  blur = true, ignore_alpha = theme.ignore_alpha, no_anim = true })
hl.layer_rule({ name = "quickbar-vault-blur",   match = { namespace = "^quickshell:quickbar-vault$" },  blur = true, ignore_alpha = theme.ignore_alpha, no_anim = true })
hl.layer_rule({ name = "sidenotch-blur",        match = { namespace = "^quickshell:sidenotch$" },       blur = true, ignore_alpha = theme.ignore_alpha })
hl.layer_rule({ name = "notifcenter-blur",      match = { namespace = "^quickshell:notifcenter$" },     blur = true, ignore_alpha = theme.ignore_alpha })
hl.layer_rule({ name = "waybar-blur",           match = { namespace = "waybar" },                       blur = true, ignore_alpha = theme.bar_ignore_alpha })
