#!/usr/bin/env python3
"""Read-only battery/power analytics helper mirroring analytics.py for Quickshell screentime."""

import datetime as dt
import json
import os
import sqlite3
import statistics
import sys

DB_PATH = os.path.expanduser("~/.local/state/quickshell/battery/battery.db")
HISTORY_JSON = os.path.expanduser("~/.local/state/quickshell/power-history.json")
BAT_PATH = "/sys/class/power_supply/BAT0"


def _rd(path: str, default: str = "") -> str:
    try:
        with open(path, "r", encoding="utf-8") as f:
            return f.read().strip()
    except Exception:
        return default


def read_live_bat_info() -> dict:
    info = {
        "cap": 0,
        "health": 0,
        "status": "Unknown",
        "fullWh": 0.0,
        "designWh": 0.0,
        "lostWh": 0.0,
        "cycles": 0,
        "voltageV": 0.0,
        "currentA": 0.0,
        "powerW": 0.0,
        "chargeLimit": 0,
        "technology": "",
    }
    if not os.path.isdir(BAT_PATH):
        return info
    try:
        info["cap"] = int(_rd(f"{BAT_PATH}/capacity", "0"))
    except Exception:
        pass
    info["status"] = _rd(f"{BAT_PATH}/status", "Unknown") or "Unknown"
    info["technology"] = _rd(f"{BAT_PATH}/technology", "")
    try:
        info["cycles"] = int(_rd(f"{BAT_PATH}/cycle_count", "0"))
    except Exception:
        pass
    try:
        info["chargeLimit"] = int(_rd(f"{BAT_PATH}/charge_control_end_threshold", "0"))
    except Exception:
        pass
    try:
        cf = float(_rd(f"{BAT_PATH}/charge_full", "0"))
        cfd = float(_rd(f"{BAT_PATH}/charge_full_design", "0"))
        vmin = float(_rd(f"{BAT_PATH}/voltage_min_design", "0"))
        info["fullWh"] = round((cf * vmin) / 1e12, 1)
        info["designWh"] = round((cfd * vmin) / 1e12, 1)
        info["lostWh"] = round(max(0.0, info["designWh"] - info["fullWh"]), 1)
        if cfd > 0:
            info["health"] = int(round((cf / cfd) * 100))
    except Exception:
        pass
    try:
        vn = float(_rd(f"{BAT_PATH}/voltage_now", "0"))
        info["voltageV"] = round(vn / 1e6, 2)
    except Exception:
        pass
    try:
        cn = float(_rd(f"{BAT_PATH}/current_now", "0"))
        info["currentA"] = round(abs(cn) / 1e6, 2)
        if info["voltageV"] > 0:
            info["powerW"] = round(info["voltageV"] * info["currentA"], 2)
    except Exception:
        pass
    return info


def _percentile(vals: list[float], p: float) -> float:
    if not vals:
        return 0.0
    s = sorted(vals)
    idx = max(0, min(len(s) - 1, int(round((p / 100.0) * (len(s) - 1)))))
    return s[idx]


def read_last_hour() -> dict:
    empty = {
        "wh": 0.0,
        "avgW": 0.0,
        "mins": 0,
        "spark": [],
        "minW": 0.0,
        "maxW": 0.0,
        "p95W": 0.0,
        "samples": 0,
    }
    try:
        with open(HISTORY_JSON, "r", encoding="utf-8") as f:
            data = json.load(f)
        spark = [float(x) for x in data.get("spark", []) if isinstance(x, (int, float))]
        raw_samples = data.get("samples", [])
        w_vals = []
        if isinstance(raw_samples, list):
            for s in raw_samples:
                if isinstance(s, dict) and isinstance(s.get("w"), (int, float)):
                    w_vals.append(float(s["w"]))
        if not w_vals:
            w_vals = spark
        return {
            "wh": round(float(data.get("wh", 0)), 2),
            "avgW": round(float(data.get("avgW", 0)), 2),
            "mins": int(data.get("mins", 0)),
            "spark": [round(x, 2) for x in spark],
            "minW": round(min(w_vals), 1) if w_vals else 0.0,
            "maxW": round(max(w_vals), 1) if w_vals else 0.0,
            "p95W": round(_percentile(w_vals, 95), 1) if w_vals else 0.0,
            "samples": len(w_vals),
        }
    except Exception:
        return empty


