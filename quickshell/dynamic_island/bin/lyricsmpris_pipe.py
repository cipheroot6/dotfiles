#!/usr/bin/env python3
"""MPRIS synced-lyrics pipe client for Dynamic Island (SysBackend)."""

import argparse
import bisect
import json
import os
import re
import shutil
import signal
import sqlite3
import subprocess
import sys
import threading
import time
import urllib.parse
import urllib.request

PROXY_BASE_URL = "http://127.0.0.1:8765/dget"
LRC_TIMESTAMP_RE = re.compile(r"\[(\d{1,3}):(\d{2})(?:[.:](\d{1,3}))?\]")
LRC_OFFSET_RE = re.compile(r"\[offset:\s*([+-]?\d+)\s*\]", re.IGNORECASE)


def emit(payload: dict) -> None:
    try:
        sys.stdout.write(json.dumps(payload, ensure_ascii=False) + "\n")
        sys.stdout.flush()
    except BrokenPipeError:
        sys.exit(0)


def parse_lrc(lrc_text: str) -> list[tuple[float, str]]:
    if not lrc_text:
        return []

    offset_sec = 0.0
    offset_match = LRC_OFFSET_RE.search(lrc_text)
    if offset_match:
        try:
            offset_sec = int(offset_match.group(1)) / 1000.0
        except ValueError:
            offset_sec = 0.0

    entries: list[tuple[float, str]] = []
    for raw_line in lrc_text.splitlines():
        matches = list(LRC_TIMESTAMP_RE.finditer(raw_line))
        if not matches:
            continue
        lyric_text = LRC_TIMESTAMP_RE.sub("", raw_line).strip()
        for m in matches:
            minutes = int(m.group(1))
            seconds = int(m.group(2))
            frac_str = m.group(3)
            if frac_str is None:
                frac = 0.0
            elif len(frac_str) == 1:
                frac = int(frac_str) / 10.0
            elif len(frac_str) == 2:
                frac = int(frac_str) / 100.0
            else:
                frac = int(frac_str[:3]) / 1000.0
            ts = max(0.0, minutes * 60.0 + seconds + frac - offset_sec)
            entries.append((ts, lyric_text))

    entries.sort(key=lambda item: item[0])
    return entries


def ensure_db(db_path: str) -> None:
    if not db_path:
        return
    os.makedirs(os.path.dirname(db_path), exist_ok=True)
    with sqlite3.connect(db_path, timeout=5.0) as conn:
        conn.execute(
            """
            CREATE TABLE IF NOT EXISTS lyrics_cache (
                track_key TEXT PRIMARY KEY,
                synced_lyrics TEXT,
                plain_lyrics TEXT,
                updated_at INTEGER NOT NULL
            )
            """
        )
        conn.commit()


def lookup_cache(db_path: str, title: str, artist: str, duration_sec: int) -> str:
    if not db_path or not os.path.exists(db_path):
        return ""
    try:
        with sqlite3.connect(db_path, timeout=2.0) as conn:
            cur = conn.cursor()
            if duration_sec > 0:
                key = f"{title}|{artist}|{duration_sec}"
                cur.execute(
                    "SELECT synced_lyrics FROM lyrics_cache WHERE track_key = ?",
                    (key,),
                )
                row = cur.fetchone()
                if row and row[0]:
                    return row[0]

            cur.execute(
                "SELECT synced_lyrics FROM lyrics_cache WHERE track_key LIKE ? ORDER BY updated_at DESC LIMIT 1",
                (f"{title}|{artist}|%",),
            )
            row = cur.fetchone()
            if row and row[0]:
                return row[0]
    except sqlite3.Error:
        return ""
    return ""


