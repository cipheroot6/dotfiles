-- Look and feel configuration
-- Pulls colors, rounding, borders, and blur from ~/.config/theme/generated/hypr-theme.lua
-- Edit ~/.config/theme/theme.json and run ~/.config/theme/apply.py to change.

local theme_path = (os.getenv("HOME") or "") .. "/.config/theme/generated/hypr-theme.lua"
local ok, theme = pcall(dofile, theme_path)
if not ok or type(theme) ~= "table" then
    theme = {
        active_border = "rgba(ffffffff)",
        inactive_border = "rgba(ffffff33)",
        shadow_color = "rgba(0b0d1877)",
        rounding = 16,
        border_size = 1,
        gaps_in = 4,
        gaps_out = 6,
        dim_inactive = true,
        dim_strength = 0.12,
        blur = {
            enabled = true,
            size = 4,
            passes = 2,
            noise = 0.015,
            contrast = 0.95,
            brightness = 0.95,
            vibrancy = 0.25,
            vibrancy_darkness = 0.2,
            popups = true,
        },
    }
end

local saved_layout = "dwindle"
local saved_scroll_width = 0.5
do
    local lf = io.open((os.getenv("HOME") or "") .. "/.local/state/quickshell/hypr-layout.txt", "r")
    if lf then
        local val = (lf:read("*a") or ""):match("^%s*(%a+)%s*$")
        lf:close()
        if val == "scrollf" then
            saved_layout = "scrolling"
            saved_scroll_width = 1.0
        elseif val == "dwindle" or val == "master" or val == "scrolling" then
            saved_layout = val
            saved_scroll_width = 0.5
        end
    end
end

hl.config({
    general = {
        layout = saved_layout,
        gaps_in = theme.gaps_in,
        gaps_out = theme.gaps_out,
        border_size = theme.border_size,
        resize_on_border = true,
        col = {
            active_border = theme.active_border,
            inactive_border = theme.inactive_border,
        },
    },
    scrolling = {
        column_width = saved_scroll_width,
    },
    decoration = {
        rounding = theme.rounding,
        dim_inactive = theme.dim_inactive,
        dim_strength = theme.dim_strength,
        wobble = { enabled = false },
        shadow = {
            enabled = true,
            range = 24,
            render_power = 3,
            color = theme.shadow_color,
        },
        blur = theme.blur,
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
        key_press_enables_dpms = false,
        mouse_move_enables_dpms = false,
    },
})
