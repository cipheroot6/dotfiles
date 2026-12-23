#!/usr/bin/env bash
set -euo pipefail
: "${BUILD_DIR:?absolute WASM-enabled build directory}"
: "${WASI_SDK_PATH:?absolute external WASI SDK directory}"
: "${WASMTIME_LIBRARY:?absolute Wasmtime shared library path}"
root="$(cd "$(dirname "$0")/../.." && pwd)"
work="${1:?pass a new absolute evidence directory}"
[[ "$work" = /* && ! -e "$work" ]] || { echo 'evidence directory must be new and absolute' >&2; exit 2; }
mkdir -p "$work/src" "$work/out"
cmake -DDEST="$work/sdk" -DBUILD_DIR="$BUILD_DIR" -DWASMTIME_LIBRARY="$WASMTIME_LIBRARY" \
    -P "$root/tools/stage-package-sdk.cmake"
cp "$root/sdk/tests/math-batch.c" "$work/src/math-batch.c"
# Checkout, home directory, and native engine headers are absent from the guest compiler namespace.
bwrap --unshare-all --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib \
    --symlink usr/lib /lib64 --proc /proc --dev /dev --tmpfs /tmp \
    --ro-bind "$work/sdk" /sdk --ro-bind "$WASI_SDK_PATH" /wasi --bind "$work" /work \
    --setenv TMPDIR /tmp --chdir /work /bin/sh -ec '
        test ! -e /home
        test ! -e '"$root"'
        /wasi/bin/clang --sysroot=/wasi/share/wasi-sysroot -O2 -msimd128 -nostartfiles \
            -I/sdk/include /work/src/math-batch.c -Wl,--no-entry -Wl,--export-memory \
            -Wl,--allow-undefined -o /work/out/math-batch.wasm
    '
"${CXX:-clang++}" -std=c++23 -O2 -I"$root/src" "$root/sdk/tests/math-batch-proof.cpp" \
    -Wl,--start-group "$BUILD_DIR/libshader-gles.a" "$BUILD_DIR/libshader-package.a" \
    "$BUILD_DIR/libshader-wasm.a" "$BUILD_DIR/libcompute-gles.a" "$BUILD_DIR/libcompute-source.a" \
    -Wl,--end-group -L"$work/sdk/lib" -Wl,-rpath,"$work/sdk/lib" -lwasmtime \
    -lpng -ldl -pthread -o "$work/math-batch-proof"
"$work/math-batch-proof" "$work/out/math-batch.wasm"