def store_cache(
    db_path: str,
    title: str,
    artist: str,
    duration_sec: int,
    synced_lyrics: str,
    plain_lyrics: str,
) -> None:
    if not db_path:
        return
    try:
        ensure_db(db_path)
        key = f"{title}|{artist}|{duration_sec}"
        with sqlite3.connect(db_path, timeout=2.0) as conn:
            conn.execute(
                """
                INSERT OR REPLACE INTO lyrics_cache (track_key, synced_lyrics, plain_lyrics, updated_at)
                VALUES (?, ?, ?, ?)
                """,
                (key, synced_lyrics or "", plain_lyrics or "", int(time.time())),
            )
            conn.commit()
    except sqlite3.Error:
        pass


def log_err(msg: str) -> None:
    try:
        sys.stderr.write(f"[lyricsmpris_pipe] {msg}\n")
        sys.stderr.flush()
    except Exception:
        pass


def fetch_lyrics_from_proxy(
    title: str, artist: str, album: str, duration_sec: int
) -> tuple[str, str]:
    params: dict[str, str] = {"track_name": title, "artist_name": artist}
    if album:
        params["album_name"] = album
    if duration_sec > 0:
        params["duration"] = str(duration_sec)

    url = f"{PROXY_BASE_URL}?{urllib.parse.urlencode(params)}"
    req = urllib.request.Request(
        url, headers={"User-Agent": "lyricsmpris-pipe/1.0"}
    )
    try:
        with urllib.request.urlopen(req, timeout=8.0) as resp:
            if resp.status != 200:
                log_err(f"Proxy returned HTTP {resp.status} for {title!r} - {artist!r}")
                return "", ""
            data = json.loads(resp.read().decode("utf-8"))
            return data.get("syncedLyrics") or "", data.get("plainLyrics") or ""
    except Exception as e:
        log_err(f"Proxy request failed for {title!r} - {artist!r}: {e}")
        return "", ""


def parse_mpris_metadata(raw_output: str) -> tuple[str, str, str, int]:
    title = ""
    artist = ""
    album = ""
    duration_sec = 0
    for line in raw_output.splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        _, key, val = parts[0], parts[1], parts[2].strip()
        if key == "xesam:title" and not title:
            title = val
        elif key == "xesam:artist" and not artist:
            artist = val
        elif key == "xesam:album" and not album:
            album = val
        elif key == "mpris:length" and duration_sec == 0:
            try:
                duration_sec = int(int(val) / 1_000_000)
            except ValueError:
                pass
    return title, artist, album, duration_sec


def _run_playerctl(args: list[str], timeout: float = 1.5) -> tuple[int, str]:
    try:
        playerctl_bin = shutil.which("playerctl") or os.path.expanduser("~/.local/bin/playerctl")
        res = subprocess.run(
            [playerctl_bin, *args],
            capture_output=True,
            text=True,
            timeout=timeout,
        )
        return res.returncode, res.stdout.strip()
    except Exception:
        return 1, ""


def query_mpris() -> tuple[str, str, str, str, int, str]:
    rc, status = _run_playerctl(["status"])
    player_name = ""

    if rc != 0 or status != "Playing":
        l_rc, players_raw = _run_playerctl(["-l"])
        if l_rc == 0 and players_raw:
            for candidate in players_raw.splitlines():
                candidate = candidate.strip()
                if not candidate:
                    continue
                c_rc, c_status = _run_playerctl(["-p", candidate, "status"])
                if c_rc == 0 and c_status == "Playing":
                    player_name = candidate
                    status = c_status
                    break

    if not status:
        return "", "", "", "", 0, ""

    meta_args = ["-p", player_name, "metadata"] if player_name else ["metadata"]
    m_rc, meta_raw = _run_playerctl(meta_args)
    if m_rc != 0 or not meta_raw:
        return status, "", "", "", 0, player_name

    title, artist, album, duration_sec = parse_mpris_metadata(meta_raw)
    return status, title, artist, album, duration_sec, player_name


def query_position(player_name: str = "") -> float | None:
    pos_args = ["-p", player_name, "position"] if player_name else ["position"]
    rc, out = _run_playerctl(pos_args, timeout=1.0)
    if rc != 0 or not out:
        return None
    try:
        return float(out)
    except ValueError:
        return None


