# 🌌 Cipheroot's Dotfiles

<p align="center">
  <strong>Arch Linux · Hyprland (Lua + Hyprimate) · QuickShell · Clear Frosted Glass</strong>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/OS-Arch_Linux-1793D1?style=for-the-badge&logo=arch-linux&logoColor=white&labelColor=161924" alt="Arch Linux">
  <img src="https://img.shields.io/badge/WM-Hyprland_Lua-33ccff?style=for-the-badge&logo=hyprland&logoColor=white&labelColor=161924" alt="Hyprland">
  <img src="https://img.shields.io/badge/Shell-QuickShell-89b4fa?style=for-the-badge&logo=qt&logoColor=white&labelColor=161924" alt="QuickShell">
  <img src="https://img.shields.io/badge/Theme-Clear_Frosted_Glass-e6eaf2?style=for-the-badge&logoColor=white&labelColor=161924" alt="Clear Frosted Glass">
  <img src="https://img.shields.io/badge/Terminals-Ghostty_%2B_Kitty-a6e3a1?style=for-the-badge&logo=gnubash&logoColor=white&labelColor=161924" alt="Ghostty + Kitty">
  <img src="https://img.shields.io/badge/Editor-Neovim_LazyVim-57A143?style=for-the-badge&logo=neovim&logoColor=white&labelColor=161924" alt="Neovim">
</p>

<p align="center">
  <a href="#-the-rice"><kbd>The Rice</kbd></a> •
  <a href="#-quickshell-suite"><kbd>QuickShell Suite</kbd></a> •
  <a href="#-under-the-hood"><kbd>Under the Hood</kbd></a> •
  <a href="#-repository-layout"><kbd>Layout</kbd></a> •
  <a href="#-setup"><kbd>Setup</kbd></a>
</p>

---

A daily-driver **Arch Linux** desktop built from the ground up around a single **Clear Frosted Glass** aesthetic — combining a **Lua-configured Hyprland** compositor, a **C++26 window animation plugin**, and an **all-QuickShell** desktop UI with custom GLSL shaders.

---

## ✨ The Rice

Every layer of the desktop shares the same translucent dark-glass language (`#10121a` base, `#e6eaf2` text, `#ffffff` accents, `16px` rounding, `1px` hairline borders, and `5px / 2-pass` compositor blur):

* **🎨 Single-Source Theme Engine (`theme/`)**: `theme/theme.json` defines every color, opacity (`0.24` bar, `0.28` panels & Ghostty, `0.56`/`0.48` windows), blur curve, and font. Running `python3 theme/apply.py` regenerates synchronized configs for **Hyprland**, **QuickShell**, **Ghostty**, and **GTK3/GTK4** in one command.
* **⚡ Hyprland in Lua + Hyprimate (`hypr/`, `hyprimate/`)**: Modular Lua compositor config (`autostart.lua`, `bindings.lua`, `looknfeel.lua`, `rules.lua`) paired with **Hyprimate**, a custom **C++26** compositor plugin for fluid window animations.
* **💻 Terminals & Editor (`ghostty/`, `kitty/`, `nvim/`)**:
  * **Ghostty** (`0.28` frosted opacity, VictorMono Nerd Font) + **Kitty** (`cursor_trail` glide) + **Zsh & Starship**.
  * **Neovim (LazyVim)** themed to match the frosted glass palette (`catppuccin` transparent overrides) with `smear-cursor.nvim`.
* **🧩 Consistent System Surface**: Matching **SDDM** login screen (`sddm/frosted-glass/`), **Walker** + **Elephant** launcher, **Yazi**, **Btop**, **Cava**, **Fastfetch**, **Spicetify**, and **Vesktop**.

---

## 🏝️ QuickShell Suite

Instead of stitching together disparate bars and notification daemons, the entire desktop shell lives in `quickshell/` as a cohesive QML/C++ suite:

| Module | What it does |
| :--- | :--- |
| **`quickbar`** | Frosted top bar with Music, Weather, Battery, System Stats, `EventHorizonVault`, custom GLSL/QSB shaders (`blackhole.frag`, `liquid_plasma.frag`, `metaball.frag`), and KDE Connect phone/earbuds/mirroring scripts. |
| **`dynamic_island`** | Morphing top capsule with 27+ QML layers, live LRCLib synced lyrics, C++ `IslandBackend` (DBus, udev, NetworkManager, Bluetooth pairing), AI prompt helpers, and a standalone Qt6 `dynamic-island-config-app`. |
| **`lockscreen`** | On-demand frosted lockscreen with analog clock and live media/timer island (`lock.sh`). |
| **`sidenotch` & `notifcenter`** | Slide-out side notch and notification center. |
| **`screenshot` & `screentime`** | Unified capture/recording overlay (`gpu-screen-recorder`) and `serpantinum` screen time manager. |
| **`clipboard`, `emoji`, `hyprquickpaper`, `usbguard`** | Clipboard history, emoji picker, wallpaper & layout switcher, and USBGuard prompt watcher. |

