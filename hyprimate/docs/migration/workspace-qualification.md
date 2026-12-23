# Brief G — Workspace qualification

> **Status (2026-12-10): the Lava and Rotation portions are complete; Cube's HDR10 and presentation evidence limitations are recorded, not waived.** Acceptance criterion 5 is met on NVIDIA GLES 3.2 and Mesa GLES 3.0: the paired four-variant Lava packages matched native RGBA8 renders across both window modes, both directions and six phases; package endpoints were exact on genuine Mesa GLES 3.0 (the native burn comparator requires GLES 3.1 texture-level queries); the `burn_up` before/after-window and full-shell capture planes are implemented and were live-witnessed with protection and queued-turn controls. A 2026-12-08 test re-run passed `lava-package-tests`, `lava-package-es30-tests`, `workspace-turn-tests` and `workspace-transition-tests`. For Rotation (criterion 1), all four gap fills matched native phase-locked on both drivers with and without static-HUD replay over HUD-excluded captures (240 pairs per context), the live static-HUD fixture re-ran pixel-exact on NVIDIA, and per-style timing was measured on NVIDIA (draw-interval p50 within 3% for all fills); live popups/HUD blur/Mesa-session/Mesa-timing cases are recorded as unwitnessed. Cube is not retirement-qualified. Planet Hop remains open. See [Outcome](#outcome).

**Agent:** `senior-developer` for the Planet Hop and Lava portions (material parity reasoning, burn_up capture plane design). If splitting into separate sessions: Cube and Rotation portions can be handled by `mid-level-developer`.

**Subagents to spawn (via `task`):**
- For the senior parent (Planet Hop / Lava):
  - `intern-developer` × 2: one for NVIDIA GLES 3.2 evidence runs (Planet Hop full material parity, Lava all flow variants), one for Mesa GLES 3.0 evidence runs. Each runs `tests/nested/planet_wide_evidence.py`, `tests/nested/lava_package_evidence.py` and produces capture directories + observations JSON + benchmark reports.
  - `mid-level-developer` × 1: implements any new runtime capabilities (Lava burn_up capture planes, Planet Hop material parity fixes) once the senior parent has designed the API. The parent reviews before evidence runs proceed.
- For a separate mid-level session (Cube / Rotation):
  - `intern-developer` × 2: one for NVIDIA GLES 3.2 evidence runs (Cube solid + inside_out, Rotation all variants), one for Mesa GLES 3.0 evidence runs. Each runs `tests/nested/cube_package_evidence.py`, `tests/nested/rotation_package_evidence.py` and produces capture directories + observations JSON.
  - No senior subagents needed for Cube/Rotation.

## Objective

Qualify the workspace effect packages (Rotation, Cube solid + inside_out, Planet Hop, Lava) for full event coverage, closing the named open blockers. These effects operate on the `workspace` event, not window events, and have different lifecycle semantics (reversal based on last presented position/velocity, third-destination queuing, capture constraints).

## Current state (from docs)

### Rotation
- The ordinary GLSL package (`examples/shaders/rotation/effect.json`) renders all four gap fills when native overlays are not held static. Uses a single full-screen draw. Still mode reconstructs aggregate foreground coverage per texel before bilinear filtering.
- **Qualified so far:**
  - Matched on 120 RGBA8 frame pairs per context (NVIDIA GLES 3.2 and exact Mesa GLES 3.0), covering all fills, both directions, matching and distinct wallpaper identities, translucent layer overlap, colored gaps and wallpaper blur. Endpoints were exact.
  - In a matched private Hyprland fixture, each native/package route drew 111-115 frames through outward and reversed legs; all eight returned pixel-exactly to the settled source.
- **Open blockers:**
  - A pair of flat shader snapshots does not reproduce layered wallpaper matching, bridge/blur or static shell; preserve geometry and live capture policy, forward/reverse, gaps and overlays.

