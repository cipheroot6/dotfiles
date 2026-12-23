#!/usr/bin/env bash
# Opt-in synthetic artifact; never install or ship this package.
set -euo pipefail
: "${WASI_SDK_PATH:?WASI_SDK_PATH must point to a WASI SDK installation}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
OUT="${1:?usage: build-contact-meter-wasi.sh OUTPUT_DIR [SERIAL [WORK_LIMIT]]}"
SERIAL="${2:-319}"
LIMIT="${3:-1000000}"
[[ "$SERIAL" =~ ^(0|[1-9][0-9]*)$ && "$LIMIT" =~ ^(0|[1-9][0-9]*)$ ]] || { echo 'serial and work limit must be decimal integers without leading zeroes' >&2; exit 2; }
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
CXX="$WASI_SDK_PATH/bin/clang++"
COMMON=(--target=wasm32-wasi --sysroot="$WASI_SDK_PATH/share/wasi-sysroot" -std=c++23 -O2 -DNDEBUG
    -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit -ffreestanding
    -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())' -DHYPRIMATE_PAPER_CONTACT_METER
    "-DPAPER_METER_SERIAL=${SERIAL}ULL" "-DPAPER_METER_LIMIT=${LIMIT}ULL"
    -ffunction-sections -fdata-sections -I"$ROOT/src" -I"$ROOT/examples/shaders")
# Set PAPER_CONTACT_POLICY=standard to compare the original solver.
case "${PAPER_CONTACT_POLICY:-compact}" in
    compact) COMMON+=(-DHYPRIMATE_PAPER_COMPACT_CLOSE_CONTACT) ;;
    standard) ;;
    *) echo 'PAPER_CONTACT_POLICY must be compact or standard' >&2; exit 2 ;;
esac
SOURCES=("$ROOT/src/window/paper/tests/PaperContactMeterGuest.cpp"
    "$ROOT/src/window/paper/PaperCrumple.cpp" "$ROOT/src/window/paper/PaperTopology.cpp"
    "$ROOT/src/window/paper/PaperContact.cpp" "$ROOT/src/window/paper/PaperInteraction.cpp"
    "$ROOT/examples/shaders/wasm-cxx-no-io.cpp" "$ROOT/src/window/paper/PaperRenderMesh.cpp")
OBJECTS=()
for i in "${!SOURCES[@]}"; do
    object="$WORK/$i.o"
    "$CXX" "${COMMON[@]}" -c "${SOURCES[$i]}" -o "$object"
    OBJECTS+=("$object")
done
"$CXX" "${COMMON[@]}" -nostartfiles "${OBJECTS[@]}" \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -Wl,--gc-sections -Wl,--fatal-warnings \
    -o "$OUT/simulation.wasm"
PACKAGE="$ROOT/examples/shaders/wasm-paper-crumple"
cp "$PACKAGE/effect.json" "$PACKAGE/paper-common.glsl" "$PACKAGE/paper.vert" \
    "$PACKAGE/shadow-depth.vert" "$PACKAGE/desktop-shadow.vert" "$OUT/"
cp "$ROOT/examples/shaders/wasm-paper-worker/"{paper.frag,shadow-depth.frag,desktop-shadow.frag,present.frag} "$OUT/"
