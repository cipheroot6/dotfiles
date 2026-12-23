#!/usr/bin/env bash
set -euo pipefail

if [[ -z "${WASI_SDK_PATH:-}" ]]; then
    echo "WASI_SDK_PATH must point to a WASI SDK installation" >&2
    exit 2
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-liquid"
OUT="${1:-$PACKAGE/dist}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O3 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding
    -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=(
    "$PACKAGE/simulation.cpp"
    "$ROOT/src/window/liquid/LiquidLifecycle.cpp"
    "$ROOT/src/window/liquid/LiquidMesh.cpp"
    "$ROOT/src/window/liquid/LiquidPose.cpp"
    "$ROOT/src/window/liquid/EdgeTransition.cpp"
    "$ROOT/src/window/shared/EdgeFrame.cpp"
)
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all \
    -o "$OUT/simulation.wasm"
python3 "$PACKAGE/generate-indices.py" "$OUT/surface-indices.u32le"
cp "$PACKAGE/effect.json" "$PACKAGE/liquid.vert" "$PACKAGE/meniscus.frag" \
    "$PACKAGE/surface.frag" "$OUT/"
