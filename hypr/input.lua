-- Control your input devices
-- See https://wiki.hypr.land/configuring/core/config-options/

hl.config({
    input = {
        kb_options         = "caps:capslock",
        repeat_rate        = 40,
        repeat_delay       = 600,
        numlock_by_default = true,
        sensitivity        = 0.35,

        touchpad = {
            clickfinger_behavior = true,
            scroll_factor        = 0.4,
            drag_3fg             = 0,
        },
    },
    cursor = {
        hide_on_key_press = true,
        inactive_timeout  = 5,
    },
    gestures = {
        workspace_swipe_use_r = true,
    },
})
