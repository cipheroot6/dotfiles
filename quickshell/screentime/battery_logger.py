#!/usr/bin/env python3
"""Append a power sample (or exact accumulated batch) into battery.db.

Usage:
  Single sample:
    battery_logger.py <watts> <dt_sec> <source> <bat_pct> <health_pct>
  Accumulated batch (exact, zero lost samples):
    battery_logger.py --batch <wh> <bat_wh> <ac_wh> <samples> <w_sum> <w_max> <bat_pct> <health_pct>
"""

import datetime as dt
import os
import sqlite3
import sys

DB_DIR = os.path.expanduser("~/.local/state/quickshell/battery")
DB_PATH = os.path.join(DB_DIR, "battery.db")


def init_db(con: sqlite3.Connection) -> None:
    con.execute(
        """
        CREATE TABLE IF NOT EXISTS power_hourly (
            log_date TEXT NOT NULL,
            hour INTEGER NOT NULL,
            wh REAL NOT NULL DEFAULT 0,
            bat_wh REAL NOT NULL DEFAULT 0,
            ac_wh REAL NOT NULL DEFAULT 0,
            samples INTEGER NOT NULL DEFAULT 0,
            w_sum REAL NOT NULL DEFAULT 0,
            w_max REAL NOT NULL DEFAULT 0,
            bat_pct_last INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (log_date, hour)
        )
        """
    )
    con.execute(
        """
        CREATE TABLE IF NOT EXISTS power_daily (
            log_date TEXT PRIMARY KEY,
            wh REAL NOT NULL DEFAULT 0,
            bat_wh REAL NOT NULL DEFAULT 0,
            ac_wh REAL NOT NULL DEFAULT 0,
            samples INTEGER NOT NULL DEFAULT 0,
            w_sum REAL NOT NULL DEFAULT 0,
            w_max REAL NOT NULL DEFAULT 0,
            bat_pct_min INTEGER NOT NULL DEFAULT 100,
            bat_pct_max INTEGER NOT NULL DEFAULT 0,
            health_pct INTEGER NOT NULL DEFAULT 0
        )
        """
    )
    con.commit()


def main() -> int:
    if len(sys.argv) < 2:
        return 1

    try:
        if sys.argv[1] == "--batch":
            if len(sys.argv) < 10:
                return 1
            wh = max(0.0, float(sys.argv[2]))
            bat_wh = max(0.0, float(sys.argv[3]))
            ac_wh = max(0.0, float(sys.argv[4]))
            samples = max(1, int(sys.argv[5]))
            w_sum = max(0.0, float(sys.argv[6]))
            w_max = max(0.0, float(sys.argv[7]))
            bat_pct = int(round(float(sys.argv[8])))
            health_pct = int(round(float(sys.argv[9])))
        else:
            if len(sys.argv) < 4:
                return 1
            watts = max(0.0, min(250.0, float(sys.argv[1])))
            dt_sec = max(0.5, min(120.0, float(sys.argv[2])))
            source = sys.argv[3].strip().lower()
            bat_pct = int(round(float(sys.argv[4]))) if len(sys.argv) > 4 else 0
            health_pct = int(round(float(sys.argv[5]))) if len(sys.argv) > 5 else 0
            wh = watts * (dt_sec / 3600.0)
            is_bat = source == "battery"
            bat_wh = wh if is_bat else 0.0
            ac_wh = 0.0 if is_bat else wh
            samples = 1
            w_sum = watts
            w_max = watts
    except Exception:
        return 1

    if wh <= 0.0 or w_sum <= 0.0:
        return 0

    now = dt.datetime.now()
    log_date = now.date().isoformat()
    hour = now.hour

    os.makedirs(DB_DIR, exist_ok=True)
    con = sqlite3.connect(DB_PATH, timeout=5.0)
    try:
        init_db(con)
        con.execute(
            """
            INSERT INTO power_hourly (log_date, hour, wh, bat_wh, ac_wh, samples, w_sum, w_max, bat_pct_last)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(log_date, hour) DO UPDATE SET
                wh = wh + excluded.wh,
                bat_wh = bat_wh + excluded.bat_wh,
                ac_wh = ac_wh + excluded.ac_wh,
                samples = samples + excluded.samples,
                w_sum = w_sum + excluded.w_sum,
                w_max = MAX(w_max, excluded.w_max),
                bat_pct_last = CASE WHEN excluded.bat_pct_last > 0 THEN excluded.bat_pct_last ELSE bat_pct_last END
            """,
            (log_date, hour, wh, bat_wh, ac_wh, samples, w_sum, w_max, bat_pct),
        )
        con.execute(
            """
            INSERT INTO power_daily (log_date, wh, bat_wh, ac_wh, samples, w_sum, w_max, bat_pct_min, bat_pct_max, health_pct)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(log_date) DO UPDATE SET
                wh = wh + excluded.wh,
                bat_wh = bat_wh + excluded.bat_wh,
                ac_wh = ac_wh + excluded.ac_wh,
                samples = samples + excluded.samples,
                w_sum = w_sum + excluded.w_sum,
                w_max = MAX(w_max, excluded.w_max),
                bat_pct_min = CASE
                    WHEN excluded.bat_pct_min > 0 AND bat_pct_min <= 0 THEN excluded.bat_pct_min
                    WHEN excluded.bat_pct_min > 0 THEN MIN(bat_pct_min, excluded.bat_pct_min)
                    ELSE bat_pct_min
                END,
                bat_pct_max = MAX(bat_pct_max, excluded.bat_pct_max),
                health_pct = CASE WHEN excluded.health_pct > 0 THEN excluded.health_pct ELSE health_pct END
            """,
            (log_date, wh, bat_wh, ac_wh, samples, w_sum, w_max, bat_pct, bat_pct, health_pct),
        )
        con.commit()
    finally:
        con.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
