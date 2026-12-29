#!/usr/bin/env python3
"""Read-only Network & Disk analytics helper mirroring battery_analytics.py.

Usage:
  sys_monitor_analytics.py <network|disk> [YYYY-MM-DD]
"""

import datetime as dt
import json
import os
import re
import shutil
import sqlite3
import statistics
import subprocess
import sys

STATE_DIR = os.path.expanduser("~/.local/state/quickshell")
VIRTUAL_IF_PREFIXES = (
    "lo", "proton", "tun", "tap", "wg", "docker", "veth",
    "br-", "virbr", "ipv6leak", "zt", "tailscale",
)
WHOLE_DISK_RE = re.compile(r"^(nvme\d+n\d+|sd[a-z]+|vd[a-z]+|mmcblk\d+)$")


def _compute_best_streak(active_dates: set[str]) -> int:
    if not active_dates:
        return 0
    ordered = sorted(dt.date.fromisoformat(d) for d in active_dates)
    best = run = 1
    for i in range(1, len(ordered)):
        if (ordered[i] - ordered[i - 1]).days == 1:
            run += 1
            if run > best:
                best = run
        else:
            run = 1
    return best


def read_actual_daily_hours() -> tuple[float, bool]:
    """Return (avg active hours/day, is_measured) from battery.db power_hourly."""
    bat_db = os.path.join(STATE_DIR, "battery", "battery.db")
    if os.path.exists(bat_db):
        try:
            con = sqlite3.connect(f"file:{bat_db}?mode=ro", uri=True)
            row = con.execute(
                "SELECT COUNT(*), COUNT(DISTINCT log_date) FROM power_hourly WHERE wh > 0"
            ).fetchone()
            con.close()
            if row and int(row[1] or 0) > 0 and int(row[0] or 0) > 0:
                avg_h = float(row[0]) / float(row[1])
                return max(1.0, min(24.0, round(avg_h, 1))), True
        except Exception:
            pass
    return 6.0, False


def read_nvme_smart() -> dict:
    smart = {
        "available": False,
        "model": "",
        "firmware": "",
        "healthPct": 0,
        "percentUsed": 0,
        "availSpare": 0,
        "spareThresh": 0,
        "tempC": 0.0,
        "powerOnHours": 0,
        "powerCycles": 0,
        "unsafeShutdowns": 0,
        "mediaErrors": 0,
        "totalReadTb": 0.0,
        "totalWrittenTb": 0.0,
        "selftest": "unknown",
        "warnings": 0,
    }
    try:
        if os.path.isdir("/sys/class/nvme/nvme0"):
            smart["model"] = open("/sys/class/nvme/nvme0/model").read().strip()
            smart["firmware"] = open("/sys/class/nvme/nvme0/firmware_rev").read().strip()
    except Exception:
        pass
    try:
        for h in os.listdir("/sys/class/hwmon"):
            nm = open(f"/sys/class/hwmon/{h}/name").read().strip()
            if nm == "nvme":
                smart["tempC"] = round(float(open(f"/sys/class/hwmon/{h}/temp1_input").read().strip()) / 1000.0, 1)
                break
    except Exception:
        pass

    import subprocess
    try:
        tree = subprocess.check_output(
            ["busctl", "--system", "tree", "org.freedesktop.UDisks2"],
            text=True, stderr=subprocess.DEVNULL, timeout=3,
        )
        m_drv = re.search(r"(/org/freedesktop/UDisks2/drives/\S+)", tree)
        if not m_drv:
            return smart
        obj = m_drv.group(1)
        props = subprocess.check_output(
            ["gdbus", "call", "--system", "--dest", "org.freedesktop.UDisks2",
             "--object-path", obj, "--method", "org.freedesktop.DBus.Properties.GetAll",
             "org.freedesktop.UDisks2.NVMe.Controller"],
            text=True, stderr=subprocess.DEVNULL, timeout=3,
        )
        attrs = subprocess.check_output(
            ["gdbus", "call", "--system", "--dest", "org.freedesktop.UDisks2",
             "--object-path", obj, "--method", "org.freedesktop.UDisks2.NVMe.Controller.SmartGetAttributes", "{}"],
            text=True, stderr=subprocess.DEVNULL, timeout=3,
        )

        def _u64(src: str, key: str) -> int:
            mm = re.search(rf"'{key}':\s*<(?:uint64|uint32|uint16|int32|int64)\s+(-?\d+)>", src)
            return int(mm.group(1)) if mm else 0

        def _byte(src: str, key: str) -> int:
            mm = re.search(rf"'{key}':\s*<byte\s+(0x[0-9a-fA-F]+|\d+)>", src)
            if not mm:
                return 0
            return int(mm.group(1), 0)

        poh = _u64(props, "SmartPowerOnHours")
        st_m = re.search(r"'SmartSelftestStatus':\s*<'([^']+)'>", props)
        if smart["tempC"] <= 0:
            tk = _u64(props, "SmartTemperature")
            if tk > 0:
                smart["tempC"] = round(tk - 273.15, 1)

        pct_used = _byte(attrs, "percent_used")
        avail_spare = _byte(attrs, "avail_spare")
        spare_thresh = _byte(attrs, "spare_thresh")
        tot_r = _u64(attrs, "total_data_read")
        tot_w = _u64(attrs, "total_data_written")
        tot_w_tb = tot_w / (1024.0 ** 4)
        tot_w_gb = tot_w / (1024.0 ** 3)
        # Actual average active hours/day from battery.db (falls back to 6.0h/d if no data)
        daily_hrs, hrs_measured = read_actual_daily_hours()
        # SMART percent_used includes internal write amplification; use at least realistic spec floor (~300 TBW for 512GB class)
        smart_rated_tbw = round(tot_w_tb / (pct_used / 100.0), 0) if pct_used > 0 else 0.0
        # For NVMe drives, realistic TBW endurance is often higher than raw host-write/percent_used ratio
        est_rated_tbw = max(smart_rated_tbw, 300.0 if ("512" in smart.get("model", "") or "500" in smart.get("model", "")) else smart_rated_tbw)
        est_rem_tbw = round(max(0.0, est_rated_tbw - tot_w_tb), 0) if est_rated_tbw > 0 else 0.0
        avg_gb_per_hr = round(tot_w_gb / poh, 1) if poh > 0 else 0.0
        rem_pct = max(0, 100 - pct_used)
        # Blend conservative SMART wear-rate remaining hours
        est_hrs_left = int(round((poh / pct_used) * rem_pct)) if (pct_used > 0 and poh > 0) else 0
        est_years_left = round(est_hrs_left / (365.0 * daily_hrs), 1) if est_hrs_left > 0 else 0.0

        smart.update({
            "available": True,
            "percentUsed": pct_used,
            "healthPct": max(0, min(100, rem_pct)),
            "availSpare": avail_spare,
            "spareThresh": spare_thresh,
            "powerOnHours": poh,
            "powerCycles": _u64(attrs, "power_cycles"),
            "unsafeShutdowns": _u64(attrs, "unsafe_shutdowns"),
            "mediaErrors": _u64(attrs, "media_errors"),
            "totalReadTb": round(tot_r / (1024.0 ** 4), 1),
            "totalWrittenTb": round(tot_w_tb, 1),
            "estRatedTbw": int(est_rated_tbw),
            "smartRatedTbw": int(smart_rated_tbw),
            "estRemainingTbw": int(est_rem_tbw),
            "avgWriteGbHr": avg_gb_per_hr,
            "dailyAvgHrs": daily_hrs,
            "dailyHrsMeasured": hrs_measured,
            "estHoursLeft": est_hrs_left,
            "estYearsLeft": est_years_left,
            "selftest": st_m.group(1) if st_m else "unknown",
            "warnings": 0 if "'SmartCriticalWarning': <@as []>" in props else 1,
        })
    except Exception:
        if smart["tempC"] > 0 or smart["model"]:
            smart["available"] = True
    return smart


