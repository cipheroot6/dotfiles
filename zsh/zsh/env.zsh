# Environment variables and PATH

export OMARCHY_PATH="$HOME/.local/share/omarchy"
export PATH="$OMARCHY_PATH/bin:$PATH"
export EDITOR=nvim
export VISUAL=nvim
export SUDO_ASKPASS="$HOME/.config/quickshell/dynamic_island/bin/sudo-askpass"

# Local environment
[ -f "$HOME/.local/bin/env" ] && . "$HOME/.local/bin/env"
