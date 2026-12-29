#!/usr/bin/env python3
"""Lightweight exact kernel-counter logger for Network and Disk usage.

Reads /proc/net/dev (physical interfaces only to avoid VPN double-counting)
and /proc/diskstats (whole physical block devices). Computes exact byte deltas
from the last snapshot, updates network.db + disk.db, and maintains rolling
1-hour JSON sparklines for quick, zero-daemon analytics in screentime.
"""

import datetime as dt
import json
import os
import re
import sqlite3
import time

STATE_DIR = os.path.expanduser("~/.local/state/quickshell")
COUNTERS_PATH = os.path.join(STATE_DIR, "sys-monitor-counters.json")
NET_DB = os.path.join(STATE_DIR, "network", "network.db")
DISK_DB = os.path.join(STATE_DIR, "disk", "disk.db")
NET_HIST = os.path.join(STATE_DIR, "network-history.json")
DISK_HIST = os.path.join(STATE_DIR, "disk-history.json")

VIRTUAL_IF_PREFIXES = (
    "lo", "proton", "tun", "tap", "wg", "docker", "veth",
    "br-", "virbr", "ipv6leak", "zt", "tailscale",
)
WHOLE_DISK_RE = re.compile(r"^(nvme\d+n\d+|sd[a-z]+|vd[a-z]+|mmcblk\d+)$")


def read_net_counters() -> tuple[int, int, list[str]]:
    rx_total = 0
    tx_total = 0
    ifaces = []
    try:
        with open("/proc/net/dev", "r", encoding="utf-8") as f:
            for line in f.readlines()[2:]:
                if ":" not in line:
                    continue
                name, rest = line.split(":", 1)
                iface = name.strip()
                if any(iface.startswith(p) for p in VIRTUAL_IF_PREFIXES):
                    continue
                cols = rest.split()
                if len(cols) >= 10:
                    rx_total += int(cols[0])
                    tx_total += int(cols[8])
                    ifaces.append(iface)
    except Exception:
        pass
    return rx_total, tx_total, ifaces


def read_disk_counters() -> tuple[int, int, list[str]]:
    rd_bytes = 0
    wr_bytes = 0
    disks = []
    try:
        with open("/proc/diskstats", "r", encoding="utf-8") as f:
            for line in f:
                cols = line.split()
                if len(cols) < 14:
                    continue
                dev = cols[2]
                if not WHOLE_DISK_RE.match(dev):
                    continue
                rd_bytes += int(cols[5]) * 512
                wr_bytes += int(cols[9]) * 512
                disks.append(dev)
    except Exception:
        pass
    return rd_bytes, wr_bytes, disks


def read_nvme_temp() -> float:
    try:
        for h in os.listdir("/sys/class/hwmon"):
            with open(f"/sys/class/hwmon/{h}/name", "r", encoding="utf-8") as nf:
                if nf.read().strip() == "nvme":
                    with open(f"/sys/class/hwmon/{h}/temp1_input", "r", encoding="utf-8") as tf:
                        return round(float(tf.read().strip()) / 1000.0, 1)
    except Exception:
        pass
    return 0.0


def read_nvme_health_pct() -> int:
    import subprocess
    try:
        tree = subprocess.check_output(
            ["busctl", "--system", "tree", "org.freedesktop.UDisks2"],
            text=True, stderr=subprocess.DEVNULL, timeout=3,
        )
        m_drv = re.search(r"(/org/freedesktop/UDisks2/drives/\S+)", tree)
        if not m_drv:
            return 0
        attrs = subprocess.check_output(
            ["gdbus", "call", "--system", "--dest", "org.freedesktop.UDisks2",
             "--object-path", m_drv.group(1), "--method",
             "org.freedesktop.UDisks2.NVMe.Controller.SmartGetAttributes", "{}"],
            text=True, stderr=subprocess.DEVNULL, timeout=3,
        )
        mm = re.search(r"'percent_used':\s*<byte\s+(0x[0-9a-fA-F]+|\d+)>", attrs)
        if not mm:
            return 0
        pct_used = int(mm.group(1), 0)
        return max(0, min(100, 100 - pct_used))
    except Exception:
        return 0