### Cube
- **Functional qualification:** Both variants have native/package phase-matched render and replay evidence, simulated RGBA16F HDR with exact endpoints, and live queued-turn settlement and gesture passes on NVIDIA GLES 3.2 and Mesa GLES 3.0 (live Mesa: private llvmpipe VKMS guest).
- **Emulated HDR activation verified on NVIDIA DRM:** With a synthetic HDR10/PQ EDID, Hyprland reported an active PQ preset and 10-bit output during native and packaged turns for both variants. Nested Wayland stayed sRGB at 10-bit. Mesa HDR remains simulation-only.
- **Physical HDR10 remains blocked:** No connected HDR10 sink; no physical range measured. Closing this requires an HDR10 sink on an HDR-capable DRM output and a range measurement with HDR active in both arms.
- **Presentation timing inconclusive:** NVIDIA nested Wayland retained zero timestamped intervals. Mesa guest VKMS yielded software-only timestamped intervals in both variants; the paired timing, memory and presentation results are diagnostic only. The direct NVIDIA DRM test verified HDR activation, not timing. See [output evidence and Mesa scope](../unified-runtime.md#cube-output-evidence-disposition-2026-12-10). Native remains the default.

### Planet Hop
- **Qualified so far:**
  - The `scene_stack` profile gives Planet Hop wallpaper-only images, per-stage coverage and bounded refresh history for each endpoint.
  - Phase-locked native/package replay for wider layouts, anchored windows and visible inactive previews on NVIDIA GLES 3.2 and Mesa GLES 3.0.
  - Private Hyprland witnesses cover all three layouts and monitor HUD, including output removal, queued navigation and late protection denial.
- **Open blockers:**
  - Full material and performance parity remain separate gates; retain the native renderer.

### Lava
- **Qualified so far:**
  - Captured a fresh standalone Lava native reference: 101 phases at 640×360 for each of four variants and both window modes. Profile is 120 completed draws per case at 1920×1080 on NVIDIA RTX 5060 Ti / GLES 3.2; p95 ranged from 0.2735 to 0.3847 ms.
- **Open blockers:**
  - A single pair of generic snapshots cannot reproduce `burn_up` window contribution and shielding. Preserve all flow variants.

## Scope

### Rotation
1. **Layered wallpaper matching:**
   - The package uses a single full-screen draw with gap fills. Native Rotation has layered wallpaper (bridge/blur), static shell, and optional native HUD.
   - Determine what "layered wallpaper matching" means for the package: does it need to render multiple layers (wallpaper → bridge → blur → content)?
   - If the package format can express this (e.g., multiple render passes or intermediate textures), implement and qualify.
   - If not, document the limitation.

2. **Static shell:**
   - The native Rotation has optional static overlays (HUD panels pinned to screen corners).
   - Determine whether the package needs to support static overlays. If yes, implement; if no, document.

3. **Live capture policy:**
   - Verify that the package respects the same capture policy as native (privacy, protected content, output lifetime).
   - Test: rotation with a protected window present — verify the package does not expose protected pixels.

4. **Final qualification pass:**
   - Run all Rotation variants (still, morph, background, wallpaper) on both GLES backends with blur on/off and static overlays on/off.
   - Compare against native on the same driver.

### Cube
1. **Solid cube full qualification:**
   - Qualify: outer face orientation, seams, winding, direction, mid-turn zoom/tilt, endpoint handoff.
   - Test both forward and reverse directions.
   - Measure capture cost and GPU draw separately (not just total frame time).

2. **Inside-out cube:**
   - Validate room-facing geometry, texture orientation, clipping, perspective, reversal and endpoint continuity.
   - This must be qualified separately from `solid` — it is not an alias.
   - Test: the inner room walls should appear correct when viewed from inside the cube.

3. **Performance measurement:**
   - Run paired benchmarks for native vs package Cube on both backends.
   - Report p50/p95/p99 submission and completion times.

### Planet Hop
1. **Full material parity:**
   - The current qualification covers wallpaper-only images, per-stage coverage, and bounded refresh history. It does not cover full material parity (lighting, atmosphere, clouds, depth).
   - Determine what "full material parity" means: does the package need to replicate the native lighting model exactly, or is visual equivalence sufficient?
   - Qualify: Planet Hop with all optional features (stars, atmosphere, lighting, clouds, depth) on both GLES backends.
   - Compare against native on the same driver.

2. **Performance parity:**
   - Run paired benchmarks for native vs package Planet Hop.
   - The native uses up to 2 million texels per journey and at most one capture per output frame. Verify the package respects these budgets.
   - Report p50/p95/p99 submission and completion times.

3. **Multi-output:**
   - Test Planet Hop on multiple outputs simultaneously (if supported by native).
   - Verify that each output has its own scene and capture.

### Lava
1. **burn_up variant:**
   - The `burn_up` variant uses before/after-window and overlying-coverage capture planes. This is the hardest variant to reproduce.
   - Determine what "window contribution and shielding" means: does the lava need to know where windows are (to create a different flow pattern around them)?
   - If yes, implement the needed capture planes in the package runtime and qualify.
   - If not expressible in the package format, document the limitation.

2. **All flow variants:**
   - Qualify: `cooling_flow`, `basalt_flow`, `pahoehoe`, `crust_plates` on both GLES backends.
   - Compare against native on the same driver.

3. **Window modes:**
   - Test both window modes (the native reference covers "both window modes").
   - Verify that the lava behaves correctly with windows present and absent.

## Relevant files

### Rotation
- `src/workspace/rotation/RotationRenderer.cpp` / `.hpp` — native rendering
- `src/workspace/rotation/RotationGeometry.cpp` / `.hpp` — geometry
- `src/workspace/rotation/GapFill.hpp` — gap fill logic
- `examples/shaders/rotation/effect.json` + assets

### Cube
- `src/workspace/cube/CubeMesh.cpp` / `.hpp` — mesh
- `src/workspace/cube/CubeMaterial.cpp` / `.hpp` — material
- `src/workspace/cube/CubeRenderer.cpp` / `.hpp` — rendering
- `examples/shaders/cube/effect.json` + assets

### Planet Hop
- `src/workspace/planet_hop/PlanetScene.cpp` / `.hpp` — scene management
- `src/workspace/planet_hop/PlanetGlPasses.cpp` / `.hpp` — GL passes
- `src/workspace/WorkspacePreviews.cpp` / `.hpp` — window thumbnails
- `examples/shaders/planet-hop/effect.json` + assets
- `docs/planet-hop.md` — Planet Hop documentation

### Lava
- `src/workspace/lava/LavaStyle.hpp` — style definition
- `src/workspace/lava/LavaCapture.cpp` / `.hpp` — capture (before/after windows, coverage planes)
- `src/workspace/lava/LavaRenderer.cpp` / `.hpp` — rendering
- `src/workspace/lava/LavaShaders.hpp` — shaders
- `examples/shaders/lava/effect.json` + assets
- `docs/lava.md` — Lava documentation

### Shared
- `src/workspace/WorkspaceTurn.hpp` / `.cpp` — turn identity, position/velocity, retargeting
- `src/workspace/WorkspaceTransition.hpp` / `.cpp` — transition management
- `src/shader/GlesRuntime.cpp` / `.hpp` — package runtime

## Acceptance criteria

For each style, on **both** NVIDIA GLES 3.2 and Mesa GLES 3.0:

1. **Rotation:** All variants (still, morph, background, wallpaper) qualified with blur/capture combinations. Static overlays either supported or documented as out of scope.
2. **Cube solid:** Full event coverage (forward/reverse, zoom/tilt, endpoint handoff). Capture and GPU draw measured separately.
3. **Cube inside_out:** Room-facing geometry, texture orientation, clipping, perspective, reversal, endpoint continuity all qualified.
4. **Planet Hop:** Full material parity (all optional features) qualified. Performance within 3% of native. Multi-output verified.
5. **Lava:** All four flow variants qualified. `burn_up` window contribution and shielding either implemented or documented as out of scope.

## Deliverables

1. Updated `docs/unified-native-matrix.md` — workspace sections: mark qualified sub-cases, document remaining gaps.
2. Updated `docs/unified-runtime.md` — workspace sections: update qualification status.
3. New capture directories with observations JSON and contact sheets.
4. Benchmark reports with raw data files.

## Outcome

The Lava portion was completed and signed off on 2026-12-08; the Rotation portion was completed on 2026-12-09. Current results live in the Lava and Rotation sections of [unified-native-matrix.md](../unified-native-matrix.md) and [unified-runtime.md](../unified-runtime.md).

| Criterion | Result |
|---|---|
| 5. Lava | All four flow variants (`cooling_flow`, `basalt_flow`, `pahoehoe`, `crust_plates`) qualified. Paired native/package RGBA8 matches on NVIDIA GLES 3.2 across both modes (`melt_with_workspace`, `burn_up`), both directions and six phases; exact package endpoints on Mesa GLES 3.0 (llvmpipe). The `burn_up` window contribution and shielding are implemented as before/after-window and full-shell capture planes, not documented as out of scope. Workspace policy checks (forward/reverse, cancel, protection, queued turn) passed in the 2026-12-08 re-run. |
| 1. Rotation | Gate complete (2026-12-09); native renderer retained — this is not a retirement qualification. All four gap fills (`still`, `morph`, `background`, `wallpaper`) matched native phase-locked on NVIDIA GLES 3.2 and exact Mesa GLES 3.0 (240 RGBA8 pairs per context: both wallpaper identities, both directions, colour/blur effects, with and without static-HUD replay over HUD-excluded captures); replayed endpoints exact. Live static HUD re-ran pixel-exact on NVIDIA across outbound, reversed and interrupted turns. Per-style timing measured on NVIDIA: draw-interval p50 within 3% for all fills, p95 within for morph/wallpaper and inconclusive for still/background, submission delta at most ~0.09 ms absolute. Recorded as unwitnessed, not faked: live popups and HUD backdrop blur during turns, non-1x output scales, a live Mesa session, Mesa timing, and phase-locked live capture. |
| Cube (solid and inside-out) | Functional evidence on both backends; HDR activation verified with a synthetic HDR10 sink on NVIDIA DRM. Physical HDR10 output range remains unmeasured and timestamped presentation timing inconclusive. Mesa GLES 3.0 render/replay, simulated HDR, and guest functional gestures/queued turns are qualified only for those checks; guest cost, memory and presentation are diagnostic. Not a retirement sign-off. |

The recorded remaining-before-cutover items were checked on stock Hyprland 0.57.2 with the `burn_up` package via [`lava_cutover_evidence.py`](../../tests/nested/lava_cutover_evidence.py) on 2026-12-09: NVIDIA used private nested sessions ([main](/tmp/lava-cutover-nvidia-main3/observations.json), [larger/concurrent](/tmp/lava-cutover-nvidia-larger/observations.json)); Mesa used the existing private KVM/vkms route through the new `--lava-cutover` mode of [`private_vkms_hypr_evidence.py`](../../tests/nested/private_vkms_hypr_evidence.py) ([guest evidence](/var/tmp/hyprimate-hypr-vkms-vm-vp4i6vs5/evidence/observations.json)). The guest log identifies Mesa 26.3.1, llvmpipe and OpenGL ES 3.0.

| Item | NVIDIA GLES 3.2 | Mesa GLES 3.0 (KVM/vkms) |
|---|---|---|
| Output scale/transform mid-turn | Verified: scale 1.25 and transform 90° applied mid-turn (compositor log), leg landed with 17/16 authored frames, 86-frame turns after restore | Verified: scale 1.25 and transform 90° observed on the monitor mid-turn, interrupted legs landed (6 authored frames each), following turns drew 20/27 frames |
| Live callbacks | Verified delivery: 86 callback samples per turn, p50 16.68 ms. Limitation: all untimestamped in the nested route (0 presentation samples), so no presentation-timing claim | Verified with timestamps: 20 callback and 20 presentation samples, zero untimestamped events; callback p50 51.76 ms. This is software/vkms cadence, not hardware performance evidence |
| Plugin reload / context replacement mid-animation | Verified to the available extent: unload/load mid-turn landed via native fallback in flight (0 authored frames, unload receipt), reloaded runtime drew the next turn (50 frames); no direct EGL context-loss injection exists on stock Hyprland | Verified to the same extent: native fallback in flight (0 authored frames), reloaded runtime drew 27 frames on the next turn |
| Interactive gestures | Verified complete: gesture turn presented through the package (50 frames) and landed; limitation: the cancel-retreat leg completes via Hyprland’s native gesture animation (0 authored frames) and correctly stays on the source | Verified complete: gesture turn presented 23 authored frames and landed; cancel-retreat used native completion (0 authored frames) and stayed on the source |
| Boundary revocation: protected | Verified: `no_screen_share` confirmed true, authored capture declined (0 frames), native landing, next turn drew (50) | Verified: protection confirmed, authored capture declined (0 frames), native landing, next turn drew 20 frames |
| Boundary revocation: special workspace | Verified: toggle shows/hides cleanly, following turn drew (50) | Verified: toggle shows/hides cleanly, following turn drew 20 frames |
| Burn-up larger/concurrent workloads | Verified: 1920×1440 turns drew 87/86 frames; second Wayland output turned concurrently (171 frames, both monitors landed) | Verified: 1920×1440 turns drew 9/15 frames; concurrent second-output turns drew 64 frames and both monitors landed. Observed fallback: the guest DRM route created the second output as headless after Wayland-output creation was unavailable |

The earlier host nested-Wayland/drm-vkms attempts abort in Hyprland’s GL initialization before plugin load under the host Mesa override; that is a host-route limitation, not a Lava failure, and the working guest route supersedes the initial blocked record. The offscreen Mesa tests also pass. No package-local or plugin bug was exposed; harness fixes were limited to preserving runtime configuration across probe-load reloads, selecting the correct guest route and using its supported second-output type. The paired cadence run remains melt-only.

Carried into Brief I as accepted limitations: timestamped presentation intervals on the NVIDIA nested route; direct EGL context-loss injection; authored-frame rendering of the gesture cancel-retreat leg. Mesa’s second-output evidence is explicitly headless/vkms rather than physical display evidence. The native renderer is retained; Lava is not qualified for retirement.

