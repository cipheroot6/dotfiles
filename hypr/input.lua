-- Control your input devices
-- See https://wiki.hypr.land/configuring/core/config-options/

hl.config({
    input = {
        -- kb_layout = "us,dk,eu",
        kb_options         = "caps:capslock",
        repeat_rate        = 40,
        repeat_delay       = 600,
        numlock_by_default = true,
        sensitivity        = 0.35,

        touchpad = {
            -- natural_scroll = true,
            clickfinger_behavior = true,
            scroll_factor        = 0.4,
            -- disable_while_typing = false,
            drag_3fg             = 1,
        },
    },
})

-- Scroll nicely in the terminal
hl.window_rule({
    name            = "scroll-touchpad-terminal",
    match           = { class = "(Alacritty|kitty)" },
    scroll_touchpad = 1.5,
})

hl.window_rule({
    name            = "scroll-touchpad-ghostty",
    match           = { class = "com.mitchellh.ghostty" },
    scroll_touchpad = 0.2,
})
