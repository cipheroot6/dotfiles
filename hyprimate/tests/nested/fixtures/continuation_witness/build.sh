#!/usr/bin/env bash
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$src/../../../.." && pwd)
: "${WASI_SDK_PATH:?set WASI_SDK_PATH to the WASI SDK}"
body=0
worker=0
if [[ ${1:-} == --body ]]; then body=1; shift
elif [[ ${1:-} == --worker ]]; then body=1; worker=1; shift; fi
if [[ $# != 1 || -e $1 ]]; then echo "usage: $0 [--body|--worker] NEW_OUTPUT_DIRECTORY" >&2; exit 2; fi
mkdir -p "$1"
if (( body )); then
  if (( worker )); then manifest=effect.worker.json; else manifest=effect.body.json; fi
  cp "$src/$manifest" "$1/effect.json"
  cp "$src"/{foreground.frag,marker.vert,marker.frag} "$1/"
  flags=(-DBODY_WITNESS=1)
  if (( worker )); then flags+=(-DWORKER_WITNESS=1); fi
  "$WASI_SDK_PATH/bin/clang" --target=wasm32-wasi -O2 -ffreestanding -nostartfiles \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -Wl,--fatal-warnings \
    "${flags[@]}" -I "$root/examples/shaders" "$src/witness.c" -o "$1/witness.wasm"
else
  cp "$src"/{effect.json,foreground.frag,marker.vert,marker.frag} "$1/"
  "$WASI_SDK_PATH/bin/clang" --target=wasm32-wasi -O2 -ffreestanding -nostartfiles \
    -Wl,--no-entry -Wl,--export-memory -Wl,--strip-all -Wl,--fatal-warnings \
    -I "$root/examples/shaders" "$src/witness.c" -o "$1/witness.wasm"
fi
