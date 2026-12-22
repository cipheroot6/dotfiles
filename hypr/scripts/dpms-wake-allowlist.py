#!/usr/bin/env python3
"""Wake Hyprland DPMS *only* on real keyboard press or touchpad touch/click.

Runs with 0% idle CPU via blocking select(). Reads /sys/class/drm/card*-eDP-*/dpms
directly so it spawns zero subprocesses while the display is already on.
"""

import glob
import os
import select
import signal
import struct
import subprocess
import sys
import time

# Exact device names matched dynamically so /dev/input/event* renumbering on reboot is safe.
KEYBOARD_NAME = "AT Translated Set 2 keyboard"
TOUCHPAD_NAME = "DELL0A36:00 0488:101A Touchpad"

TARGET_USER = os.environ.get("DPMS_WAKE_USER", "cipheroot")
TARGET_UID = int(os.environ.get("DPMS_WAKE_UID", "1000"))

EV_KEY = 0x01
# BTN_TOUCH (330), BTN_LEFT (272), BTN_RIGHT (273)
TOUCHPAD_WAKE_CODES = {330, 272, 273}
EVENT_STRUCT = struct.Struct("llHHI")  # struct input_event on 64-bit Linux
EVENT_SIZE = EVENT_STRUCT.size

running = True


def _stop(_sig, _frame):
    global running
    running = False


signal.signal(signal.SIGTERM, _stop)
signal.signal(signal.SIGINT, _stop)


def find_devices() -> dict[int, str]:
    fds: dict[int, str] = {}
    for ev_path in sorted(glob.glob("/dev/input/event*")):
        ev_name = os.path.basename(ev_path)
        name_path = f"/sys/class/input/{ev_name}/device/name"
        try:
            with open(name_path, "r", encoding="utf-8") as f:
                dev_name = f.read().strip()
        except OSError:
            continue

        role = None
        if dev_name == KEYBOARD_NAME:
            role = "keyboard"
        elif dev_name == TOUCHPAD_NAME:
            role = "touchpad"

        if role is None:
            continue

        try:
            fd = os.open(ev_path, os.O_RDONLY | os.O_NONBLOCK)
            fds[fd] = role
            print(f"[dpms-wake] watching {ev_path} ({role}: {dev_name})", flush=True)
        except OSError as e:
            print(f"[dpms-wake] failed to open {ev_path}: {e}", file=sys.stderr, flush=True)
    return fds


def close_fds(fds: dict[int, str]) -> None:
    for fd in list(fds.keys()):
        try:
            os.close(fd)
        except OSError:
            pass
    fds.clear()


def is_dpms_off() -> bool:
    paths = sorted(glob.glob("/sys/class/drm/card*-eDP-*/dpms"))
    if not paths:
        return False
    for path in paths:
        try:
            with open(path, "r", encoding="utf-8") as f:
                if f.read().strip().lower() != "on":
                    return True
        except OSError:
            continue
    return False


def find_hypr_instance() -> str | None:
    hypr_dir = f"/run/user/{TARGET_UID}/hypr"
    try:
        entries = [
            e
            for e in os.listdir(hypr_dir)
            if os.path.isdir(os.path.join(hypr_dir, e))
            and os.path.exists(os.path.join(hypr_dir, e, ".socket.sock"))
        ]
    except OSError:
        return None
    if not entries:
        return None
    entries.sort(key=lambda e: os.path.getmtime(os.path.join(hypr_dir, e)), reverse=True)
    return entries[0]


def wake_dpms() -> None:
    sig = find_hypr_instance()
    if not sig:
        return
    runtime_dir = f"/run/user/{TARGET_UID}"
    cmd_inner = [
        "env",
        f"XDG_RUNTIME_DIR={runtime_dir}",
        f"HYPRLAND_INSTANCE_SIGNATURE={sig}",
        "hyprctl",
        "dispatch",
        'hl.dsp.dpms({ state = "on" })',
    ]
    cmd = ["runuser", "-u", TARGET_USER, "--", *cmd_inner] if os.geteuid() == 0 else cmd_inner
    try:
        subprocess.run(
            cmd,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=3.0,
        )
    except Exception:
        pass


def main() -> int:
    fds: dict[int, str] = {}
    last_wake = 0.0
    last_dpms_check = 0.0

    try:
        while running:
            if not fds:
                fds = find_devices()
                if not fds:
                    time.sleep(3.0)
                    continue

            try:
                readable, _, _ = select.select(list(fds.keys()), [], [], 5.0)
            except (OSError, ValueError):
                close_fds(fds)
                time.sleep(1.0)
                continue

            if not readable:
                continue

            triggered = False
            needs_rescan = False
            for fd in readable:
                role = fds.get(fd)
                try:
                    data = os.read(fd, EVENT_SIZE * 64)
                except BlockingIOError:
                    continue
                except OSError:
                    needs_rescan = True
                    continue

                if not data:
                    needs_rescan = True
                    continue

                # Parse events: wake only on key press (value==1) or touchpad touch/click press (value==1)
                for offset in range(0, len(data) - (len(data) % EVENT_SIZE), EVENT_SIZE):
                    _sec, _usec, ev_type, code, value = EVENT_STRUCT.unpack_from(data, offset)
                    if ev_type != EV_KEY or value != 1:
                        continue
                    if role == "keyboard":
                        triggered = True
                    elif role == "touchpad" and code in TOUCHPAD_WAKE_CODES:
                        triggered = True

            if needs_rescan:
                close_fds(fds)

            if not triggered:
                continue

            now = time.monotonic()
            # Throttle sysfs reads during active typing/scrolling
            if now - last_dpms_check < 0.5:
                continue
            last_dpms_check = now

            if is_dpms_off() and (now - last_wake >= 0.8):
                last_wake = now
                wake_dpms()
    finally:
        close_fds(fds)

    return 0


if __name__ == "__main__":
    sys.exit(main())
