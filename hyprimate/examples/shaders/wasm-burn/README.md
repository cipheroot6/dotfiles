# Burn window material and diagnostic ground continuation

This opt-in WASM lifecycle package renders the window-local native Burn material.
The native renderer remains selectable and is the reference. It uses the shared
`BurnSimulation` and native material, including the close sheet grid, curled
flakes, particles, depth testing, and premultiplied client texture. Open settles
the host fade only after an accepted mapped projection; Close runs until both the
sheet and debris have disappeared. At that point it completes rather than
presenting the original flat window.

Open, Move and Resize opt into the generic adapter's synchronous Shape-source
mapped blur path. The adapter prepares the native Shape coverage, private color
and matte as one transaction; mapped admission rejects workers, normalized
profiles and non-Shape blur sources. The matte represents surviving material
coverage independently of client alpha and excludes source-free rim, soot and
diagnostic ground/visual emissions. Move and Resize do not start a Burn
open/close animation; native Burn state continues according to its existing
movement behavior.

Close keeps its existing native-unwarped blur behavior and requires the host's
authorized fixed, unblurred source crop; blurred, recentered and other
unavailable producer/crop modes fail closed. Only stationary integral captures
at scale 1 are supported for lifecycle Open and Close. A retained Open-to-Close
transition is accepted only when its latest positive Open history was committed,
and capture, screen and placement remain unchanged; other retained transitions
are rejected. If native Close bounds are entirely offscreen, a transparent
one-pixel pose keeps the solver running until its real terminal state.

Build with `WASI_SDK_PATH=/path/to/wasi-sdk ./examples/shaders/wasm-burn/build.sh
/path/to/staging/wasm-burn`. Select the staged `effect.json` for window events
using the ordinary shader package configuration. Shared options
match native Burn; `consume` is 0 for curl (the default) or 1 for consume, and
`debris_direction` is 0 natural, 1 fall, 2 rise or 3 wind. Duration comes from
the selected window animation duration.
The source shader is staged directly from the native material, so rebuild after
changing that material. No generated WASM or generated fragment is checked in.

The diagnostic continuation consumes host-approved bounded value records in
order and uses the native `CBurnGround` grid and movement solver. Its Store is
output-scoped, so random consumption is isolated per output; native's single
global inter-output random stream is intentionally not reproduced by passing
hidden or protected events across output boundaries. Native defaults and
renderers remain unchanged. Source-free field pixels are an oracle, not a
wallpaper substitute or permission to sample a framebuffer.

The required generic post-wallpaper lease must be issued only at the actual
post-background-roots/fadeouts, pre-Bottom stage for an authorized normal
submission. It binds output incarnation, submission/exclusion epoch, physical
target/color attachment, GLES context/owner, source protection and destination
eligibility; it provides an output-local physical crop, logical-to-crop UV
origin and two basis vectors (including output transform and scale), color
format/orientation, valid bounds and filter-tap padding. The crop covers the
draw footprint, warp/fold taps and all paper-flake birth-sample positions,
including bilinear taps. Its damage provenance must cover every background root
and fadeout used, including animated sources, and stale backing must be refreshed
before use. The host revalidates source and destination at synchronous use;
the guest may neither retain nor export the borrowed image or its handles.
Missing identity, protection, repair/fence or source coverage denies the lease.
This is separate from source-free rendering and is not `currentFB`, an original
wallpaper file, or an unrestricted whole-screen capture.

The host must route the union of approved old/new capture sweeps to all eligible
destination outputs, map each destination to its own authorized scope, preserve
a stable owner across Move/Resize, and deliver initial/terminal retained Close
and Open events after validation. Hidden scopes need independent clocks and
may not leak records across trust partitions. Revoke/lock/export, output changes
and terminal healing require old-footprint repair through accepted clean
composition; a private field draw does not certify that repair.
`burn-ground-routed-tests` exercises routed native state without a compositor.
`shader-burn-ground-package-replay` matched RGBA8 field channels, opening
order and debris against the native solver on NVIDIA GLES 3.2 and actual
Mesa GLES 3.0. It includes diagonal Move and Resize across two separately
seeded output Stores, interruption, and terminal healing. The diagnostic
atlas checks ordered opening and debris values; it does not render their
native material or prove sampled parity. The linked guest was 157,295 bytes,
below the 512 KiB module limit.
`burn-material-tests` separately exercises the native ground shader and flake
material with synthetic private textures, including opening over scorch,
surviving print and flake birth UVs. It does not test an authorized compositor
lease or package material parity.


For same-driver qualification, build `shader-burn-package-replay` with WASM
support enabled and run it against the staged `effect.json`, once on the target
GLES driver and once with an actual Mesa GLES 3.0 context, for example:

```
EGL_PLATFORM=surfaceless ./build/shader-burn-package-replay /path/to/staging/wasm-burn/effect.json
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0 ./build/shader-burn-package-replay /path/to/staging/wasm-burn/effect.json --require-es30
```

The replay compares phase-matched private RGBA output to `CBurnMaterial` using an
asymmetric translucent client. A larger high-density fixture exercises aged
flakes, subdivided curl fragments and post-sheet debris for consume and curl in
every direction; the default-density small crop cannot emit flakes. It also covers
native state bounds, retained positive-history Open-to-Close, uncommitted and
zero-history rejection, fixed-placement rejection, offscreen
completion and exact terminal transparency. It also checks committed replay
does not run the guest or upload again. The current generation passed 140 Open
and 928 Close frames per context on hardware GLES 3.2 and Mesa GLES 3.0.

The harness defaults to the active compositor's render device; pass --render-node
only to select a device explicitly for headless or CI runs.
```sh
python tests/nested/window_open_lifecycle_evidence.py /tmp/burn-local-live \
  --plugin build/hyprimate.so --style burn --close --manifest /path/to/staging/wasm-burn/effect.json
```

The [private hardware-backed Close run](/var/tmp/hyprimate-burn-construction-final.r5cnrR/burn-close/observations.json)
verified isolated crops, fresh curl and consume, and an interrupted package
Open. The three owning closes erased exactly to the background; the protected
control had zero package draws and no source copy. These are lifecycle
witnesses, not phase-matched screenshots or proof of detached ground parity.
