#!/usr/bin/env bash
set -euo pipefail

if [[ -z "${WASI_SDK_PATH:-}" ]]; then
    echo "WASI_SDK_PATH must point to a WASI SDK installation" >&2
    exit 2
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-smoke"
OUT="$PACKAGE/dist"
if [[ $# -gt 0 && "$1" != --* ]]; then OUT="$1"; shift; fi
STAGE_ARGS=("$@")
CAPTURE=0
for arg in "${STAGE_ARGS[@]}"; do
    if [[ "$arg" == "--capture-state" ]]; then CAPTURE=1; fi
done
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
python3 "$PACKAGE/stage.py" "$OUT" "${STAGE_ARGS[@]}"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding
    -I"$ROOT/src" -I"$ROOT/examples/shaders" -I"$OUT")
LINK_FLAGS=()
if (( CAPTURE )); then
    COMMON+=(-DHYPRIMATE_CAPTURE_STATE)
    LINK_FLAGS+=(-Wl,--max-memory=16777216)
fi
SOURCES=(
    "$PACKAGE/simulation.cpp"
    "$ROOT/src/window/smoke/Smoke.cpp"
    "$ROOT/src/window/smoke/SmokeTransit.cpp"
)
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all "${LINK_FLAGS[@]}" \
    -o "$OUT/simulation.wasm"
