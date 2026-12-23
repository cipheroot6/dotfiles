# Smoke ordinary window package candidate

This is an ordinary v2 window-lifecycle package, not a native style switch. `simulation.cpp` compiles the repository's `Smoke.cpp` and `SmokeTransit.cpp` guest-side; the staging generator reads the native Smoke GLSL and embeds the exact native xorshift32 R8 volume-generation sequence. Native Smoke remains selected by style name until its package passes visual and timing qualification.

The package declares all seven native solver textures at first-owner extent: velocity `RG16F`, pressure `R16F`, dye `RGBA16F`, age `R16F` (each ping-ponged); divergence `R16F`, predicted dye `RGBA16F`, predicted age `R16F`; and a shared immutable repeating linear-filtered `R8` 32³ volume. It stages Velocity → Divergence → 22 Pressure iterations → Project → Advect MRT → Dye MRT, then Composite. Grid extent is computed from `smoke_domain(logical_capture_size, trail_length)` and latched by the lifecycle's `gpu_update.extent_parameters`; Prime writes the dimensions and skips the solver.

## Build and stage

Install a WASI SDK and run from the repository:

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-smoke/build.sh /tmp/wasm-smoke-package
```

The WASI SDK is only a compiler and library toolchain. The staged guest
does not import WASI or receive filesystem, clock, or device access.
The emitted `effect.json`, WASM, shaders, and noise volume are the
distributable package; consuming it requires neither the repository nor
Hyprland headers. Keep those files together when copying the package.

## Selection and tuning

Point `window.open.effect`, `window.close.effect`, `window.move.effect`,
and `window.resize.effect` to the staged `effect.json`. To retain the
guest and private fluid history across overlapping events, use the same
package in those slots. Set `effect_duration` separately, e.g. 1400 ms
for Open and 1600 ms for Close.

Use `effect_parameters` for the declared tunings. `cfg_turbulence`
controls movement; `cfg_transit_turbulence` can be set independently
on Open and Close. Set the transition `direction` to `-1` for the
native defaults (Inside on Open, Bottom preferred on Close), `0` for
Inside, or `1` through `4` for Top, Bottom, Left, Right preferences.
The host resolves edges against the authorized window and screen.
Close uses fixed placement. Open settles the host's own fade channel
only after an authorized Project. Source sampling uses
`hypr_sample_source`, never arbitrary GL or a synthetic capture.

## Qualification

Use the private native fixture with `--package /tmp/wasm-smoke-package/effect.json`
to capture the same Open, Move, Resize and interrupted Close requests
through the package. These comparisons are not phase-locked. See the
[qualification notes](../../../docs/unified-runtime.md#smoke-package-candidate)
for the current evidence and remaining gates.

Pass `--bottom-open-only` to the same private fixture to check smoke
entering from the bottom edge and exact handoff to a flat client. Run
once without `--package` for the native reference and once with it,
using distinct output directories.

For phase-matched Inside and Bottom Open, Move, Resize, replay, and Bottom Close:

```sh
cmake --build build --target smoke-package-replay
EGL_PLATFORM=surfaceless build/smoke-package-replay \
  --package /tmp/wasm-smoke-package/effect.json
```

Pass `--require-es30` when testing an actual OpenGL ES 3.0 context.
This test compares with native Smoke on the same driver.
