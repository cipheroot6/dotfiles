-- Look and feel configuration
-- See https://wiki.hypr.land/configuring/core/config-options/

hl.config({
    general = {
        gaps_in = 3,
        gaps_out = 5,
        resize_on_border = true,
        col = {
            active_border = "rgba(ffffff66)",
            inactive_border = "rgba(ffffff1a)",
        },
    },
    decoration = {
        rounding = 35,
        wobble = { enabled = false },
        blur = {
            enabled = true,
            size = 6,
            passes = 2,
            vibrancy = 0.15,
            popups = true,
        },
    },
    plugin = {
        hyprimate = {
            window = {
                style = "smoke", -- liquid, cloth, paper, swarm, bubble, smoke, burn, construction
            },
            workspace = {
                enabled = true,
                style = "planet_hop", -- rotation, planet_hop, cube, lava
            },
        },
    },
    misc = {
        key_press_enables_dpms = true,
        mouse_move_enables_dpms = true,
    },
})
