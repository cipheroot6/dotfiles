#!/usr/bin/env python3
"""Fetch GitHub contribution stats and render a Catppuccin Mocha heatmap PNG for hyprlock."""

from __future__ import annotations

import fcntl
import json
import os
import subprocess
import sys
import time
from datetime import date
from pathlib import Path

CACHE_DIR = Path.home() / ".cache" / "hyprlock"
CACHE_JSON = CACHE_DIR / "github.json"
CACHE_LOCK = CACHE_DIR / "github.lock"
HEATMAP_SVG = CACHE_DIR / "github-heatmap.svg"
HEATMAP_PNG = CACHE_DIR / "github-heatmap.png"
CACHE_TTL_SEC = 300
WEEKS_TO_SHOW = 26

GRAPHQL_QUERY = """
query {
  viewer {
    login
    contributionsCollection {
      contributionYears
      contributionCalendar {
        totalContributions
        weeks {
          contributionDays {
            date
            contributionCount
            contributionLevel
          }
        }
      }
    }
  }
}
""".strip()

LEVEL_COLORS = {
    "NONE": "#313244",
    "FIRST_QUARTILE": "#58447a",
    "SECOND_QUARTILE": "#7c5fb3",
    "THIRD_QUARTILE": "#a682e6",
    "FOURTH_QUARTILE": "#cba6f7",
}


def _read_fresh_cache() -> dict | None:
    if not CACHE_JSON.exists():
        return None
    if time.time() - CACHE_JSON.stat().st_mtime >= CACHE_TTL_SEC:
        return None
    try:
        return json.loads(CACHE_JSON.read_text())
    except json.JSONDecodeError:
        return None


def fetch_calendar() -> dict | None:
    """Return cached or freshly fetched GitHub contribution calendar."""
    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    cached = _read_fresh_cache()
    if cached is not None:
        return cached

    with CACHE_LOCK.open("w") as lockf:
        fcntl.flock(lockf, fcntl.LOCK_EX)
        cached = _read_fresh_cache()
        if cached is not None:
            return cached

        try:
            res = subprocess.run(
                ["gh", "api", "graphql", "-f", f"query={GRAPHQL_QUERY}"],
                capture_output=True,
                text=True,
                timeout=10,
                check=True,
            )
            data = json.loads(res.stdout)
            viewer = data["data"]["viewer"]
            years = viewer["contributionsCollection"].get("contributionYears") or []
            lifetime_total = 0
            if years:
                year_fields = " ".join(
                    f'y{y}: contributionsCollection(from: "{y}-01-01T00:00:00Z", to: "{y}-12-31T23:59:59Z") '
                    "{ contributionCalendar { totalContributions } }"
                    for y in years
                )
                yr_res = subprocess.run(
                    ["gh", "api", "graphql", "-f", f"query=query {{ viewer {{ {year_fields} }} }}"],
                    capture_output=True,
                    text=True,
                    timeout=10,
                    check=True,
                )
                yr_viewer = json.loads(yr_res.stdout)["data"]["viewer"]
                for y in years:
                    coll = yr_viewer.get(f"y{y}") or {}
                    cal = coll.get("contributionCalendar") or {}
                    lifetime_total += cal.get("totalContributions", 0)
            viewer["lifetimeCommits"] = lifetime_total
            tmp_json = CACHE_JSON.with_suffix(".tmp")
            tmp_json.write_text(json.dumps(viewer))
            tmp_json.replace(CACHE_JSON)
            return viewer
        except Exception:
            if CACHE_JSON.exists():
                try:
                    return json.loads(CACHE_JSON.read_text())
                except json.JSONDecodeError:
                    return None
            return None


def compute_stats(viewer: dict) -> tuple[str, int, int, int]:
    """Compute (login, today_count, current_streak, year_total)."""
    cal = viewer["contributionsCollection"]["contributionCalendar"]
    total = cal["totalContributions"]
    days = [d for w in cal["weeks"] for d in w["contributionDays"]]
    today_str = date.today().isoformat()

    today_count = 0
    for d in reversed(days):
        if d["date"] == today_str:
            today_count = d["contributionCount"]
            break

    # Count streak ending today (or yesterday if no commits yet today)
    streak = 0
    idx = len(days) - 1
    while idx >= 0 and days[idx]["date"] > today_str:
        idx -= 1
    if idx >= 0 and days[idx]["contributionCount"] == 0:
        idx -= 1
    while idx >= 0 and days[idx]["contributionCount"] > 0:
        streak += 1
        idx -= 1

    return viewer["login"], today_count, streak, total


def render_heatmap(viewer: dict | None) -> Path:
    """Render last WEEKS_TO_SHOW weeks as an SVG and convert to PNG."""
    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    cell = 13
    gap = 4
    step = cell + gap
    width = WEEKS_TO_SHOW * step - gap
    height = 7 * step - gap

    weeks = []
    if viewer:
        all_weeks = viewer["contributionsCollection"]["contributionCalendar"]["weeks"]
        weeks = all_weeks[-WEEKS_TO_SHOW:]

    rects = []
    for col in range(WEEKS_TO_SHOW):
        days = weeks[col]["contributionDays"] if col < len(weeks) else []
        for row in range(7):
            color = LEVEL_COLORS["NONE"]
            if row < len(days):
                level = days[row].get("contributionLevel", "NONE")
                color = LEVEL_COLORS.get(level, LEVEL_COLORS["NONE"])
            x = col * step
            y = row * step
            rects.append(
                f'<rect x="{x}" y="{y}" width="{cell}" height="{cell}" '
                f'rx="2.5" ry="2.5" fill="{color}"/>'
            )

    svg = (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
        f'viewBox="0 0 {width} {height}">\n'
        + "\n".join(rects)
        + "\n</svg>\n"
    )
    HEATMAP_SVG.write_text(svg)
    subprocess.run(
        ["rsvg-convert", "-o", str(HEATMAP_PNG), str(HEATMAP_SVG)],
        check=True,
        timeout=5,
    )
    return HEATMAP_PNG


def main() -> int:
    mode = sys.argv[1] if len(sys.argv) > 1 else "stats"
    viewer = fetch_calendar()

    if mode == "heatmap":
        png = render_heatmap(viewer)
        print(png)
        return 0

    if not viewer:
        if mode == "header":
            print('<span foreground="#a6adc8">GitHub offline</span>')
        else:
            print("")
        return 0

    login, today_count, streak, total = compute_stats(viewer)
    lifetime = viewer.get("lifetimeCommits", total)
    if mode == "header":
        print(
            f'<span foreground="#cba6f7">󰊤</span>  '
            f'<span foreground="#cdd6f4"><b>{login}</b></span>'
        )
    else:
        print(
            f'<span foreground="#a6adc8">Today</span> '
            f'<span foreground="#a6e3a1"><b>{today_count}</b></span>'
            f'<span foreground="#585b70"> • </span>'
            f'<span foreground="#a6adc8">Streak</span> '
            f'<span foreground="#fab387"><b>{streak}d</b></span>'
            f'<span foreground="#585b70"> • </span>'
            f'<span foreground="#a6adc8">Year</span> '
            f'<span foreground="#cba6f7"><b>{total}</b></span>'
            f'<span foreground="#585b70"> • </span>'
            f'<span foreground="#a6adc8">Lifetime</span> '
            f'<span foreground="#89b4fa"><b>{lifetime}</b></span>'
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
