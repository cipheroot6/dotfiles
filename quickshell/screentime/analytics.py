#!/usr/bin/env python3
"""Read-only analytics helper for Quickshell screentime popup."""
import calendar
import datetime as dt
import json
import os
import sqlite3
import sys


def main():
    db_path = os.path.expanduser("~/.local/state/quickshell/focustime/focustime.db")
    if not os.path.exists(db_path):
        print("{}")
        return

    date_str = sys.argv[1] if len(sys.argv) > 1 else dt.date.today().isoformat()
    app_filter = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] else None
    try:
        target = dt.date.fromisoformat(date_str)
    except ValueError:
        target = dt.date.today()

    con = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    con.row_factory = sqlite3.Row
    db_size_kb = round(os.path.getsize(db_path) / 1024.0, 1)

    app_clause = " AND app_class = ?" if app_filter else ""
    app_params = (app_filter,) if app_filter else ()

    # Current streak (consecutive days with >0s ending at today or yesterday)
    today = dt.date.today()
    active_dates = {
        r[0]
        for r in con.execute(
            f"SELECT log_date FROM focus_log WHERE seconds > 0{app_clause} GROUP BY log_date",
            app_params,
        )
    }
    streak = 0
    cursor = today
    if cursor.isoformat() not in active_dates:
        cursor -= dt.timedelta(days=1)
    while cursor.isoformat() in active_dates:
        streak += 1
        cursor -= dt.timedelta(days=1)

    # All-time summary
    at_row = con.execute(
        f"SELECT COALESCE(SUM(seconds),0), COUNT(DISTINCT log_date), COUNT(*) FROM focus_log WHERE seconds > 0{app_clause}",
        app_params,
    ).fetchone()
    top_at = con.execute(
        "SELECT app_class, MAX(COALESCE(app_title, app_class)) AS name, SUM(seconds) AS s "
        "FROM focus_log WHERE seconds > 0 GROUP BY app_class ORDER BY s DESC LIMIT 1"
    ).fetchone()

    def tod_breakdown(start_iso, end_iso):
        rows = con.execute(
            f"SELECT hour, SUM(seconds) FROM focus_hourly WHERE log_date >= ? AND log_date <= ?{app_clause} GROUP BY hour",
            (start_iso, end_iso) + app_params,
        ).fetchall()
        tod = {"night": 0, "morning": 0, "afternoon": 0, "evening": 0}
        for h, s in rows:
            s = int(s or 0)
            if 0 <= h < 6:
                tod["night"] += s
            elif 6 <= h < 12:
                tod["morning"] += s
            elif 12 <= h < 18:
                tod["afternoon"] += s
            else:
                tod["evening"] += s
        return tod

    # Day analytics
    day_iso = target.isoformat()
    day_tod = tod_breakdown(day_iso, day_iso)
    day_apps_rows = con.execute(
        f"SELECT SUM(seconds) AS s FROM focus_log WHERE log_date = ? AND seconds > 0{app_clause} GROUP BY app_class ORDER BY s DESC",
        (day_iso,) + app_params,
    ).fetchall()
    day_total = sum(int(r[0] or 0) for r in day_apps_rows)
    day_top_share = round((int(day_apps_rows[0][0]) / day_total * 100.0), 1) if day_total > 0 and day_apps_rows else 0.0

    # Week analytics (Mon-Sun containing target)
    wk_start = target - dt.timedelta(days=target.weekday())
    wk_end = wk_start + dt.timedelta(days=6)
    prev_wk_start = wk_start - dt.timedelta(days=7)
    prev_wk_end = wk_start - dt.timedelta(days=1)

    wk_daily = {
        r[0]: int(r[1] or 0)
        for r in con.execute(
            f"SELECT log_date, SUM(seconds) FROM focus_log WHERE log_date >= ? AND log_date <= ?{app_clause} GROUP BY log_date",
            (wk_start.isoformat(), wk_end.isoformat()) + app_params,
        )
    }
    prev_wk_total = int(
        con.execute(
            f"SELECT COALESCE(SUM(seconds),0) FROM focus_log WHERE log_date >= ? AND log_date <= ?{app_clause}",
            (prev_wk_start.isoformat(), prev_wk_end.isoformat()) + app_params,
        ).fetchone()[0]
    )
    wk_weekday_vals = [wk_daily.get((wk_start + dt.timedelta(days=i)).isoformat(), 0) for i in range(5)]
    wk_weekend_vals = [wk_daily.get((wk_start + dt.timedelta(days=i)).isoformat(), 0) for i in range(5, 7)]
    wk_wd_active = [v for v in wk_weekday_vals if v > 0]
    wk_we_active = [v for v in wk_weekend_vals if v > 0]
    wk_best = max(wk_daily.items(), key=lambda kv: kv[1]) if wk_daily else ("", 0)
    wk_apps_count = int(
        con.execute(
            f"SELECT COUNT(DISTINCT app_class) FROM focus_log WHERE log_date >= ? AND log_date <= ? AND seconds > 0{app_clause}",
            (wk_start.isoformat(), wk_end.isoformat()) + app_params,
        ).fetchone()[0]
    )
    wk_tod = tod_breakdown(wk_start.isoformat(), wk_end.isoformat())

    # Month analytics
    dim = calendar.monthrange(target.year, target.month)[1]
    m_start = dt.date(target.year, target.month, 1)
    m_end = dt.date(target.year, target.month, dim)
    pm_end = m_start - dt.timedelta(days=1)
    pm_start = dt.date(pm_end.year, pm_end.month, 1)

    m_daily = {
        r[0]: int(r[1] or 0)
        for r in con.execute(
            f"SELECT log_date, SUM(seconds) FROM focus_log WHERE log_date >= ? AND log_date <= ?{app_clause} GROUP BY log_date",
            (m_start.isoformat(), m_end.isoformat()) + app_params,
        )
    }
    pm_total = int(
        con.execute(
            f"SELECT COALESCE(SUM(seconds),0) FROM focus_log WHERE log_date >= ? AND log_date <= ?{app_clause}",
            (pm_start.isoformat(), pm_end.isoformat()) + app_params,
        ).fetchone()[0]
    )

    m_series = []
    m_wd_active = []
    m_we_active = []
    cur_m_streak = 0
    best_m_streak = 0
    for d in range(1, dim + 1):
        cur_date = dt.date(target.year, target.month, d)
        iso = cur_date.isoformat()
        secs = m_daily.get(iso, 0)
        is_we = cur_date.weekday() >= 5
        if secs > 0:
            cur_m_streak += 1
            if cur_m_streak > best_m_streak:
                best_m_streak = cur_m_streak
            if is_we:
                m_we_active.append(secs)
            else:
                m_wd_active.append(secs)
        else:
            cur_m_streak = 0
        m_series.append({"date": iso, "day": d, "seconds": secs, "is_weekend": is_we, "is_target": iso == day_iso})

    m_total = sum(m_daily.values())
    m_active_days = sum(1 for v in m_daily.values() if v > 0)
    m_best = max(m_daily.items(), key=lambda kv: kv[1]) if m_daily else ("", 0)
    m_apps_rows = con.execute(
        f"SELECT app_class, MAX(COALESCE(app_title, app_class)) AS name, SUM(seconds) AS s, COUNT(DISTINCT log_date) AS days "
        f"FROM focus_log WHERE log_date >= ? AND log_date <= ? AND seconds > 0{app_clause} "
        f"GROUP BY app_class ORDER BY s DESC LIMIT 50",
        (m_start.isoformat(), m_end.isoformat()) + app_params,
    ).fetchall()
    m_apps = [
        {
            "class": r[0],
            "name": r[1],
            "seconds": int(r[2] or 0),
            "percent": round(int(r[2] or 0) / m_total * 100.0, 1) if m_total > 0 else 0.0,
            "active_days": int(r[3] or 0),
        }
        for r in m_apps_rows
    ]
    m_tod = tod_breakdown(m_start.isoformat(), m_end.isoformat())

    # Month peak hour
    m_peak_row = con.execute(
        f"SELECT hour, SUM(seconds) AS s FROM focus_hourly WHERE log_date >= ? AND log_date <= ?{app_clause} GROUP BY hour ORDER BY s DESC LIMIT 1",
        (m_start.isoformat(), m_end.isoformat()) + app_params,
    ).fetchone()
    m_peak_str = f"{int(m_peak_row[0]):02d}:00 - {(int(m_peak_row[0]) + 1) % 24:02d}:00" if m_peak_row and m_peak_row[1] else "N/A"

    # Year analytics
    yr = target.year
    y_start = dt.date(yr, 1, 1)
    y_end = dt.date(yr, 12, 31)
    days_in_year = 366 if calendar.isleap(yr) else 365
    py_start = dt.date(yr - 1, 1, 1)
    py_end = dt.date(yr - 1, 12, 31)

    y_daily = {
        r[0]: int(r[1] or 0)
        for r in con.execute(
            f"SELECT log_date, SUM(seconds) FROM focus_log WHERE log_date >= ? AND log_date <= ?{app_clause} GROUP BY log_date",
            (y_start.isoformat(), y_end.isoformat()) + app_params,
        )
    }
    py_total = int(
        con.execute(
            f"SELECT COALESCE(SUM(seconds),0) FROM focus_log WHERE log_date >= ? AND log_date <= ?{app_clause}",
            (py_start.isoformat(), py_end.isoformat()) + app_params,
        ).fetchone()[0]
    )
    y_total = sum(y_daily.values())
    y_active_days = sum(1 for v in y_daily.values() if v > 0)
    y_best_day = max(y_daily.items(), key=lambda kv: kv[1]) if y_daily else ("", 0)

    # Monthly buckets (Jan..Dec)
    month_names_short = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
    y_months = []
    best_m = {"month": 0, "label": "—", "seconds": 0}
    for m_idx in range(1, 13):
        prefix = f"{yr:04d}-{m_idx:02d}-"
        ms = sum(v for k, v in y_daily.items() if k.startswith(prefix))
        mad = sum(1 for k, v in y_daily.items() if k.startswith(prefix) and v > 0)
        y_months.append({"month": m_idx, "label": month_names_short[m_idx - 1], "date": f"{yr:04d}-{m_idx:02d}-01", "seconds": ms, "active_days": mad})
        if ms > best_m["seconds"]:
            best_m = {"month": m_idx, "label": month_names_short[m_idx - 1], "seconds": ms}

    # Year streak, weekday/weekend avg, day-of-week avg
    dow_sums = [0] * 7
    dow_cnts = [0] * 7
    y_wd_active = []
    y_we_active = []
    cur_y_streak = 0
    best_y_streak = 0
    d_iter = y_start
    while d_iter <= y_end:
        iso = d_iter.isoformat()
        secs = y_daily.get(iso, 0)
        wd = d_iter.weekday()
        if secs > 0:
            cur_y_streak += 1
            if cur_y_streak > best_y_streak:
                best_y_streak = cur_y_streak
            dow_sums[wd] += secs
            dow_cnts[wd] += 1
            if wd >= 5:
                y_we_active.append(secs)
            else:
                y_wd_active.append(secs)
        else:
            cur_y_streak = 0
        d_iter += dt.timedelta(days=1)

    dow_labels = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
    y_dow_avg = [
        {"day": dow_labels[i], "avg": int(dow_sums[i] / dow_cnts[i]) if dow_cnts[i] > 0 else 0, "days": dow_cnts[i]}
        for i in range(7)
    ]

    # Contribution heatmap (53 cols x 7 rows, aligned to Monday of Jan 1 week)
    grid_start = y_start - dt.timedelta(days=y_start.weekday())
    y_heatmap = []
    for w_idx in range(53):
        col = []
        for r_idx in range(7):
            cd = grid_start + dt.timedelta(days=w_idx * 7 + r_idx)
            if cd.year == yr:
                iso = cd.isoformat()
                col.append({"date": iso, "seconds": y_daily.get(iso, 0), "valid": True})
            else:
                col.append({"date": "", "seconds": -1, "valid": False})
        y_heatmap.append(col)

    y_apps_rows = con.execute(
        f"SELECT app_class, MAX(COALESCE(app_title, app_class)) AS name, SUM(seconds) AS s, COUNT(DISTINCT log_date) AS days "
        f"FROM focus_log WHERE log_date >= ? AND log_date <= ? AND seconds > 0{app_clause} "
        f"GROUP BY app_class ORDER BY s DESC LIMIT 50",
        (y_start.isoformat(), y_end.isoformat()) + app_params,
    ).fetchall()
    y_apps = [
        {
            "class": r[0],
            "name": r[1],
            "seconds": int(r[2] or 0),
            "percent": round(int(r[2] or 0) / y_total * 100.0, 1) if y_total > 0 else 0.0,
            "active_days": int(r[3] or 0),
        }
        for r in y_apps_rows
    ]
    y_tod = tod_breakdown(y_start.isoformat(), y_end.isoformat())

    out = {
        "streak_current": streak,
        "db_size_kb": db_size_kb,
        "all_time_total": int(at_row[0] or 0),
        "all_time_days": int(at_row[1] or 0),
        "all_time_rows": int(at_row[2] or 0),
        "all_time_top_app": {"class": top_at[0], "name": top_at[1], "seconds": int(top_at[2] or 0)} if top_at else None,
        "day": {"tod": day_tod, "apps_count": len(day_apps_rows), "top_share": day_top_share},
        "week": {
            "prev_total": prev_wk_total,
            "weekday_avg": int(sum(wk_wd_active) / len(wk_wd_active)) if wk_wd_active else 0,
            "weekend_avg": int(sum(wk_we_active) / len(wk_we_active)) if wk_we_active else 0,
            "best_day": {"date": wk_best[0], "seconds": wk_best[1]},
            "apps_count": wk_apps_count,
            "tod": wk_tod,
        },
        "month": {
            "total": m_total,
            "prev_total": pm_total,
            "active_days": m_active_days,
            "days_in_month": dim,
            "avg_active": int(m_total / m_active_days) if m_active_days > 0 else 0,
            "weekday_avg": int(sum(m_wd_active) / len(m_wd_active)) if m_wd_active else 0,
            "weekend_avg": int(sum(m_we_active) / len(m_we_active)) if m_we_active else 0,
            "best_day": {"date": m_best[0], "seconds": m_best[1]},
            "longest_streak": best_m_streak,
            "peak_hour": m_peak_str,
            "tod": m_tod,
            "series": m_series,
            "apps": m_apps,
            "apps_count": len(m_apps),
        },
        "year": {
            "year": yr,
            "total": y_total,
            "prev_total": py_total,
            "active_days": y_active_days,
            "days_in_year": days_in_year,
            "avg_active": int(y_total / y_active_days) if y_active_days > 0 else 0,
            "weekday_avg": int(sum(y_wd_active) / len(y_wd_active)) if y_wd_active else 0,
            "weekend_avg": int(sum(y_we_active) / len(y_we_active)) if y_we_active else 0,
            "best_day": {"date": y_best_day[0], "seconds": y_best_day[1]},
            "best_month": best_m,
            "longest_streak": best_y_streak,
            "dow_avg": y_dow_avg,
            "months": y_months,
            "heatmap": y_heatmap,
            "tod": y_tod,
            "apps": y_apps,
            "apps_count": len(y_apps),
        },
    }
    print(json.dumps(out))


if __name__ == "__main__":
    main()
