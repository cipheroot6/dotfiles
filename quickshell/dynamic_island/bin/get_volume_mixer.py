#!/usr/bin/env python3
import json
import os
import re
import subprocess
import sys


COMBINE_SINK_NAME = "multi_bt"
PACTL_ENV = {**os.environ, "LC_ALL": "C"}
VOLUME_RE = re.compile(r"/\s*(\d+)\s*%")


def run(cmd):
    return subprocess.check_output(cmd, text=True, stderr=subprocess.DEVNULL, env=PACTL_ENV)


def parse_volume(line):
    match = VOLUME_RE.search(line)
    if match:
        return int(match.group(1))
    return 100


def get_default_sink():
    try:
        return run(["pactl", "get-default-sink"]).strip()
    except Exception:
        return ""


def get_sinks():
    default_sink = get_default_sink()
    try:
        output = run(["pactl", "list", "sinks"])
    except Exception:
        return []

    sinks = []
    cur = {}
    for raw in output.splitlines():
        line = raw.strip()
        if line.startswith("Sink #"):
            if cur and cur.get("name"):
                sinks.append(cur)
            cur = {"id": line.split("#", 1)[1]}
        elif line.startswith("Name:"):
            cur["name"] = line.split(":", 1)[1].strip()
        elif line.startswith("Description:"):
            cur["description"] = line.split(":", 1)[1].strip()
        elif line.startswith("Volume:") and "volume" not in cur:
            cur["volume"] = parse_volume(line)
        elif line.startswith("Mute:"):
            cur["mute"] = line.split(":", 1)[1].strip() == "yes"

    if cur and cur.get("name"):
        sinks.append(cur)

    result = []
    for s in sinks:
        name = s["name"]
        desc = s.get("description", name)
        if desc.startswith("Built-in Audio"):
            label = "Laptop Speaker"
        elif len(desc) > 22:
            label = desc[:19] + "..."
        else:
            label = desc
        result.append({
            "name": name,
            "label": label,
            "is_default": name == default_sink,
            "is_bt": name.startswith("bluez_output."),
            "is_combine": name == COMBINE_SINK_NAME,
            "volume": s.get("volume", 100),
            "mute": s.get("mute", False),
        })
    return result


def get_sink_inputs():
    try:
        output = run(["pactl", "list", "sink-inputs"])
    except Exception:
        return []

    apps = []
    cur = {}
    for raw in output.splitlines():
        line = raw.strip()
        if line.startswith("Sink Input #"):
            if cur:
                apps.append(cur)
            cur = {"id": line.split("#", 1)[1]}
        elif line.startswith("application.name ="):
            name = line.split("=", 1)[1].strip().strip('"')
            if len(name) > 20:
                name = name[:17] + "..."
            cur["name"] = name
        elif line.startswith("Volume:"):
            cur["volume"] = parse_volume(line)
        elif line.startswith("Mute:"):
            cur["mute"] = line.split(":", 1)[1].strip() == "yes"

    if cur:
        apps.append(cur)

    return [a for a in apps if "name" in a]


def move_all_inputs_to(sink_name):
    for app in get_sink_inputs():
        subprocess.run(
            ["pactl", "move-sink-input", app["id"], sink_name],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )


def unload_combine_modules():
    try:
        mods = run(["pactl", "list", "short", "modules"])
    except Exception:
        return
    for line in mods.splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and parts[1] == "module-combine-sink":
            subprocess.run(
                ["pactl", "unload-module", parts[0]],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )


def set_sink(sink_name):
    if sink_name != COMBINE_SINK_NAME:
        unload_combine_modules()
    subprocess.run(["pactl", "set-default-sink", sink_name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    move_all_inputs_to(sink_name)


def toggle_combine():
    sinks = get_sinks()
    combine_exists = any(s["is_combine"] for s in sinks)
    if combine_exists:
        unload_combine_modules()
        bt_sinks = [s["name"] for s in sinks if s["is_bt"]]
        fallback = bt_sinks[0] if bt_sinks else (sinks[0]["name"] if sinks else "")
        if fallback:
            subprocess.run(["pactl", "set-default-sink", fallback], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            move_all_inputs_to(fallback)
    else:
        bt_sinks = [s["name"] for s in sinks if s["is_bt"]]
        if len(bt_sinks) >= 2:
            slaves = ",".join(bt_sinks)
            subprocess.run(
                [
                    "pactl",
                    "load-module",
                    "module-combine-sink",
                    f"sink_name={COMBINE_SINK_NAME}",
                    f"slaves={slaves}",
                    "sink_properties=device.description=All Bluetooth",
                ],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                env=PACTL_ENV,
            )
            subprocess.run(["pactl", "set-default-sink", COMBINE_SINK_NAME], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=PACTL_ENV)
            move_all_inputs_to(COMBINE_SINK_NAME)


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "--set-sink":
        set_sink(sys.argv[2])
    elif len(sys.argv) >= 2 and sys.argv[1] == "--toggle-combine":
        toggle_combine()

    sinks = get_sinks()
    apps = get_sink_inputs()
    combine_active = any(s["is_combine"] for s in sinks)
    bt_count = sum(1 for s in sinks if s["is_bt"])
    print(json.dumps({
        "sinks": [s for s in sinks if not s["is_combine"]],
        "combine_active": combine_active,
        "bt_count": bt_count,
        "apps": apps,
    }))


if __name__ == "__main__":
    main()
