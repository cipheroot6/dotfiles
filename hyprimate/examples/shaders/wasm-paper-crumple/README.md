# Paper crumple Open/Close worker

This opt-in package runs the native `PaperCrumple` Open and Close solver,
including its packing code, `PaperTopology` and `PaperContact`, compiled for
WASI without threads, stop tokens, environment tuning, or changes to the native
physics. `PaperInteraction.cpp` supplies the shared sampling code linked by the
solver; this is not the interactive Paper Move/Resize effect. Native Paper
remains the default.
When a transparent Open is closed before its first visible pose, the host
revokes its worker and attempts a verified blank Close instead of creating
a fresh sheet. This requires the compositor's Close hooks and an eligible
public snapshot/fadeout; unavailable or rejected snapshot proof is not
claimed to provide a no-flash guarantee. An eligible visible Open continues in
the same guest instead of starting a flat sheet. Fresh Close starts flat.
An interrupted Move or Resize Close starts from the PIH1 v3 handoff of the
selected displayed Move/Resize pose (see below).

## Worker contract

The module exports `memory` and `simulate: () -> i32`. `simulate` reads one
`hyprimate_window_worker_v3.job`, returns a `POSE` or `COMPLETE` via
`hyprimate_window_worker_v3.result`, and stages position/normal/UV floats,
material floats and little-endian U16 triangle indices in that order. A POSE
also supplies capture-local conservative bounds. A nonzero return, trap,
exhausted fuel, or invalid receipt must retire the instance without publishing
partial output. Staged memory remains valid until the next invocation. BEGIN
sets up a fresh Open and returns an empty indexed pose. The next 56 ADVANCE
jobs each perform exactly one original packing tick and return that same
transparent pose. The host replaces the client raster with a transparent clear
until a nonempty pose is authorized and drawn. The following ADVANCE finalizes
packing and marks its receipt ready (`pose.progress = 1`) even if still
transparent; preparation receipts use `pose.progress = 0`. Later ADVANCE jobs integrate
and publish native surfaces until COMPLETE. During preparation, elapsed is
accumulated as `min(backlog + advance_s, 0.05)` and not integrated. Once active,
each job consumes at most the native 1/240-second publication slice and keeps
the rest. The host splits authorized display intervals into ordered slices and
retries unsent work under bounded backpressure. Unsubmitted integration time
is capped at 50 ms; elapsed time beyond the cap is dropped, counted by the live
profiler and reported by a rate-limited log, so overload stretches the effect.
If wall time exceeds four times the requested duration, the host ends the event
in its terminal state (restored client for Open, erased for Close) without a
worker fault. Traps and protocol errors still retire the worker. The host must
schedule preparation on authorized display ticks even without elapsed time; do
not invent elapsed or publish partially completed work. A preparation tick is a
bound on tick *count*, not on its cost.

The package opts in to presentation checkpoints (`"presentation_checkpoints": 8`,
see [the worker ABI](../../../docs/wasm-effects.md)). The guest keeps up to eight
solver checkpoints keyed by published serial and drops those older than the
host's `retain_from_serial`. On an interrupted Close the host selects the newest
confirmed draw no more than two frames older than the latest draw and passes it
as `rollback_serial`; the guest restores exactly that checkpoint before
reversing, or fails closed if it no longer holds it. It never restarts flat.

On the patched private Hyprland host, confirmation is an exact scene receipt.
On stock Hyprland it is best effort: each successful owner draw is paired with
the same monitor's next present. Capture, snapshot, read-only and workspace
passes and privacy-blocked draws are never confirmed; a monitor pass that is
also copied for screencopy or mirroring is presented and counts. Without a
selectable checkpoint the interrupted Close falls back natively.

The package declares 128,000,000 fuel per quantum. One invocation may resume
across at most 16 quanta and must finish within 750 ms; output is published
only when the guest returns, and Close cancels a pending invocation without
losing the last drawn checkpoint. Fuel or deadline exhaustion fails closed.
`wasm::ExecutionStatistics` provides additive `worker_fuel`, `entry_calls`,
`math_calls`, `inclusive_ns`, `host_ns` and transfer counters when a profile
pointer is supplied to the worker runtime.

