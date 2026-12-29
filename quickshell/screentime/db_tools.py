#!/usr/bin/env python3
"""Safe SQLite helper for renaming and merging apps in focustime.db."""
import os
import shutil
import sqlite3
import subprocess
import sys

DB = os.path.expanduser("~/.local/state/quickshell/focustime/focustime.db")


def restart_service(action):
    subprocess.run(["systemctl", "--user", action, "serpantinum-screentime.service"], check=False)


def backup_db():
    if os.path.exists(DB):
        shutil.copy2(DB, DB + ".bak")


def main():
    if len(sys.argv) < 2:
        print("Usage: db_tools.py rename <class> <new_name> | merge <src_class> <dst_class> [dst_name]")
        sys.exit(1)

    cmd = sys.argv[1]
    if cmd == "rename" and len(sys.argv) >= 4:
        cls, new_name = sys.argv[2], sys.argv[3].strip()
        if not cls or not new_name:
            print("Invalid rename arguments")
            sys.exit(1)
        restart_service("stop")
        con = None
        try:
            backup_db()
            con = sqlite3.connect(DB)
            cur = con.execute("UPDATE focus_log SET app_title = ? WHERE app_class = ?", (new_name, cls))
            con.commit()
            print(f"Renamed {cls} -> {new_name} ({cur.rowcount} rows)")
        except Exception:
            if con is not None:
                con.rollback()
            raise
        finally:
            if con is not None:
                con.close()
            restart_service("start")

    elif cmd == "merge" and len(sys.argv) >= 4:
        src, dst = sys.argv[2], sys.argv[3]
        dst_name = sys.argv[4].strip() if len(sys.argv) >= 5 else ""
        if not src or not dst or src == dst:
            print("Source and destination classes must differ")
            sys.exit(1)
        restart_service("stop")
        con = None
        try:
            backup_db()
            con = sqlite3.connect(DB)
            cur = con.cursor()
            cur.execute("BEGIN IMMEDIATE")
            if not dst_name:
                row = cur.execute(
                    "SELECT COALESCE(MAX(app_title), ?) FROM focus_log WHERE app_class = ?", (dst, dst)
                ).fetchone()
                dst_name = row[0] if row and row[0] else dst
            cur.execute(
                """
                INSERT INTO focus_log (log_date, app_class, seconds, app_title)
                SELECT log_date, ?, seconds, ? FROM focus_log WHERE app_class = ?
                ON CONFLICT(log_date, app_class) DO UPDATE SET
                    seconds = focus_log.seconds + excluded.seconds,
                    app_title = ?
                """,
                (dst, dst_name, src, dst_name),
            )
            cur.execute("DELETE FROM focus_log WHERE app_class = ?", (src,))
            for tbl, col in [
                ("focus_hourly", "hour"),
                ("focus_intervals", "interval_idx"),
                ("focus_minutes", "minute_idx"),
            ]:
                cur.execute(
                    f"""
                    INSERT INTO {tbl} (log_date, {col}, app_class, seconds)
                    SELECT log_date, {col}, ?, seconds FROM {tbl} WHERE app_class = ?
                    ON CONFLICT(log_date, {col}, app_class) DO UPDATE SET
                        seconds = {tbl}.seconds + excluded.seconds
                    """,
                    (dst, src),
                )
                cur.execute(f"DELETE FROM {tbl} WHERE app_class = ?", (src,))
            con.commit()
            print(f"Merged {src} into {dst} ({dst_name})")
        except Exception:
            if con is not None:
                con.rollback()
            raise
        finally:
            if con is not None:
                con.close()
            restart_service("start")
    else:
        print("Unknown command")
        sys.exit(1)


if __name__ == "__main__":
    main()
