# Continuation witness fixture

This is a synthetic, public, test-only ordinary package, not a production
activation or an authorization bypass. Stock and otherwise unqualified hosts
must continue to deny continuation presentation. Do not run it on a real
workspace or over protected content.

Stage into a fresh directory (the consumer and compositor must use these exact
manifest and asset bytes):

```sh
export WASI_SDK_PATH=/tmp/wasi
export TMPDIR=/var/tmp/hyprimate-witness-tmp
mkdir -p "$TMPDIR"
tests/nested/fixtures/continuation_witness/build.sh /var/tmp/witness-package
```

Use only with a private synthetic owner, scale 1, normal transform, and a
32-by-16-pixel free public region immediately to the right of the observed
owner, beginning 8 pixels below its top; the rectangle must fit entirely in
one output. The producer stages one typed pair (owner right, owner top + 8)
from the real Open Project observation. Publication requires a final accepted
mapped owner draw; staging alone is not a receipt. The foreground pass samples
and presents the owner normally. The source-free consumer draws opaque magenta
RGBA (255,0,255,255), 32 by 16 physical pixels, PostWindows only. It runs for
2 seconds from the first intake, then completes; no-record completes without a
draw. It does not read a host buffer or request a sampled lease. The physical
output's logical origin is subtracted in the consumer; scale other than 1 is
rejected. Ensure this region does not overlap another client.

`offscreen.cpp` loads the staged manifest with the production loader and uses
private textures: it checks exact magenta and transparent pixels, no-record
completion, and expiry. Its direct typed input isolates the consumer and is not
proof of a real owner receipt. The private compositor driver must separately
prove owner acceptance, publication, ordering, and final erase through actual
receipts.

For example, with a separately configured WASM-enabled build in `$BUILD` and
its Wasmtime C API library directory in `$WASMTIME_LIB`:

```sh
c++ -O2 -std=c++26 -Itests -Isrc \
  tests/nested/fixtures/continuation_witness/offscreen.cpp -o /var/tmp/witness-offscreen \
  -L"$WASMTIME_LIB" -Wl,-rpath,"$WASMTIME_LIB" \
  "$BUILD/libshader-gles.a" "$BUILD/libshader-package.a" -lpng -lz \
  "$BUILD/libcompute-gles.a" "$BUILD/libcompute-source.a" "$BUILD/libshader-wasm.a" \
  -lwasmtime -ldl -lEGL -lGLESv2
__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/10_nvidia.json \
  /var/tmp/witness-offscreen /var/tmp/witness-package/effect.json /dev/dri/renderD128
EGL_PLATFORM=surfaceless __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json \
  LIBGL_ALWAYS_SOFTWARE=true MESA_GLES_VERSION_OVERRIDE=3.0 \
  /var/tmp/witness-offscreen /var/tmp/witness-package/effect.json --require-es30
```

Select the NVIDIA render node appropriate to the machine. A missing EGL context
returns 77 rather than silently substituting another GPU.

## Private compositor prerequisites

The [experimental patch](hyprland-0.57.2-abi2.patch) applies to Hyprland
`11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`. It is not part of Hyprimate's
default build or installation. Use a private Hyprland source tree and enable
`HYPRLAND_EXPERIMENTAL_CONTINUATION_FENCE` and
`HYPRLAND_PRIVATE_CONTINUATION_TEST` for the instrumented host. Configure the
test plugin with `BUILD_TESTING=ON`, `HYPRIMATE_ENABLE_WASM=ON`,
`HYPRIMATE_CONTINUATION_WITNESS=ON`, and the **complete development
headers from that patched host**, including the generated protocols and
version header. The patch changes native C++ layouts and uses a distinct
plugin API version and hash; adding only the fence header to stock
headers does not produce a compatible plugin. Use a separate
stock-header build for the refusal control. Use
`HYPRIMATE_CAPTURE_HOLD_CLIENT=ON` to build `capture-hold-client`.

Run `tests/nested/first_export_continuation_evidence.py --help` for
`--mode stock` and `--mode patched`. First obtain the independent stock
refusal with the same staged package; the patched run requires that artifact.
The probe refuses all but the harness's isolated synthetic Wayland scene.
The harness waits for an admitted native traversal of its synthetic
wallpaper before opening the only window. The native pop-in animates
within that window's exact goal box, outside the independent marker.
The first visible marker must come from a strictly
later submission of the same output and exclusion epoch as an accepted
owner draw. The client does not request capture until that marker's
full-patch digest and exact buffer commit have both been observed.
A successful object build or the offscreen test is not first-export proof.

`--mirror-after-export` keeps that client parked and then verifies the
first native mirror destination commit. `--protect-after-marker` instead
launches no capture client: it changes the synthetic owner's
`no_screen_share` rule, checks the matched native repair receipts while
protection is active, then checks the exact patch on the first normal
commit after release.
Use `--lock-after-marker` for the separate real `ext_session_lock_v1`
transition instead of an owner rule. It uses the same metadata-only
repair receipts under lock and checks the first ordinary commit after
the fixture unlocks. Neither policy case launches a capture client.

`--reconfigure-after-marker` also launches no capture client. It verifies
exact native repair on the changed output after an actual scale and
rotation rule change, and checks independently committed pixels on the
unchanged second output before and after the repair.