def main() -> int:
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--pipe", action="store_true")
    parser.add_argument("--database", default="")
    args, _ = parser.parse_known_args()

    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    if args.database:
        try:
            ensure_db(args.database)
        except sqlite3.Error:
            pass

    emit({"type": "status", "status": "running"})

    lock = threading.Lock()
    current_track_key = ""
    current_lrc: list[tuple[float, str]] = []
    current_timestamps: list[float] = []
    fetch_generation = 0

    last_emitted: tuple[str, bool] = ("", False)
    last_mpris_poll = 0.0
    last_pos_poll = 0.0
    status = ""
    active_player = ""
    base_pos = 0.0
    base_pos_time = time.monotonic()

    def start_fetch(track_key: str, title: str, artist: str, album: str, duration_sec: int, gen: int) -> None:
        synced_raw = lookup_cache(args.database, title, artist, duration_sec)
        plain_raw = ""
        source = "cache"
        if not synced_raw:
            source = "proxy"
            synced_raw, plain_raw = fetch_lyrics_from_proxy(
                title, artist, album, duration_sec
            )
            if synced_raw or plain_raw:
                store_cache(
                    args.database, title, artist, duration_sec, synced_raw, plain_raw
                )

        parsed = parse_lrc(synced_raw)
        log_err(f"Track {title!r} - {artist!r} ({duration_sec}s): {len(parsed)} synced lines from {source}")
        timestamps = [t for t, _ in parsed]
        with lock:
            if gen == fetch_generation and track_key == current_track_key:
                nonlocal current_lrc, current_timestamps
                current_lrc = parsed
                current_timestamps = timestamps

    def emit_line(text: str, synced: bool) -> None:
        nonlocal last_emitted
        state = (text, synced)
        if state != last_emitted:
            last_emitted = state
            emit({"type": "line", "text": text, "synced": synced})

    while True:
        now = time.monotonic()

        poll_interval = 1.0 if status == "Playing" else 2.0
        if now - last_mpris_poll >= poll_interval:
            last_mpris_poll = now
            new_status, title, artist, album, duration_sec, player_name = query_mpris()
            new_key = f"{title}|{artist}|{duration_sec}" if title else ""
            active_player = player_name

            if new_key != current_track_key:
                log_err(f"Track changed: status={new_status!r} player={player_name!r} title={title!r} artist={artist!r} dur={duration_sec}s")
                with lock:
                    current_track_key = new_key
                    current_lrc = []
                    current_timestamps = []
                    fetch_generation += 1
                    gen = fetch_generation
                emit_line("", False)

                pos = query_position(active_player)
                base_pos = pos if pos is not None else 0.0
                base_pos_time = now
                last_pos_poll = now

                if title:
                    threading.Thread(
                        target=start_fetch,
                        args=(new_key, title, artist, album, duration_sec, gen),
                        daemon=True,
                    ).start()

            if new_status != status:
                status = new_status
                pos = query_position(active_player)
                if pos is not None:
                    base_pos = pos
                    base_pos_time = now
                    last_pos_poll = now

        if status == "Playing" and now - last_pos_poll >= 1.5:
            last_pos_poll = now
            pos = query_position(active_player)
            if pos is not None:
                base_pos = pos
                base_pos_time = now

        if status == "Playing":
            est_pos = base_pos + (now - base_pos_time) + 0.05
            with lock:
                lrc = current_lrc
                timestamps = current_timestamps
            if lrc:
                idx = bisect.bisect_right(timestamps, est_pos) - 1
                if idx >= 0:
                    line_text = lrc[idx][1]
                    emit_line(line_text, bool(line_text))
                else:
                    emit_line("", False)
            else:
                emit_line("", False)
        else:
            emit_line("", False)

        time.sleep(0.15 if status == "Playing" else 2.0)


if __name__ == "__main__":
    sys.exit(main())