def init_db(db_path: str) -> sqlite3.Connection:
    os.makedirs(os.path.dirname(db_path), exist_ok=True)
    con = sqlite3.connect(db_path, timeout=5.0)
    con.execute(
        """
        CREATE TABLE IF NOT EXISTS io_hourly (
            log_date TEXT NOT NULL,
            hour INTEGER NOT NULL,
            a_mb REAL NOT NULL DEFAULT 0,
            b_mb REAL NOT NULL DEFAULT 0,
            total_mb REAL NOT NULL DEFAULT 0,
            samples INTEGER NOT NULL DEFAULT 0,
            rate_sum REAL NOT NULL DEFAULT 0,
            rate_max REAL NOT NULL DEFAULT 0,
            PRIMARY KEY (log_date, hour)
        )
        """
    )
    con.execute(
        """
        CREATE TABLE IF NOT EXISTS io_daily (
            log_date TEXT PRIMARY KEY,
            a_mb REAL NOT NULL DEFAULT 0,
            b_mb REAL NOT NULL DEFAULT 0,
            total_mb REAL NOT NULL DEFAULT 0,
            samples INTEGER NOT NULL DEFAULT 0,
            rate_sum REAL NOT NULL DEFAULT 0,
            rate_max REAL NOT NULL DEFAULT 0,
            a_peak REAL NOT NULL DEFAULT 0,
            b_peak REAL NOT NULL DEFAULT 0,
            health_pct INTEGER NOT NULL DEFAULT 0,
            temp_max REAL NOT NULL DEFAULT 0
        )
        """
    )
    # Safe schema migration for existing DBs created before health tracking
    cols = {r[1] for r in con.execute("PRAGMA table_info(io_daily)").fetchall()}
    if "health_pct" not in cols:
        con.execute("ALTER TABLE io_daily ADD COLUMN health_pct INTEGER NOT NULL DEFAULT 0")
    if "temp_max" not in cols:
        con.execute("ALTER TABLE io_daily ADD COLUMN temp_max REAL NOT NULL DEFAULT 0")
    return con


def write_db(
    db_path: str,
    log_date: str,
    hour: int,
    a_mb: float,
    b_mb: float,
    rate: float,
    a_rate: float,
    b_rate: float,
    health_pct: int = 0,
    temp_max: float = 0.0,
) -> None:
    total_mb = a_mb + b_mb
    if total_mb <= 0 and rate <= 0 and health_pct <= 0 and temp_max <= 0:
        return
    con = init_db(db_path)
    try:
        if total_mb > 0 or rate > 0:
            con.execute(
                """
                INSERT INTO io_hourly (log_date, hour, a_mb, b_mb, total_mb, samples, rate_sum, rate_max)
                VALUES (?, ?, ?, ?, ?, 1, ?, ?)
                ON CONFLICT(log_date, hour) DO UPDATE SET
                    a_mb = a_mb + excluded.a_mb,
                    b_mb = b_mb + excluded.b_mb,
                    total_mb = total_mb + excluded.total_mb,
                    samples = samples + 1,
                    rate_sum = rate_sum + excluded.rate_sum,
                    rate_max = MAX(rate_max, excluded.rate_max)
                """,
                (log_date, hour, a_mb, b_mb, total_mb, rate, rate),
            )
        con.execute(
            """
            INSERT INTO io_daily (log_date, a_mb, b_mb, total_mb, samples, rate_sum, rate_max, a_peak, b_peak, health_pct, temp_max)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(log_date) DO UPDATE SET
                a_mb = a_mb + excluded.a_mb,
                b_mb = b_mb + excluded.b_mb,
                total_mb = total_mb + excluded.total_mb,
                samples = samples + excluded.samples,
                rate_sum = rate_sum + excluded.rate_sum,
                rate_max = MAX(rate_max, excluded.rate_max),
                a_peak = MAX(a_peak, excluded.a_peak),
                b_peak = MAX(b_peak, excluded.b_peak),
                health_pct = CASE WHEN excluded.health_pct > 0 THEN excluded.health_pct ELSE health_pct END,
                temp_max = MAX(temp_max, excluded.temp_max)
            """,
            (log_date, a_mb, b_mb, total_mb, 1 if (total_mb > 0 or rate > 0) else 0, rate, rate, a_rate, b_rate, health_pct, temp_max),
        )
        con.commit()
    finally:
        con.close()


def atomic_write_json(path: str, payload: dict) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(payload, f)
    os.replace(tmp, path)


