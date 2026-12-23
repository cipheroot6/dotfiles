# Construction lifecycle packages

These opt-in window-lifecycle packages use the native Construction simulations
and original premultiplied atlas. Native selectors and defaults remain unchanged.
`effect.json`, `effect-crew-carry.json`, `effect-resize.json` and
`effect-close.json` select individual events. Select `effect-unified.json` for
each event to retain one Construction guest across Open, Move, Resize and Close.
The `transport` integer is `0` for native Move/Resize opt-out, `1` for
`crew_carry` (default), `2` for `crane`, and `3` for `piece_by_piece`.
Crane and Piece by Piece Move opt in to the host-provided adjusted owner and
complete visible-output inventory, and use the same culling gates as native
MotionSite. Their Resize still uses the native intact stretch. Configure the
same transport and worker size on each event. Selecting a shader
does not change `window.movement.options.construction.variant`.

Open uses `ConstructionSite`; Move and Resize use `MotionSite`; Close uses
`CloseSite` and `RegionalClose`. Artwork and the print use the native ordered
packet and premultiplied material. The package requests native presentation on
an identity frame. Open snaps to its goal, then releases placement. The native
site declines a capture that excludes any part of the body.

Workspace shifts, changed scope, invalid timing and unsupported capture geometry
remain admission gates. Alternate Move variants require the authorized layout;
missing or invalid layout fails closed. Native `MotionSite` checks all visible
outputs in the workspace/floating-offset-adjusted coordinate frame.
Fresh Close supports fractional scales and clipped output sources when the
visible crop covers the faces required by the native close model. Retained
regional Close requires the immediately preceding projected pose to have been
promoted by the physical owner at the same body and capture; it reconstructs
the visible faces and departing workers, never guesses source pixels, and
declines an attached crane. A seated native-identity interval instead uses the
freshly authorized Close snapshot at the same body and capture. Unpromoted or
stale non-identity publications are not claimed as retained regional Close.

The manifests opt in to the generic mapped-blur adapter with
`window_lifecycle.mapped_blur: true` and `blur_source: "shape"`. It uses the
host's pre-paint rounded shape, not Construction artwork or backdrop pixels,
and renders color and matte as one transaction. The opt-in is limited to
synchronous, non-normalized lifecycle profiles. It does not enable posed Close
blur; native Close behavior remains unchanged. A failed pair returns both
native color and matte outputs. Exact scene acceptance is not available from
stock Hyprland's transformer callback, so generated color or a matte receipt
must not be described as proof that the scene accepted the pair.

The existing native rounded-matte comparisons cover package replay only; they
do not establish stock compositor admission or dynamic pre-paint property parity.

## Build and stage

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-construction/build.sh /tmp/wasm-construction-package
```

The script requires a host C++ compiler and libpng. It stages the manifests,
one WASI guest, and a premultiplied copy of the tracked atlas. The guest links
the tracked native simulations and imports the public lifecycle output layout.

## Native comparison

The offscreen replay compares seeded native and package poses, asymmetric RGBA
material and atlas, ordered artwork, bounds, lifecycle status and invalid
observations. It covers fresh and retained Close, carry, resize, native
Move/Resize opt-out, and alternate Move with authorized and rejected layouts.
Geometry and `shape` blur comparisons exercise shader replay; they do not prove
compositor admission or dynamic pre-blur property parity:

```sh
cmake --build build --target shader-construction-package-replay
EGL_PLATFORM=surfaceless build/shader-construction-package-replay /tmp/wasm-construction-package/effect-unified.json
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0 \
  build/shader-construction-package-replay /tmp/wasm-construction-package/effect-unified.json --require-es30
```

The current unified guest passed on NVIDIA GLES 3.2 and actual Mesa GLES
3.0, including the native `shape` matte comparisons. The
[private NVIDIA Hyprland 0.57.0 runs](/var/tmp/hyprimate-construction-live.7u4tGK)
showed owning shader Open, Move, Resize and Close draws with blur enabled for
all three transport modes, and exact final wallpaper erase. Reproduce with
`tests/nested/mapped_package_blur_evidence.py --transport MODE` and the
unified manifest. This verifies lifecycle ownership under blur configuration,
not dynamically changing pre-blur properties.

Earlier, the [private Open run](/var/tmp/hyprimate-final-live.sxxzml/construction/observations.json)
settled to the exact flat source, denied protected Open, and unloaded during
an active package draw without changing the resulting native image.
The [private Crew Carry run](/var/tmp/hyprimate-construction-carry-live.Azk6mv/evidence/observations.json)
showed separate moving crew pixels on both translation legs, kept the
asymmetric print aligned, and restored the exact client and wallpaper.
Reproduce these with `tests/nested/window_open_lifecycle_evidence.py --style construction`
and `tests/nested/construction_carry_evidence.py`, respectively.
The [installed Close run](/var/tmp/hyprimate-installed-construction-close.c6zKfk/evidence/observations.json)
selected `bundled:wasm-construction/effect-close` on the private output.
Fresh Close presented a moving fold, made one authorized crop copy, then
erased pixel-exactly; protected Close made no crop copy or package draw.
Use the Open harness with `--close` to reproduce. The
[private Resize run](/var/tmp/hyprimate-construction-resize.zZx2uu/live/observations.json)
witnessed supporting crew on both anchored resize legs, aligned print and
pixel-exact settle and erase. Reproduce with
`tests/nested/window_resize_lifecycle_evidence.py --style construction`.
These historical checks predate the unified guest and do not qualify its
blurred, alternate-transport or retained transitions. Persistent wallpaper
damage, detached debris, and independently timed output tails belong to the
shared continuation broker and are not represented by this window package.
