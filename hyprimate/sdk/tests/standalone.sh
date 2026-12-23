#!/usr/bin/env bash
# End-to-end regression proof. Supply a WASM-enabled build with
# shader-wasm-package-tests and compute-package-example-tests already built.
set -euo pipefail
: "${BUILD_DIR:?absolute WASM-enabled build directory}"
: "${WASI_SDK_PATH:?absolute WASI SDK directory}"
: "${WASMTIME_LIBRARY:?absolute Wasmtime shared library path}"
root="$(cd "$(dirname "$0")/../.." && pwd)"
work="${1:?pass a new absolute evidence directory under /var/tmp}"
[[ "$work" = /* && ! -e "$work" ]] || { echo 'evidence directory must be new and absolute' >&2; exit 2; }
mkdir -p "$work"/{src,out,tmp}
export TMPDIR="$work/tmp"
cmake -DDEST="$work/sdk" -DBUILD_DIR="$BUILD_DIR" -DWASMTIME_LIBRARY="$WASMTIME_LIBRARY" \
    -P "$root/tools/stage-package-sdk.cmake"
cp -a "$work/sdk/examples/shaders/"{worker,wasm-compute,compute-stencil,compute-particles} "$work/src/"
cp -a "$work/src/"compute-{stencil,particles} "$work/out/"
# No /home or repository mount exists in the private mount namespace.
bwrap --unshare-all --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib \
    --symlink usr/lib /lib64 --proc /proc --dev /dev --tmpfs /tmp \
    --ro-bind "$work/sdk" /sdk --ro-bind "$WASI_SDK_PATH" /wasi --bind "$work" /work \
    --setenv WASI_SDK_PATH /wasi --setenv TMPDIR /tmp --chdir /work /bin/sh -ec '
        test ! -e /home
        python3 /sdk/bin/build-package.py /work/src/worker /work/out/worker --source simulation.c
        python3 /sdk/bin/build-package.py /work/src/wasm-compute /work/out/wasm-compute --source simulation.c
    '
# Compile the repository-side behavioral witness against the production runtime.
"${CXX:-clang++}" -std=c++23 -O2 -I"$root/src" "$root/sdk/tests/worker-proof.cpp" \
    -Wl,--start-group "$BUILD_DIR/libshader-package.a" "$BUILD_DIR/libshader-wasm.a" \
    "$BUILD_DIR/libcompute-source.a" -Wl,--end-group -L"$work/sdk/lib" \
    -Wl,-rpath,"$work/sdk/lib" -lwasmtime -lpng -ldl -pthread -o "$work/worker-proof"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=true
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
"$work/worker-proof" "$work/out/worker/effect.json"
"$work/sdk/bin/hyprimate-validate" "$work/out/worker/effect.json"
"$work/sdk/bin/hyprimate-validate" "$work/out/wasm-compute/effect.json" native
cp -a "$work/out/worker" "$work/bad-worker"
printf 'not wasm' > "$work/bad-worker/simulation.wasm"
if "$work/sdk/bin/hyprimate-validate" "$work/bad-worker/effect.json"; then
    echo 'validator accepted an invalid WASM module' >&2; exit 1
fi
"$BUILD_DIR/shader-wasm-package-tests" "$work/out/wasm-compute" 2>&1 | tee "$work/wasm-native.log"
grep -q 'OpenGL ES 3.2' "$work/wasm-native.log"
grep -q 'Checking WASM pipeline on native' "$work/wasm-native.log"
"$BUILD_DIR/compute-package-example-tests" "$work/out" 2>&1 | tee "$work/compute-native.log"
grep -q 'PASS compute-stencil native' "$work/compute-native.log"
grep -q 'PASS compute-particles native' "$work/compute-native.log"
export MESA_GLES_VERSION_OVERRIDE=3.0
"$work/sdk/bin/hyprimate-validate" "$work/out/wasm-compute/effect.json" slibs
"$BUILD_DIR/shader-wasm-package-tests" "$work/out/wasm-compute" --require-es30 2>&1 | tee "$work/wasm-es30.log"
grep -q 'OpenGL ES 3.0' "$work/wasm-es30.log"
grep -q 'Checking WASM pipeline on SLIBS' "$work/wasm-es30.log"
"$BUILD_DIR/compute-package-example-tests" "$work/out" 2>&1 | tee "$work/compute-es30.log"
grep -q 'GLES OpenGL ES 3.0' "$work/compute-es30.log"
grep -q 'PASS compute-stencil slibs' "$work/compute-es30.log"
grep -q 'PASS compute-particles slibs' "$work/compute-es30.log"
echo "PASS: standalone SDK evidence in $work"
