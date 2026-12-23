# Swarm Open, Close and Move ordinary-package candidate

This is an Open, fixed-placement Close and translated-Move qualification candidate, not a full replacement claim for native Swarm. It uses the committed `Swarm` model and `SwarmGeometry::fill`, the native spider sheet/measurement rules, a finite F32 per-mesh prefix, public edge-set/acquisition data, and the ordered GLES mask/cut/field/filter/creature/source/piece stages. Default tunings match `SwarmParams` (250 agents, 1400 px/s, 0.6 s stagger, and 0.5 for cohesion, separation, responsiveness, settling, wander, and variation). The manifest includes `lone_window_sides` in Top, Bottom, Left, Right bit order. It declares `events: ["open", "close", "move"]` and `window_lifecycle.motion_trigger: "translation"`, so Move starts only on a translated, same-size mapped window. The ordinary build rejects scales other than 1.

## Reproducible build and staging

With a WASI SDK, C++23 host compiler, Cairo, libpng, and `pkg-config` available:

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-swarm/build.sh \
  [output-directory] [path/to/native-four-column-two-row-creature.png]
```

The default sprite is `src/window/swarm/sprites/spider.png`; pass an explicit sheet to substitute it. The command generates the premultiplied eight-frame atlas and measured frame table in a temporary build directory, compiles `Swarm.cpp` and `SwarmStep.cpp` to `simulation.wasm`, and stages only `effect.json`, shaders, `simulation.wasm`, and `atlas.png` in the output directory. The build defines libc++'s verbose-abort customization to trap instead of using diagnostics. Inspect the resulting module imports before loading; any WASI I/O import is unsupported and must be reported rather than accepted.

## Qualification boundary

The host exposes the authorized Open and Close edge masks and lifecycle acquisition/event facts. Close starts from native seeded formation or retains an active Open or Move when the same package instance is retained. Retained Close requires the final capture, body and screen to match the last supported solver placement exactly. As in native Swarm, a later rest-only change without a motion sample does not relayout the solver. A pre-drive entry motion is applied to the solver; if it ends away from the driven placement, a subsequent goal-ending sample must restore that placement before retained Close. Independent later motion away from that placement or a resize sample also invalidates the handoff. The ordinary Open, Move and Close paths require an exactly device-aligned capture origin and extent at a finite positive scale; a changed scale or screen is rejected. Resize and other event handoffs are not implemented. Move remains qualified only for translation (below).

A remaining source-interface boundary prevents claiming universal pixel parity. Native Swarm uses the current paint box in device coordinates, rounds each layer edge outward, and samples that rectangle relative to the physical image origin and size. The ordinary shader helper instead exposes the authorized `draw.source` viewport and returns transparent black outside its normalized domain. For an unaligned paint box, parity would require the host to attest the exact device-space paint box, outward crop and image origin, and positively authorize every extra edge texel (including in a retained Close snapshot); the current lifecycle observation does not provide that proof. The package therefore rejects unaligned origins or extents rather than guessing or bypassing `hypr_sample_source`. Workspace/floating offsets and output transforms are also not established by guest arithmetic. This candidate is scoped to an independently authenticated device-aligned acquisition with those offsets absent, not arbitrary fractional-edge or mixed-output placement.

Capture-affine layer storage uses scale `[2,1]` and padding `[2,1]`; its active dimensions remain exactly `2 * rounded_capture_width + 2` by `rounded_capture_height`. The one extra backing row is reserved capacity only: vertex and filter shaders map/read the native active height and explicitly clear the inactive row. The standing analytic field is `[1,1]` without padding. This mapping preserves the geometry's active pixel coordinates instead of stretching them to rounded backing dimensions.

## Reproduce the nested open comparison

From the repository root, with Hyprimate built with WASM and a private
render node available:

```sh
python tests/nested/swarm_open_evidence.py /tmp/swarm-open-evidence \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package /tmp/wasm-swarm-package/effect.json
```

The harness captures a flat client, native Swarm and this package with
the same image and integral 440×300 geometry at scale 1. It requires
owning draws, off-source creature pixels during assembly, no fallback,
and an exact flat endpoint. The opening seeds are intentionally not
matched; intermediate frames and load times are qualification evidence,
not timing or pixel-equivalence claims.

On private RTX 5070 Ti GLES 3.2, the [paired frames and receipts](/var/tmp/hyprimate-swarm-integral.x6IF7A/final-top-first/)
recorded 79 native and 85 package owning draws with zero denials. Both
settled endpoints matched the flat client exactly. The [comparison](/var/tmp/hyprimate-paper-worker-print.YcUlAT/final-top-first/latest-comparison.png)
shows visible assembly in both routes, but seed differences preclude a
matched intermediate image comparison. Complete workload timing, actual
GLES 3.0 nested presentation of Swarm, and fractional/workspace placement
are not qualified.

## Compare seed-matched pose publication

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-swarm/build.sh \
  /tmp/wasm-swarm-package '' /tmp/swarm-frame-metadata.json
cmake --build build --target shader-swarm-package-replay
EGL_PLATFORM=surfaceless build/shader-swarm-package-replay \
  /tmp/wasm-swarm-package/effect.json /tmp/swarm-frame-metadata.json
```

