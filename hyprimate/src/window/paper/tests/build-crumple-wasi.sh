#!/usr/bin/env bash
set -euo pipefail
: "${WASI_SDK_PATH:?WASI_SDK_PATH must point to a WASI SDK installation}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
OUT="${1:?pass an output wasm path}"
mkdir -p "$(dirname "$OUT")"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())'
    -ffunction-sections -fdata-sections -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=("$ROOT/src/window/paper/tests/PaperCrumpleWasiGuest.cpp"
    "$ROOT/src/window/paper/PaperCrumple.cpp" "$ROOT/src/window/paper/PaperTopology.cpp"
    "$ROOT/src/window/paper/PaperContact.cpp" "$ROOT/src/window/paper/PaperInteraction.cpp"
    "$ROOT/examples/shaders/wasm-cxx-no-io.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -Wl,--gc-sections -Wl,--fatal-warnings \
    -o "$OUT"
