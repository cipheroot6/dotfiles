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

-- Render XWayland apps (e.g. VirtualBox) at native resolution instead of upscaling
hl.config({
    xwayland = {
        force_zero_scaling = true,
    },
})