def read_live_info(mode: str) -> dict:
    if mode == "network":
        ifaces = []
        vpn_active = False
        rx_errs = tx_drops = 0
        rx_total_gb = tx_total_gb = 0.0
        try:
            with open("/proc/net/dev", "r", encoding="utf-8") as f:
                for line in f.readlines()[2:]:
                    if ":" not in line:
                        continue
                    name, rest = line.split(":", 1)
                    iface = name.strip()
                    cols = rest.split()
                    if len(cols) < 12:
                        continue
                    if iface.startswith(("proton", "tun", "wg", "tailscale")):
                        if int(cols[0]) > 0 or int(cols[8]) > 0:
                            vpn_active = True
                    if any(iface.startswith(p) for p in VIRTUAL_IF_PREFIXES):
                        continue
                    rx_total_gb += int(cols[0]) / (1024.0 ** 3)
                    tx_total_gb += int(cols[8]) / (1024.0 ** 3)
                    rx_errs += int(cols[2])
                    tx_drops += int(cols[11])
                    oper = "unknown"
                    try:
                        oper = open(f"/sys/class/net/{iface}/operstate").read().strip()
                    except Exception:
                        pass
                    ifaces.append({"name": iface, "state": oper})
        except Exception:
            pass
        primary = next((i for i in ifaces if i["state"] == "up"), ifaces[0] if ifaces else {"name": "—", "state": "down"})
        return {
            "primaryLabel": primary["name"],
            "status": "VPN + " + primary["state"].upper() if vpn_active else primary["state"].upper(),
            "vpn": vpn_active,
            "aTotalGb": round(rx_total_gb, 2),
            "bTotalGb": round(tx_total_gb, 2),
            "errors": rx_errs,
            "drops": tx_drops,
            "usedPct": 0,
            "usedGb": 0.0,
            "totalGb": 0.0,
            "freeGb": 0.0,
            "detailText": f"Errs: {rx_errs} · Drops: {tx_drops} · Boot: {rx_total_gb:.1f}G↓ / {tx_total_gb:.1f}G↑",
        }
    else:
        disks = []
        rd_gb = wr_gb = 0.0
        try:
            with open("/proc/diskstats", "r", encoding="utf-8") as f:
                for line in f:
                    cols = line.split()
                    if len(cols) >= 14 and WHOLE_DISK_RE.match(cols[2]):
                        disks.append(cols[2])
                        rd_gb += (int(cols[5]) * 512) / (1024.0 ** 3)
                        wr_gb += (int(cols[9]) * 512) / (1024.0 ** 3)
        except Exception:
            pass
        used_gb = total_gb = free_gb = 0.0
        used_pct = 0
        try:
            st = os.statvfs("/")
            total_gb = (st.f_blocks * st.f_frsize) / (1024.0 ** 3)
            free_gb = (st.f_bavail * st.f_frsize) / (1024.0 ** 3)
            used_gb = total_gb - ((st.f_bfree * st.f_frsize) / (1024.0 ** 3))
            used_pct = int(round((used_gb / total_gb) * 100)) if total_gb > 0 else 0
        except Exception:
            pass
        dev = disks[0] if disks else "disk"
        smart = read_nvme_smart()
        return {
            "primaryLabel": dev,
            "status": f"{used_pct}% USED",
            "vpn": False,
            "aTotalGb": round(rd_gb, 2),
            "bTotalGb": round(wr_gb, 2),
            "errors": 0,
            "drops": 0,
            "usedPct": used_pct,
            "usedGb": round(used_gb, 1),
            "totalGb": round(total_gb, 1),
            "freeGb": round(free_gb, 1),
            "smart": smart,
            "detailText": f"Free: {free_gb:.0f}G · Used: {used_gb:.0f}/{total_gb:.0f}G · Boot: {rd_gb:.1f}G R / {wr_gb:.1f}G W",
        }


def read_last_hour(hist_path: str) -> dict:
    try:
        with open(hist_path, "r", encoding="utf-8") as f:
            data = json.load(f)
        return {
            "totalMb": round(float(data.get("totalMb", 0)), 2),
            "aMb": round(float(data.get("aMb", 0)), 2),
            "bMb": round(float(data.get("bMb", 0)), 2),
            "avgRate": round(float(data.get("avgRate", 0)), 2),
            "minRate": round(float(data.get("minRate", 0)), 2),
            "maxRate": round(float(data.get("maxRate", 0)), 2),
            "p95Rate": round(float(data.get("p95Rate", 0)), 2),
            "mins": int(data.get("mins", 0)),
            "spark": [float(x) for x in data.get("spark", []) if isinstance(x, (int, float))],
        }
    except Exception:
        return {
            "totalMb": 0.0, "aMb": 0.0, "bMb": 0.0,
            "avgRate": 0.0, "minRate": 0.0, "maxRate": 0.0, "p95Rate": 0.0,
            "mins": 0, "spark": [],
        }


def band_thresholds(mode: str) -> tuple[float, float, float, list[str]]:
    if mode == "network":
        return 0.5, 5.0, 25.0, ["<0.5", "0.5–5", "5–25", "25+"]
    return 1.0, 10.0, 50.0, ["<1", "1–10", "10–50", "50+"]


def classify_band(rate: float, t1: float, t2: float, t3: float) -> str:
    if rate < t1:
        return "idle"
    if rate < t2:
        return "light"
    if rate < t3:
        return "moderate"
    return "heavy"


