#!/usr/bin/env bash
set -euo pipefail

: "${WASI_SDK_PATH:?point WASI_SDK_PATH at a WASI SDK installation}"
package="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="${1:-$package/dist}"
mkdir -p "$out"
"$WASI_SDK_PATH/bin/clang" --target=wasm32-wasi -O2 -ffreestanding -nostartfiles \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all \
    -I"$package/.." "$package/aperture.c" -o "$out/aperture.wasm"
cp "$package/effect.json" "$package/advance.glsl" "$package/reveal.frag" "$out/"
