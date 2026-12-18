#!/usr/bin/env python3
import fcntl
import json
import os
import subprocess
import tempfile

DATA_HOME = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
HISTORY_FILE = os.path.join(DATA_HOME, "quickshell_clipboard.json")
LOCK_FILE = os.path.join(DATA_HOME, "quickshell_clipboard.lock")
MAX_ITEMS = 15
TEXT_MIME_PREFIXES = ("text/", "UTF8_STRING", "STRING", "TEXT")


def has_text_clipboard():
    try:
        res = subprocess.run(
            ["wl-paste", "--list-types"],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=2,
        )
        if res.returncode != 0:
            return False
        types = [line.strip() for line in res.stdout.splitlines() if line.strip()]
        return any(t.startswith(TEXT_MIME_PREFIXES) for t in types)
    except Exception:
        return False


def get_current_clipboard():
    if not has_text_clipboard():
        return ""
    try:
        result = subprocess.run(
            ["wl-paste", "--no-newline"],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=2,
        )
        if result.returncode != 0:
            return ""
        return result.stdout.strip()
    except Exception:
        return ""


def main():
    content = get_current_clipboard()
    if not content or len(content) > 1000:  # Ignore very long texts or empty
        return

    os.makedirs(os.path.dirname(HISTORY_FILE), exist_ok=True)
    with open(LOCK_FILE, "w", encoding="utf-8") as lock_f:
        fcntl.flock(lock_f, fcntl.LOCK_EX)
        try:
            if os.path.exists(HISTORY_FILE):
                with open(HISTORY_FILE, "r", encoding="utf-8") as f:
                    history = json.load(f)
                if not isinstance(history, list):
                    history = []
            else:
                history = []
        except Exception:
            history = []

        # Remove duplicates and prepend latest entry
        history = [item for item in history if item != content]
        history.insert(0, content)
        history = history[:MAX_ITEMS]

        fd, tmp_path = tempfile.mkstemp(
            prefix=".quickshell_clipboard.",
            suffix=".tmp",
            dir=os.path.dirname(HISTORY_FILE),
        )
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as tmp_f:
                json.dump(history, tmp_f)
            os.replace(tmp_path, HISTORY_FILE)
        except Exception:
            try:
                os.unlink(tmp_path)
            except OSError:
                pass
            raise


if __name__ == "__main__":
    main()