def build_vnstat_network_payload(target: dt.date, meta: dict, live: dict, last_hour: dict, t1: float, t2: float, t3: float) -> dict | None:
    if not shutil.which("vnstat"):
        return None
    try:
        raw_json = subprocess.check_output(["vnstat", "--json"], text=True, stderr=subprocess.DEVNULL, timeout=4)
        parsed = json.loads(raw_json)
        ifaces = parsed.get("interfaces") or []
        if not ifaces:
            return None
        primary_name = str(live.get("primaryLabel") or "")
        iface_obj = next((i for i in ifaces if i.get("name") == primary_name), ifaces[0])
        traffic = iface_obj.get("traffic") or {}
    except Exception:
        return None

    def _mb(val: float) -> float:
        return float(val) / (1024.0 * 1024.0)

    def _mbps_from_hour_mb(mb: float) -> float:
        # Average Mbps over 1 hour = MB * 1.048576 * 8 / 3600
        return (mb * 1024.0 * 1024.0 * 8.0) / (3600.0 * 1_000_000.0)

    daily_map: dict[str, tuple[float, float, float]] = {}
    for row in traffic.get("day") or []:
        d = row.get("date") or {}
        iso = f"{int(d.get('year', 0)):04d}-{int(d.get('month', 0)):02d}-{int(d.get('day', 0)):02d}"
        rx = _mb(row.get("rx", 0))
        tx = _mb(row.get("tx", 0))
        daily_map[iso] = (rx, tx, rx + tx)

    hourly_map: dict[tuple[str, int], tuple[float, float, float]] = {}
    for row in traffic.get("hour") or []:
        d = row.get("date") or {}
        tm = row.get("time") or {}
        iso = f"{int(d.get('year', 0)):04d}-{int(d.get('month', 0)):02d}-{int(d.get('day', 0)):02d}"
        hr = int(tm.get("hour", 0))
        rx = _mb(row.get("rx", 0))
        tx = _mb(row.get("tx", 0))
        hourly_map[(iso, hr)] = (rx, tx, rx + tx)

    def tod_for(start_iso: str, end_iso: str) -> dict:
        tod = {"night": 0.0, "morning": 0.0, "afternoon": 0.0, "evening": 0.0}
        for (iso, h), (_, _, tot) in hourly_map.items():
            if start_iso <= iso <= end_iso:
                if 0 <= h < 6: tod["night"] += tot
                elif 6 <= h < 12: tod["morning"] += tot
                elif 12 <= h < 18: tod["afternoon"] += tot
                else: tod["evening"] += tot
        return {k: round(v, 2) for k, v in tod.items()}

    def bands_for(start_iso: str, end_iso: str) -> dict:
        bands = {"idle": 0, "light": 0, "moderate": 0, "heavy": 0}
        for (iso, _), (_, _, tot) in hourly_map.items():
            if start_iso <= iso <= end_iso and tot > 0:
                bands[classify_band(_mbps_from_hour_mb(tot), t1, t2, t3)] += 1
        return bands

    day_iso = target.isoformat()
    prev_day_iso = (target - dt.timedelta(days=1)).isoformat()
    d_a, d_b, d_tot = daily_map.get(day_iso, (0.0, 0.0, 0.0))
    prev_tot = daily_map.get(prev_day_iso, (0.0, 0.0, 0.0))[2]

    hourly = [0.0] * 24
    hourly_a = [0.0] * 24
    hourly_b = [0.0] * 24
    hourly_avg = [0.0] * 24
    for h in range(24):
        ra, rb, rt = hourly_map.get((day_iso, h), (0.0, 0.0, 0.0))
        hourly[h] = round(rt, 2)
        hourly_a[h] = round(ra, 2)
        hourly_b[h] = round(rb, 2)
        hourly_avg[h] = round(_mbps_from_hour_mb(rt), 2)

    active_hours = sorted(
        [
            {"hour": h, "mb": hourly[h], "avgRate": hourly_avg[h], "pct": round((hourly[h] / d_tot) * 100.0, 1) if d_tot > 0 else 0.0}
            for h in range(24) if hourly[h] > 0
        ],
        key=lambda x: x["mb"], reverse=True,
    )
    peak_h_idx = max(range(24), key=lambda i: hourly[i]) if any(hourly) else -1
    day_avg_r = sum(x["avgRate"] for x in active_hours) / len(active_hours) if active_hours else 0.0
    day_peak_r = max(last_hour.get("maxRate", 0.0), max((x["avgRate"] for x in active_hours), default=0.0))

    day_data = {
        "totalMb": round(d_tot, 2), "aMb": round(d_a, 2), "bMb": round(d_b, 2),
        "avgRate": round(day_avg_r, 2), "peakRate": round(day_peak_r, 2),
        "aPeak": round(max((_mbps_from_hour_mb(x) for x in hourly_a), default=0.0), 2),
        "bPeak": round(max((_mbps_from_hour_mb(x) for x in hourly_b), default=0.0), 2),
        "peakHour": f"{peak_h_idx:02d}:00" if peak_h_idx >= 0 else "—",
        "peakHourMb": round(hourly[peak_h_idx], 2) if peak_h_idx >= 0 else 0.0,
        "prevMb": round(prev_tot, 2),
        "activeHours": len(active_hours),
        "avgHourlyMb": round(d_tot / len(active_hours), 2) if active_hours else 0.0,
        "samples": len(active_hours),
        "hourly": hourly, "hourlyA": hourly_a, "hourlyB": hourly_b, "hourlyAvgRate": hourly_avg,
        "topHours": active_hours[:3],
        "bands": bands_for(day_iso, day_iso),
        "tod": tod_for(day_iso, day_iso),
    }

    day_names = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
    full_day_names = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]

    # WEEK
    wk_start = target - dt.timedelta(days=6)
    wk_end = target
    prev_wk_start = wk_start - dt.timedelta(days=7)
    prev_wk_end = wk_start - dt.timedelta(days=1)
    prev_wk_mb = sum(v[2] for k, v in daily_map.items() if prev_wk_start.isoformat() <= k <= prev_wk_end.isoformat())
    wk_days, wd_vals, we_vals, wk_active = [], [], [], []
    wk_total = wk_a = wk_b = wk_peak = 0.0
    best = ("", 1e18)
    worst = ("", 0.0)
    for i in range(7):
        cd = wk_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        a, b, tot = daily_map.get(iso, (0.0, 0.0, 0.0))
        avg_r = _mbps_from_hour_mb(tot / 24.0) if tot > 0 else 0.0
        wk_days.append({"date": iso, "label": day_names[cd.weekday()], "mb": round(tot, 2), "aMb": round(a, 2), "bMb": round(b, 2), "avgRate": round(avg_r, 2)})
        if tot > 0:
            wk_total += tot; wk_a += a; wk_b += b
            wk_active.append(tot)
            (we_vals if cd.weekday() >= 5 else wd_vals).append(tot)
            if tot < best[1]: best = (iso, tot)
            if tot > worst[1]: worst = (iso, tot)
    wk_heatmap = []
    wk_h_tot = [0.0] * 24
    max_wk_hour = 0.0
    for i in range(7):
        cd = wk_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        hrs = [round(hourly_map.get((iso, h), (0.0, 0.0, 0.0))[2], 2) for h in range(24)]
        rates = [round(_mbps_from_hour_mb(v), 2) for v in hrs]
        for h in range(24):
            wk_h_tot[h] += hrs[h]
            wk_peak = max(wk_peak, rates[h])
        max_wk_hour = max(max_wk_hour, max(hrs))
        wk_heatmap.append({"date": iso, "label": full_day_names[cd.weekday()], "shortLabel": day_names[cd.weekday()], "isTarget": cd == target, "hours": hrs, "hoursAvgRate": rates})
    wk_peak_idx = max(range(24), key=lambda i: wk_h_tot[i]) if any(wk_h_tot) else -1
    wk_a_share = round((wk_a / wk_total) * 100) if wk_total > 0 else 0
    week_data = {
        "range": f"{wk_start.strftime('%b %d')} – {wk_end.strftime('%b %d')}",
        "totalMb": round(wk_total, 2), "aMb": round(wk_a, 2), "bMb": round(wk_b, 2),
        "aSharePct": wk_a_share, "bSharePct": max(0, 100 - wk_a_share) if wk_total > 0 else 0,
        "avgRate": round(_mbps_from_hour_mb(wk_total / max(1, 24 * len(wk_active))), 2) if wk_active else 0.0,
        "peakRate": round(wk_peak, 2),
        "dailyAvgMb": round(wk_total / max(1, len(wk_active)), 2) if wk_active else 0.0,
        "medianDailyMb": round(statistics.median(wk_active), 2) if wk_active else 0.0,
        "activeDays": len(wk_active),
        "peakHour": f"{wk_peak_idx:02d}:00" if wk_peak_idx >= 0 else "—",
        "peakHourAvgRate": round(_mbps_from_hour_mb(wk_h_tot[wk_peak_idx] / max(1, len(wk_active))), 2) if (wk_peak_idx >= 0 and wk_active) else 0.0,
        "prevMb": round(prev_wk_mb, 2),
        "days": wk_days, "heatmap": wk_heatmap, "maxHourMb": round(max_wk_hour, 2),
        "weekdayAvgMb": round(sum(wd_vals) / len(wd_vals), 2) if wd_vals else 0.0,
        "weekendAvgMb": round(sum(we_vals) / len(we_vals), 2) if we_vals else 0.0,
        "bestDay": best[0], "bestMb": round(best[1], 2) if best[0] else 0.0,
        "worstDay": worst[0], "worstMb": round(worst[1], 2) if worst[0] else 0.0,
        "bands": bands_for(wk_start.isoformat(), wk_end.isoformat()),
        "tod": tod_for(wk_start.isoformat(), wk_end.isoformat()),
    }

    # MONTH
    m_start = target - dt.timedelta(days=29)
    m_end = target
    pm_start = m_start - dt.timedelta(days=30)
    pm_end = m_start - dt.timedelta(days=1)
    pm_mb = sum(v[2] for k, v in daily_map.items() if pm_start.isoformat() <= k <= pm_end.isoformat())
    m_days, m_active, m_wd, m_we = [], [], [], []
    m_total = m_a = m_b = 0.0
    m_best = ("", 1e18)
    m_worst = ("", 0.0)
    for i in range(30):
        cd = m_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        a, b, tot = daily_map.get(iso, (0.0, 0.0, 0.0))
        avg_r = _mbps_from_hour_mb(tot / 24.0) if tot > 0 else 0.0
        m_days.append({"day": cd.day, "date": iso, "label": cd.strftime("%d %b"), "mb": round(tot, 2), "aMb": round(a, 2), "bMb": round(b, 2), "avgRate": round(avg_r, 2), "peakRate": 0.0})
        if tot > 0:
            m_total += tot; m_a += a; m_b += b
            m_active.append(tot)
            (m_we if cd.weekday() >= 5 else m_wd).append(tot)
            if tot < m_best[1]: m_best = (iso, tot)
            if tot > m_worst[1]: m_worst = (iso, tot)
    m_daily_avg = m_total / len(m_active) if m_active else 0.0
    month_data = {
        "label": f"{m_start.strftime('%d %b')} – {m_end.strftime('%d %b')}",
        "firstWeekday": m_start.weekday(),
        "totalMb": round(m_total, 2), "aMb": round(m_a, 2), "bMb": round(m_b, 2),
        "avgRate": round(_mbps_from_hour_mb(m_total / max(1, 24 * len(m_active))), 2) if m_active else 0.0,
        "dailyAvgMb": round(m_daily_avg, 2),
        "medianDailyMb": round(statistics.median(m_active), 2) if m_active else 0.0,
        "weekdayAvgMb": round(sum(m_wd) / len(m_wd), 2) if m_wd else 0.0,
        "weekendAvgMb": round(sum(m_we) / len(m_we), 2) if m_we else 0.0,
        "bestDay": m_best[0], "bestMb": round(m_best[1], 2) if m_best[0] else 0.0,
        "worstDay": m_worst[0], "worstMb": round(m_worst[1], 2) if m_worst[0] else 0.0,
        "highDays": sum(1 for v in m_active if m_daily_avg > 0 and v >= m_daily_avg * 1.25),
        "prevMb": round(pm_mb, 2),
        "days": m_days, "maxDayMb": round(max((x["mb"] for x in m_days), default=0.0), 2),
        "activeDays": len(m_active),
        "bands": bands_for(m_start.isoformat(), m_end.isoformat()),
        "tod": tod_for(m_start.isoformat(), m_end.isoformat()),
    }

    # YEAR
    y_start_d = target - dt.timedelta(days=364)
    y_end_d = target
    m_names = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
    y_months = []
    y_total = y_a = y_b = 0.0
    y_active = 0
    best_mo = ("", 1e18)
    worst_mo = ("", 0.0)
    for back in range(11, -1, -1):
        tot_m = target.year * 12 + (target.month - 1) - back
        yr, mo = divmod(tot_m, 12)
        mo += 1
        prefix = f"{yr}-{mo:02d}-"
        ma = sum(v[0] for k, v in daily_map.items() if k.startswith(prefix))
        mb = sum(v[1] for k, v in daily_map.items() if k.startswith(prefix))
        mt = ma + mb
        mdays = sum(1 for k, v in daily_map.items() if k.startswith(prefix) and v[2] > 0)
        lbl = f"{m_names[mo - 1]} {yr}"
        y_months.append({"month": mo, "label": m_names[mo - 1], "fullLabel": lbl, "year": yr, "mb": round(mt, 2), "aMb": round(ma, 2), "bMb": round(mb, 2), "avgRate": round(_mbps_from_hour_mb(mt / max(1, 24 * mdays)), 2) if mdays > 0 else 0.0, "activeDays": mdays})
        y_total += mt; y_a += ma; y_b += mb
        if mt > 0:
            y_active += mdays
            if mt < best_mo[1]: best_mo = (lbl, mt)
            if mt > worst_mo[1]: worst_mo = (lbl, mt)

    y_heatmap = []
    cur_d = y_start_d
    y_max_day = 0.0
    y_peak_day = ""
    while cur_d <= y_end_d:
        iso = cur_d.isoformat()
        v = daily_map.get(iso, (0.0, 0.0, 0.0))[2]
        if v > y_max_day: y_max_day = v; y_peak_day = iso
        y_heatmap.append({"date": iso, "mb": round(v, 2), "weekday": cur_d.weekday()})
        cur_d += dt.timedelta(days=1)

    y_a_share = round((y_a / y_total) * 100) if y_total > 0 else 0
    year_data = {
        "year": f"{y_start_d.strftime('%b %Y')} – {y_end_d.strftime('%b %Y')}",
        "totalMb": round(y_total, 2), "aMb": round(y_a, 2), "bMb": round(y_b, 2),
        "aSharePct": y_a_share, "bSharePct": max(0, 100 - y_a_share) if y_total > 0 else 0,
        "avgRate": round(_mbps_from_hour_mb(y_total / max(1, 24 * y_active)), 2) if y_active > 0 else 0.0,
        "months": y_months, "heatmap": y_heatmap, "maxDayMb": round(y_max_day, 2),
        "activeDays": y_active,
        "bestMonth": best_mo[0], "bestMonthMb": round(best_mo[1], 2) if best_mo[0] else 0.0,
        "worstMonth": worst_mo[0], "worstMonthMb": round(worst_mo[1], 2) if worst_mo[0] else 0.0,
        "peakDay": y_peak_day, "peakDayMb": round(y_max_day, 2),
    }

    active_dates = {k for k, v in daily_map.items() if v[2] > 0}
    streak = 0
    cur = dt.date.today()
    if cur.isoformat() not in active_dates:
        cur -= dt.timedelta(days=1)
    while cur.isoformat() in active_dates:
        streak += 1
        cur -= dt.timedelta(days=1)
    total_all = sum(v[2] for v in daily_map.values())
    days_tracked = len(active_dates)
    peak_rate_all = max(last_hour.get("maxRate", 0.0), max((_mbps_from_hour_mb(v[2]) for v in hourly_map.values()), default=0.0))

    live["detailText"] = f"Source: vnstat ({iface_obj.get('name', primary_name)}) · " + str(live.get("detailText", ""))
    return {
        "hasData": days_tracked > 0,
        "date": day_iso,
        "meta": meta,
        "live": live,
        "lastHour": last_hour,
        "day": day_data,
        "week": week_data,
        "month": month_data,
        "year": year_data,
        "allTime": {
            "totalMb": round(total_all, 2),
            "daysTracked": days_tracked,
            "avgDailyMb": round(total_all / days_tracked, 2) if days_tracked > 0 else 0.0,
            "peakRate": round(peak_rate_all, 2),
            "streak": streak,
            "bestStreak": _compute_best_streak(active_dates),
        },
    }


