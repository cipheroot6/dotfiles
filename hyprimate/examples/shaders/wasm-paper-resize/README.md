# Paper Resize package

This ordinary worker v3 Resize package uses the native `PaperInteraction`
implementation, including its measured motion interval, bounded integration,
stall handling, edge loads, movement response, and exact settle boundary. It
accepts changing capture sizes throughout the gesture. Native Paper remains
selectable; selecting this package is optional.

The guest emits the native 25×25 grid, area-weighted normals, material and
conservative bounds. Rendering reuses the Paper Move material and index topology.
The two transient color/depth surfaces have fixed 1024×1024 backing so a change
of capture does not recreate the lifecycle instance. The shadow vertex and
material shaders use only the current padded subrectangle; presentation clips to
that subrectangle. No desktop image is sampled.

Each pose stages the 15,304-byte PIH1 v3 handoff: the displayed grid, uniform
Resize crease and a `PaperInteraction` solver snapshot. The package opts in to
presentation checkpoints (`"presentation_checkpoints": 8`): the guest keeps up
to eight snapshot/handoff pairs keyed by published serial, restores exactly the
one named by `rollback_serial`, and drops those older than `retain_from_serial`.
The host hands the selected displayed pose to a following Paper Move (which
continues bit-for-bit without a jump) or to the crumple Close. Selection is an
exact scene receipt on the patched private Hyprland host and best-effort
present pairing on stock Hyprland; see [the worker ABI](../../../docs/wasm-effects.md).
The handoff is bounded geometry and solver state, not a client image.

Because the worker runs asynchronously, a pose may have been projected for a
slightly older capture size. The host draws such a pose in its own projected
box, sampling the current window source, when it is at most three frames old
and shares the live resize anchor; otherwise it re-renders the last committed
pose. It never falls back to the native animation mid-gesture or shows a flat
sheet.

Supported inputs are finite body and capture boxes, each 1–16,384 logical pixels
in both dimensions with coordinates between -1,000,000 and +1,000,000. Every
box in a motion sample must meet the same limits. Unsupported input fails before
publishing a pose. Conservative Paper bounds beyond the 32-device-pixel padding
of the intermediate surfaces are clipped (`HYPRIMATE_WINDOW_CLIP_PRESENT`)
rather than failing the worker. This package does not provide Open/Close.
The compositor's other lifecycle, source, output and resource limits still apply.

The float parameters `stiffness`, `inertia`, `settle_damping`, `shading`,
`resize_fold_intensity`, `resize_curl_intensity`, `resize_crease_density`,
`flutter_air_resistance`, `flutter_intensity`, `flutter_frequency`,
`flutter_lift`, `flutter_torsion`, `glide_friction`, `glide_corner_lift`,
`glide_edge_curl`, and `glide_shadow_separation` have the corresponding native
Paper defaults and ranges. `move_style` is 0 for Flutter and 1 for Glide. These
are package parameters, not automatic reads of native settings; set them to
match the selected native configuration. Move controls matter for translated
resize samples as in native Paper.

## Build and replay

```sh
WASI_SDK_PATH=/path/to/wasi-sdk bash examples/shaders/wasm-paper-resize/build.sh /tmp/wasm-paper-resize-package
cmake --build build --target shader-paper-resize-package-replay
EGL_PLATFORM=surfaceless build/shader-paper-resize-package-replay /tmp/wasm-paper-resize-package/effect.json
```

To require actual Mesa GLES 3.0, additionally set
`MESA_GLES_VERSION_OVERRIDE=3.0 LIBGL_ALWAYS_SOFTWARE=true`, select the Mesa EGL
vendor as appropriate, and append `--require-es30`. The offscreen replay compares
native and package RGBA at the same observation/Project phase through held growth,
shrinkage, translation and release, using changing source dimensions and alpha
holes. The native reference models the worker's BEGIN initialization followed
by the first sampled ADVANCE, and each staged pose is compared at its own tick
and capture. It exercises default and custom settings, conservative bounds,
unsupported-geometry rejection and the exact completion boundary. The replay
passes on NVIDIA GLES 3.2 and actual Mesa GLES 3.0 with the same native and
package completion boundary in each parameter set. Move↔Resize continuation is
covered by `paper-open-package-replay`.

```sh
python tests/nested/window_resize_lifecycle_evidence.py /tmp/paper-resize-live --style paper \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --manifest /tmp/wasm-paper-resize-package/effect.json
```

The [private NVIDIA run](/var/tmp/hyprimate-paper-planet-live.hrOMPR/paper/observations.json)
predates the worker conversion: the synchronous package then made 92 owning
draws during anchored 440×300 → 520×356 → 440×300 resize, with deformed,
upright printed content and exact settle and erase. With the worker package,
Resize→Close passed live on stock and patched Hyprland with fade on and off
(`build/paper-brief-b-q3/witness-motion-final/`). These are compositor
lifecycle witnesses, not phase-matched live pixel parity.
