#!/usr/bin/env python3
import subprocess
import re
import sys
import time
import json
import os
import shutil

# Global variables for caching totals
last_total_update = 0.0
cached_totals = ("0 B", "0 B", "0 B", "0 B", "0 B", "0 B")
last_emitted_payload = None

def emit_if_changed(payload_obj):
    global last_emitted_payload
    encoded = json.dumps(payload_obj)
    if encoded != last_emitted_payload:
        last_emitted_payload = encoded
        print(encoded, flush=True)

def detect_interface(preferred=None):
    if preferred and os.path.isdir(f"/sys/class/net/{preferred}"):
        return preferred
    net_dir = "/sys/class/net"
    ifaces = [i for i in sorted(os.listdir(net_dir)) if i != "lo"]
    for prefix in ("wl", "en", "eth"):
        for iface in ifaces:
            if iface.startswith(prefix):
                try:
                    with open(f"{net_dir}/{iface}/operstate") as f:
                        if f.read().strip() == "up":
                            return iface
                except OSError:
                    pass
    for iface in ifaces:
        try:
            with open(f"{net_dir}/{iface}/operstate") as f:
                if f.read().strip() == "up":
                    return iface
        except OSError:
            pass
    return ifaces[0] if ifaces else "wlan0"

def format_rate(bps):
    for unit in ("B", "KiB", "MiB", "GiB"):
        if bps < 1024.0 or unit == "GiB":
            return f"{bps:.1f}{unit}"
        bps /= 1024.0
    return f"{bps:.1f}B"

def format_bytes(n):
    for unit in ("B", "KiB", "MiB", "GiB", "TiB"):
        if n < 1024.0 or unit == "TiB":
            return f"{n:.2f} {unit}"
        n /= 1024.0
    return f"{n:.2f} B"

def fallback_sysfs_loop(interface):
    rx_path = f"/sys/class/net/{interface}/statistics/rx_bytes"
    tx_path = f"/sys/class/net/{interface}/statistics/tx_bytes"

    def read_bytes():
        with open(rx_path) as rf, open(tx_path) as tf:
            return int(rf.read().strip()), int(tf.read().strip())

    prev_rx, prev_tx = read_bytes()
    prev_t = time.time()
    while True:
        time.sleep(1.0)
        now = time.time()
        dt = max(now - prev_t, 0.1)
        cur_rx, cur_tx = read_bytes()
        rx_rate = max(0.0, (cur_rx - prev_rx) / dt)
        tx_rate = max(0.0, (cur_tx - prev_tx) / dt)
        prev_rx, prev_tx, prev_t = cur_rx, cur_tx, now

        rx_s = format_rate(rx_rate)
        tx_s = format_rate(tx_rate)
        tot_s = format_bytes(cur_rx + cur_tx).replace(" ", "")
        tooltip = (
            f"Interface: {interface}\n"
            f"─────────────────────────────\n"
            f"Session Received: {format_bytes(cur_rx)}\n"
            f"Session Sent:     {format_bytes(cur_tx)}\n"
            f"(Install & enable vnstat for daily/monthly totals)"
        )
        emit_if_changed({"text": f"↓{rx_s} ↑{tx_s} ({tot_s})", "tooltip": tooltip})

def get_totals(interface):
    try:
        # Run vnstat --oneline for the interface to get database summary
        res = subprocess.run(["vnstat", "--oneline", "-i", interface], capture_output=True, text=True, check=True)
        fields = res.stdout.strip().split(";")
        if len(fields) >= 15:
            # Field 6 (index 5): Daily Total
            # Field 11 (index 10): Monthly Total
            # Field 4 (index 3): Daily RX, Field 5 (index 4): Daily TX
            # Field 9 (index 8): Monthly RX, Field 10 (index 9): Monthly TX
            daily_total = fields[5].strip()
            monthly_total = fields[10].strip()
            daily_rx = fields[3].strip()
            daily_tx = fields[4].strip()
            monthly_rx = fields[8].strip()
            monthly_tx = fields[9].strip()
            return daily_total, monthly_total, daily_rx, daily_tx, monthly_rx, monthly_tx
    except Exception:
        pass
    return "0 B", "0 B", "0 B", "0 B", "0 B", "0 B"

