#!/usr/bin/env bash
set -euo pipefail
: "${WASI_SDK_PATH:?WASI_SDK_PATH must point to a WASI SDK installation}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-paper-crumple"
OUT="${1:-${TMPDIR:-/tmp}/wasm-paper-crumple-package}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O3 -msimd128 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit -mbulk-memory -mnontrapping-fptoint
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())'
    -DHYPRIMATE_PAPER_COMPACT_CLOSE_CONTACT
    -ffunction-sections -fdata-sections -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=("$PACKAGE/simulation.cpp" "$ROOT/src/window/paper/PaperCrumple.cpp"
    "$ROOT/src/window/paper/PaperTopology.cpp" "$ROOT/src/window/paper/PaperContact.cpp"
    "$ROOT/src/window/paper/PaperInteraction.cpp" "$ROOT/src/window/paper/PaperBounds.cpp"
    "$ROOT/examples/shaders/wasm-cxx-no-io.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -c "$ROOT/src/window/paper/PaperRenderMesh.cpp" -o "$WORK/render-mesh.o"
OBJECTS+=("$WORK/render-mesh.o")
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -Wl,--gc-sections -Wl,--fatal-warnings \
    -o "$OUT/simulation.wasm"
cp "$PACKAGE/effect.json" "$PACKAGE/paper-common.glsl" "$PACKAGE/paper.vert" \
    "$PACKAGE/shadow-depth.vert" "$PACKAGE/desktop-shadow.vert" "$OUT/"
cp "$ROOT/examples/shaders/wasm-paper-worker/"{paper.frag,shadow-depth.frag,desktop-shadow.frag,present.frag} "$OUT/"