The opt-in `paper-open-package-replay effect.json --close-fuel-diagnostic`
generates a flat 320×220 interaction handoff and advances a Low-quality,
1400 ms Close using seed `16395720442988922074`. The original guest exhausted
the 128M quantum at serial 319. With the fade-only solver policy, this case
completes at serial 337 and peaks at 93,949,268 fuel at serial 297. The
diagnostic requires no GL context and contains no captured client data.
Opaque Close and all of Open still use the original contact solver. During
Close's existing final fade, the WASI build budgets fewer thickness-contact
passes while retaining hard-core continuous collision detection. The native
solver and the point in the transition where opacity falls are unchanged.
Refitting the clearance tree across unchanged topology did not fix the
same serial-319 failure. The experimental refit was not adopted.
An experiment replacing integrated Close render patches with straight
triangles eliminated their clearance searches but moved the same trap
only to [serial 320](/var/tmp/hyprimate-paper-linear.DGRjGK/diagnostic.log).
The matching WASM symbol table identified the active stack as the
contact broadphase sweep inside `ContactSolver::resolve_impacts`, not
mesh reconstruction. The rendering change was not adopted.

The strict module imports `hyprimate_math_v1` for native host `sin`, `cos`,
`exp`, `expm1`, `pow`, `atan2` and two-argument `hypot`, avoiding differences
between native and WASI library implementations. Three-argument `hypot` is a
shared inline implementation compiled identically into native and guest code,
which removed most of the host-boundary calls. Math calls have a separate
budget of 131,072 per quantum (16× that per invocation) and trap on non-finite
arguments or results. See [the worker ABI](../../../docs/wasm-effects.md#window-worker-profile-v1).

## Interaction handoff

Paper Move (`wasm-paper-worker`) and Paper Resize (`wasm-paper-resize`) are
worker v3 packages that stage a fixed 15,304-byte `PIH1` version-3 record with
each pose. It contains a checksum, the displayed serial, integral capture
dimensions, thickness, opacity, shading, shadow, the uniform interaction-face
crease, 625 `x/y/z` little-endian `f64` samples on the canonical 25×25
interaction UV grid, and a versioned `PaperInteraction` solver snapshot. UVs
and faces are implicit; the record contains no client pixels or native
pointers. Restoring the snapshot continues the interaction solver bit-for-bit
as if uninterrupted, so Move and Resize hand off to each other without a jump
and Close starts from the displayed bent grid. Version 2 (15,080 bytes,
geometry only) still decodes. The consumer validates exact size, version,
checksum, source serial, finite bounded geometry, dimensions, material ranges
and snapshot ranges before use. The record reaching Close is the one the
presentation checkpoint selection chose; a valid payload alone does not prove
its pose reached the scene. Crumple consumes this sideband outside its render
packet.

## Geometry and material

Capture and body must be finite rectangles, 1–16,384 logical pixels per side, at
any positive output scale, with coordinates in [-1,000,000, 1,000,000]. Capture
size and parameters must remain fixed. Intermediate targets carry 64 device
pixels of padding per side; conservative bounds beyond that are clipped
(`HYPRIMATE_WINDOW_CLIP_PRESENT`) and counted by the profiler rather than
faulting. Native blur is not available. The packet reserves at most 1,006
physical faces, the native High topology bound (2·520 − 2 − 32). The shared
`CPaperRenderMesh` reconstructs twelve 32-byte vertices per face, with
crease-weighted normals and PN patch geometry. A sequential U16 index stream
preserves that exact triangle order: 12,072 vertices, 12,072 indices and a
96-byte material block total 410,544 bytes, below the 512 KiB worker packet.
If the surface exceeds capacity, it fails rather than decimating. UVs come from
the native material coordinates, not vertex IDs. Light bounds are fitted to the
reconstructed stream as in `CPaperMaterial`; the package reuses the existing
light-depth, desktop-shadow, sheet shade and presentation material.

## Qualification

The seeded native-versus-package replay passes Low, Medium and High quality for
seeds 1–10 on NVIDIA GLES 3.2 and actual Mesa GLES 3.0. Native and package
complete on the same serial: 202, or 243 for the High seeds that need the
native solver's final flattening phase. Low seed 41 Open and fresh/interaction
Close also pass at scales 0.75 and 1.5. The oracle validates packet structure
and compares rendered output rather than requiring pairwise-identical adaptive
triangulations. It also checks transparent preparation, readiness, bounded
backlog, exact flat completion, replay without another upload, and
fuel-exhaustion denial. Close checks retain packet validation, exact completion
and erasure, direct Open checkpoint reversal, Move→Close and Resize→Close
interaction traces, and malformed, truncated and wrong-serial PIH1 v3
rejection. Live witnesses on stock and patched Hyprland pass interrupted
Open→Close and Move→Close with fade on and off. Current results are recorded in
[the runtime report](../../../docs/unified-runtime.md).

Close raster parity is phase-aware: while native opacity is fully opaque, the
existing strict mean/local pixel oracle is unchanged. Once native opacity
starts fading, both images are composited over the same contrasting checker
before comparison. The silhouette uses alpha at half the native opacity. At
least 95% of covered pixels across both silhouettes must be within 5% of
the native fold's longest dimension of the other silhouette (minimum two
pixels). Their centroids may differ by at most the same 5% (minimum one
pixel), and the visible area may differ by at most 25%. These bounds allow
local fold edges to change without accepting a missing or displaced sheet.
The color check compares average RGB in 4×4 tiles fully inside both
silhouettes, or shared pixels for remnants smaller than a tile. The largest
channel error per tile must average at most 12/255; its 95th percentile
must be at most 48/255. This catches broad recoloring without requiring
individual crease highlights to land on the same pixels.

