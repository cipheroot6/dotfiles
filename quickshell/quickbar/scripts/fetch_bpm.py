#!/usr/bin/env python3
"""Fetch track BPM from Deezer's public API with MusicBrainz/AcousticBrainz fallback.

Usage: fetch_bpm.py <artist> <title>
Prints integer BPM to stdout (0 if unavailable/offline).
"""

import json
import os
import sys
import urllib.parse
import urllib.request

CACHE_PATH = os.path.expanduser("~/.cache/quickshell/bpm-cache.json")
TIMEOUT_SEC = 4.0
USER_AGENT = "quickshell-quickbar/1.0 (https://github.com/cipheroot/dotfiles)"


def load_cache() -> dict:
    try:
        with open(CACHE_PATH, "r", encoding="utf-8") as f:
            data = json.load(f)
            return data if isinstance(data, dict) else {}
    except Exception:
        return {}


def save_cache(cache: dict) -> None:
    try:
        os.makedirs(os.path.dirname(CACHE_PATH), exist_ok=True)
        tmp = CACHE_PATH + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(cache, f, indent=2)
        os.replace(tmp, CACHE_PATH)
    except Exception:
        pass


def fetch_json(url: str) -> dict:
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(req, timeout=TIMEOUT_SEC) as resp:
        return json.loads(resp.read().decode("utf-8", errors="ignore"))


def lookup_deezer_query(query: str, limit: int = 8) -> int:
    query = query.strip()
    if not query:
        return 0
    search_url = f"https://api.deezer.com/search?limit={limit}&q=" + urllib.parse.quote(query)
    res = fetch_json(search_url)
    for tr in (res.get("data") or []):
        tid = tr.get("id")
        if not tid:
            continue
        try:
            detail = fetch_json(f"https://api.deezer.com/track/{tid}")
            bpm_val = int(round(float(detail.get("bpm") or 0)))
        except Exception:
            continue
        if 40 <= bpm_val <= 240:
            return bpm_val
    return 0


def lookup_acousticbrainz(artist: str, title: str) -> int:
    parts = [f'recording:"{title}"']
    if artist:
        parts.append(f'artist:"{artist}"')
    q = " AND ".join(parts)
    mb_url = "https://musicbrainz.org/ws/2/recording/?fmt=json&limit=4&query=" + urllib.parse.quote(q)
    mb = fetch_json(mb_url)
    for rec in (mb.get("recordings") or []):
        rid = rec.get("id")
        if not rid:
            continue
        try:
            ab = fetch_json(f"https://acousticbrainz.org/api/v1/{rid}/low-level")
            bpm_raw = ab.get("rhythm", {}).get("bpm") or 0
            bpm_val = int(round(float(bpm_raw)))
        except Exception:
            continue
        if 40 <= bpm_val <= 240:
            return bpm_val
    return 0


def main() -> int:
    artist = sys.argv[1].strip() if len(sys.argv) > 1 else ""
    title = sys.argv[2].strip() if len(sys.argv) > 2 else ""
    if not title:
        print(0)
        return 0

    key = f"{artist.lower()}::{title.lower()}"
    cache = load_cache()
    if key in cache and isinstance(cache[key], int) and cache[key] > 0:
        print(cache[key])
        return 0

    bpm = 0
    # 1. Deezer artist + title
    try:
        bpm = lookup_deezer_query(f"{artist} {title}", limit=8)
    except Exception:
        bpm = 0

    # 2. Deezer title-only fallback (handles differing artist/feature strings from KDE Connect)
    if bpm <= 0 and artist:
        try:
            bpm = lookup_deezer_query(title, limit=8)
        except Exception:
            bpm = 0

    # 3. MusicBrainz -> AcousticBrainz fallback
    if bpm <= 0:
        try:
            bpm = lookup_acousticbrainz(artist, title)
        except Exception:
            bpm = 0

    if bpm > 0:
        cache[key] = bpm
        save_cache(cache)

    print(bpm)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
