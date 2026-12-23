#!/usr/bin/env bash
set -euo pipefail
if [[ -z "${WASI_SDK_PATH:-}" ]]; then
    echo "WASI_SDK_PATH must point to a WASI SDK installation" >&2
    exit 2
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-bubble-formation"
OUT="${1:-$PACKAGE/dist}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())' -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=("$PACKAGE/simulation.cpp" "$ROOT/examples/shaders/wasm-cxx-no-io.cpp"
    "$ROOT/src/window/bubble/BubbleFormation.cpp" "$ROOT/src/window/bubble/BubbleFoam.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$WORK/$i.o"
    OBJECTS+=("$WORK/$i.o")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -o "$OUT/simulation.wasm"
"${CXX_FOR_BUILD:-c++}" -std=c++23 -O2 -I"$ROOT/src" "$PACKAGE/film-table.cpp" "$ROOT/src/window/bubble/BubbleOptics.cpp" -o "$WORK/film-table"
FILM_MAX_THICKNESS="$("$WORK/film-table" "$OUT/film.rgba16f")"
# Adapt only the native shader interface required by ordinary packages.
awk -v soap="$ROOT/src/window/bubble/shaders/soap.glsl" -v film_max="$FILM_MAX_THICKNESS" '
    NR <= 2 {next}
    /^#include "soap.glsl"$/ {
        while ((getline line < soap) > 0) {
            if (line == "uniform float filmMaxThickness;")
                print "const float filmMaxThickness=" film_max ";"
            else print line
        }
        close(soap); includes++; next
    }
    /^out vec4 colour;$/ {print "layout(location=0) out vec4 colour;"; outputs++; next}
    {print}
    END {if (includes != 1 || outputs != 1) exit 1}
' "$ROOT/src/window/bubble/shaders/microbubble.frag" > "$OUT/microbubble.frag"
cp "$PACKAGE/effect.json" "$PACKAGE/microbubble.vert" "$PACKAGE/copy.frag" "$OUT/"
