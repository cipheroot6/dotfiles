# =====================================================
#                OH MY ZSH CORE
# =====================================================

export ZSH="$HOME/.oh-my-zsh"
ZSH_THEME="robbyrussell"

plugins=(git)

[ -f "$ZSH/oh-my-zsh.sh" ] && source "$ZSH/oh-my-zsh.sh"


# =====================================================
#                LOAD CUSTOM CONFIGS
# =====================================================

ZSH_CONFIG="$HOME/.config/zsh"

source $ZSH_CONFIG/env.zsh
source $ZSH_CONFIG/plugins.zsh
source $ZSH_CONFIG/keybinds.zsh
source $ZSH_CONFIG/tools.zsh
source $ZSH_CONFIG/aliases.zsh

fastfetch

# opencode
export PATH=/home/cipheroot/.opencode/bin:$PATH

. "$HOME/.local/env"

export PATH="$HOME/.local/bin:$PATH"
