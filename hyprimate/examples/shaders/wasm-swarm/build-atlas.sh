#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-swarm"
SPRITE="${1:-$ROOT/src/window/swarm/sprites/spider.png}"
OUT="${2:-$PACKAGE/dist}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"
CXX="${CXX:-c++}"
"$CXX" -std=c++23 -O2 -I"$ROOT/src" \
    $(pkg-config --cflags cairo libpng) \
    "$PACKAGE/atlas.cpp" "$ROOT/src/window/swarm/SwarmSprite.cpp" \
    $(pkg-config --libs cairo libpng) \
    -o "$WORK/swarm-atlas"
"$WORK/swarm-atlas" "$SPRITE" "$OUT/atlas.png" "${3:-$OUT/atlas.json}"
