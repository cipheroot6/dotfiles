-- See https://wiki.hypr.land/configuring/core/monitors/
-- List current monitors and resolutions possible: hyprctl monitors

-- Optimized for retina-class 2x displays
hl.env("GDK_SCALE", "1")

hl.monitor({
    output   = "",
    mode     = "preferred",
    position = "auto",
    scale    = "auto",
})
