# Bubble formation companion component

This opt-in ordinary, source-free package renders only the bounded companion
films from `BubbleFormation`. It is not Bubble Open or Move: the parent and
shell, client image, compositor-positioned refraction, movement and release
are not provided. No production output broker or lower-scene lease is enabled
by this package. Native renderers and their defaults remain unchanged.

The guest uses native `begin`, `advance` and `writeFrame` with the frame seed,
size and progress and native default formation parameters. It packs the live
`BubbleFrame::formation` prefix in native slot order, filtering only films
with nonpositive visibility or radius. Draw count is bounded at 161; the ABI
requires the full instance buffer upload even though only the active prefix is
rasterized. The caller owns timing, seed and authorized placement. For a
native opening, use the formation sample's post-mutation seed, unchanged
logical size and fixed-step revision; its `progress()` produces an F32 value
inside that step. Keep native simulation running for immediate fallback.

For an expanded private canvas, select the package parameter
`{"expanded_canvas":true}` and set the ordinary frame's `geometry` to
`[(canvas.x-source.x)/source.w, (canvas.y-source.y)/source.h,
canvas.w/source.w, canvas.h/source.h]`, where canvas and source share device
coordinates. Initialize the instance at canvas dimensions and pass the logical
formation dimensions as `width` and `height`. The default `expanded_canvas` is
false and preserves the original unit window domain. The vertex shader uses
this explicit mapping in the existing private RGBA intermediate; no new
final-output blend authorization is required. The package consumes no client or
desktop pixels. Its private RGBA layer uses destination-over for individual
films, preserving native order when subsequently placed behind a parent
membrane. Such composition still requires an authorized caller and is not
enabled by this example.

## Build

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-bubble-formation/build.sh /tmp/bubble-formation
```

A C++23 host compiler with `_Float16` support generates the native 512×32
thin-film table as little-endian RGBA16F, with the same float-to-half conversion
and linear clamp sampling as the native texture. The build stages the native
microbubble fragment and shared soap helpers, with the version/precision header
supplied by the package runtime. The vertex shader maps native local geometry
onto the private target. Staged assets, not source-tree paths, are needed at
runtime. Inspect the module imports if changing its source or toolchain; WASI
I/O imports are unsupported.

## Same-driver private replay

With WASM enabled in the build and a WASI SDK:

```sh
cmake --build build --target shader-bubble-formation-package-replay
EGL_PLATFORM=surfaceless build/shader-bubble-formation-package-replay /tmp/bubble-formation/effect.json
MESA_GLES_VERSION_OVERRIDE=3.0 LIBGL_ALWAYS_SOFTWARE=true EGL_PLATFORM=surfaceless \
  build/shader-bubble-formation-package-replay /tmp/bubble-formation/effect.json --require-es30
```

The replay advances native and package formation on the same seed and F32 clock
for square, wide and tall targets and compares private RGBA using the same GLES
driver. A separate static material fixture compares attached neck, collapse,
squash, overlap, visibility, filtered zero-radius input and different film
thicknesses through the same staged shaders and LUT. It also compares a native
parent membrane with package-layer destination-over composition, including
premultiplied tinted private destinations. Formation itself currently emits
unattached films; the synthetic case exercises the reusable material rather
than claiming formation produces necks. Both NVIDIA GLES 3.2 and exact Mesa
GLES 3.0 passed, including the native film-table bytes and the expanded,
off-center subpixel canvas. In that fixture an actual native `Bubble`
supplies the membrane and formation clock; the private package layer is
composited behind the same membrane. This does not qualify live compositor
ordering, authorization, first export or mirror consumption, scene access,
or a complete Bubble animation.
