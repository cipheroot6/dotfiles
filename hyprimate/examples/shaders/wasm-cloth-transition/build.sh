#!/usr/bin/env bash
set -euo pipefail
: "${WASI_SDK_PATH:?WASI_SDK_PATH must point to the WASI SDK root}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-cloth-transition"
OUT="${1:-${TMPDIR:-/tmp}/wasm-cloth-transition-package}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
  -msimd128 -D__SSE2__=1 -ffp-contract=off -fno-math-errno -fno-exceptions -fno-rtti
  -fno-threadsafe-statics -fno-use-cxa-atexit -ffreestanding -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())'
  -ffunction-sections -fdata-sections -I"$ROOT/src" -I"$ROOT/examples/shaders" -I"$ROOT/examples/shaders/wasm-cloth")
SOURCES=("$PACKAGE/simulation.cpp" "$ROOT/examples/shaders/wasm-cxx-no-io.cpp"
  "$ROOT/src/window/cloth/ClothTransitionStep.cpp" "$ROOT/src/window/cloth/ClothSolver.cpp"
  "$ROOT/src/window/shared/SheetFrame.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
  object="$WORK/$i.o"
  "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
  OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" -Wl,--no-entry -Wl,--export-memory \
  -Wl,--strip-all -Wl,--gc-sections -Wl,--fatal-warnings -Wl,-z,stack-size=8388608 \
  -Wl,--initial-memory=33554432 -o "$OUT/simulation.wasm"
cp "$PACKAGE/effect.json" "$ROOT/examples/shaders/wasm-cloth-resize/cloth.vert" \
  "$ROOT/examples/shaders/wasm-cloth-resize/cloth.frag" "$OUT/"
