# Bubble lifecycle candidate

This is an **unqualified development candidate**, not the default Bubble renderer.
It uses one window-lifecycle v1 store for Open, translated Move, and fixed retained
Close. The guest compiles the native CPU Bubble model and projects bounded float
packets for the native membrane, curl, particle, and microbubble materials. The
build derives the shaders and the RGBA16F film table from the native sources.
The `movement_shape` values are 0 (pillow), 1 (ellipse), and 2 (circle).

The shared foam model resolves exactly coincident contacts on a deterministic
axis, retires neck remnants relative to their receiver's size, and disconnects
donors before a recipient slot is reused. These rules apply to native Bubble
as well as the guest; coalescence does not replenish a draining film's air.
The membrane material rejects ill-conditioned inverse-deformation points outside
a conservative forward envelope; the package includes that envelope in damage
bounds, including the physical antialiasing margin.

The output is **window-local only**. It has no access to the already-rendered
lower scene and does not approximate it with a wallpaper, full-screen image, or
client texture. The native material's no-underlay branch is selected. In
particular, the rounded moving window's transmission does not match a native
window refracting other lower windows. `screen-oracle.wasm` is an independent,
source-free numerical probe; it has no package manifest and cannot produce
compositor output. Detached wakes and beads are **not enabled in production**.

## Building and private replay

With a WASI SDK and the project's WASM development dependencies installed:

```sh
WASI_SDK_PATH=/path/to/wasi-sdk TMPDIR=/var/tmp/hyprimate-compiler-tmp \
  examples/shaders/wasm-bubble/build.sh /var/tmp/bubble-package
cmake --build /path/to/build --target shader-bubble-lifecycle-replay shader-bubble-screen-replay
EGL_PLATFORM=surfaceless /path/to/build/shader-bubble-lifecycle-replay /var/tmp/bubble-package/effect.json
/path/to/build/shader-bubble-screen-replay /var/tmp/bubble-package/screen-oracle.wasm
```

For actual NVIDIA GLES 3.2, select the NVIDIA EGL vendor and append
`--require-nvidia`. For actual Mesa GLES 3.0, select the Mesa EGL vendor and
run with `LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0` and append
`--require-es30`. Both checks verify and print the real renderer and GL version;
a requested override alone is not evidence of the actual context.
`tests/nested/bubble_package_evidence.py` is a separate private compositor
witness. It checks exact window handoff/erase and rejects profiled native fallback,
with the same explicit no-underlay and no-detached-output scope. It is not an
export, mirror, lock, or protection witness.
The [private NVIDIA Hyprland 0.57.0 run](/var/tmp/hyprimate-live-replay.ULdtvV/bubble/observations.json)
matched the flat Open handoff and exact background erase after interrupted
Move-to-Close and Open-to-Close, without native fallback.
The [locked Hyprland 0.57.2 run](/var/tmp/hyprimate-pinned-g6cVKJ/bubble-nvidia-complete/observations.json)
also passed without fallback, recording 67 shader Open, 49 Move, 84
Move-to-Close and 40 Open-to-Close frames with the same exact handoff/erase
checks. Stock 0.57.2 does not expose either the continuation fence or the
snapshot-paint interface; this is window-local evidence only.

`shader-bubble-fuel-probe` runs the private `fuel-probe.wasm` in a worker with
128 million fuel. Its `sample_s` requests diagnostic work, not a production
advance: the worker's normal `advance_s` remains limited to 50 ms. On the
current model with default formation knobs, one 250 ms Open catch-up including
setup used 49,310,989 fuel at count 140 and 54,477,273 at count 160. With count
160 and maximum formation knobs it used 91,496,546 fuel; the previous
unfiltered contact loop exhausted 128 million for that case. The candidate
declares the generic 128 million fuel-per-quantum capability. These private
measurements do not by themselves qualify the candidate.
To measure it after building, run:

```sh
cmake --build /path/to/build --target shader-bubble-fuel-probe
/path/to/build/shader-bubble-fuel-probe /var/tmp/bubble-package/fuel-probe.wasm
```

The private screen probe consumes actual continuation records, record metadata,
and progress/terminal notices instead of encoding a record in float parameters.
It is deliberately limited to one producer and one transition: it rejects mixed
producer tokens and duration changes. Record duration converts the broker's
normalized progress to the native impact clock's seconds. It publishes the
bounded float view and an empty diagnostic frame result, not drawable geometry.
The shared store accepts up to 16 trail points, 16 releases and 8 impacts,
validates them before mutation, and rejects duplicate revisions or capacity
exhaustion. It uses `BubbleWake` and the native bead clock and aging equations.
The [typed replay](/var/tmp/hyprimate-bubble-typed.YETB68/screen.log)
compares native and WASM numerical output; it is not a GLES or compositor
receipt. The window-only package does not stage rupture impacts or wakes.
A production producer needs bounded records with per-sample origins and
an accepted-owner acknowledgement to retire them without loss or
duplication. The window-only guest continues discarding emissions it
does not publish.

## Production prerequisites

A host continuation broker must own event arbitration, copy bounded typed
producer records only after an accepted owner publication, stamp the owner,
incarnation, output and physical transition progress, and enforce one ingress
and one screen advance per authorized revision. It must offer ordered
under-owner and post-windows placements, output-local lifetime and clipped
old/new-footprint damage, scanout inhibition through repair, and first-consumer
revocation/erase for lock, export, mirror, context/output changes and failures.
Normal producer cancellation must remove pending beads without undoing already
landed beads. The native global wake soft limit and global creation serial also
need an explicit cross-output policy; a per-output store with a hard bound is
not automatically equivalent.

Separately, true native refraction needs a protected, frame- and target-bound,
cropped **lower-scene** lease at the owner's z position, with output transform,
filtering, lifetime and protected-contributor rules. A broker alone does not
supply this capability. Live routing additionally needs native-equivalent raw
translation arbitration during simultaneous resize and the policy-gated
workspace-movement fact used for carry. The profile's F32 duration and 60-second
selection limit do not cover the native duration domain. A single prepared
package generation is needed across Open, Move and Close to preserve interrupted
state; switching packages or falling back to native cannot preserve that state.
The existing worker cannot replace this store without losing continuity: it
does not yet provide one generation accepting ordered Open, Move and Close, or
resumable bounded quanta for the native 250 ms catch-up with retained ordered
inputs and atomic owner publication from the last drawn checkpoint. Those are
generic worker and arbitration capabilities, not a Bubble-specific host solver.
Do not replace the native default until those independent gates and the driver,
fuel, bounds, replay, retained-close and first-consumer evidence are complete.