def _empty_bands() -> dict:
    return {"idle": 0, "light": 0, "moderate": 0, "heavy": 0}


def _classify_band(avg_w: float) -> str:
    if avg_w < 6.0:
        return "idle"
    if avg_w < 12.0:
        return "light"
    if avg_w < 18.0:
        return "moderate"
    return "heavy"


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


def empty_payload(date_str: str) -> dict:
    return {
        "hasData": False,
        "date": date_str,
        "live": read_live_bat_info(),
        "lastHour": read_last_hour(),
        "day": {
            "totalWh": 0.0,
            "batWh": 0.0,
            "acWh": 0.0,
            "avgW": 0.0,
            "peakW": 0.0,
            "peakHour": "—",
            "peakHourWh": 0.0,
            "prevWh": 0.0,
            "activeHours": 0,
            "avgHourlyWh": 0.0,
            "batPctMin": 0,
            "batPctMax": 0,
            "batPctSwing": 0,
            "equivCycles": 0.0,
            "totalCycles": 0.0,
            "estRuntimeHrs": 0.0,
            "estPeakHrs": 0.0,
            "samples": 0,
            "hourly": [0.0] * 24,
            "hourlyAvgW": [0.0] * 24,
            "hourlyBat": [0.0] * 24,
            "hourlyAc": [0.0] * 24,
            "hourlyBatPct": [0] * 24,
            "topHours": [],
            "bands": _empty_bands(),
            "tod": {"night": 0, "morning": 0, "afternoon": 0, "evening": 0},
        },
        "week": {
            "range": "",
            "totalWh": 0.0,
            "batWh": 0.0,
            "acWh": 0.0,
            "batSharePct": 0,
            "acSharePct": 0,
            "avgW": 0.0,
            "dailyAvgWh": 0.0,
            "medianDailyWh": 0.0,
            "activeDays": 0,
            "peakW": 0.0,
            "peakHour": "—",
            "peakHourAvgW": 0.0,
            "prevWh": 0.0,
            "days": [],
            "heatmap": [],
            "maxHourWh": 0.0,
            "weekdayAvgWh": 0.0,
            "weekendAvgWh": 0.0,
            "bestDay": "",
            "bestWh": 0.0,
            "worstDay": "",
            "worstWh": 0.0,
            "equivCycles": 0.0,
            "bands": _empty_bands(),
            "tod": {"night": 0, "morning": 0, "afternoon": 0, "evening": 0},
        },
        "month": {
            "label": "",
            "firstWeekday": 0,
            "totalWh": 0.0,
            "batWh": 0.0,
            "acWh": 0.0,
            "avgW": 0.0,
            "dailyAvgWh": 0.0,
            "medianDailyWh": 0.0,
            "weekdayAvgWh": 0.0,
            "weekendAvgWh": 0.0,
            "bestDay": "",
            "bestWh": 0.0,
            "worstDay": "",
            "worstWh": 0.0,
            "highDrainDays": 0,
            "equivCycles": 0.0,
            "prevWh": 0.0,
            "days": [],
            "maxDayWh": 0.0,
            "activeDays": 0,
            "bands": _empty_bands(),
            "healthTrend": [],
            "tod": {"night": 0, "morning": 0, "afternoon": 0, "evening": 0},
        },
        "year": {
            "year": "",
            "totalWh": 0.0,
            "totalKwh": 0.0,
            "batWh": 0.0,
            "acWh": 0.0,
            "batSharePct": 0,
            "acSharePct": 0,
            "avgW": 0.0,
            "months": [],
            "heatmap": [],
            "maxDayWh": 0.0,
            "activeDays": 0,
            "equivCycles": 0.0,
            "bestMonth": "",
            "bestMonthWh": 0.0,
            "worstMonth": "",
            "worstMonthWh": 0.0,
            "peakDay": "",
            "peakDayWh": 0.0,
            "healthStart": 0,
            "healthEnd": 0,
            "healthDelta": 0,
        },
        "allTime": {
            "totalWh": 0.0,
            "totalKwh": 0.0,
            "batWh": 0.0,
            "acWh": 0.0,
            "batSharePct": 0,
            "daysTracked": 0,
            "avgDailyWh": 0.0,
            "peakW": 0.0,
            "peakDay": "",
            "peakDayWh": 0.0,
            "equivCycles": 0.0,
            "streak": 0,
            "bestStreak": 0,
            "firstDate": "",
        },
    }


