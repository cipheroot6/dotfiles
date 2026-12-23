#!/usr/bin/env python3
"""Compile an author's freestanding WASM module and copy its package assets."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="package source directory containing effect.json")
    parser.add_argument("output", type=Path, help="new or existing distribution directory")
    parser.add_argument("--source", dest="sources", action="append", required=True,
                        help="C or C++ translation unit, relative to the source directory (repeatable)")
    args = parser.parse_args()
    src = args.source.resolve(strict=True)
    dest = args.output.resolve()
    if not src.is_dir() or src == dest or src in dest.parents or dest in src.parents:
        parser.error("source and output must be separate, non-nested directories")
    sdk = Path(__file__).resolve().parent.parent
    if dest.exists() and (not dest.is_dir() or any(dest.iterdir())):
        parser.error("output directory must be empty or not exist")
    wasi = os.environ.get("WASI_SDK_PATH")
    if not wasi:
        parser.error("WASI_SDK_PATH must point to a local WASI SDK")
    manifest = json.loads((src / "effect.json").read_text())
    wasm = Path(manifest["wasm"]["path"])
    if wasm.is_absolute() or not wasm.parts or ".." in wasm.parts:
        parser.error("wasm.path must be a relative path inside the package")
    units = []
    for name in args.sources:
        unit = (src / name).resolve(strict=True)
        if src not in unit.parents or not unit.is_file():
            parser.error(f"translation unit outside source directory: {name}")
        units.append(unit)
    # Refuse symlinks: a distributed package must not depend on local files.
    for entry in src.rglob("*"):
        if entry.is_symlink():
            parser.error(f"source contains a symlink: {entry}")
    shutil.copytree(src, dest, dirs_exist_ok=True)
    target = dest / wasm
    target.parent.mkdir(parents=True, exist_ok=True)
    cxx = any(unit.suffix in (".cpp", ".cc", ".cxx") for unit in units)
    compiler = Path(wasi) / "bin" / ("clang++" if cxx else "clang")
    flags = ["--target=wasm32-wasi", "-O2", "-ffreestanding", "-nostartfiles",
             "-Wl,--no-entry", "-Wl,--export-memory", "-Wl,--strip-all", "-Wl,--fatal-warnings",
             "-I", str(sdk / "include")]
    if cxx:
        flags += ["-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics"]
    subprocess.run([str(compiler), *flags, *(str(unit) for unit in units), "-o", str(target)], check=True)
    print(f"Built {target}; validate {dest / 'effect.json'} with bin/hyprimate-validate")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        print(f"build-package: {exc}", file=sys.stderr)
        sys.exit(1)
