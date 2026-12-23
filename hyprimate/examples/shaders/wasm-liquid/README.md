# Liquid window lifecycle package

This is an authored v2 shader package using the opt-in window lifecycle v1 guest ABI. It packages Liquid's native `LiquidLifecycle` solver (movement field, opening/closing edge transition, close compensation, and fixed-span pose projection) with a 32×32 immutable indexed surface lattice and a 96-column dynamic meniscus. The guest owns fixed-capacity storage: 1,089 `xyuv` surface vertices (17,424 bytes), 6,144 immutable u32 indices, and at most 576 meniscus vertices (9,216 bytes). No geometry is allocated per observation.

`effect.json` selects open, move, resize, and close. Its parameter defaults follow `config/settings.json`'s Liquid defaults. `natural_timing` defaults to true and maps to the native `-1 ms` solver duration; false passes the selected positive duration in milliseconds. Open/close colors and strengths, movement material values, edge fallbacks, and close `auto` side use their native defaults. A zero strength is declined by the native lifecycle. Ordinary manifest selection can override typed values.

## Build and stage

Install the tested WASI SDK Clang 19 toolchain, then set `WASI_SDK_PATH` to its installation root. For example:

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash build.sh /tmp/wasm-liquid-package
```

The script compiles the guest and shared solver, links a freestanding module with no start function, and generates the little-endian topology. It stages the manifest, WASM, indices, vertex shader, and two fragment shaders. The runtime admitted this module without granting WASI or host math imports; the solver math is linked into the module. The authoring sources are not runtime native plugins.

Build Hyprimate with its [optional WASM runtime](../../../docs/wasm-effects.md). Use the staged `effect.json` as an ordinary window package. For example, set `window.open.effect` and `window.move.effect` to its absolute path and use positive `effect_duration` values. For retimed opening set `effect_parameters = "{\"natural_timing\":false}"`; otherwise the guest selects the natural physical timing. Keep the native Liquid close selection if you need reliable recentered drains on stock Hyprland.

## Integration limitations

The candidate declares native blur-mask replay using the host rounded shape and its own deformed mesh. Stock Hyprland 0.57.0 does not expose the finalized snapshot paint extent, so an off-centre recentered close falls back unless all bilinear taps fit inside the authorized crop. On capable compositor headers the adapter can certify that extent only for the same monitor-sized snapshot, when the paint is inside the crop and no other plugin is loaded. Protected sources remain denied. See the [qualification report](../../../docs/unified-runtime.md#pre-paint-window-lifecycle-and-liquid). This remains an opt-in candidate, not a replacement for native Liquid: matched full-workload timing and broader visual qualification remain unmeasured.

Mapped blur uses the deformed package matte; Close selects the guarded
`native_unwarped` policy so Hyprland's original pre-blur rectangle is drawn
before the closing mesh, as with native Liquid.

## Manual package replay

With `BUILD_TESTING=ON` and `HYPRIMATE_ENABLE_WASM=ON`, build the manual EGL replay executable:

```sh
cmake --build build --target shader-liquid-package-replay
EGL_PLATFORM=surfaceless "$PWD/build/shader-liquid-package-replay" "$PWD/wasm-liquid-package/effect.json"
```

Pass the staged ordinary `effect.json` path as the sole positional argument. To require an actual GLES 3.0 context:

```sh
EGL_PLATFORM=surfaceless MESA_GLES_VERSION_OVERRIDE=3.0 LIBGL_ALWAYS_SOFTWARE=true \
  "$PWD/build/shader-liquid-package-replay" "$PWD/wasm-liquid-package/effect.json" --require-es30
```

The replay compares native and guest geometry, terminal ticks, asymmetric-source RGBA, and warped native blur-shape coverage for natural Open, retimed Open, an interrupted Open followed by Close, and translated Move. For that independent mask oracle it temporarily selects the `posed` Close policy; the production manifest still uses `native_unwarped`. Close uses a synthetic monitor-sized backing with a moving, off-centre subpixel presentation; it does not establish authorization for a real fadeout. Repeating a committed render or replaying a matte must neither re-upload state nor replay guest host calls. This target does not compile a WASI guest; stage the package separately as shown above.
