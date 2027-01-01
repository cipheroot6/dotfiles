#!/usr/bin/env python3
import configparser
import json
import os
import re
import shutil
import subprocess
import sys
import time


COMBINE_SINK_NAME = "multi_bt"
EASYEFFECTS_SINK_NAME = "easyeffects_sink"
EASYEFFECTS_RC = os.path.expanduser(
    os.path.join(os.environ.get("XDG_CONFIG_HOME", "~/.config"), "easyeffects/db/easyeffectsrc")
)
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


def get_easyeffects_output_device():
    if not os.path.exists(EASYEFFECTS_RC):
        return ""
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.optionxform = str
    try:
        cfg.read(EASYEFFECTS_RC, encoding="utf-8")
        use_default = cfg.get("StreamOutputs", "useDefaultOutputDevice", fallback="true").strip().lower()
        if use_default != "false":
            return ""
        return cfg.get("StreamOutputs", "outputDevice", fallback="").strip()
    except Exception:
        return ""


def get_live_easyeffects_sink():
    if not shutil.which("pw-link"):
        return ""
    try:
        output = run(["pw-link", "-l"])
    except Exception:
        return ""
    inside = False
    for raw in output.splitlines():
        line = raw.rstrip()
        if not line:
            continue
        if not line[0].isspace():
            inside = line.strip() in (
                "ee_soe_output_level:output_FL",
                "ee_soe_output_level:output_FR",
                "ee_soe_output_level:output_MONO",
            )
            continue
        if inside and "|->" in line:
            target = line.split("|->", 1)[1].strip()
            sink_name = target.split(":playback_", 1)[0].strip()
            if sink_name and sink_name != EASYEFFECTS_SINK_NAME:
                return sink_name
    return ""


def set_easyeffects_output_device(sink_name):
    os.makedirs(os.path.dirname(EASYEFFECTS_RC), exist_ok=True)
    if shutil.which("kwriteconfig6"):
        subprocess.run(
            [
                "kwriteconfig6",
                "--file",
                EASYEFFECTS_RC,
                "--group",
                "StreamOutputs",
                "--key",
                "useDefaultOutputDevice",
                "false",
            ],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        subprocess.run(
            [
                "kwriteconfig6",
                "--file",
                EASYEFFECTS_RC,
                "--group",
                "StreamOutputs",
                "--key",
                "outputDevice",
                sink_name,
            ],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        return

    cfg = configparser.ConfigParser(interpolation=None)
    cfg.optionxform = str
    if os.path.exists(EASYEFFECTS_RC):
        cfg.read(EASYEFFECTS_RC, encoding="utf-8")
    if not cfg.has_section("StreamOutputs"):
        cfg.add_section("StreamOutputs")
    cfg.set("StreamOutputs", "useDefaultOutputDevice", "false")
    cfg.set("StreamOutputs", "outputDevice", sink_name)
    with open(EASYEFFECTS_RC, "w", encoding="utf-8") as f:
        cfg.write(f, space_around_delimiters=False)


def _list_raw_sinks():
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
    return sinks


def has_easyeffects_sink(raw_sinks=None):
    if raw_sinks is None:
        raw_sinks = _list_raw_sinks()
    return any(s.get("name") == EASYEFFECTS_SINK_NAME for s in raw_sinks)


def get_sinks():
    default_sink = get_default_sink()
    sinks = _list_raw_sinks()
    ee_active = has_easyeffects_sink(sinks)
    visible_sinks = [s for s in sinks if s["name"] != EASYEFFECTS_SINK_NAME] if ee_active else sinks

    active_sink_name = default_sink
    if ee_active and default_sink == EASYEFFECTS_SINK_NAME:
        visible_names = {s["name"] for s in visible_sinks}
        live_ee = get_live_easyeffects_sink()
        ee_out = get_easyeffects_output_device()
        if live_ee in visible_names:
            active_sink_name = live_ee
        elif ee_out in visible_names:
            active_sink_name = ee_out
        else:
            bt_names = [s["name"] for s in visible_sinks if s["name"].startswith("bluez_output.")]
            if bt_names:
                active_sink_name = bt_names[0]
            elif visible_sinks:
                active_sink_name = visible_sinks[0]["name"]

    result = []
    for s in visible_sinks:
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
            "is_default": name == active_sink_name,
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
        if "easy effects" in app.get("name", "").lower():
            continue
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


def _quit_easyeffects():
    if not shutil.which("easyeffects"):
        return
    subprocess.run(
        ["easyeffects", "--quit"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    for _ in range(30):
        if not has_easyeffects_sink():
            break
        time.sleep(0.1)


def _start_easyeffects():
    if not shutil.which("easyeffects"):
        return
    subprocess.Popen(
        ["easyeffects", "--service-mode", "--hide-window"],
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        start_new_session=True,
    )
    for _ in range(40):
        if has_easyeffects_sink():
            return
        time.sleep(0.1)


def _restart_easyeffects():
    _quit_easyeffects()
    _start_easyeffects()


def _route_output(sink_name):
    if has_easyeffects_sink():
        prev_live = get_live_easyeffects_sink()
        prev_out = get_easyeffects_output_device()
        need_switch = (prev_live != sink_name) or (prev_out != sink_name)
        if need_switch:
            # Quit EasyEffects BEFORE editing easyeffectsrc so it cannot overwrite
            # the new outputDevice with its stale in-memory config during shutdown.
            _quit_easyeffects()
            set_easyeffects_output_device(sink_name)
            _start_easyeffects()
        else:
            set_easyeffects_output_device(sink_name)
        subprocess.run(
            ["pactl", "set-default-sink", EASYEFFECTS_SINK_NAME],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            env=PACTL_ENV,
        )
        move_all_inputs_to(EASYEFFECTS_SINK_NAME)
    else:
        subprocess.run(
            ["pactl", "set-default-sink", sink_name],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            env=PACTL_ENV,
        )
        move_all_inputs_to(sink_name)


def set_sink(sink_name):
    if sink_name == EASYEFFECTS_SINK_NAME:
        subprocess.run(
            ["pactl", "set-default-sink", EASYEFFECTS_SINK_NAME],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            env=PACTL_ENV,
        )
        move_all_inputs_to(EASYEFFECTS_SINK_NAME)
        return
    if sink_name != COMBINE_SINK_NAME:
        unload_combine_modules()
    _route_output(sink_name)


def toggle_combine():
    sinks = get_sinks()
    combine_exists = any(s["is_combine"] for s in sinks)
    if combine_exists:
        unload_combine_modules()
        bt_sinks = [s["name"] for s in sinks if s["is_bt"]]
        fallback = bt_sinks[0] if bt_sinks else (sinks[0]["name"] if sinks else "")
        if fallback:
            _route_output(fallback)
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
            _route_output(COMBINE_SINK_NAME)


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