`paper-open-package-replay effect.json --close-visual-evidence <existing-dir>`
also writes native-left/candidate-right PPM pairs for each native-fade sample
and prints raw RGBA difference statistics. Those raw figures are diagnostic,
not a pass criterion; the same phase-aware visual oracle still gates the run.
In the paired Low/Medium fresh/bent captures on NVIDIA GLES 3.2 and Mesa GLES
3.0, visual inspection found the same recognizable printed folds, with small
silhouette/contact divergence only during the existing fade. The captured
results do not establish every seed, size, parameter, High quality, blurred
path, or loaded-machine cadence.

`paper-open-package-replay effect.json --concurrent-close` drives two Low-quality
interrupted Close instances in the same two-lane worker pool. Their synthetic
handoffs carry different serials, and different printed sources let the native
raster checks catch a cross-owner mix-up. The replay requires overlap, a
survivor draw after the first owner retires, exact erasure for both owners,
and post-retirement draw denial. The measured per-quantum fuel in the
matching reference runs peaked at 71,855,614 out of 128,000,000. The offscreen
test passed on NVIDIA GLES 3.2 and Mesa GLES 3.0; it does not prove a compositor
receipt or production cadence.

`paper-open-package-replay effect.json --best-effort-close` exercises the
same-instance Open-to-Close rollback offscreen with synthetic input and a
real WASM worker. It compares the reversal with the earlier drawn fold
while a different, newer pose is ready but undrawn, then checks motion and
erasure. It does not exercise the stock Hyprland transformer, fadeout
association, or physical presentation.

Earlier, `tests/nested/window_open_lifecycle_evidence.py --style paper` passed
on private NVIDIA Hyprland 0.57.0 with fade enabled and disabled: the printed sheet visibly
folded, the final client matched exactly, erasure was exact, and Close during
transparent preparation left only the wallpaper. Pop-in goal sizing and source
placement are covered by that witness. These checks do not establish every seed,
size, parameter, High quality, blurred path, or loaded-machine cadence.

