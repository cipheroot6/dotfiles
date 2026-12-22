#!/usr/bin/env sh
# Background terminal/process input-prompt watcher blended into quickbar's 10s master timer.
# Reconciles ~/.local/state/quickshell/input-prompt.json:
#   1. Auto-clears stale alerts whose owner PID has exited.
#   2. Keeps active PTY/sudo-askpass alerts intact while their PID is alive.
#   3. Checks tmux panes if tmux is running.
#   4. Scans /proc for interactive commands waiting on terminal input, including
#      setuid root commands (sudo/doas/pkexec/su/passwd) where /proc/pid/wchan is "0"
#      and /proc/pid/fd/0 is unreadable by the user.

STATE_DIR="${XDG_STATE_HOME:-$HOME/.local/state}/quickshell"
STATE_FILE="$STATE_DIR/input-prompt.json"
mkdir -p "$STATE_DIR"

write_state() {
    # $1=source $2=kind $3=cmd $4=text $5=pid
    src=$1; kind=$2; cmd=$3; txt=$4; pid=$5
    ts=$(date +%s)
    esc_cmd=$(printf '%s' "$cmd" | sed 's/\\/\\\\/g; s/"/\\"/g' | tr -d '\r\n\t' | cut -c1-40)
    esc_txt=$(printf '%s' "$txt" | sed 's/\\/\\\\/g; s/"/\\"/g' | tr -d '\r\n\t' | cut -c1-80)
    printf '{"active":true,"source":"%s","kind":"%s","cmd":"%s","text":"%s","pid":%s,"ts":%s}\n' \
        "$src" "$kind" "$esc_cmd" "$esc_txt" "${pid:-0}" "$ts" > "$STATE_FILE.tmp" \
        && mv -f "$STATE_FILE.tmp" "$STATE_FILE"
}

clear_state() {
    printf '{"active":false,"source":"","kind":"","cmd":"","text":"","pid":0,"ts":%s}\n' "$(date +%s)" > "$STATE_FILE.tmp" \
        && mv -f "$STATE_FILE.tmp" "$STATE_FILE"
}

# 1. Inspect existing state file — preserve live pty/sudo alerts, clear dead ones.
cur_active=0
cur_source=""
cur_pid=0
if [ -f "$STATE_FILE" ]; then
    cur_active=$(grep -o '"active": *true' "$STATE_FILE" >/dev/null 2>&1 && echo 1 || echo 0)
    cur_source=$(sed -n 's/.*"source": *"\([^"]*\)".*/\1/p' "$STATE_FILE" | head -n1)
    cur_pid=$(sed -n 's/.*"pid": *\([0-9]*\).*/\1/p' "$STATE_FILE" | head -n1)
    cur_pid=${cur_pid:-0}
fi

if [ "$cur_active" = "1" ] && { [ "$cur_source" = "pty" ] || [ "$cur_source" = "sudo" ]; }; then
    if [ "$cur_pid" -gt 0 ] && kill -0 "$cur_pid" 2>/dev/null; then
        echo "prompt 1 $cur_source"
        exit 0
    fi
    clear_state
    cur_active=0
    cur_source=""
fi

# 2. Check tmux panes if tmux server is running (exact last-line prompt detection).
if command -v tmux >/dev/null 2>&1 && tmux list-panes -a >/dev/null 2>&1; then
    found_tmux=$(tmux list-panes -a -F '#{pane_id} #{pane_pid} #{pane_current_command}' 2>/dev/null | while read -r pane_id pane_pid pane_cmd; do
        tail_txt=$(tmux capture-pane -p -t "$pane_id" -S -3 2>/dev/null | awk 'NF{line=$0} END{print line}')
        [ -z "$tail_txt" ] && continue
        case "$tail_txt" in
            *"[sudo] password"*|*"Password:"*|*"password for"*)
                printf 'sudo|%s|%s|%s\n' "$pane_cmd" "$tail_txt" "$pane_pid"
                break ;;
            *"[Y/n]"*|*"[y/N]"*|*"(y/n)"*|*"Proceed with"*|*"Enter passphrase"*)
                printf 'yn|%s|%s|%s\n' "$pane_cmd" "$tail_txt" "$pane_pid"
                break ;;
        esac
    done)
    if [ -n "$found_tmux" ]; then
        IFS='|' read -r f_kind f_cmd f_txt f_pid <<EOF
$found_tmux
EOF
        write_state "watcher" "$f_kind" "$f_cmd" "$f_txt" "$f_pid"
        echo "prompt 1 watcher"
        exit 0
    fi
fi

# 3. Single awk pass over /proc/*/stat for fast, setuid-safe detection.
found_proc=$(awk '
    FNR == 1 {
        # Filename: /proc/<pid>/stat
        n = split(FILENAME, parts, "/")
        pid = parts[3]
        line = $0
        lp = index(line, "(")
        rp = 0
        for (i = length(line); i > lp; i--) {
            if (substr(line, i, 1) == ")") { rp = i; break }
        }
        if (lp == 0 || rp == 0) next
        comm = substr(line, lp + 1, rp - lp - 1)
        rest = substr(line, rp + 2)
        split(rest, f, " ")
        # f[1]=state f[2]=ppid f[3]=pgrp f[5]=tty_nr f[6]=tpgid
        state = f[1]
        ppid = f[2]
        pgrp = f[3]
        tty_nr = f[5] + 0
        tpgid = f[6] + 0
        has_child[ppid]++
        if (state == "S" && tty_nr != 0 && pgrp == tpgid) {
            if (comm == "sudo" || comm == "doas" || comm == "pkexec" || comm == "su" || comm == "passwd") {
                cand_pid[++nc] = pid
                cand_comm[nc] = comm
                cand_kind[nc] = "sudo"
            } else if (comm == "pacman" || comm == "yay" || comm == "paru" || comm == "ssh" || comm == "gpg" || comm == "gpg2" || comm == "pass") {
                cand_pid[++nc] = pid
                cand_comm[nc] = comm
                cand_kind[nc] = (comm == "pacman" || comm == "yay" || comm == "paru") ? "yn" : "passphrase"
            }
        }
    }
    END {
        for (i = 1; i <= nc; i++) {
            pid = cand_pid[i]
            comm = cand_comm[i]
            kind = cand_kind[i]
            # For sudo/doas/pkexec/su/passwd: when waiting for password, it has no child process yet.
            if (kind == "sudo") {
                if (has_child[pid] == 0) {
                    print kind "|" comm "|Password prompt|" pid
                    exit
                }
            } else {
                # Non-setuid: check readable wchan to confirm blocked tty read.
                wchan = ""
                wf = "/proc/" pid "/wchan"
                if ((getline wchan < wf) > 0) close(wf)
                if (wchan == "n_tty_read" || wchan == "wait_woken" || wchan == "tty_read" || wchan == "read_chan") {
                    txt = (kind == "yn") ? "Confirm prompt (Y/n)" : "Passphrase / input"
                    print kind "|" comm "|" txt "|" pid
                    exit
                }
            }
        }
    }
' /proc/[0-9]*/stat 2>/dev/null)

if [ -n "$found_proc" ]; then
    IFS='|' read -r f_kind f_cmd f_txt f_pid <<EOF
$found_proc
EOF
    write_state "watcher" "$f_kind" "$f_cmd" "$f_txt" "$f_pid"
    echo "prompt 1 watcher"
    exit 0
fi

# 4. Nothing waiting — clear if watcher had previously set it.
if [ "$cur_active" = "1" ] && [ "$cur_source" = "watcher" ]; then
    clear_state
fi

echo "prompt 0 none"
