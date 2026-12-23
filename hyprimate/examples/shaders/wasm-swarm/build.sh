#!/usr/bin/env bash
set -euo pipefail

if [[ -z "${WASI_SDK_PATH:-}" ]]; then
    echo "WASI_SDK_PATH must point to a WASI SDK installation" >&2
    exit 2
fi
MATH_MODE="${HYPRIMATE_SWARM_MATH_MODE:-5}"
if [[ ! "$MATH_MODE" =~ ^(0|2|4|5)$ ]]; then
    echo "HYPRIMATE_SWARM_MATH_MODE must be 0, 2, 4, or 5" >&2
    exit 2
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-swarm"
OUT="${1:-$PACKAGE/dist}"
SPRITE="${2:-$ROOT/src/window/swarm/sprites/spider.png}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
ASSETS="$WORK/assets"
mkdir -p "$ASSETS"
bash "$PACKAGE/build-atlas.sh" "$SPRITE" "$ASSETS" "$WORK/atlas.json"
if [[ -n "${3:-}" ]]; then cp "$WORK/atlas.json" "$3"; fi
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -msimd128 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())'
    -DHYPRIMATE_SWARM_MATH_MODE="$MATH_MODE"
    -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=(
    "$PACKAGE/simulation.cpp"
    "$PACKAGE/math.cpp"
    "$ROOT/examples/shaders/wasm-cxx-no-io.cpp"
    "$ROOT/src/window/swarm/Swarm.cpp"
    "$ROOT/src/window/swarm/SwarmStep.cpp"
    "$ROOT/src/window/swarm/SwarmSpriteProjection.cpp"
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
cp "$ASSETS/atlas.png" "$OUT/atlas.png"
python3 - "$PACKAGE/effect.json" "$WORK/atlas.json" "$OUT/effect.json" <<'PY'
import json, struct, sys
with open(sys.argv[1]) as f:
    effect = json.load(f)
with open(sys.argv[2]) as f:
    atlas = json.load(f)
def encode(value):
    bits = struct.unpack('<Q', struct.pack('<d', value))[0]
    return [(bits >> (16 * i)) & 65535 for i in range(4)]
effect['parameters']['sprite_core_share']['default'] = encode(atlas['core_share'])
for i, frame in enumerate(atlas['frames']):
    for name, value in (('centre_x', frame['centre'][0]), ('centre_y', frame['centre'][1]),
                        ('core', frame['core']), ('reach', frame['reach'])):
        effect['parameters'][f'sprite_frame_{i}_{name}']['default'] = encode(value)
with open(sys.argv[3], 'w') as f:
    json.dump(effect, f, indent=2)
    f.write('\n')
PY
cp "$PACKAGE"/*.frag "$PACKAGE"/*.vert "$OUT/"
