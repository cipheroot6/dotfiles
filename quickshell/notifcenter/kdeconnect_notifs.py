#!/usr/bin/env python3
"""
KDE Connect notification bridge for QuickShell Notification Center.
Zero external Python dependencies (uses qdbus6/qdbus/kdeconnect-cli).

Commands:
  list                        Output JSON snapshot of connected phone & all notifications
  dismiss <devId> <notifId>   Dismiss a single phone notification
  dismiss-all <devId>         Dismiss all dismissable phone notifications
  reply <devId> <notifId> <msg>  Send inline reply to a notification
  action <devId> <notifId> <key> Invoke a notification action button
  ping <devId>                Send a ping to the phone
  ring <devId>                Ring the phone (findmyphone)
"""

import json
import re
import shutil
import subprocess
import sys
import time
from typing import Any, List, Optional, Tuple


SERVICE = "org.kde.kdeconnect"
DAEMON_PATH = "/modules/kdeconnect"
DAEMON_IFACE = "org.kde.kdeconnect.daemon"
DEV_IFACE = "org.kde.kdeconnect.device"
NOTIF_MGR_IFACE = "org.kde.kdeconnect.device.notifications"
NOTIF_IFACE = "org.kde.kdeconnect.device.notifications.notification"
BATTERY_IFACE = "org.kde.kdeconnect.device.battery"


def find_qdbus() -> Optional[str]:
    for name in ("qdbus6", "qdbus-qt6", "qdbus"):
        path = shutil.which(name)
        if path:
            return path
    return None


