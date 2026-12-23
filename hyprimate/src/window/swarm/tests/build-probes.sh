#!/usr/bin/env bash
set -euo pipefail
sdk="$1"; root="$2"; output="$3"; mode="$4"; source_dir="${5:-$root/src/window/swarm}"
mkdir -p "$(dirname "$output")"
# The frozen source is copied into an isolated include overlay; originals remain untouched.
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/window/swarm"
cp "$source_dir"/*.hpp "$work/window/swarm/"
"$sdk/bin/clang++" --target=wasm32-wasi --sysroot="$sdk/share/wasi-sysroot" -std=c++23 -O2 -msimd128 -DNDEBUG \
  -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffreestanding -fno-access-control \
  -D'_LIBCPP_VERBOSE_ABORT(...)=(__builtin_trap())' -DHYPRIMATE_SWARM_MATH_MODE="$mode" \
  -I"$work" -I"$root/src" -I"$root/examples/shaders" \
  "$root/src/window/swarm/tests/SwarmProbeGuest.cpp" "$source_dir/Swarm.cpp" "$source_dir/SwarmStep.cpp" \
  "$root/examples/shaders/wasm-swarm/math.cpp" "$root/examples/shaders/wasm-cxx-no-io.cpp" \
  -nostartfiles -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -o "$output"
