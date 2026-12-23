#!/usr/bin/env bash
set -euo pipefail
if [[ -z "${WASI_SDK_PATH:-}" ]]; then
    echo "WASI_SDK_PATH must point to a WASI SDK installation" >&2
    exit 2
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-construction"
OUT="${1:-$PACKAGE/dist}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
"${CXX:-c++}" -std=c++23 -O2 "$PACKAGE/atlas.cpp" -lpng -o "$WORK/atlas"
"$WORK/atlas" "$ROOT/src/window/construction/art/construction.png" "$OUT/atlas.png"
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())'
    -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=("$PACKAGE/simulation.cpp" "$ROOT/examples/shaders/wasm-cxx-no-io.cpp"
    "$ROOT/src/window/construction/ConstructionSite.cpp" "$ROOT/src/window/construction/ConstructionCrew.cpp"
    "$ROOT/src/window/construction/ConstructionMotionSite.cpp" "$ROOT/src/window/construction/ConstructionMotionArt.cpp"
    "$ROOT/src/window/construction/ConstructionCraneArt.cpp" "$ROOT/src/window/construction/ConstructionPieceArt.cpp"
    "$ROOT/src/window/construction/studies/IntactTransport.cpp" "$ROOT/src/window/construction/studies/IntactTransportCarry.cpp"
    "$ROOT/src/window/construction/studies/IntactTransportCrane.cpp" "$ROOT/src/window/construction/studies/EdgeStretch.cpp"
    "$ROOT/src/window/construction/studies/PieceRelocation.cpp"
    "$ROOT/src/window/construction/ConstructionCloseSite.cpp"
    "$ROOT/src/window/construction/ConstructionCloseSource.cpp" "$ROOT/src/window/construction/ConstructionCloseArt.cpp"
    "$ROOT/src/window/construction/studies/RegionalClose.cpp" "$ROOT/src/window/construction/studies/RegionalCloseMesh.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -o "$OUT/simulation.wasm"
cp "$PACKAGE"/effect*.json "$PACKAGE"/*.vert "$PACKAGE"/*.frag "$OUT/"
