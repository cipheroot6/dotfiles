# Paper movement worker package

This fixed-size mapped Move package uses the shared native `PaperInteraction` model for Flutter and Glide without changing its solver, units, or timing equations. The guest initializes the native 25×25 grid on `BEGIN`, then passes each ordered ADVANCE's unchanged `sample_s`, body/capture geometry, stall flag, and integration interval into `PaperInteraction::advance`. The first authorized motion sample is delivered once as the first ADVANCE. The package rejects capture-size changes.

The worker publishes 625 interleaved `f32` positions and area-weighted
normals (15,000 bytes), a 96-byte material block, and conservative
Paper bounds. The immutable 3,456-index topology uses native face
order. Rendering consists of a light-depth pass, a maximum-blended
desktop shadow, a depth-tested printed sheet with shadow reception,
and final composition. All intermediate images and depth attachments
are private; the only borrowed image is the authorized window source.
The light-depth pass packs depth to RGBA8 for sampling on both GLES
contexts. `shading` is an optional float parameter in `[0,1]`.

Worker v3 also stages the 15,304-byte PIH1 v3 handoff with each pose: the
displayed grid, uniform interaction crease and a `PaperInteraction` solver
snapshot. The package opts in to presentation checkpoints
(`"presentation_checkpoints": 8`); the guest keeps up to eight snapshot/handoff
pairs keyed by published serial, restores exactly the one named by
`rollback_serial`, and drops those older than `retain_from_serial`. The host
hands the selected displayed pose to a following Paper Resize, which continues
bit-for-bit without a jump, or to `wasm-paper-crumple` for Close. Selection is
an exact scene receipt on the patched private Hyprland host and best-effort
present pairing on stock Hyprland. A fresh Move with no predecessor starts
normally. The sideband is bounded separately from the render packet and
contains no client pixels.

`move_style` selects Flutter (`0`, the default) or Glide (`1`). Glide
accepts `glide_friction` (default `0.6`), `glide_corner_lift` (`0.25`),
`glide_edge_curl` (`0.3`), and `glide_shadow_separation` (`0.2`), each
in `[0,1]`. These defaults match native Paper's Glide configuration.
For example, set the Move effect parameters to
`{"move_style":1,"glide_friction":0.4,"glide_shadow_separation":0.8}`.
These are package parameters, not automatic reads of native Paper settings.
Parameters are fixed for the lifetime of a worker. Other movement and
material settings use native defaults.

This candidate accepts integral scale-1 geometry whose padded
width and height are at most 1,024 pixels, not every native Paper
window. It does not implement opening, closing, or native blur.
Glide's native shadow separation is applied by the shared model to the
surface's desktop shadow strength; opacity, thickness, shading, geometry
normals, and shadow strength are carried into the same material block used
for Flutter rather than replaced with Flutter-specific values.

## Build and stage

With the WASI SDK installed, set `WASI_SDK_PATH` to its root and choose an output directory outside this source tree:

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-paper-worker/build.sh /tmp/wasm-paper-worker-package
```

The script compiles the guest and the tracked `src/window/paper/PaperInteraction.cpp`, links a freestanding module, emits the immutable little-endian index stream, and stages only runtime package assets. No generated binary or documentation is written into the source tree by default. The worker ABI header is shared from `../hyprimate_window_worker_v3.h`; this package does not define another ABI header. The runtime must validate the module against the strict worker import allowlist and reject WASI imports; `--fatal-warnings` does not replace that runtime check.

## Deterministic numerical fixture

[`trace.json`](trace.json) describes the fixed-size move, reversal and release
chosen for the [deterministic native-versus-guest runner](../../../src/wasm/tests/PaperWorkerComparison.cpp).
The BEGIN pose initializes the grid without integrating; every ADVANCE
uses the original motion sample and takes one explicit integration step.
With the WASM-enabled Hyprimate build and staged package:

```sh
cmake --build build --target shader-paper-worker-comparison
build/shader-paper-worker-comparison /tmp/wasm-paper-worker-package/simulation.wasm
```

The runner compares BEGIN and every phase-matched ADVANCE, including the
exact completion boundary, for default Flutter, default Glide, individual
Glide tuning changes, and a combined Glide override. It checks the seed
mesh is restored exactly at settle, as well as positions, normals,
material and conservative bounds while active.

## Matched native material replay

```sh
cmake --build build --target shader-paper-package-material-replay
EGL_PLATFORM=surfaceless build/shader-paper-package-material-replay \
  /tmp/wasm-paper-worker-package/effect.json /tmp/paper-material-pairs
```

For actual Mesa GLES 3.0, select the Mesa EGL vendor, set
`MESA_GLES_VERSION_OVERRIDE=3.0 LIBGL_ALWAYS_SOFTWARE=true`, and pass
`--require-es30`. Use a new output directory for each run.

The replay compares the native material and package against the same
worker receipt and a printed source with alpha holes. It runs default
Flutter, default Glide, and a translated Glide trace with all four tunings
overridden, comparing travel, reversal, and release. BEGIN and the first
ADVANCE share a host frame tick, so the replay skips that ambiguous receipt;
the numerical runner compares BEGIN separately. The replay checks the exact
settled native mesh and release of the committed worker pose. A separate
two-panel geometry control exercises self-shadow in both renderers.

## Private compositor witness

```sh
python tests/nested/paper_worker_evidence.py /tmp/paper-worker-evidence \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --manifest /tmp/wasm-paper-worker-package/effect.json
# To exercise native/package Glide instead of Flutter, add --move-style glide.
```

The harness checks the printed client, including the orientation of
an asymmetric green fiducial, after outward movement and reversal.
It records owning-draw receipts and checks the exact settled image
against the flat native client. Default Glide passed on a private NVIDIA
output: 81 package draws, at least 1,059 pixels of visible deformation
on each leg, and a pixel-exact handoff. This live check is not the
phase-matched material comparison above. Native Paper remains selectable
by name.