---

## 🔐 Under the Hood

* **RAM-Only Encryption Vault v5.2 (`scripts/enc`, `scripts/dec`)**: Zero-disk-residue encryption operating strictly inside `/dev/shm` (100 MiB cap) with Argon2id KDF, AES-256-GCM / ChaCha20, HMAC-SHA256 verification, and 10 compression formats.
* **Idle & GPU Hygiene**: QuickShell `FrameAnimation` loops are gated to open popups/panels so idle GPU usage stays near zero.
* **Arch Linux CI & Prebuilt Releases (`.github/workflows/`)**: Automated Arch container CI (`ci.yml`) covering shell/Python/Lua/QML/GLSL/config validation, `dynamic_island` CTest, `hyprimate` C++26 checks, and headless Neovim verification — plus `v*` tag releases (`release.yml`) publishing prebuilt `x86_64` binaries (`hyprimate.so`, `IslandBackend`, `dynamic-island-config-app`).

---

## 🛠️ Repository Layout

```text
./
├── .github/workflows/        # Arch Linux CI (ci.yml) & v* binary releases (release.yml)
├── hypr/                     # Hyprland Lua configs & helper scripts
├── hyprimate/                # C++26 Hyprland animation plugin
├── quickshell/               # Complete QuickShell QML/C++ desktop suite
├── theme/                    # Clear Frosted Glass central theme (theme.json + apply.py)
├── sddm/frosted-glass/       # SDDM login theme
├── ghostty/ & kitty/         # Terminal configs
├── nvim/                     # LazyVim + smear-cursor.nvim + frosted glass theme
├── zsh/ & starship/          # Zsh modules (.zshrc, aliases, env, keybinds) & Starship prompt
├── walker/ & elephant/       # App launcher & clipboard provider
├── systemd/user/             # Custom user systemd services
├── gtk-3.0/, gtk-4.0/, qt6ct/, yazi/, btop/, cava/, fastfetch/, spicetify/, vesktop/, skwd-wall/, nautilus/
├── xdg-desktop-portal/       # hyprland-portals.conf
├── flags/ & git/             # Wayland Electron flags & .gitconfig
├── scripts/                  # RAM-only enc/dec vault (v5.2) & fuzyfinder.sh
├── wallpaper_changer/        # Standalone QML wallpaper changer
└── bg/                       # Curated wallpaper collection
```

---

## 📥 Setup

### 1. Clone & Symlink
```bash
git clone https://github.com/cipheroot6/dotfiles.git ~/Projects/dotfiles
DOT=~/Projects/dotfiles

ln -sfn "$DOT/zsh/.zshrc" ~/.zshrc
ln -sfn "$DOT/git/.gitconfig" ~/.gitconfig
for dir in hypr cava ghostty kitty fastfetch nautilus quickshell theme nvim walker elephant gtk-3.0 gtk-4.0 qt6ct yazi btop spicetify vesktop skwd-wall; do
  ln -sfn "$DOT/$dir" ~/.config/"$dir"
done
ln -sfn "$DOT/zsh/zsh" ~/.config/zsh
ln -sfn "$DOT/starship/starship.toml" ~/.config/starship.toml
ln -sfn "$DOT/xdg-desktop-portal/hyprland-portals.conf" ~/.config/xdg-desktop-portal/hyprland-portals.conf
ln -sfn "$DOT/flags/helium-browser-flags.conf" ~/.config/helium-browser-flags.conf
ln -sfn "$DOT/flags/spotify-flags.conf" ~/.config/spotify-flags.conf
```

### 2. Build Native Components *(or grab prebuilt binaries from Releases)*
```bash
# Dynamic Island C++ backend & config app
cmake -B quickshell/dynamic_island/build -S quickshell/dynamic_island -G Ninja
cmake --build quickshell/dynamic_island/build --parallel

# Hyprimate compositor plugin
cmake -B hyprimate/build -S hyprimate -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build hyprimate/build --target hyprimate --parallel
```

### 3. Apply Central Theme
```bash
python3 theme/apply.py
```

### 4. Encryption Vault
```bash
scripts/enc -c aes-256-gcm -z zstd /path/to/target
scripts/dec /path/to/target.enc
```
