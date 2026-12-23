#!/usr/bin/env bash
set -euo pipefail

if [[ -z "${WASI_SDK_PATH:-}" ]]; then
    echo "WASI_SDK_PATH must point to a WASI SDK installation" >&2
    exit 2
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-paper-resize"
PAPER="$ROOT/examples/shaders/wasm-paper-worker"
OUT="${1:-${TMPDIR:-/tmp}/wasm-paper-resize-package}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())'
    -ffunction-sections -fdata-sections -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=("$PACKAGE/simulation.cpp" "$ROOT/examples/shaders/wasm-cxx-no-io.cpp"
    "$ROOT/src/window/paper/PaperInteraction.cpp" "$ROOT/src/window/paper/PaperBounds.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -Wl,--gc-sections -Wl,--fatal-warnings \
    -o "$OUT/simulation.wasm"
python3 "$PAPER/generate-indices.py" "$OUT/surface-indices.u32le"
cp "$PACKAGE/effect.json" "$PACKAGE/shadow-depth.vert" "$PACKAGE/paper.frag" "$PACKAGE/present.frag" \
    "$PAPER/paper-common.glsl" "$PAPER/shadow-depth.frag" "$PAPER/desktop-shadow.vert" \
    "$PAPER/desktop-shadow.frag" "$PAPER/paper.vert" "$OUT/"