def get_totals_cached(interface):
    global last_total_update, cached_totals
    now = time.time()
    # Cache for 60 seconds to minimize subprocess/CPU/IO overhead
    if now - last_total_update > 60.0:
        cached_totals = get_totals(interface)
        last_total_update = now
    return cached_totals

def parse_traffic(interface):
    # Run vnstat -l on the specified interface, line-buffered
    cmd = ["stdbuf", "-oL", "vnstat", interface, "-l"]
    
    # Regular expression to extract rx and tx values and their units
    pattern = re.compile(r"rx:\s*([0-9.]+)\s*(\S+).*?tx:\s*([0-9.]+)\s*(\S+)")

    try:
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
    except Exception as e:
        # If vnstat fails to run, print error JSON and wait
        err_json = {
            "text": "Err",
            "tooltip": f"Error starting vnstat: {e}"
        }
        print(json.dumps(err_json), flush=True)
        time.sleep(5)
        return

    buffer = ""
    while True:
        # Check if process has terminated
        if proc.poll() is not None:
            break
            
        char = proc.stdout.read(1)
        if not char:
            break
        buffer += char
        
        # Process lines separated by ANSI cursor-movement codes or newlines
        if "\x1b[1G" in buffer:
            parts = buffer.split("\x1b[1G")
            for part in parts[:-1]:
                process_line(part, pattern, interface)
            buffer = parts[-1]
        elif "\n" in buffer:
            parts = buffer.split("\n")
            for part in parts[:-1]:
                process_line(part, pattern, interface)
            buffer = parts[-1]

    # If the process exited, wait 5 seconds before retrying
    time.sleep(5)

def process_line(line, pattern, interface):
    # Remove terminal escape sequences (ANSI codes)
    clean_line = re.sub(r"\x1b\[[0-9;]*[a-zA-Z]", "", line).strip()
    if not clean_line:
        return
    
    match = pattern.search(clean_line)
    if match:
        rx_val, rx_unit, tx_val, tx_unit = match.groups()
        
        # Strip '/s' from units to make it more compact
        rx_u = rx_unit.replace("/s", "")
        tx_u = tx_unit.replace("/s", "")
        
        # Get cached totals
        daily_total, monthly_total, daily_rx, daily_tx, monthly_rx, monthly_tx = get_totals_cached(interface)
        
        # Format compact display text: ↓Rx ↑Tx (Today's Total)
        # e.g., ↓12.4KiB ↑2.3KiB (2.25GiB)
        d_tot_clean = daily_total.replace(" ", "")
        display_text = f"↓{rx_val}{rx_u} ↑{tx_val}{tx_u} ({d_tot_clean})"
        
        # Build structured tooltip
        tooltip_text = (
            f"Interface: {interface}\n"
            f"─────────────────────────────\n"
            f"Today's Total: {daily_total}\n"
            f"  Received: {daily_rx}\n"
            f"  Sent: {daily_tx}\n"
            f"─────────────────────────────\n"
            f"Month's Total: {monthly_total}\n"
            f"  Received: {monthly_rx}\n"
            f"  Sent: {monthly_tx}"
        )
        
        # Output JSON line only when changed to avoid waking quickbar/compositor at idle
        json_output = {
            "text": display_text,
            "tooltip": tooltip_text
        }
        emit_if_changed(json_output)

if __name__ == "__main__":
    preferred = sys.argv[1] if len(sys.argv) > 1 else None
    interface = detect_interface(preferred)

    while True:
        try:
            if shutil.which("vnstat"):
                parse_traffic(interface)
            else:
                fallback_sysfs_loop(interface)
        except KeyboardInterrupt:
            sys.exit(0)
        except Exception:
            time.sleep(5)