def update_history(path: str, now_ms: int, dt_sec: float, a_mb: float, b_mb: float, rate: float) -> None:
    cutoff = now_ms - 3600000
    samples = []
    try:
        with open(path, "r", encoding="utf-8") as f:
            old = json.load(f)
        if isinstance(old.get("samples"), list):
            samples = [
                s for s in old["samples"]
                if isinstance(s, dict) and isinstance(s.get("ts"), (int, float)) and s["ts"] >= cutoff
            ]
    except Exception:
        pass

    samples.append({
        "ts": now_ms,
        "dt": round(dt_sec, 1),
        "a": round(a_mb, 4),
        "b": round(b_mb, 4),
        "r": round(rate, 3),
    })
    total_a = sum(float(s.get("a", 0)) for s in samples)
    total_b = sum(float(s.get("b", 0)) for s in samples)
    total_sec = sum(float(s.get("dt", 30)) for s in samples)
    step = max(1, len(samples) // 48)
    spark = [round(float(samples[i].get("r", 0)), 3) for i in range(0, len(samples), step)]
    if samples and (not spark or spark[-1] != round(float(samples[-1].get("r", 0)), 3)):
        spark.append(round(float(samples[-1].get("r", 0)), 3))
    r_vals = [float(s.get("r", 0)) for s in samples]
    r_sorted = sorted(r_vals)
    p95 = r_sorted[min(len(r_sorted) - 1, int(round(0.95 * (len(r_sorted) - 1))))] if r_sorted else 0.0
    atomic_write_json(path, {
        "totalMb": round(total_a + total_b, 2),
        "aMb": round(total_a, 2),
        "bMb": round(total_b, 2),
        "avgRate": round(sum(r_vals) / len(r_vals), 2) if r_vals else 0.0,
        "minRate": round(min(r_vals), 2) if r_vals else 0.0,
        "maxRate": round(max(r_vals), 2) if r_vals else 0.0,
        "p95Rate": round(p95, 2),
        "mins": int(round(total_sec / 60.0)),
        "spark": spark,
        "samples": samples,
    })


def main() -> int:
    now_ts = time.time()
    now_ms = int(now_ts * 1000)
    rx, tx, ifaces = read_net_counters()
    rd, wr, disks = read_disk_counters()

    prev = None
    try:
        with open(COUNTERS_PATH, "r", encoding="utf-8") as f:
            prev = json.load(f)
    except Exception:
        pass

    # Cache NVMe health % poll to once per hour (temp is cheap sysfs read every flush)
    last_health_ts = float(prev.get("health_ts", 0)) if prev else 0.0
    cached_health = int(prev.get("health_pct", 0)) if prev else 0
    health_ts = last_health_ts
    health_pct = cached_health
    if now_ts - last_health_ts >= 3600.0 or cached_health <= 0:
        hp = read_nvme_health_pct()
        if hp > 0:
            health_pct = hp
            health_ts = now_ts
    nvme_temp = read_nvme_temp()

    atomic_write_json(COUNTERS_PATH, {
        "ts": now_ts,
        "rx": rx,
        "tx": tx,
        "rd": rd,
        "wr": wr,
        "ifaces": ifaces,
        "disks": disks,
        "health_ts": health_ts,
        "health_pct": health_pct,
    })

    if not prev or not isinstance(prev.get("ts"), (int, float)):
        # First sample just seeds baseline counters
        init_db(NET_DB).close()
        init_db(DISK_DB).close()
        return 0

    dt_sec = now_ts - float(prev["ts"])
    # Skip tiny intervals or huge suspend gaps
    if dt_sec < 2.0 or dt_sec > 300.0:
        return 0

    now_dt = dt.datetime.now()
    log_date = now_dt.date().isoformat()
    hour = now_dt.hour

    # Network delta (MB + Mbps rate)
    d_rx = max(0, rx - int(prev.get("rx", rx)))
    d_tx = max(0, tx - int(prev.get("tx", tx)))
    rx_mb = d_rx / (1024.0 * 1024.0)
    tx_mb = d_tx / (1024.0 * 1024.0)
    rx_mbps = (d_rx * 8.0) / (dt_sec * 1_000_000.0)
    tx_mbps = (d_tx * 8.0) / (dt_sec * 1_000_000.0)
    net_mbps = rx_mbps + tx_mbps

    # Guard against counter wraps/resets producing impossible spikes (> 10 Gbps)
    if net_mbps <= 10_000.0:
        # Always keep network.db updated as an independent backup alongside vnstat
        write_db(NET_DB, log_date, hour, rx_mb, tx_mb, net_mbps, rx_mbps, tx_mbps)
        update_history(NET_HIST, now_ms, dt_sec, rx_mb, tx_mb, net_mbps)

    # Disk delta (MB + MB/s rate)
    d_rd = max(0, rd - int(prev.get("rd", rd)))
    d_wr = max(0, wr - int(prev.get("wr", wr)))
    rd_mb = d_rd / (1024.0 * 1024.0)
    wr_mb = d_wr / (1024.0 * 1024.0)
    rd_mbs = rd_mb / dt_sec
    wr_mbs = wr_mb / dt_sec
    disk_mbs = rd_mbs + wr_mbs

    # Guard against impossible NVMe reset spikes (> 20 GB/s)
    if disk_mbs <= 20_000.0:
        write_db(DISK_DB, log_date, hour, rd_mb, wr_mb, disk_mbs, rd_mbs, wr_mbs, health_pct, nvme_temp)
        update_history(DISK_HIST, now_ms, dt_sec, rd_mb, wr_mb, disk_mbs)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