The optional third staging argument exports the measured atlas geometry
outside the package. The oracle gives both solvers the same seed,
1/64-second input sequence, and effective F32 parameter values (including
the ABI's rounding of `stagger`). It verifies every published receipt and
active mesh prefix, then checks that capture and repeated owner draw do
not upload again. Both [NVIDIA GLES 3.2](/var/tmp/hyprimate-swarm-integral.x6IF7A/replay-nvidia.txt)
and [actual Mesa GLES 3.0](/var/tmp/hyprimate-swarm-integral.x6IF7A/replay-mesa.txt)
produced 95 poses, completed at 1.5 s, and matched the native bounds within
1.5e-10 device pixels.

The replay also exercises fresh Close and same-instance Open-to-Close and
Move-to-Close, using the same seeds and native solver, a distinct Close parameter
bank, and a restricted top/left edge mask. It compares every published mesh,
bounds and receipt, including the zero-delta entry, the exact completion tick,
receipt invalidation and repeated owner/replay draws. The Open prelude includes
goal-ending motion samples and a rest-only change. Entry and intermediate RGBA frames
are compared with the independent native raster. The stock replay exercises scales 1
and 1.25 with the same package, including fresh and retained Close and both 56- and
64-tick Open interruptions at 1.25. Nonaligned scaled edges, scale changes, resizes,
edge-less, independently moved Open and incompatible retained captures are also exercised. The historical nine scale-1 Close raster
comparisons passed on NVIDIA GLES 3.2 (maximum two channel levels) and actual Mesa GLES 3.0
(maximum one).

The current package passed all 21 sampled device-aligned **scale 1.25**
raster comparisons, including the 64-tick Open interruption and a late
Close sample fully transparent on both routes. The worst channel
difference was [4/255 on NVIDIA GLES 3.2](/var/tmp/hyprimate-swarm-aligned-pkg.PJajxD/nvidia.log)
and [2/255 on actual Mesa GLES 3.0](/var/tmp/hyprimate-swarm-aligned-pkg.PJajxD/mesa.log).
The long case still reports deviations above `2e-4` on some mesh and
bounds samples. The replay checks actual render output, exact staged to
committed bounds, stream shape, and lifecycle independently of those
numerical deviations. Other cases retain their original mesh checks.
Instrumented solver state at the Close entry already differs in double precision
([receipt](/var/tmp/hyprimate-swarm-scaled.dAuaXW/entry-diagnostic2.txt)); by tick 131
agent headings and positions differ before mesh packing or texture sampling
([receipt](/var/tmp/hyprimate-swarm-scaled.dAuaXW/agent-diagnostic2.txt)).
These offscreen results do not establish non-aligned cropping.
The same ordinary package also passed private NVIDIA Hyprland at
[scale 1](/var/tmp/hyprimate-repair-live.mwYQas/swarm-1/observations.json)
and [aligned scale 1.25](/var/tmp/hyprimate-repair-live.mwYQas/swarm-1.25/observations.json).
Fresh Close and Close retained from Open or Move each produced 85
shader draws per scale, with exact wallpaper restoration and no
fallback. The protected controls produced no shader draws or source
acquisition. The fractional fixture aligns the full window capture
including Hyprland's two-pixel padding, not just the client body.

The [frozen trace](/var/tmp/hyprimate-swarm-scaled.dAuaXW/step-trace-full.txt)
records native and guest state for all agents at each published tick 62–131.
At tick 72 agent 6's vertical velocity first differs by more than `1e-6`;
no agent flags, hash buckets, or pairwise proximity classifications differed at
published samples. Each sample contains multiple internal solver steps, so this
does not exclude an internal branch difference.

The same replay compares actual package RGBA with an independent
offscreen reference built from the original `spider.png` and native mesh,
blend, and field rules. Three Open and five Move frames use the same
published poses and an asymmetric premultiplied source with transparent
and translucent pixels. The 440×300 output comparison passed with
maximum error [5/255 on NVIDIA GLES 3.2](/var/tmp/hyprimate-swarm-parity.YcNtTv/nvidia.txt)
and [1/255 on Mesa GLES 3.0](/var/tmp/hyprimate-swarm-parity.YcNtTv/gles30.txt).
Multiplying by the backing scale ratio avoids rounding the normalized
coordinate on the unpadded axis; the prior expression exceeded the
5/255 bound on NVIDIA Move tick 80. This comparison does not invoke
the compositor's native renderer or cover the area outside the fixture.

On the Mesa EGL vendor, repeat with `MESA_GLES_VERSION_OVERRIDE=3.0`,
`LIBGL_ALWAYS_SOFTWARE=true`, and `--require-es30` as the final argument
to assert that the context really is GLES 3.0.

## Move: seed-matched replay and live handoff

The same replay target also runs a Move case. Native and package get one acquisition seed, a
40-tick held translation with a motion sample each tick, then release and natural regrouping.
Every published tick compares the Draw/Complete status, the padded bounds and all six mesh
uploads. On NVIDIA GLES 3.2 and actual Mesa GLES 3.0 it projected 139 poses and completed on
tick 140 with a worst bounds difference of 1.1e-13 px. The case fails at tick 1 if the native
model's held flag is changed for the first six ticks, so it does detect divergence.

```sh
python tests/nested/swarm_move_evidence.py /tmp/swarm-move \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --manifest /tmp/wasm-swarm-package/effect.json
```

The live check drives a real held pointer on a private output: drag out, hold, reverse and
release. It requires Swarm pixels outside the window while held and reversed, owning package
draws only (178 native, 179 package, no fallback), the expected final geometry, no change after
release, and a settled frame that equals the exact flat client. Live seeds and phases are not
matched, so intermediate frames are ownership evidence, not pixel or timing equivalence.
After the coordinate correction, private NVIDIA
[Open](/var/tmp/hyprimate-swarm-parity.YcNtTv/live-open/observations.json)
and [Move](/var/tmp/hyprimate-swarm-parity.YcNtTv/live-move/observations.json)
passed again. The private nested Mesa lane failed EGL display
initialization before plugin load; GLES 3.0 parity is offscreen only.
Resize, unaligned placement, workspace motion and arbitrary scaled presentation are not qualified.

## Close: live retained-source handoff

```sh
python tests/nested/swarm_close_evidence.py /tmp/swarm-close \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package /tmp/wasm-swarm-package/effect.json
```

The [private RTX 5070 Ti run](/var/tmp/hyprimate-final-live.sxxzml/swarm/observations.json)
exercised fresh Close, interrupted Open, and interrupted Move. Each package
sequence drew 85 owning Close frames, including dispersal outside the removed
window, and erased exactly to the settled wallpaper with no substitution.
The protected-window control had no retained-source copy or shader Close draw.
This is an integral unblurred single-output witness, not proof of arbitrary
fadeout capture or protection changes after acquisition. The aligned scale 1.25
witness above covers the same Close routes on a private NVIDIA output.
