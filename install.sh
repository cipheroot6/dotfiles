#!/usr/bin/env bash
set -euo pipefail

DOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BACKUP_DIR="$HOME/.dotfiles_backup/$(date +%Y%m%d-%H%M%S)"
REPO_SLUG="cipheroot6/dotfiles"

DO_BUILD=0
DO_RELEASE=0
DO_SYSTEMD=1

usage() {
    cat <<'EOF'
Usage: ./install.sh [OPTIONS]

Options:
  --build       Build hyprimate.so and quickshell/dynamic_island from source
  --release     Download prebuilt Arch x86_64 binaries from latest GitHub Release
  --no-systemd  Skip enabling systemd --user services
  -h, --help    Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build) DO_BUILD=1 ;;
        --release) DO_RELEASE=1 ;;
        --no-systemd) DO_SYSTEMD=0 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage; exit 1 ;;
    esac
    shift
done

link_item() {
    local src="$1"
    local dst="$2"
    mkdir -p "$(dirname "$dst")"

    if [[ -L "$dst" ]]; then
        if [[ "$(readlink "$dst")" == "$src" ]]; then
            return 0
        fi
        rm -f "$dst"
    elif [[ -e "$dst" ]]; then
        mkdir -p "$BACKUP_DIR"
        mv "$dst" "$BACKUP_DIR/$(basename "$dst")"
        echo "Backed up $dst -> $BACKUP_DIR/"
    fi

    ln -s "$src" "$dst"
    echo "Linked $dst -> $src"
}

echo "==> Symlinking home & ~/.config items..."
link_item "$DOT/zsh/.zshrc" "$HOME/.zshrc"
link_item "$DOT/git/.gitconfig" "$HOME/.gitconfig"

for dir in \
    hypr cava ghostty kitty fastfetch nautilus quickshell theme nvim \
    walker elephant gtk-3.0 gtk-4.0 qt6ct yazi btop spicetify vesktop skwd-wall
do
    link_item "$DOT/$dir" "$HOME/.config/$dir"
done

link_item "$DOT/zsh/zsh" "$HOME/.config/zsh"
link_item "$DOT/starship/starship.toml" "$HOME/.config/starship.toml"
link_item "$DOT/xdg-desktop-portal/hyprland-portals.conf" "$HOME/.config/xdg-desktop-portal/hyprland-portals.conf"
link_item "$DOT/flags/helium-browser-flags.conf" "$HOME/.config/helium-browser-flags.conf"
link_item "$DOT/flags/spotify-flags.conf" "$HOME/.config/spotify-flags.conf"

echo "==> Symlinking custom systemd user units..."
for unit in \
    elephant.service \
    polkit-agent.service \
    usbguard-prompt.service \
    serpantinum-screentime.service \
    serpantinum-clipboard.service \
    app-org.kde.kdeconnect.daemon@autostart.service.d/restart.conf
do
    link_item "$DOT/systemd/user/$unit" "$HOME/.config/systemd/user/$unit"
done

if [[ "$DO_SYSTEMD" -eq 1 ]] && command -v systemctl >/dev/null 2>&1; then
    echo "==> Enabling systemd --user services..."
    systemctl --user daemon-reload || true
    for svc in elephant.service polkit-agent.service usbguard-prompt.service serpantinum-screentime.service serpantinum-clipboard.service; do
        systemctl --user enable "$svc" || true
    done
fi

if command -v python3 >/dev/null 2>&1; then
    echo "==> Generating Clear Frosted Glass theme files..."
    python3 "$DOT/theme/apply.py"
fi

if [[ "$DO_RELEASE" -eq 1 ]]; then
    echo "==> Downloading latest prebuilt binaries from GitHub Releases..."
    tmp_dir="$(mktemp -d)"
    trap 'rm -rf "$tmp_dir"' EXIT
    curl -fsSL "https://github.com/$REPO_SLUG/releases/latest/download/dotfiles-arch-x86_64.tar.gz" -o "$tmp_dir/bin.tar.gz"
    tar -C "$DOT" -xzf "$tmp_dir/bin.tar.gz"
    if [[ -f "$DOT/bin/dynamic-island-config-app" ]]; then
        mkdir -p "$HOME/.local/bin"
        ln -sfn "$DOT/bin/dynamic-island-config-app" "$HOME/.local/bin/dynamic-island-config-app"
    fi
elif [[ "$DO_BUILD" -eq 1 ]]; then
    echo "==> Building hyprimate.so..."
    cmake -B "$DOT/hyprimate/build" -S "$DOT/hyprimate" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$DOT/hyprimate/build" --target hyprimate --parallel

    echo "==> Building quickshell/dynamic_island..."
    cmake -B "$DOT/quickshell/dynamic_island/build" -S "$DOT/quickshell/dynamic_island" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$DOT/quickshell/dynamic_island/build" --parallel
fi

echo "==> Done! Reload Hyprland or log out/in to apply everything."
