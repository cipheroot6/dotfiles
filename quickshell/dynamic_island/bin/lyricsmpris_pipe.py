#!/usr/bin/env python3
"""Lightweight MPRIS synced-lyrics pipe daemon compatible with SysBackend."""

import argparse
import bisect
import json
import os
import re
import signal
import sqlite3
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

LRC_LINE_RE = re.compile(r"^((?:\[\d{1,3}:\d{2}(?:\.\d{1,3})?\])+)(.*)$")
LRC_TIME_RE = re.compile(r"\[(\d{1,3}):(\d{2})(?:\.(\d{1,3}))?\]")
PROXY_BASE = "http://127.0.0.1:8765"
LRCLIB_BASE = "https://lrclib.net"

_running = True


def _handle_signal(_signum, _frame):
    global _running
    _running = False


def emit(payload):
    sys.stdout.write(json.dumps(payload, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def init_db(db_path):
    if not db_path:
        return None
    os.makedirs(os.path.dirname(os.path.abspath(db_path)), exist_ok=True)
    conn = sqlite3.connect(db_path)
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
    return conn


def get_cached_lyrics(conn, track_key):
    if conn is None:
        return None
    row = conn.execute(
        "SELECT synced_lyrics, plain_lyrics FROM lyrics_cache WHERE track_key = ?",
        (track_key,),
    ).fetchone()
    if row is None:
        return None
    return row[0] or "", row[1] or ""


def save_cached_lyrics(conn, track_key, synced_lyrics, plain_lyrics):
    if conn is None:
        return
    conn.execute(
        """
        INSERT INTO lyrics_cache (track_key, synced_lyrics, plain_lyrics, updated_at)
        VALUES (?, ?, ?, ?)
        ON CONFLICT(track_key) DO UPDATE SET
            synced_lyrics = excluded.synced_lyrics,
            plain_lyrics = excluded.plain_lyrics,
            updated_at = excluded.updated_at
        """,
        (track_key, synced_lyrics or "", plain_lyrics or "", int(time.time())),
    )
    conn.commit()


def fetch_lyrics(title, artist, album, duration_sec):
    params = {"track_name": title, "artist_name": artist}
    if album:
        params["album_name"] = album
    if duration_sec and duration_sec > 0:
        params["duration"] = str(int(round(duration_sec)))

    query = urllib.parse.urlencode(params)
    headers = {"User-Agent": "dynamic-island-lyrics/1.0"}

    for base, path in ((PROXY_BASE, "/dget"), (LRCLIB_BASE, "/api/get")):
        url = f"{base}{path}?{query}"
        req = urllib.request.Request(url, headers=headers)
        try:
            with urllib.request.urlopen(req, timeout=6) as resp:
                data = json.loads(resp.read().decode("utf-8"))
                return data.get("syncedLyrics") or "", data.get("plainLyrics") or ""
        except urllib.error.HTTPError as err:
            if err.code == 404:
                return "", ""
        except Exception:
            continue
    return "", ""


def parse_lrc(synced_lyrics):
    timestamps = []
    lines = []
    entries = []
    for raw in synced_lyrics.splitlines():
        match = LRC_LINE_RE.match(raw.strip())
        if not match:
            continue
        tags, text = match.group(1), match.group(2).strip()
        for m in LRC_TIME_RE.finditer(tags):
            minutes = int(m.group(1))
            seconds = int(m.group(2))
            frac = m.group(3) or "0"
            millis = int(frac.ljust(3, "0")[:3])
            total_ms = (minutes * 60 + seconds) * 1000 + millis
            entries.append((total_ms, text))
    entries.sort(key=lambda item: item[0])
    for ts, text in entries:
        timestamps.append(ts)
        lines.append(text)
    return timestamps, lines


def query_playerctl():
    fmt = "{{playerName}}\t{{status}}\t{{title}}\t{{artist}}\t{{album}}\t{{mpris:length}}\t{{position}}"
    try:
        res = subprocess.run(
            ["playerctl", "metadata", "--format", fmt],
            capture_output=True,
            text=True,
            timeout=1.5,
        )
    except Exception:
        return None
    if res.returncode != 0:
        return None
    parts = res.stdout.rstrip("\n").split("\t")
    if len(parts) < 7:
        return None
    player, status, title, artist, album, length_us, pos_us = parts[:7]
    try:
        duration_sec = int(length_us) / 1_000_000 if length_us else 0.0
    except ValueError:
        duration_sec = 0.0
    try:
        pos_ms = int(pos_us) // 1000 if pos_us else 0
    except ValueError:
        pos_ms = 0
    return {
        "player": player.strip(),
        "status": status.strip(),
        "title": title.strip(),
        "artist": artist.strip(),
        "album": album.strip(),
        "duration_sec": duration_sec,
        "pos_ms": pos_ms,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pipe", action="store_true")
    parser.add_argument("--database", default="")
    args, _ = parser.parse_known_args()

    signal.signal(signal.SIGTERM, _handle_signal)
    signal.signal(signal.SIGINT, _handle_signal)

    conn = init_db(args.database)
    emit({"type": "status", "status": "running"})

    current_key = None
    timestamps = []
    lines = []
    plain_text = ""
    last_emitted_line = None
    last_emitted_synced = None

    while _running:
        info = query_playerctl()
        if not info or not info["title"] or info["status"] == "Stopped":
            if last_emitted_line not in (None, ""):
                emit({"type": "line", "text": "", "synced": False})
                last_emitted_line = ""
                last_emitted_synced = False
            current_key = None
            timestamps = []
            lines = []
            plain_text = ""
            time.sleep(0.5)
            continue

        track_key = f"{info['title']}|{info['artist']}|{int(round(info['duration_sec']))}"
        if track_key != current_key:
            current_key = track_key
            timestamps = []
            lines = []
            plain_text = ""
            last_emitted_line = None
            last_emitted_synced = None
            emit({"type": "status", "status": "searching"})

            cached = get_cached_lyrics(conn, track_key)
            if cached is not None:
                synced_raw, plain_raw = cached
            else:
                synced_raw, plain_raw = fetch_lyrics(
                    info["title"], info["artist"], info["album"], info["duration_sec"]
                )
                if synced_raw or plain_raw:
                    save_cached_lyrics(conn, track_key, synced_raw, plain_raw)

            if synced_raw:
                timestamps, lines = parse_lrc(synced_raw)
            plain_text = (plain_raw or "").strip()

            if not timestamps and not plain_text:
                emit({"type": "line", "text": "", "synced": False})
                emit({"type": "status", "status": "not_found"})
                last_emitted_line = ""
                last_emitted_synced = False

        if timestamps:
            idx = bisect.bisect_right(timestamps, info["pos_ms"] + 150) - 1
            text = lines[idx] if idx >= 0 else ""
            if text != last_emitted_line or last_emitted_synced is not True:
                emit({"type": "line", "text": text, "synced": True})
                last_emitted_line = text
                last_emitted_synced = True
        elif plain_text:
            if last_emitted_line != plain_text or last_emitted_synced is not False:
                emit({"type": "line", "text": plain_text, "synced": False})
                last_emitted_line = plain_text
                last_emitted_synced = False

        time.sleep(0.15 if info["status"] == "Playing" else 0.4)

    if conn is not None:
        conn.close()


if __name__ == "__main__":
    main()