def main() -> int:
    date_str = sys.argv[1] if len(sys.argv) > 1 else dt.date.today().isoformat()
    try:
        target = dt.date.fromisoformat(date_str)
    except ValueError:
        target = dt.date.today()

    live = read_live_bat_info()
    full_wh = float(live["fullWh"]) if live["fullWh"] > 0 else 0.0

    if not os.path.exists(DB_PATH):
        print(json.dumps(empty_payload(target.isoformat())))
        return 0

    con = sqlite3.connect(f"file:{DB_PATH}?mode=ro", uri=True)
    con.row_factory = sqlite3.Row

    def tod_for(start_iso: str, end_iso: str) -> dict:
        rows = con.execute(
            "SELECT hour, SUM(wh) AS s FROM power_hourly WHERE log_date >= ? AND log_date <= ? GROUP BY hour",
            (start_iso, end_iso),
        ).fetchall()
        tod = {"night": 0.0, "morning": 0.0, "afternoon": 0.0, "evening": 0.0}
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
        bands = _empty_bands()
        rows = con.execute(
            "SELECT w_sum, samples, wh FROM power_hourly WHERE log_date >= ? AND log_date <= ?",
            (start_iso, end_iso),
        ).fetchall()
        for r in rows:
            cnt = int(r["samples"] or 0)
            wh = float(r["wh"] or 0.0)
            if cnt > 0 and wh > 0:
                avg_w = float(r["w_sum"] or 0.0) / cnt
                bands[_classify_band(avg_w)] += 1
        return bands

    # ── DAY ──
    day_iso = target.isoformat()
    prev_day_iso = (target - dt.timedelta(days=1)).isoformat()
    d_row = con.execute("SELECT * FROM power_daily WHERE log_date = ?", (day_iso,)).fetchone()
    pd_row = con.execute("SELECT wh FROM power_daily WHERE log_date = ?", (prev_day_iso,)).fetchone()

    hourly = [0.0] * 24
    hourly_avg = [0.0] * 24
    hourly_bat = [0.0] * 24
    hourly_ac = [0.0] * 24
    hourly_pct = [0] * 24
    day_bands = _empty_bands()
    for r in con.execute(
        "SELECT hour, wh, bat_wh, ac_wh, samples, w_sum, bat_pct_last FROM power_hourly WHERE log_date = ?",
        (day_iso,),
    ):
        h = int(r["hour"])
        if 0 <= h < 24:
            wh = float(r["wh"] or 0.0)
            cnt = int(r["samples"] or 0)
            avg_w = (float(r["w_sum"] or 0.0) / cnt) if cnt > 0 else 0.0
            hourly[h] = round(wh, 3)
            hourly_bat[h] = round(float(r["bat_wh"] or 0.0), 3)
            hourly_ac[h] = round(float(r["ac_wh"] or 0.0), 3)
            hourly_avg[h] = round(avg_w, 2)
            hourly_pct[h] = int(r["bat_pct_last"] or 0)
            if cnt > 0 and wh > 0:
                day_bands[_classify_band(avg_w)] += 1

    day_total = float(d_row["wh"]) if d_row else 0.0
    day_bat = float(d_row["bat_wh"]) if d_row else 0.0
    day_ac = float(d_row["ac_wh"]) if d_row else 0.0
    day_samples = int(d_row["samples"]) if d_row else 0
    day_avg_w = (float(d_row["w_sum"]) / max(1, day_samples)) if d_row else 0.0
    day_peak_w = float(d_row["w_max"]) if d_row else 0.0
    pct_min = int(d_row["bat_pct_min"]) if d_row else 0
    pct_max = int(d_row["bat_pct_max"]) if d_row else 0
    if pct_min == 100 and pct_max == 0:
        pct_min = 0

    active_hours_list = []
    for i in range(24):
        if hourly[i] > 0:
            active_hours_list.append(
                {
                    "hour": i,
                    "wh": round(hourly[i], 2),
                    "avgW": hourly_avg[i],
                    "batPct": hourly_pct[i],
                    "pct": round((hourly[i] / day_total) * 100.0, 1) if day_total > 0 else 0.0,
                }
            )
    active_hours_list.sort(key=lambda x: x["wh"], reverse=True)
    peak_h_idx = max(range(24), key=lambda i: hourly[i]) if any(hourly) else -1
    active_hrs_cnt = len(active_hours_list)

    day_data = {
        "totalWh": round(day_total, 2),
        "batWh": round(day_bat, 2),
        "acWh": round(day_ac, 2),
        "avgW": round(day_avg_w, 2),
        "peakW": round(day_peak_w, 2),
        "peakHour": f"{peak_h_idx:02d}:00" if peak_h_idx >= 0 else "—",
        "peakHourWh": round(hourly[peak_h_idx], 2) if peak_h_idx >= 0 else 0.0,
        "prevWh": round(float(pd_row["wh"]), 2) if pd_row else 0.0,
        "activeHours": active_hrs_cnt,
        "avgHourlyWh": round(day_total / active_hrs_cnt, 2) if active_hrs_cnt > 0 else 0.0,
        "batPctMin": pct_min,
        "batPctMax": pct_max,
        "batPctSwing": max(0, pct_max - pct_min),
        "equivCycles": round(day_bat / full_wh, 2) if full_wh > 0 else 0.0,
        "totalCycles": round(day_total / full_wh, 2) if full_wh > 0 else 0.0,
        "estRuntimeHrs": round(full_wh / day_avg_w, 1) if (full_wh > 0 and day_avg_w > 0) else 0.0,
        "estPeakHrs": round(full_wh / day_peak_w, 1) if (full_wh > 0 and day_peak_w > 0) else 0.0,
        "samples": day_samples,
        "hourly": hourly,
        "hourlyAvgW": hourly_avg,
        "hourlyBat": hourly_bat,
        "hourlyAc": hourly_ac,
        "hourlyBatPct": hourly_pct,
        "topHours": active_hours_list[:3],
        "bands": day_bands,
        "tod": tod_for(day_iso, day_iso),
    }

    # ── WEEK (rolling 7 days ending on target) ──
    wk_start = target - dt.timedelta(days=6)
    wk_end = target
    prev_wk_start = wk_start - dt.timedelta(days=7)
    prev_wk_end = wk_start - dt.timedelta(days=1)

    wk_rows = {
        r["log_date"]: r
        for r in con.execute(
            "SELECT * FROM power_daily WHERE log_date >= ? AND log_date <= ?",
            (wk_start.isoformat(), wk_end.isoformat()),
        )
    }
    prev_wk_wh = float(
        con.execute(
            "SELECT COALESCE(SUM(wh), 0) FROM power_daily WHERE log_date >= ? AND log_date <= ?",
            (prev_wk_start.isoformat(), prev_wk_end.isoformat()),
        ).fetchone()[0]
    )
    wk_days = []
    wk_total = wk_bat = wk_ac = wk_wsum = wk_peak = 0.0
    wk_samples = 0
    wd_vals, we_vals, wk_active_vals = [], [], []
    day_names = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
    best = ("", 999999.0)
    worst = ("", 0.0)
    for i in range(7):
        cd = wk_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        r = wk_rows.get(iso)
        wh = float(r["wh"]) if r else 0.0
        bwh = float(r["bat_wh"]) if r else 0.0
        awh = float(r["ac_wh"]) if r else 0.0
        cnt = int(r["samples"]) if r else 0
        avg_w = (float(r["w_sum"]) / cnt) if (r and cnt > 0) else 0.0
        wk_days.append(
            {
                "date": iso,
                "label": day_names[cd.weekday()],
                "wh": round(wh, 2),
                "batWh": round(bwh, 2),
                "acWh": round(awh, 2),
                "avgW": round(avg_w, 1),
            }
        )
        if r:
            wk_total += wh
            wk_bat += bwh
            wk_ac += awh
            wk_wsum += float(r["w_sum"])
            wk_samples += cnt
            wk_peak = max(wk_peak, float(r["w_max"]))
            if wh > 0:
                wk_active_vals.append(wh)
                if cd.weekday() >= 5:
                    we_vals.append(wh)
                else:
                    wd_vals.append(wh)
                if wh < best[1]:
                    best = (iso, wh)
                if wh > worst[1]:
                    worst = (iso, wh)

    # 7x24 hourly heatmap for Week view
    full_day_names = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
    wk_hour_map = {}
    wk_hour_avg_map = {}
    wk_hour_totals = [0.0] * 24
    wk_hour_wsum = [0.0] * 24
    wk_hour_samples = [0] * 24
    for r in con.execute(
        "SELECT log_date, hour, wh, w_sum, samples FROM power_hourly WHERE log_date >= ? AND log_date <= ?",
        (wk_start.isoformat(), wk_end.isoformat()),
    ):
        hv = float(r["wh"] or 0.0)
        ws = float(r["w_sum"] or 0.0)
        cnt = int(r["samples"] or 0)
        hi = int(r["hour"])
        wk_hour_map[(r["log_date"], hi)] = round(hv, 3)
        wk_hour_avg_map[(r["log_date"], hi)] = round(ws / cnt, 1) if cnt > 0 else 0.0
        if 0 <= hi < 24:
            wk_hour_totals[hi] += hv
            wk_hour_wsum[hi] += ws
            wk_hour_samples[hi] += cnt

    wk_heatmap = []
    max_wk_hour = 0.0
    for i in range(7):
        cd = wk_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        row_vals = [wk_hour_map.get((iso, h), 0.0) for h in range(24)]
        row_avg_w = [wk_hour_avg_map.get((iso, h), 0.0) for h in range(24)]
        if row_vals:
            max_wk_hour = max(max_wk_hour, max(row_vals))
        wk_heatmap.append(
            {
                "date": iso,
                "label": full_day_names[cd.weekday()],
                "shortLabel": day_names[cd.weekday()],
                "isTarget": cd == target,
                "hours": row_vals,
                "hoursAvgW": row_avg_w,
            }
        )

    wk_peak_idx = max(range(24), key=lambda i: wk_hour_totals[i]) if any(wk_hour_totals) else -1
    wk_peak_avg_w = (
        round(wk_hour_wsum[wk_peak_idx] / wk_hour_samples[wk_peak_idx], 1)
        if (wk_peak_idx >= 0 and wk_hour_samples[wk_peak_idx] > 0)
        else 0.0
    )
    wk_active_days = len(wk_active_vals)
    wk_bat_share = round((wk_bat / wk_total) * 100) if wk_total > 0 else 0

    week_data = {
        "range": f"{wk_start.strftime('%b %d')} – {wk_end.strftime('%b %d')}",
        "totalWh": round(wk_total, 2),
        "batWh": round(wk_bat, 2),
        "acWh": round(wk_ac, 2),
        "batSharePct": wk_bat_share,
        "acSharePct": max(0, 100 - wk_bat_share) if wk_total > 0 else 0,
        "avgW": round(wk_wsum / wk_samples, 2) if wk_samples > 0 else 0.0,
        "dailyAvgWh": round(wk_total / max(1, wk_active_days), 2) if wk_active_days > 0 else 0.0,
        "medianDailyWh": round(statistics.median(wk_active_vals), 2) if wk_active_vals else 0.0,
        "activeDays": wk_active_days,
        "peakW": round(wk_peak, 2),
        "peakHour": f"{wk_peak_idx:02d}:00" if wk_peak_idx >= 0 else "—",
        "peakHourAvgW": wk_peak_avg_w,
        "prevWh": round(prev_wk_wh, 2),
        "days": wk_days,
        "heatmap": wk_heatmap,
        "maxHourWh": round(max_wk_hour, 3),
        "weekdayAvgWh": round(sum(wd_vals) / len(wd_vals), 2) if wd_vals else 0.0,
        "weekendAvgWh": round(sum(we_vals) / len(we_vals), 2) if we_vals else 0.0,
        "bestDay": best[0] if best[0] else "",
        "bestWh": round(best[1], 2) if best[0] else 0.0,
        "worstDay": worst[0] if worst[0] else "",
        "worstWh": round(worst[1], 2) if worst[0] else 0.0,
        "equivCycles": round(wk_bat / full_wh, 2) if full_wh > 0 else 0.0,
        "bands": bands_for(wk_start.isoformat(), wk_end.isoformat()),
        "tod": tod_for(wk_start.isoformat(), wk_end.isoformat()),
    }

    # ── MONTH (rolling last 30 days ending on target) ──
    m_start = target - dt.timedelta(days=29)
    m_end = target
    pm_start = m_start - dt.timedelta(days=30)
    pm_end = m_start - dt.timedelta(days=1)
    m_rows = {
        r["log_date"]: r
        for r in con.execute(
            "SELECT * FROM power_daily WHERE log_date >= ? AND log_date <= ?",
            (m_start.isoformat(), m_end.isoformat()),
        )
    }
    pm_wh = float(
        con.execute(
            "SELECT COALESCE(SUM(wh), 0) FROM power_daily WHERE log_date >= ? AND log_date <= ?",
            (pm_start.isoformat(), pm_end.isoformat()),
        ).fetchone()[0]
    )
    m_days = []
    m_total = m_bat = m_ac = m_wsum = 0.0
    m_samples = m_active = 0
    m_active_vals, m_wd_vals, m_we_vals, m_health_trend = [], [], [], []
    m_best = ("", 999999.0)
    m_worst = ("", 0.0)
    for i in range(30):
        cd = m_start + dt.timedelta(days=i)
        iso = cd.isoformat()
        r = m_rows.get(iso)
        wh = float(r["wh"]) if r else 0.0
        bwh = float(r["bat_wh"]) if r else 0.0
        awh = float(r["ac_wh"]) if r else 0.0
        cnt = int(r["samples"]) if r else 0
        avg_w = (float(r["w_sum"]) / cnt) if (r and cnt > 0) else 0.0
        peak_w = float(r["w_max"]) if r else 0.0
        hp = int(r["health_pct"]) if r else 0
        m_days.append(
            {
                "day": cd.day,
                "date": iso,
                "label": cd.strftime("%d %b"),
                "wh": round(wh, 2),
                "batWh": round(bwh, 2),
                "acWh": round(awh, 2),
                "avgW": round(avg_w, 1),
                "peakW": round(peak_w, 1),
            }
        )
        if r and wh > 0:
            m_total += wh
            m_bat += bwh
            m_ac += awh
            m_wsum += float(r["w_sum"])
            m_samples += cnt
            m_active += 1
            m_active_vals.append(wh)
            if cd.weekday() >= 5:
                m_we_vals.append(wh)
            else:
                m_wd_vals.append(wh)
            if wh < m_best[1]:
                m_best = (iso, wh)
            if wh > m_worst[1]:
                m_worst = (iso, wh)
            if hp > 0:
                m_health_trend.append({"date": iso, "healthPct": hp})

    m_daily_avg = (m_total / m_active) if m_active > 0 else 0.0
    m_high_drain = sum(1 for v in m_active_vals if m_daily_avg > 0 and v >= m_daily_avg * 1.25)
    month_max_day = max((x["wh"] for x in m_days), default=0.0)
    month_data = {
        "label": f"{m_start.strftime('%d %b')} – {m_end.strftime('%d %b')}",
        "firstWeekday": m_start.weekday(),
        "totalWh": round(m_total, 2),
        "batWh": round(m_bat, 2),
        "acWh": round(m_ac, 2),
        "avgW": round(m_wsum / m_samples, 2) if m_samples > 0 else 0.0,
        "dailyAvgWh": round(m_daily_avg, 2),
        "medianDailyWh": round(statistics.median(m_active_vals), 2) if m_active_vals else 0.0,
        "weekdayAvgWh": round(sum(m_wd_vals) / len(m_wd_vals), 2) if m_wd_vals else 0.0,
        "weekendAvgWh": round(sum(m_we_vals) / len(m_we_vals), 2) if m_we_vals else 0.0,
        "bestDay": m_best[0] if m_best[0] else "",
        "bestWh": round(m_best[1], 2) if m_best[0] else 0.0,
        "worstDay": m_worst[0] if m_worst[0] else "",
        "worstWh": round(m_worst[1], 2) if m_worst[0] else 0.0,
        "highDrainDays": m_high_drain,
        "equivCycles": round(m_bat / full_wh, 2) if full_wh > 0 else 0.0,
        "prevWh": round(pm_wh, 2),
        "days": m_days,
        "maxDayWh": round(month_max_day, 2),
        "activeDays": m_active,
        "bands": bands_for(m_start.isoformat(), m_end.isoformat()),
        "healthTrend": m_health_trend,
        "tod": tod_for(m_start.isoformat(), m_end.isoformat()),
    }

    # ── YEAR (rolling last 365 days ending on target) ──
    y_start_d = target - dt.timedelta(days=364)
    y_end_d = target
    y_start = y_start_d.isoformat()
    y_end = y_end_d.isoformat()
    m_names = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]

    y_months = []
    y_total = y_bat = y_ac = y_wsum = 0.0
    y_samples = y_active = 0
    best_mo = ("", 999999.0)
    worst_mo = ("", 0.0)
    for back in range(11, -1, -1):
        tot_m = target.year * 12 + (target.month - 1) - back
        yr = tot_m // 12
        mo = (tot_m % 12) + 1
        prefix = f"{yr}-{mo:02d}-"
        row = con.execute(
            "SELECT COALESCE(SUM(wh),0), COALESCE(SUM(bat_wh),0), COALESCE(SUM(ac_wh),0), COALESCE(SUM(w_sum),0), COALESCE(SUM(samples),0), COUNT(*) FROM power_daily WHERE log_date LIKE ?",
            (prefix + "%",),
        ).fetchone()
        wh = float(row[0] or 0.0)
        bwh = float(row[1] or 0.0)
        awh = float(row[2] or 0.0)
        ws = float(row[3] or 0.0)
        cnt = int(row[4] or 0)
        days_cnt = int(row[5] or 0) if wh > 0 else 0
        mo_lbl = f"{m_names[mo - 1]} {yr}"
        y_months.append(
            {
                "month": mo,
                "label": m_names[mo - 1],
                "fullLabel": mo_lbl,
                "year": yr,
                "wh": round(wh, 2),
                "batWh": round(bwh, 2),
                "acWh": round(awh, 2),
                "avgW": round(ws / cnt, 1) if cnt > 0 else 0.0,
                "activeDays": days_cnt,
            }
        )
        y_total += wh
        y_bat += bwh
        y_ac += awh
        y_wsum += ws
        y_samples += cnt
        if wh > 0:
            y_active += days_cnt
            if wh < best_mo[1]:
                best_mo = (mo_lbl, wh)
            if wh > worst_mo[1]:
                worst_mo = (mo_lbl, wh)

    y_day_rows = {
        r["log_date"]: round(float(r["wh"] or 0.0), 2)
        for r in con.execute(
            "SELECT log_date, wh FROM power_daily WHERE log_date >= ? AND log_date <= ?",
            (y_start, y_end),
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
        y_heatmap.append({"date": iso, "wh": v, "weekday": cur_d.weekday()})
        cur_d += dt.timedelta(days=1)

    hp_rows = con.execute(
        "SELECT health_pct FROM power_daily WHERE log_date >= ? AND log_date <= ? AND health_pct > 0 ORDER BY log_date ASC",
        (y_start, y_end),
    ).fetchall()
    h_start = int(hp_rows[0][0]) if hp_rows else 0
    h_end = int(hp_rows[-1][0]) if hp_rows else 0
    y_bat_share = round((y_bat / y_total) * 100) if y_total > 0 else 0

    year_data = {
        "year": f"{y_start_d.strftime('%b %Y')} – {y_end_d.strftime('%b %Y')}",
        "totalWh": round(y_total, 2),
        "totalKwh": round(y_total / 1000.0, 2),
        "batWh": round(y_bat, 2),
        "acWh": round(y_ac, 2),
        "batSharePct": y_bat_share,
        "acSharePct": max(0, 100 - y_bat_share) if y_total > 0 else 0,
        "avgW": round(y_wsum / y_samples, 2) if y_samples > 0 else 0.0,
        "months": y_months,
        "heatmap": y_heatmap,
        "maxDayWh": round(y_max_day, 2),
        "activeDays": y_active,
        "equivCycles": round(y_bat / full_wh, 2) if full_wh > 0 else 0.0,
        "bestMonth": best_mo[0] if best_mo[0] else "",
        "bestMonthWh": round(best_mo[1], 2) if best_mo[0] else 0.0,
        "worstMonth": worst_mo[0] if worst_mo[0] else "",
        "worstMonthWh": round(worst_mo[1], 2) if worst_mo[0] else 0.0,
        "peakDay": y_peak_day,
        "peakDayWh": round(y_max_day, 2),
        "healthStart": h_start,
        "healthEnd": h_end,
        "healthDelta": h_end - h_start if (h_start > 0 and h_end > 0) else 0,
    }

    # ── ALL-TIME + STREAK ──
    at = con.execute(
        "SELECT COALESCE(SUM(wh),0), COALESCE(SUM(bat_wh),0), COALESCE(SUM(ac_wh),0), COUNT(*), COALESCE(MAX(w_max),0), MIN(log_date) FROM power_daily WHERE wh > 0"
    ).fetchone()
    peak_day_row = con.execute(
        "SELECT log_date, wh FROM power_daily WHERE wh > 0 ORDER BY wh DESC LIMIT 1"
    ).fetchone()
    active_dates = {r[0] for r in con.execute("SELECT log_date FROM power_daily WHERE wh > 0")}
    streak = 0
    cur = dt.date.today()
    if cur.isoformat() not in active_dates:
        cur -= dt.timedelta(days=1)
    while cur.isoformat() in active_dates:
        streak += 1
        cur -= dt.timedelta(days=1)

    total_all = float(at[0] or 0.0)
    bat_all = float(at[1] or 0.0)
    ac_all = float(at[2] or 0.0)
    days_tracked = int(at[3] or 0)
    at_bat_share = round((bat_all / total_all) * 100) if total_all > 0 else 0

    con.close()
    print(
        json.dumps(
            {
                "hasData": days_tracked > 0,
                "date": day_iso,
                "live": live,
                "lastHour": read_last_hour(),
                "day": day_data,
                "week": week_data,
                "month": month_data,
                "year": year_data,
                "allTime": {
                    "totalWh": round(total_all, 2),
                    "totalKwh": round(total_all / 1000.0, 2),
                    "batWh": round(bat_all, 2),
                    "acWh": round(ac_all, 2),
                    "batSharePct": at_bat_share,
                    "daysTracked": days_tracked,
                    "avgDailyWh": round(total_all / days_tracked, 2) if days_tracked > 0 else 0.0,
                    "peakW": round(float(at[4] or 0.0), 2),
                    "peakDay": str(peak_day_row[0]) if peak_day_row else "",
                    "peakDayWh": round(float(peak_day_row[1]), 2) if peak_day_row else 0.0,
                    "equivCycles": round(bat_all / full_wh, 2) if full_wh > 0 else 0.0,
                    "streak": streak,
                    "bestStreak": _compute_best_streak(active_dates),
                    "firstDate": str(at[5]) if at[5] else "",
                },
            }
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