def run_cmd(args: List[str], timeout: float = 4.0) -> Tuple[int, str, str]:
    try:
        proc = subprocess.run(
            args,
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
        return proc.returncode, proc.stdout.strip(), proc.stderr.strip()
    except (subprocess.SubprocessError, OSError) as exc:
        return 1, "", str(exc)


def qdbus_call(qdbus: str, path: str, member: str, *args: str) -> Tuple[bool, str]:
    rc, out, _ = run_cmd([qdbus, SERVICE, path, member, *args])
    return rc == 0, out


def parse_bool(val: str) -> bool:
    return val.strip().lower() in ("true", "1", "yes")


def parse_int(val: str, default: int = -1) -> int:
    try:
        return int(val.strip())
    except ValueError:
        return default


def parse_lines(val: str) -> List[str]:
    if not val:
        return []
    return [line.strip() for line in val.splitlines() if line.strip()]


def get_connected_device(qdbus: str) -> Tuple[Optional[str], str]:
    # Only reachable (True) and paired (True) devices
    ok, out = qdbus_call(qdbus, DAEMON_PATH, f"{DAEMON_IFACE}.devices", "true", "true")
    dev_ids = parse_lines(out) if ok else []

    if not dev_ids:
        # Fallback: kdeconnect-cli
        cli = shutil.which("kdeconnect-cli")
        if cli:
            rc, cli_out, _ = run_cmd([cli, "--list-available", "--id-only"])
            if rc == 0:
                dev_ids = parse_lines(cli_out)

    if not dev_ids:
        return None, ""

    dev_id = dev_ids[0]
    ok_name, name_out = qdbus_call(qdbus, f"{DAEMON_PATH}/devices/{dev_id}", f"{DEV_IFACE}.name")
    return dev_id, name_out if ok_name and name_out else "Phone"


def get_battery(qdbus: str, dev_id: str) -> Tuple[int, bool]:
    bpath = f"{DAEMON_PATH}/devices/{dev_id}/battery"
    ok_chg, chg_out = qdbus_call(qdbus, bpath, f"{BATTERY_IFACE}.charge")
    ok_is, is_out = qdbus_call(qdbus, bpath, f"{BATTERY_IFACE}.isCharging")
    return (parse_int(chg_out, -1) if ok_chg else -1), (parse_bool(is_out) if ok_is else False)


def get_notification_detail(qdbus: str, dev_id: str, notif_id: str) -> Optional[dict[str, Any]]:
    npath = f"{DAEMON_PATH}/devices/{dev_id}/notifications/{notif_id}"

    ok_app, app_name = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.appName")
    ok_title, title = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.title")
    ok_text, text = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.text")
    ok_ticker, ticker = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.ticker")

    if not any((ok_app, ok_title, ok_text, ok_ticker)):
        return None

    ok_dis, dis_out = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.dismissable")
    if not ok_dis:
        ok_dis, dis_out = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.isClearable")

    ok_reply_id, reply_id = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.replyId")
    ok_silent, silent_out = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.silent")
    ok_actions, actions_out = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.actions")
    ok_icon, icon_path = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.iconPath")

    actions: List[str] = []
    if ok_actions and actions_out:
        actions = parse_lines(actions_out)

    # Check if KDE Connect reports a valid replyId
    reply_id_clean = reply_id.strip() if ok_reply_id else ""
    has_reply = bool(reply_id_clean and reply_id_clean not in ("", "0", "false", "null"))

    # If title/text are both empty, fall back to ticker
    clean_title = title.strip() if ok_title else ""
    clean_text = text.strip() if ok_text else ""
    clean_ticker = ticker.strip() if ok_ticker else ""
    if not clean_title and not clean_text and clean_ticker:
        clean_title = clean_ticker

    return {
        "id": notif_id,
        "deviceId": dev_id,
        "appName": app_name.strip() if ok_app and app_name.strip() else "Phone",
        "title": clean_title,
        "text": clean_text,
        "ticker": clean_ticker,
        "dismissable": parse_bool(dis_out) if ok_dis else True,
        "hasReply": has_reply,
        "replyId": reply_id_clean,
        "silent": parse_bool(silent_out) if ok_silent else False,
        "actions": actions,
        "iconPath": icon_path.strip() if ok_icon and icon_path.strip() else "",
        "timestamp": int(time.time() * 1000),
    }


def cmd_list() -> int:
    qdbus = find_qdbus()
    if not qdbus:
        print(json.dumps({
            "available": False,
            "connected": False,
            "deviceId": "",
            "deviceName": "",
            "battery": -1,
            "charging": False,
            "notifications": [],
            "error": "qdbus6 / qdbus not found",
        }))
        return 0

    dev_id, dev_name = get_connected_device(qdbus)
    if not dev_id:
        print(json.dumps({
            "available": True,
            "connected": False,
            "deviceId": "",
            "deviceName": "",
            "battery": -1,
            "charging": False,
            "notifications": [],
            "error": "",
        }))
        return 0

    battery, charging = get_battery(qdbus, dev_id)
    mgr_path = f"{DAEMON_PATH}/devices/{dev_id}/notifications"
    ok_ids, ids_out = qdbus_call(qdbus, mgr_path, f"{NOTIF_MGR_IFACE}.activeNotifications")

    notif_ids: List[str] = []
    if ok_ids and ids_out:
        # Handle newline-separated or space-separated IDs safely
        for line in ids_out.splitlines():
            line = line.strip()
            if line:
                notif_ids.append(line)

    notifications: List[dict[str, Any]] = []
    for nid in notif_ids:
        detail = get_notification_detail(qdbus, dev_id, nid)
        if detail is not None:
            notifications.append(detail)

    # Sort non-silent first, preserve KDE Connect order otherwise
    notifications.sort(key=lambda n: 1 if n.get("silent") else 0)

    print(json.dumps({
        "available": True,
        "connected": True,
        "deviceId": dev_id,
        "deviceName": dev_name,
        "battery": battery,
        "charging": charging,
        "notifications": notifications,
        "error": "",
    }))
    return 0


def cmd_dismiss(dev_id: str, notif_id: str) -> int:
    qdbus = find_qdbus()
    if not qdbus:
        return 1
    npath = f"{DAEMON_PATH}/devices/{dev_id}/notifications/{notif_id}"
    ok, _ = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.dismiss")
    return 0 if ok else 1


def cmd_dismiss_all(dev_id: str) -> int:
    qdbus = find_qdbus()
    if not qdbus:
        return 1
    mgr_path = f"{DAEMON_PATH}/devices/{dev_id}/notifications"
    ok_ids, ids_out = qdbus_call(qdbus, mgr_path, f"{NOTIF_MGR_IFACE}.activeNotifications")
    if not ok_ids:
        return 1
    for nid in parse_lines(ids_out):
        npath = f"{DAEMON_PATH}/devices/{dev_id}/notifications/{nid}"
        qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.dismiss")
    return 0


def cmd_reply(dev_id: str, notif_id: str, message: str) -> int:
    qdbus = find_qdbus()
    if not qdbus or not message.strip():
        return 1
    npath = f"{DAEMON_PATH}/devices/{dev_id}/notifications/{notif_id}"
    ok, _ = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.sendReply", message)
    return 0 if ok else 1


def cmd_action(dev_id: str, notif_id: str, action_key: str) -> int:
    qdbus = find_qdbus()
    if not qdbus or not action_key:
        return 1
    npath = f"{DAEMON_PATH}/devices/{dev_id}/notifications/{notif_id}"
    ok, _ = qdbus_call(qdbus, npath, f"{NOTIF_IFACE}.sendAction", action_key)
    return 0 if ok else 1


def cmd_ping(dev_id: str) -> int:
    cli = shutil.which("kdeconnect-cli")
    if cli:
        rc, _, _ = run_cmd([cli, "--device", dev_id, "--ping"])
        return rc
    qdbus = find_qdbus()
    if not qdbus:
        return 1
    ok, _ = qdbus_call(qdbus, f"{DAEMON_PATH}/devices/{dev_id}/ping", "org.kde.kdeconnect.device.ping.sendPing")
    return 0 if ok else 1


def cmd_ring(dev_id: str) -> int:
    cli = shutil.which("kdeconnect-cli")
    if cli:
        rc, _, _ = run_cmd([cli, "--device", dev_id, "--ring"])
        return rc
    qdbus = find_qdbus()
    if not qdbus:
        return 1
    ok, _ = qdbus_call(qdbus, f"{DAEMON_PATH}/devices/{dev_id}/findmyphone", "org.kde.kdeconnect.device.findmyphone.ring")
    return 0 if ok else 1


def main() -> int:
    args = sys.argv[1:]
    if not args or args[0] == "list":
        return cmd_list()

    cmd = args[0]
    if cmd == "dismiss" and len(args) >= 3:
        return cmd_dismiss(args[1], args[2])
    if cmd == "dismiss-all" and len(args) >= 2:
        return cmd_dismiss_all(args[1])
    if cmd == "reply" and len(args) >= 4:
        return cmd_reply(args[1], args[2], " ".join(args[3:]))
    if cmd == "action" and len(args) >= 4:
        return cmd_action(args[1], args[2], " ".join(args[3:]))
    if cmd == "ping" and len(args) >= 2:
        return cmd_ping(args[1])
    if cmd == "ring" and len(args) >= 2:
        return cmd_ring(args[1])

    sys.stderr.write(__doc__ or "")
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
