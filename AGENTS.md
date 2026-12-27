# dotfiles

**Arch Linux** · **Hyprland (Lua + hyprimate)** · **QuickShell** · **Clear Frosted Glass**

## OVERVIEW

Personal Arch Linux dotfiles organized by app/component at the top level. Driven by Hyprland with Lua configuration (`hypr/*.lua`) and the `hyprimate` C++26 animation plugin, a full **QuickShell** desktop suite (`quickshell/` — `quickbar`, `dynamic_island`, `sidenotch`, `notifcenter`, `lockscreen`, `screenshot`, `screentime`, `clipboard`, `emoji`, `hyprquickpaper`, `usbguard`), centralized **Clear Frosted Glass** theming (`theme/`), **Ghostty** + **Kitty** terminals, **Neovim** (LazyVim + `smear-cursor.nvim`), **Zsh** + **Starship**, and a RAM-only encryption vault (`scripts/enc`, `scripts/dec`).

## STRUCTURE

```
./
├── .github/workflows/        # Arch Linux CI (ci.yml) & v* binary releases (release.yml)
├── hypr/                     # Hyprland Lua config (hyprland.lua, bindings.lua, autostart.lua, rules.lua, looknfeel.lua, etc.)
│   └── scripts/              # Hyprland helpers (toggle-record.sh, toggle-caffeinate.sh, dpms-wake-allowlist.py, vpn.sh, etc.)
├── hyprimate/                # C++26 Hyprland compositor animation plugin (CMake + tools/dev.py)
├── quickshell/               # QuickShell QML/C++ desktop suite
│   ├── dynamic_island/       # Dynamic Island overlay, C++ IslandBackend, Python lyrics/AI helpers, & Qt6 config-app
│   ├── quickbar/             # Status bar (`shell.qml`, `qml/{effects,popups,vault}/`, `scripts/`, `shaders/`)
│   ├── lockscreen/           # On-demand QuickShell lockscreen (lock.sh + media/timers island)
│   ├── sidenotch/            # Side notch panel
│   ├── notifcenter/          # Notification center
│   ├── screenshot/           # Unified screenshot & recording overlay (`shell.qml`, `settings.qml`, `qml/`, `scripts/`, `shaders/`)
│   ├── screentime/           # Screen time manager UI (serpantinum-core)
│   ├── clipboard/ & emoji/   # Clipboard history & emoji picker overlays
│   ├── hyprquickpaper/       # Wallpaper switcher & layout settings
│   └── usbguard/             # USBGuard prompt watcher
├── theme/                    # Centralized "Clear Frosted Glass" theme (theme.json + apply.py -> generated/)
├── sddm/frosted-glass/       # SDDM login theme
├── ghostty/                  # Ghostty config + cursor shaders
├── kitty/                    # Kitty config (cursor_trail + skwd-theme.conf)
├── nvim/                     # LazyVim config (smear-cursor.nvim + Clear Frosted Glass catppuccin theme)
├── zsh/                      # .zshrc + modular zsh/zsh/*.zsh (aliases, env, keybinds, plugins, tools)
├── starship/                 # Starship prompt config
├── walker/ & elephant/       # App launcher & clipboard provider
├── systemd/user/             # Custom user services (serpantinum, usbguard-prompt, elephant, kdeconnect restart)
├── gtk-3.0/ & gtk-4.0/       # GTK3/GTK4 settings & CSS
├── qt6ct/, yazi/, btop/, cava/, fastfetch/, spicetify/, vesktop/, skwd-wall/, nautilus/
├── xdg-desktop-portal/       # hyprland-portals.conf
├── flags/                    # Wayland Electron/Chromium flags (helium-browser, spotify)
├── git/                      # .gitconfig
├── scripts/                  # RAM-only enc/dec vault (v5.2) & fuzyfinder.sh
├── wallpaper_changer/        # Standalone QML wallpaper changer
└── bg/                       # Curated wallpaper collection
```

## WHERE TO LOOK

| Task | Location |
|------|----------|
| Hyprland entry & keybinds | `hypr/hyprland.lua`, `hypr/bindings.lua` |
| App autostart & window rules | `hypr/autostart.lua`, `hypr/rules.lua` |
| Central theme source & generator | `theme/theme.json`, `theme/apply.py`, `theme/generated/` |
| QuickShell status bar & phone scripts | `quickshell/quickbar/shell.qml`, `quickshell/quickbar/qml/`, `quickshell/quickbar/scripts/` |
| QuickShell screenshot & recorder | `quickshell/screenshot/shell.qml`, `quickshell/screenshot/settings.qml`, `quickshell/screenshot/qml/`, `quickshell/screenshot/scripts/` |
| Dynamic Island QML & C++ backend | `quickshell/dynamic_island/qml/`, `quickshell/dynamic_island/backend/` |
| Dynamic Island Settings App | `quickshell/dynamic_island/config-app/`, `quickshell/dynamic_island/open-settings.sh` |
| QuickShell lockscreen | `quickshell/lockscreen/lock.sh`, `quickshell/lockscreen/shell.qml` |
| Hyprimate plugin | `hyprimate/CMakeLists.txt`, `hyprimate/tools/dev.py` |
| ZSH config | `zsh/.zshrc`, `zsh/zsh/` |
| Neovim plugins & theme | `nvim/lua/plugins/theme.lua`, `nvim/lua/plugins/smear-cursor.lua` |
| Encryption vault | `scripts/enc`, `scripts/dec` |
| CI & Release workflows | `.github/workflows/ci.yml`, `.github/workflows/release.yml` |

## CONVENTIONS

- **Theme**: **Clear Frosted Glass** defined in `theme/theme.json` (`#10121a` base, `#e6eaf2` text, `#ffffff` accent). Run `python3 theme/apply.py` to regenerate `theme/generated/{ghostty.conf,gtk.css,hypr-theme.lua,quickshell.json,theme.css}`.
- **Compositor**: Hyprland configured in Lua (`hypr/*.lua`) with `hyprimate.so` for window animations.
- **Symlinks**: `~/.config/<app>` directories, `~/.zshrc`, `~/.gitconfig`, and custom `systemd/user` unit files are symlinked directly into this repository.
- **Idle/GPU hygiene**: Avoid `custom-shader-animation = always` in Ghostty; keep QuickShell `FrameAnimation` loops gated to open popups/panels.

## COMMANDS

- **Apply Central Theme**:
  ```bash
  python3 theme/apply.py
  ```
- **Build Dynamic Island C++ Backend & Config App**:
  ```bash
  cmake -B quickshell/dynamic_island/build -S quickshell/dynamic_island -G Ninja
  cmake --build quickshell/dynamic_island/build --parallel
  ctest --test-dir quickshell/dynamic_island/build --output-on-failure
  ```
- **Build & Check Hyprimate**:
  ```bash
  (cd hyprimate && python3 tools/dev.py check)
  ```
- **Encrypt / Decrypt Files**:
  ```bash
  scripts/enc -c aes-256-gcm -z zstd /path/to/target
  scripts/dec /path/to/target.enc
  ```