def main() -> int:
    mode = sys.argv[1].lower() if len(sys.argv) > 1 else "network"
    if mode not in ("network", "disk"):
        mode = "network"
    date_str = sys.argv[2] if len(sys.argv) > 2 else dt.date.today().isoformat()
    try:
        target = dt.date.fromisoformat(date_str)
    except ValueError:
        target = dt.date.today()

    db_path = os.path.join(STATE_DIR, mode, f"{mode}.db")
    hist_path = os.path.join(STATE_DIR, f"{mode}-history.json")
    t1, t2, t3, band_labels = band_thresholds(mode)

    meta = {
        "mode": mode,
        "aLabel": "Download" if mode == "network" else "Read",
        "bLabel": "Upload" if mode == "network" else "Write",
        "aShort": "DL" if mode == "network" else "R",
        "bShort": "UL" if mode == "network" else "W",
        "rateUnit": "Mbps" if mode == "network" else "MB/s",
        "bandLabels": band_labels,
    }

    live = read_live_info(mode)
    last_hour = read_last_hour(hist_path)

    # network.db is primary (backed up by user). Fall back to vnstat only if network.db doesn't exist yet.
    if mode == "network" and not os.path.exists(db_path):
        vn_payload = build_vnstat_network_payload(target, meta, live, last_hour, t1, t2, t3)
        if vn_payload is not None:
            print(json.dumps(vn_payload))
            return 0

    empty_tod = {"night": 0.0, "morning": 0.0, "afternoon": 0.0, "evening": 0.0}
    empty_bands = {"idle": 0, "light": 0, "moderate": 0, "heavy": 0}

    if not os.path.exists(db_path):
        print(json.dumps({
            "hasData": False,
            "date": target.isoformat(),
            "meta": meta,
            "live": live,
            "lastHour": last_hour,
            "day": {
                "totalMb": 0, "aMb": 0, "bMb": 0, "avgRate": 0, "peakRate": 0,
                "peakHour": "—", "peakHourMb": 0, "prevMb": 0, "activeHours": 0,
                "avgHourlyMb": 0, "samples": 0, "aPeak": 0, "bPeak": 0,
                "hourly": [0.0] * 24, "hourlyA": [0.0] * 24, "hourlyB": [0.0] * 24,
                "hourlyAvgRate": [0.0] * 24, "topHours": [], "bands": empty_bands, "tod": empty_tod,
            },
            "week": {
                "range": "", "totalMb": 0, "aMb": 0, "bMb": 0, "aSharePct": 0, "bSharePct": 0,
                "avgRate": 0, "peakRate": 0, "dailyAvgMb": 0, "medianDailyMb": 0,
                "activeDays": 0, "peakHour": "—", "peakHourAvgRate": 0, "prevMb": 0,
                "days": [], "heatmap": [], "maxHourMb": 0, "weekdayAvgMb": 0, "weekendAvgMb": 0,
                "bestDay": "", "bestMb": 0, "worstDay": "", "worstMb": 0,
                "bands": empty_bands, "tod": empty_tod,
            },
            "month": {
                "label": "", "firstWeekday": 0, "totalMb": 0, "aMb": 0, "bMb": 0,
                "avgRate": 0, "dailyAvgMb": 0, "medianDailyMb": 0, "weekdayAvgMb": 0, "weekendAvgMb": 0,
                "bestDay": "", "bestMb": 0, "worstDay": "", "worstMb": 0, "highDays": 0,
                "prevMb": 0, "days": [], "maxDayMb": 0, "activeDays": 0,
                "bands": empty_bands, "tod": empty_tod,
            },
            "year": {
                "year": "", "totalMb": 0, "aMb": 0, "bMb": 0, "aSharePct": 0, "bSharePct": 0,
                "avgRate": 0, "months": [], "heatmap": [], "maxDayMb": 0, "activeDays": 0,
                "bestMonth": "", "bestMonthMb": 0, "worstMonth": "", "worstMonthMb": 0,
                "peakDay": "", "peakDayMb": 0,
            },
            "allTime": {
                "totalMb": 0, "daysTracked": 0, "avgDailyMb": 0, "peakRate": 0,
                "streak": 0, "bestStreak": 0,
            },
        }))
        return 0

    con = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    con.row_factory = sqlite3.Row

    def tod_for(start_iso: str, end_iso: str) -> dict:
        rows = con.execute(
            "SELECT hour, SUM(total_mb) AS s FROM io_hourly WHERE log_date >= ? AND log_date <= ? GROUP BY hour",
            (start_iso, end_iso),
        ).fetchall()
        tod = dict(empty_tod)
        for r in rows:
            h = int(r["hour"])
            v = float(r["s"] or 0.0)
            if 0 <= h < 6:
                tod["night"] += v
            elif 6 <= h < 12:
                tod["morning"] += v
            elif 12 <= h < 18:
                tod["afternoon"] += v
            else:
                tod["evening"] += v
        return {k: round(v, 2) for k, v in tod.items()}

    def bands_for(start_iso: str, end_iso: str) -> dict:
        bands = dict(empty_bands)
        for r in con.execute(
            "SELECT rate_sum, samples, total_mb FROM io_hourly WHERE log_date >= ? AND log_date <= ?",
            (start_iso, end_iso),
        ):
            cnt = int(r["samples"] or 0)
            if cnt > 0 and float(r["total_mb"] or 0) > 0:
                bands[classify_band(float(r["rate_sum"] or 0) / cnt, t1, t2, t3)] += 1
        return bands

    # ── DAY ──
    day_iso = target.isoformat()
    prev_day_iso = (target - dt.timedelta(days=1)).isoformat()
    d_row = con.execute("SELECT * FROM io_daily WHERE log_date = ?", (day_iso,)).fetchone()
    pd_row = con.execute("SELECT total_mb FROM io_daily WHERE log_date = ?", (prev_day_iso,)).fetchone()

    hourly = [0.0] * 24
    hourly_a = [0.0] * 24
    hourly_b = [0.0] * 24
    hourly_avg = [0.0] * 24
    day_bands = dict(empty_bands)
    for r in con.execute("SELECT * FROM io_hourly WHERE log_date = ?", (day_iso,)):
        h = int(r["hour"])
        if 0 <= h < 24:
            tot = float(r["total_mb"] or 0.0)
            cnt = int(r["samples"] or 0)
            avg_r = float(r["rate_sum"] or 0.0) / cnt if cnt > 0 else 0.0
            hourly[h] = round(tot, 2)
            hourly_a[h] = round(float(r["a_mb"] or 0.0), 2)
            hourly_b[h] = round(float(r["b_mb"] or 0.0), 2)
            hourly_avg[h] = round(avg_r, 2)
            if cnt > 0 and tot > 0:
                day_bands[classify_band(avg_r, t1, t2, t3)] += 1

    day_total = float(d_row["total_mb"]) if d_row else 0.0
    day_a = float(d_row["a_mb"]) if d_row else 0.0
    day_b = float(d_row["b_mb"]) if d_row else 0.0
    day_samples = int(d_row["samples"]) if d_row else 0
    day_avg_r = float(d_row["rate_sum"]) / max(1, day_samples) if d_row else 0.0
    day_peak_r = float(d_row["rate_max"]) if d_row else 0.0

    active_hours = []
    for i in range(24):
        if hourly[i] > 0:
            active_hours.append({
                "hour": i,
                "mb": hourly[i],
                "avgRate": hourly_avg[i],
                "pct": round((hourly[i] / day_total) * 100.0, 1) if day_total > 0 else 0.0,
            })
    active_hours.sort(key=lambda x: x["mb"], reverse=True)
    peak_h_idx = max(range(24), key=lambda i: hourly[i]) if any(hourly) else -1

    day_data = {
        "totalMb": round(day_total, 2),
        "aMb": round(day_a, 2),
        "bMb": round(day_b, 2),
        "avgRate": round(day_avg_r, 2),
        "peakRate": round(day_peak_r, 2),
        "aPeak": round(float(d_row["a_peak"]), 2) if d_row else 0.0,
        "bPeak": round(float(d_row["b_peak"]), 2) if d_row else 0.0,
        "peakHour": f"{peak_h_idx:02d}:00" if peak_h_idx >= 0 else "—",
        "peakHourMb": round(hourly[peak_h_idx], 2) if peak_h_idx >= 0 else 0.0,
        "prevMb": round(float(pd_row["total_mb"]), 2) if pd_row else 0.0,
        "activeHours": len(active_hours),
        "avgHourlyMb": round(day_total / len(active_hours), 2) if active_hours else 0.0,
        "samples": day_samples,
        "hourly": hourly,
        "hourlyA": hourly_a,
        "hourlyB": hourly_b,
        "hourlyAvgRate": hourly_avg,
        "topHours": active_hours[:3],
        "bands": day_bands,
        "tod": tod_for(day_iso, day_iso),
    }

    # ── WEEK ──
    wk_start = target - dt.timedelta(days=6)
    wk_end = target
    prev_wk_start = wk_start - dt.timedelta(days=7)
    prev_wk_end = wk_start - dt.timedelta(days=1)
    wk_rows = {
        r["log_date"]: r
        for r in con.execute(
            "SELECT * FROM io_daily WHERE log_date >= ? AND log_date <= ?",
            (wk_start.isoformat(), wk_end.isoformat()),
        )
    }
    prev_wk_mb = float(
        con.execute(
            "SELECT COALESCE(SUM(total_mb), 0) FROM io_daily WHERE log_date >= ? AND log_date <= ?",
            (prev_wk_start.isoformat(), prev_wk_end.isoformat()),
        ).fetchone()[0]
    )
    day_names = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
    full_day_names = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
    wk_days = []
    wk_total = wk_a = wk_b = wk_rsum = wk_peak = 0.0
    wk_samples = 0
    wd_vals, we_vals, wk_active_vals = [], [], []
    best = ("", 1e18)
    worst = ("", 0.0)
    for i in range(7):
        cd = wk_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        r = wk_rows.get(iso)
        tot = float(r["total_mb"]) if r else 0.0
        a = float(r["a_mb"]) if r else 0.0
        b = float(r["b_mb"]) if r else 0.0
        cnt = int(r["samples"]) if r else 0
        avg_r = float(r["rate_sum"]) / cnt if (r and cnt > 0) else 0.0
        wk_days.append({
            "date": iso, "label": day_names[cd.weekday()],
            "mb": round(tot, 2), "aMb": round(a, 2), "bMb": round(b, 2), "avgRate": round(avg_r, 2),
        })
        if r:
            wk_total += tot
            wk_a += a
            wk_b += b
            wk_rsum += float(r["rate_sum"])
            wk_samples += cnt
            wk_peak = max(wk_peak, float(r["rate_max"]))
            if tot > 0:
                wk_active_vals.append(tot)
                (we_vals if cd.weekday() >= 5 else wd_vals).append(tot)
                if tot < best[1]:
                    best = (iso, tot)
                if tot > worst[1]:
                    worst = (iso, tot)

    wk_h_map, wk_h_rate = {}, {}
    wk_h_tot = [0.0] * 24
    wk_h_rsum = [0.0] * 24
    wk_h_cnt = [0] * 24
    for r in con.execute(
        "SELECT log_date, hour, total_mb, rate_sum, samples FROM io_hourly WHERE log_date >= ? AND log_date <= ?",
        (wk_start.isoformat(), wk_end.isoformat()),
    ):
        hi = int(r["hour"])
        v = float(r["total_mb"] or 0.0)
        rs = float(r["rate_sum"] or 0.0)
        cnt = int(r["samples"] or 0)
        wk_h_map[(r["log_date"], hi)] = round(v, 2)
        wk_h_rate[(r["log_date"], hi)] = round(rs / cnt, 2) if cnt > 0 else 0.0
        if 0 <= hi < 24:
            wk_h_tot[hi] += v
            wk_h_rsum[hi] += rs
            wk_h_cnt[hi] += cnt

    wk_heatmap = []
    max_wk_hour = 0.0
    for i in range(7):
        cd = wk_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        hrs = [wk_h_map.get((iso, h), 0.0) for h in range(24)]
        rates = [wk_h_rate.get((iso, h), 0.0) for h in range(24)]
        max_wk_hour = max(max_wk_hour, max(hrs))
        wk_heatmap.append({
            "date": iso, "label": full_day_names[cd.weekday()], "shortLabel": day_names[cd.weekday()],
            "isTarget": cd == target, "hours": hrs, "hoursAvgRate": rates,
        })

    wk_peak_idx = max(range(24), key=lambda i: wk_h_tot[i]) if any(wk_h_tot) else -1
    wk_a_share = round((wk_a / wk_total) * 100) if wk_total > 0 else 0

    week_data = {
        "range": f"{wk_start.strftime('%b %d')} – {wk_end.strftime('%b %d')}",
        "totalMb": round(wk_total, 2),
        "aMb": round(wk_a, 2),
        "bMb": round(wk_b, 2),
        "aSharePct": wk_a_share,
        "bSharePct": max(0, 100 - wk_a_share) if wk_total > 0 else 0,
        "avgRate": round(wk_rsum / wk_samples, 2) if wk_samples > 0 else 0.0,
        "peakRate": round(wk_peak, 2),
        "dailyAvgMb": round(wk_total / max(1, len(wk_active_vals)), 2) if wk_active_vals else 0.0,
        "medianDailyMb": round(statistics.median(wk_active_vals), 2) if wk_active_vals else 0.0,
        "activeDays": len(wk_active_vals),
        "peakHour": f"{wk_peak_idx:02d}:00" if wk_peak_idx >= 0 else "—",
        "peakHourAvgRate": round(wk_h_rsum[wk_peak_idx] / wk_h_cnt[wk_peak_idx], 2) if (wk_peak_idx >= 0 and wk_h_cnt[wk_peak_idx] > 0) else 0.0,
        "prevMb": round(prev_wk_mb, 2),
        "days": wk_days,
        "heatmap": wk_heatmap,
        "maxHourMb": round(max_wk_hour, 2),
        "weekdayAvgMb": round(sum(wd_vals) / len(wd_vals), 2) if wd_vals else 0.0,
        "weekendAvgMb": round(sum(we_vals) / len(we_vals), 2) if we_vals else 0.0,
        "bestDay": best[0],
        "bestMb": round(best[1], 2) if best[0] else 0.0,
        "worstDay": worst[0],
        "worstMb": round(worst[1], 2) if worst[0] else 0.0,
        "bands": bands_for(wk_start.isoformat(), wk_end.isoformat()),
        "tod": tod_for(wk_start.isoformat(), wk_end.isoformat()),
    }

    # ── MONTH ──
    m_start = target - dt.timedelta(days=29)
    m_end = target
    pm_start = m_start - dt.timedelta(days=30)
    pm_end = m_start - dt.timedelta(days=1)
    m_rows = {
        r["log_date"]: r
        for r in con.execute(
            "SELECT * FROM io_daily WHERE log_date >= ? AND log_date <= ?",
            (m_start.isoformat(), m_end.isoformat()),
        )
    }
    pm_mb = float(
        con.execute(
            "SELECT COALESCE(SUM(total_mb), 0) FROM io_daily WHERE log_date >= ? AND log_date <= ?",
            (pm_start.isoformat(), pm_end.isoformat()),
        ).fetchone()[0]
    )
    m_days = []
    m_total = m_a = m_b = m_rsum = 0.0
    m_samples = 0
    m_active_vals, m_wd, m_we = [], [], []
    m_best = ("", 1e18)
    m_worst = ("", 0.0)
    for i in range(30):
        cd = m_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        r = m_rows.get(iso)
        tot = float(r["total_mb"]) if r else 0.0
        a = float(r["a_mb"]) if r else 0.0
        b = float(r["b_mb"]) if r else 0.0
        cnt = int(r["samples"]) if r else 0
        avg_r = float(r["rate_sum"]) / cnt if (r and cnt > 0) else 0.0
        pk_r = float(r["rate_max"]) if r else 0.0
        m_days.append({
            "day": cd.day, "date": iso, "label": cd.strftime("%d %b"),
            "mb": round(tot, 2), "aMb": round(a, 2), "bMb": round(b, 2),
            "avgRate": round(avg_r, 2), "peakRate": round(pk_r, 2),
        })
        if r and tot > 0:
            m_total += tot
            m_a += a
            m_b += b
            m_rsum += float(r["rate_sum"])
            m_samples += cnt
            m_active_vals.append(tot)
            (m_we if cd.weekday() >= 5 else m_wd).append(tot)
            if tot < m_best[1]:
                m_best = (iso, tot)
            if tot > m_worst[1]:
                m_worst = (iso, tot)

    m_daily_avg = m_total / len(m_active_vals) if m_active_vals else 0.0
    m_health_trend = []
    if mode == "disk":
        for i in range(30):
            cd = m_start + dt.timedelta(days=i)
            iso = cd.isoformat()
            r = m_rows.get(iso)
            if r:
                hp = int(r["health_pct"]) if "health_pct" in r.keys() else 0
                tm = float(r["temp_max"]) if "temp_max" in r.keys() else 0.0
                if hp > 0 or tm > 0:
                    m_health_trend.append({
                        "date": iso,
                        "label": cd.strftime("%d %b"),
                        "healthPct": hp,
                        "tempMax": round(tm, 1),
                    })
    month_data = {
        "label": f"{m_start.strftime('%d %b')} – {m_end.strftime('%d %b')}",
        "firstWeekday": m_start.weekday(),
        "totalMb": round(m_total, 2),
        "aMb": round(m_a, 2),
        "bMb": round(m_b, 2),
        "avgRate": round(m_rsum / m_samples, 2) if m_samples > 0 else 0.0,
        "dailyAvgMb": round(m_daily_avg, 2),
        "medianDailyMb": round(statistics.median(m_active_vals), 2) if m_active_vals else 0.0,
        "weekdayAvgMb": round(sum(m_wd) / len(m_wd), 2) if m_wd else 0.0,
        "weekendAvgMb": round(sum(m_we) / len(m_we), 2) if m_we else 0.0,
        "bestDay": m_best[0],
        "bestMb": round(m_best[1], 2) if m_best[0] else 0.0,
        "worstDay": m_worst[0],
        "worstMb": round(m_worst[1], 2) if m_worst[0] else 0.0,
        "highDays": sum(1 for v in m_active_vals if m_daily_avg > 0 and v >= m_daily_avg * 1.25),
        "prevMb": round(pm_mb, 2),
        "days": m_days,
        "maxDayMb": round(max((x["mb"] for x in m_days), default=0.0), 2),
        "activeDays": len(m_active_vals),
        "healthTrend": m_health_trend,
        "bands": bands_for(m_start.isoformat(), m_end.isoformat()),
        "tod": tod_for(m_start.isoformat(), m_end.isoformat()),
    }

    # ── YEAR ──
    y_start_d = target - dt.timedelta(days=364)
    y_end_d = target
    m_names = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
    y_months = []
    y_total = y_a = y_b = y_rsum = 0.0
    y_samples = y_active = 0
    best_mo = ("", 1e18)
    worst_mo = ("", 0.0)
    for back in range(11, -1, -1):
        tot_m = target.year * 12 + (target.month - 1) - back
        yr, mo = divmod(tot_m, 12)
        mo += 1
        row = con.execute(
            "SELECT COALESCE(SUM(total_mb),0), COALESCE(SUM(a_mb),0), COALESCE(SUM(b_mb),0), COALESCE(SUM(rate_sum),0), COALESCE(SUM(samples),0), COUNT(*) FROM io_daily WHERE log_date LIKE ?",
            (f"{yr}-{mo:02d}-%",),
        ).fetchone()
        tot = float(row[0] or 0.0)
        a = float(row[1] or 0.0)
        b = float(row[2] or 0.0)
        rs = float(row[3] or 0.0)
        cnt = int(row[4] or 0)
        days_cnt = int(row[5] or 0) if tot > 0 else 0
        lbl = f"{m_names[mo - 1]} {yr}"
        y_months.append({
            "month": mo, "label": m_names[mo - 1], "fullLabel": lbl, "year": yr,
            "mb": round(tot, 2), "aMb": round(a, 2), "bMb": round(b, 2),
            "avgRate": round(rs / cnt, 2) if cnt > 0 else 0.0, "activeDays": days_cnt,
        })
        y_total += tot
        y_a += a
        y_b += b
        y_rsum += rs
        y_samples += cnt
        if tot > 0:
            y_active += days_cnt
            if tot < best_mo[1]:
                best_mo = (lbl, tot)
            if tot > worst_mo[1]:
                worst_mo = (lbl, tot)

    y_day_rows = {
        r["log_date"]: round(float(r["total_mb"] or 0.0), 2)
        for r in con.execute(
            "SELECT log_date, total_mb FROM io_daily WHERE log_date >= ? AND log_date <= ?",
            (y_start_d.isoformat(), y_end_d.isoformat()),
        )
    }
    y_heatmap = []
    cur_d = y_start_d
    y_max_day = 0.0
    y_peak_day = ""
    while cur_d <= y_end_d:
        iso = cur_d.isoformat()
        v = y_day_rows.get(iso, 0.0)
        if v > y_max_day:
            y_max_day = v
            y_peak_day = iso
        y_heatmap.append({"date": iso, "mb": v, "weekday": cur_d.weekday()})
        cur_d += dt.timedelta(days=1)

    y_h_start = y_h_end = 0
    y_temp_max = 0.0
    if mode == "disk":
        d_cols = {r[1] for r in con.execute("PRAGMA table_info(io_daily)").fetchall()}
        if "health_pct" in d_cols:
            h_rows = con.execute(
                "SELECT health_pct FROM io_daily WHERE log_date >= ? AND log_date <= ? AND health_pct > 0 ORDER BY log_date ASC",
                (y_start_d.isoformat(), y_end_d.isoformat()),
            ).fetchall()
            if h_rows:
                y_h_start = int(h_rows[0][0])
                y_h_end = int(h_rows[-1][0])
        if "temp_max" in d_cols:
            t_row = con.execute(
                "SELECT COALESCE(MAX(temp_max), 0) FROM io_daily WHERE log_date >= ? AND log_date <= ?",
                (y_start_d.isoformat(), y_end_d.isoformat()),
            ).fetchone()
            y_temp_max = round(float(t_row[0] or 0.0), 1)

    y_a_share = round((y_a / y_total) * 100) if y_total > 0 else 0
    year_data = {
        "year": f"{y_start_d.strftime('%b %Y')} – {y_end_d.strftime('%b %Y')}",
        "totalMb": round(y_total, 2),
        "aMb": round(y_a, 2),
        "bMb": round(y_b, 2),
        "aSharePct": y_a_share,
        "bSharePct": max(0, 100 - y_a_share) if y_total > 0 else 0,
        "avgRate": round(y_rsum / y_samples, 2) if y_samples > 0 else 0.0,
        "months": y_months,
        "heatmap": y_heatmap,
        "maxDayMb": round(y_max_day, 2),
        "activeDays": y_active,
        "bestMonth": best_mo[0],
        "bestMonthMb": round(best_mo[1], 2) if best_mo[0] else 0.0,
        "worstMonth": worst_mo[0],
        "worstMonthMb": round(worst_mo[1], 2) if worst_mo[0] else 0.0,
        "peakDay": y_peak_day,
        "peakDayMb": round(y_max_day, 2),
        "healthStart": y_h_start,
        "healthEnd": y_h_end,
        "healthDelta": (y_h_end - y_h_start) if (y_h_start > 0 and y_h_end > 0) else 0,
        "tempMax": y_temp_max,
    }

    # ── ALL TIME ──
    at = con.execute(
        "SELECT COALESCE(SUM(total_mb),0), COUNT(*), COALESCE(MAX(rate_max),0) FROM io_daily WHERE total_mb > 0"
    ).fetchone()
    active_dates = {r[0] for r in con.execute("SELECT log_date FROM io_daily WHERE total_mb > 0")}
    streak = 0
    cur = dt.date.today()
    if cur.isoformat() not in active_dates:
        cur -= dt.timedelta(days=1)
    while cur.isoformat() in active_dates:
        streak += 1
        cur -= dt.timedelta(days=1)
    days_tracked = int(at[1] or 0)
    total_all = float(at[0] or 0.0)

    con.close()
    print(json.dumps({
        "hasData": days_tracked > 0,
        "date": day_iso,
        "meta": meta,
        "live": live,
        "lastHour": last_hour,
        "day": day_data,
        "week": week_data,
        "month": month_data,
        "year": year_data,
        "allTime": {
            "totalMb": round(total_all, 2),
            "daysTracked": days_tracked,
            "avgDailyMb": round(total_all / days_tracked, 2) if days_tracked > 0 else 0.0,
            "peakRate": round(float(at[2] or 0.0), 2),
            "streak": streak,
            "bestStreak": _compute_best_streak(active_dates),
        },
    }))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