Before the exact scene-acceptance gate, `tests/nested/paper_close_package_evidence.py`
also passed on private NVIDIA Hyprland 0.57.0 for fresh Close, visible-Open reversal, continuously active Move
and continuously active Resize, each with fade on and off. Lossless screencopy
frames showed the printed folded sheet without a flat intermediate for the
interrupted cases, followed by exact wallpaper erasure and no native fallback.
The witness checks Move/Resize during recorder warmup so Close interrupts an
active bent pose rather than an already settled flat sheet. Evidence is in
[the recorded run](/var/tmp/hyprimate-paper-close-v2-6/observations.json). This
is visual/lifecycle evidence at 60 Hz, not phase-matched live native parity.

The following native standalone measurements use seed 1, default
`PaperParams` except 600 ms duration and explicit quality, sampling the
finalized pose and every 1/240 s advance through completion. Point and face
columns are independent maxima; packet size is calculated from maximum faces
using `faces * 408 + 96` bytes. They are examples, not bounds on other seeds,
parameters, aspect ratios or High quality.

| Capture | Quality | Max points | Max faces | Max packet bytes |
|---|---:|---:|---:|---:|
| 320×240 | Low | 124 | 218 | 89,040 |
| 320×240 | Medium | 122 | 215 | 87,816 |
| 640×480 | Low | 124 | 218 | 89,040 |
| 640×480 | Medium | 122 | 215 | 87,816 |
| 960×540 | Low | 145 | 263 | 107,400 |
| 960×540 | Medium | 145 | 263 | 107,400 |
| 960×960 | Low | 157 | 286 | 116,784 |
| 960×960 | Medium | 158 | 282 | 115,152 |

`measure.cpp` reproduces the sampling method without a repository build:

```sh
c++ -std=c++23 -O2 -DNDEBUG -Isrc examples/shaders/wasm-paper-crumple/measure.cpp \
  src/window/paper/{PaperCrumple,PaperTopology,PaperContact,PaperInteraction}.cpp \
  -o /tmp/paper-crumple-measure
env -i /tmp/paper-crumple-measure
```

The clean environment prevents native tuning environment variables from
altering the result.

## Settings

Package parameters do not automatically read native configuration. Set them to
the effective native values for the selected transition. Defaults and ranges
mirror native Open/Close:
`crumpliness` 0.6, `shading` 0.7, `variation` 0.5, `fold_density` 0.55,
`paper_stiffness` 0.72, `crumple_size` 0.18 (0.1–0.45),
`rotation_intensity` 0.22, `unfold_tension` 0.62, `settling` 0.45,
`crease_persistence` 0.62, and shared `inertia` 0.45. Unless specified,
ranges are 0–1. `duration_ms` defaults to 600 and this package accepts
1–60,000 ms; zero-duration native Open/Close declines rather than starting.
`crumple_origin` is 0 center, 1 random, 2 cursor, 3 left, 4 right, 5 top,
6 bottom. Cursor uses the event pointer clamped to capture or the center if
absent. `force_direction` is 0 inward, 1 directional, 2 rotational.
`simulation_quality` is explicitly 1 Low (default), 2 Medium, or 3 High.
Native Adaptive also depends on concurrent worker load and is intentionally
not offered or claimed equivalent. Values are fixed within each transition.
A same-instance Open-to-Close continuation deliberately replaces the Open bank
with the Close bank; other parameter changes are rejected for that worker. The
event seed is supplied by the host.

## Build

```sh
WASI_SDK_PATH=/tmp/wasi bash examples/shaders/wasm-paper-crumple/build.sh /tmp/wasm-paper-crumple-package
```

The builder stages shaders and a freestanding module outside the source tree.
To install, stage it as `wasm-paper-crumple` inside a directory passed as
`HYPRIMATE_STAGED_SHADER_DIR` when configuring a Wasmtime-enabled build; select
`bundled:wasm-paper-crumple` explicitly as the window Open and/or Close effect.
The package does not change native defaults or transfer package solver state
into a native Close fallback.
