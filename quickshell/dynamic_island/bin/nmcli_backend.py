#!/usr/bin/env python3
import subprocess
import json
import sys

def get_wifi_device():
    try:
        out = subprocess.check_output(["nmcli", "-t", "-f", "device,type", "dev", "status"], text=True)
        for line in out.splitlines():
            parts = line.split(":")
            if len(parts) >= 2 and parts[1] == "wifi":
                return parts[0]
    except Exception:
        pass
    return "wlan0"

def get_status():
    try:
        out = subprocess.check_output(["nmcli", "radio", "wifi"], text=True).strip()
        print(json.dumps({"enabled": out == "enabled"}))
    except Exception:
        print(json.dumps({"enabled": False}))

def split_terse_fields(line):
    fields = []
    current = []
    escaped = False
    for ch in line:
        if escaped:
            current.append(ch)
            escaped = False
        elif ch == "\\":
            escaped = True
        elif ch == ":":
            fields.append("".join(current))
            current = []
        else:
            current.append(ch)
    fields.append("".join(current))
    return fields


def get_networks(rescan=False):
    try:
        cmd = ["nmcli", "-t", "-f", "active,ssid,signal,security", "dev", "wifi", "list"]
        if rescan:
            cmd.extend(["--rescan", "yes"])
        out = subprocess.check_output(cmd, text=True, stderr=subprocess.DEVNULL)
        networks = []
        seen_ssids = set()
        for line in out.splitlines():
            parts = split_terse_fields(line)
            if len(parts) >= 4:
                active = parts[0]
                sec = parts[-1]
                signal = parts[-2]
                ssid = ":".join(parts[1:-2])

                if not ssid or ssid in seen_ssids:
                    continue
                seen_ssids.add(ssid)
                networks.append({
                    "connected": active == "yes",
                    "name": ssid,
                    "signalStrength": int(signal) if signal.isdigit() else 0,
                    "security": 0 if not sec else 1
                })
        print(json.dumps(networks))
    except Exception:
        print(json.dumps([]))


def run_nmcli_action(args):
    try:
        res = subprocess.run(args, capture_output=True, text=True)
        if res.returncode == 0:
            print(json.dumps({"ok": True}))
        else:
            err = (res.stderr or res.stdout or "Command failed").strip()
            print(json.dumps({"ok": False, "error": err}))
    except Exception as exc:
        print(json.dumps({"ok": False, "error": str(exc)}))


def connect(ssid, password=None):
    if not ssid:
        print(json.dumps({"ok": False, "error": "Missing SSID."}))
        return
    cmd = ["nmcli", "dev", "wifi", "connect", ssid]
    if password:
        cmd.extend(["password", password])
    run_nmcli_action(cmd)


def disconnect():
    dev = get_wifi_device()
    run_nmcli_action(["nmcli", "dev", "disconnect", dev])


def toggle(state):
    run_nmcli_action(["nmcli", "radio", "wifi", state])


if __name__ == "__main__":
    if len(sys.argv) > 1:
        cmd = sys.argv[1]
        if cmd == "status":
            get_status()
        elif cmd == "networks":
            get_networks(rescan="--rescan" in sys.argv[2:])
        elif cmd == "connect":
            ssid = sys.argv[2] if len(sys.argv) > 2 else ""
            pwd = sys.argv[3] if len(sys.argv) > 3 else None
            connect(ssid, pwd)
        elif cmd == "disconnect":
            disconnect()
        elif cmd == "toggle":
            state = sys.argv[2] if len(sys.argv) > 2 else "on"
            toggle(state)
