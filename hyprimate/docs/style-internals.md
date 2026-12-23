# Built-in Style Internals & Qualification Notes

Developer-only architecture, capture-safety, art-reproduction, and private test-harness notes for work-in-progress and experimental styles. User-facing guides and configuration tables live in the [GitHub Wiki](https://github.com/JustinBacher/hyprimate/wiki).

---

## Burn: Portable Package & Private Desktop Review

### Portable package (`examples/shaders/wasm-burn`)

The opt-in [`examples/shaders/wasm-burn/`](../examples/shaders/wasm-burn/) package is separate from the native `burn` style. Open has a warm rim around the advancing edge. After an eligible close, its continuation composes textured char and procedural embers and debris in a post-wallpaper layer on the current output. The char takes its print from the original wallpaper when the host authorizes that source (an unobscured stock image, or a configured `wallpaper.source_namespace`) and from a neutral grey otherwise; it never samples lower-scene pixels. Its optional `scorch_opacity` controls a temporary window-local soot veil and defaults to `0` (disabled); it does not create persistent wallpaper damage.

On stock Hyprland, an eligible unprotected close can leave an aftermath after the window is destroyed. The host checks the owner's live privacy rule and records its final state at destruction; protection or an unknown state denies or revokes the effect. Lock, output and workspace changes, incompatible geometry or producer changes can retire it. Cross-output footprints are denied. When the explicitly selected package is rejected or cannot run on a protected or unsupported route, no built-in animation is substituted; the normal compositor surface or close fade remains.

The aftermath shares an output/workspace effect with other contributing windows, compositing as ordinary output content (included in `grim` for an unprotected owner, omitted on separate capture/snapshot passes, and drawn only on the normal unlocked output route without zoom). Blurred mapped Open, Move, and Resize remain unsupported for Burn; the package selects `native_unwarped` Close blur. See [the closeout plan](migration/liquid-burn-construction-closeouts.md#subsequent-burn-optimization-stage) for timings and reproduction.

The private `tests/nested/burn_package_evidence.py` harness offers `--blur` and `--mode` selectors and the phases `close`, `aftermath-concurrent`, `aftermath-lock`, `owner-revocation`, and `cross-output`.

### Native Burn material & wallpaper pass

Burn samples the compositor's live window image on opening and its retained fadeout image on closing. Detached flakes carry source coordinates from that image; local bends use a depth-tested mesh. The wallpaper pass samples the rendered background before other windows and combines a per-pixel opening rim with a 96×64 heat/damage field per affected output/workspace (at most eight fields resident; saturation drops new damage rather than evicting a visible trail).

### Private desktop inspection

```sh
cmake -S . -B build -G Ninja -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure -R burn
/usr/bin/python tests/nested/burn_evidence.py build/burn-review --record
```

Use a new output directory per run (add `--single-output` if Aquamarine cannot allocate a second virtual output). For interactive inspection, `tests/nested/run.sh --no-build --style burn` starts a disposable nested compositor.

---

## Construction: Art, Blur & Private Review

### Construction art and reproduction

`src/window/construction/art/construction.svg` is original vector artwork authored for Hyprimate. `ConstructionArt.hpp` specifies the part anchors in 64-texel cell coordinates. The 512×256 atlas contains 24 painted cells (524,288 bytes decoded RGBA, premultiplied at upload). No fonts, external images, asset downloads, or rasterizer are required for normal builds.

To regenerate the committed PNG (authoring only, exported with `resvg 0.49.0`):

```sh
resvg src/window/construction/art/construction.svg src/window/construction/art/construction.png
```

The normal build embeds the PNG via `tools/embed_construction_atlas.cmake`.

### Internal models & blur integration

| Model | What the model publishes |
| --- | --- |
| `IntactTransport` | One posed window and either its carrying crew or the crane with two corner cables. |
| `PieceRelocation` | Source regions of the current window, their destinations, and the workers carrying them. |
| `EdgeStretch` | The authoritative resize rectangle, with workers pushing or pulling its edges. |
| `RegionalClose` | A connected deformation of the faces visible when closing began, using Hyprland's retained close image under existing fadeout identity and draw guards. |

Construction keeps compositor blur enabled during opening, movement, resize, and closing by warping the native blur matte through the same client geometry (without crew artwork or shadows) and never recording a matte draw as a client publication. Opening also tracks animated shadow extents.

### Private review harnesses

* Opening slice: `tests/nested/construction_evidence.py --slice --record <out-dir> --plugin <abs-hyprimate.so>` (add `--visual-only` for choreography-only captures).
* Null-work-lease negative control: `python3 tests/nested/link_construction_fault.py build/construction-review build/construction-fault/hyprimate.so` passed via `--fault-plugin`.
* Motion/resize/close evidence: `python3 -B tests/nested/construction_motion_evidence.py --sealed-sha256 <plugin-sha256> --take <take-id>` (supports `--installed-abi`, `--seam`, `--close-alpha`).
* Blur evidence: `python3 tests/nested/construction_blur_evidence.py /tmp/construction-blur-proof --plugin <abs-hyprimate.so>`.

---

## Planet Hop: Capture Safety & Renderer Profiling

### Capture and safety

Planet Hop follows Hyprland's normal monitor-scene render order: a background-layer capture supplies the wallpaper while bottom shell, windows, and top shell have independent coverage. Inactive worlds use GPU thumbnails (at most one inactive workspace captured per output frame, capped at two million texels per journey and released on completion).

`overlay_mode = "hud"` draws the live shell once in screen coordinates with Hyprland's own alpha and blur. Locked sessions, `no_screen_share` content, output changes, unsupported capture stages, and framebuffer allocation failures yield to native presentation and discard affected preview sets. Queued frames revalidate their turn and capture authorization before presentation.

### Planet Hop renderer profiling

```sh
EGL_PLATFORM=surfaceless build/planet-renderer-tests --profile 2560 1440 120
EGL_PLATFORM=surfaceless build/planet-renderer-tests --profile 3840 2160 120
```

Sweeps a complete journey with cached workspace layers across all three `sampling_quality` levels and individual environmental effects, reporting wall time and (where `GL_EXT_disjoint_timer_query` is available) GPU time. Does not include compositor capture, vsync, or recording overhead.

---

## Lava: Capture & Renderer Inspection

### Capture behavior

`burn_up` captures the scene before and after the app-window pass together with overlying layer coverage. While any special workspace is visible or animating (or its dimming/blur is active), Lava stays native on all outputs. Cursor, lock screens, `no_screen_share` content, and unsupported capture paths remain under native compositor control.

### Inspecting the renderer

```sh
cmake --build build --target lava-renderer-tests
EGL_PLATFORM=surfaceless build/lava-renderer-tests --capture /tmp/hyprimate-lava
EGL_PLATFORM=surfaceless build/lava-renderer-tests --profile
```

Uses two synthetic desktops (not a live compositor session) and profiles warmed 1920×1080 draw time without compositor capture, display, or scanout overhead.
