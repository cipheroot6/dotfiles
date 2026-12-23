#!/usr/bin/env bash
set -euo pipefail
: "${WASI_SDK_PATH:?WASI_SDK_PATH must point to a WASI SDK installation}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PACKAGE="$ROOT/examples/shaders/wasm-bubble"
OUT="${1:-$PACKAGE/dist}"
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())' -I"$ROOT/src" -I"$ROOT/examples/shaders")
SOURCES=("$PACKAGE/simulation.cpp" "$ROOT/examples/shaders/wasm-cxx-no-io.cpp")
for name in Bubble BubbleFrame BubbleFoam BubbleFormation BubbleRupture BubbleRuptureEvents BubbleSheets BubbleDebris BubbleMotion BubbleDeformation BubbleMicrobubbles BubbleMotionTrail BubblePackage; do
    SOURCES+=("$ROOT/src/window/bubble/$name.cpp")
done
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$WORK/$i.o"
    OBJECTS+=("$WORK/$i.o")
done
"$CXX" "${COMMON[@]}" -DBUBBLE_DRAWABLE -c "$PACKAGE/screen.cpp" -o "$WORK/screen-package.o"
OBJECTS+=("$WORK/screen-package.o")
for name in BubbleWake BubbleScreen; do
    "$CXX" "${COMMON[@]}" -c "$ROOT/src/window/bubble/$name.cpp" -o "$WORK/$name.o"
    OBJECTS+=("$WORK/$name.o")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -o "$OUT/simulation.wasm"
"$CXX" "${COMMON[@]}" -c "$PACKAGE/fuel-probe.cpp" -o "$WORK/fuel-probe.o"
"$CXX" "${COMMON[@]}" -nostartfiles "$WORK/fuel-probe.o" "${OBJECTS[@]:1}" \
    -Wl,--no-entry -Wl,--export-memory -o "$OUT/fuel-probe.wasm"
"${CXX_FOR_BUILD:-c++}" -std=c++23 -O2 -I"$ROOT/src" "$ROOT/examples/shaders/wasm-bubble-formation/film-table.cpp" "$ROOT/src/window/bubble/BubbleOptics.cpp" -o "$WORK/film-table"
FILM_MAX_THICKNESS="$("$WORK/film-table" "$OUT/film.rgba16f")"
python3 "$PACKAGE/shaders.py" "$OUT" "$FILM_MAX_THICKNESS"
# Build the separate numerical replay guest as well as the drawable package guest.
SCREEN_SOURCES=("$PACKAGE/screen.cpp" "$ROOT/examples/shaders/wasm-cxx-no-io.cpp"
    "$ROOT/src/window/bubble/BubbleFoam.cpp" "$ROOT/src/window/bubble/BubbleWake.cpp"
    "$ROOT/src/window/bubble/BubbleScreen.cpp")
SCREEN_OBJECTS=()
for i in "${!SCREEN_SOURCES[@]}"; do
    "$CXX" "${COMMON[@]}" -c "${SCREEN_SOURCES[$i]}" -o "$WORK/screen-$i.o"
    SCREEN_OBJECTS+=("$WORK/screen-$i.o")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${SCREEN_OBJECTS[@]}" -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -o "$OUT/screen-oracle.wasm"
cp "$PACKAGE/effect.json" "$PACKAGE/screen.vert" "$OUT/"
