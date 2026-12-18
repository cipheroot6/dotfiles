# hypr/

Hyprland Wayland compositor configuration (Hyprland Lua API + companion `.conf` files).

## STRUCTURE

```
hypr/
├── hyprland.lua            # Entry point: env vars → requires modular Lua configs
├── monitors.lua            # Display config + GDK_SCALE
├── input.lua               # Keyboard, touchpad, and cursor settings
├── looknfeel.lua           # Gaps, rounding, hyprimate animations, DPMS misc
├── rules.lua               # All window rules and layer rules (ordered cleanly)
├── bindings.lua            # Super-based keybinds, gestures, media & screenshots
├── autostart.lua           # Startup apps/daemons on `hyprland.start`
├── mocha.lua               # Catppuccin Mocha RGB table for Lua configs
├── mocha.config            # Catppuccin Mocha color variables (sourced by hyprlock.conf)
├── hypridle.conf           # Default idle/lock/DPMS/suspend timeouts
├── hypridle-caffeinate.conf# Caffeinate idle profile (DPMS only; lock & suspend off)
├── hyprlock.conf           # Lock screen with avatar, media card, and GitHub widget
├── hyprsunset.conf         # Night light identity profile (disabled unless launched)
├── xdph.conf               # xdg-desktop-portal-hyprland screencopy/picker config
└── scripts/                # Shell/Python helpers (VPN, hot corners, recording, lock widgets)
```

## WHERE TO LOOK

| File | Purpose |
|------|---------|
| `hyprland.lua` | Orchestrator — sets env vars and loads modules in order |
| `rules.lua` | Single place for all `hl.window_rule` and `hl.layer_rule` definitions |
| `bindings.lua` | Keybindings, touchpad gestures, cyclic focus, screenshot commands |
| `autostart.lua` | Startup tasks; `scripts/planet.sh` toggles `nms-sky` / `skwd-daemon` here |
| `mocha.config` | Catppuccin Mocha palette sourced by `hyprlock.conf` |

## CONVENTIONS

- **Modular Lua**: Settings live in `monitors.lua`, `input.lua`, `looknfeel.lua`; all window/layer rules live in `rules.lua`; keybinds/gestures live in `bindings.lua`.
- **Rule ordering**: `rules.lua` defines `default-opacity` first, app-specific overrides after, and `floating-size` excludes `ai-moeru-airi` (plus `airi-companion` follows it) so custom floating sizes are preserved.
- **`autostart.lua` ↔ `scripts/planet.sh`**: Keep `hl.exec_cmd("setpriv --ambient-caps -all /usr/bin/skwd-daemon")` and `-- hl.exec_cmd("qs -c nms-sky")` in their exact single-line format so `planet.sh` can toggle them safely.
- **Self-contained commands**: `bindings.lua` and `autostart.lua` only invoke binaries installed on this host (no Omarchy helpers).
