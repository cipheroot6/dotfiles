# Native capability and migration matrix — Phase A

This is an inventory of the **existing native implementations**, not a report of migration or verified parity. Native styles remain the reference implementations. A proposed approach is a hypothesis to qualify against those references, not a commitment to use compute or a claim that a package can express the effect today. The production lists are [`HyprWindowAnimations.hpp`](../src/window/hyprland/HyprWindowAnimations.hpp) and [`WorkspaceStyleList.hpp`](../src/workspace/WorkspaceStyleList.hpp); the generated configuration is [`config/settings.json`](../config/settings.json). GPU rasterization, shader animation, and GPU simulation are different things: existing effects do **not** opt into portable compute automatically ([compute guide](compute.md)).

## Package-default dispositions

2026-12-10 review, updated 2026-12-11; see [stock verification and evidence](unified-runtime.md#scoped-package-default-review-2026-12-10)
and the [accepted waivers](migration/retirement-config-migration-docs.md#accepted-relaxations-and-waivers-user-decisions-2026-12-09).

| Effect | Default after review | Qualified or witnessed scope; fallback or blocker |
|---|---|---|
| Paper | Package, retired under waiver 2026-12-09 | Open/Close/Move/Resize; every normal build installs the packages since 2026-12-11. Built-in remains selectable and is retained for fallback. |
| Liquid | Package in qualified cases, scoped retirement under waiver 2026-12-10 | Standard-edge Open, fixed Close, and translated Move. Explicit unsupported legacy recentered Close leaves the ordinary compositor fade. Custom edges, independent Resize, and unavailable automatic bundles retain their legacy native routing. |
| Swarm | Existing trusted package, no new retirement | Device-aligned extents and fractional origins are witnessed. Fractional extents, in-lifecycle scale changes, and missing or faulting packages cannot switch to the built-in Swarm renderer in production. |
| Construction | Package-only, retired 2026-12-11 | Open, Move, Resize and Close for every transport (crew_carry, crane, piece_by_piece) at scale 1 and 1.5, including clipped and seated-tail Close, through `bundled:wasm-construction/effect-unified`. No built-in renderer or backend switch remains in production. Protected sources and a mid-event output scale change leave ordinary presentation. [Stock evidence](unified-runtime.md#construction-package-only-cutover-2026-12-11). |
| Bubble | Native, no retirement | Stock lifecycle, source-free wake, and scoped live Open/Move refraction are witnessed. Explicit package faults no longer restart built-in Bubble. [Interrupted Close uses posed blur on stock NVIDIA, or fades without a backdrop](unified-runtime.md#interrupted-bubble-close-use-blur-on-stock). Exact retained refraction requires upstream changes; output lease, capture exclusion and independent Resize remain unqualified. |
| Cloth | Native, no retirement | Prompt 4 records NVIDIA private lifecycle passes and both-driver offscreen budget isolation, not stock fallback for the first fault. Private Mesa lifecycle is blocked; no scoped cutover disposition is recorded. |
| Rotation | Native, no retirement | Prompt 9 covers the four gap fills and scoped HUD replay. Unwitnessed combinations and the remaining NVIDIA/Mesa timing limits are not waived. |
| Cube | Native, no retirement | Prompt 10 separates NVIDIA functional and emulated-HDR evidence from unqualified physical HDR10 and presentation timing. Mesa timing is diagnostic. |
| Lava | Native, no retirement | Prompt 11 covers four variants and scoped lifecycle probes. Untimestamped callbacks, context loss, gesture retreat and untested workload sizes are not accepted in the Brief I waiver section. |
| Burn | Native, no retirement | Motion accepted; prompt 12 leaves capture transports and tail/particle edges outside its evidence. Unsupported active package routes still fail closed, not to built-in Burn. |
| Planet Hop | Native, no retirement | Focused cadence held, but NVIDIA CPU and GPU completion costs rose. Animated HUD blur/popups, wide-layout end-to-end timing and below-floor hardware remain outside qualification; the gates are not waived. |
| Smoke | Native, no retirement | Current-source Motion phase-lock and residual physical measurements lack an accepted cutover disposition; historical timing waivers are narrower. |

## Public events and ownership

All migrations target recognizable visual and motion equivalence, not
identical pixel or solver output. Check the scene and handoff in motion;
keep source authorization, ownership and cleanup strict. See
[qualification criteria](unified-runtime.md#references-and-retirement-gates).

The shader package event vocabulary is exactly `open`, `close`, `move`, `resize`, `workspace`, `wallpaper` ([`Package.hpp`](../src/shader/Package.hpp), [`Package.cpp`](../src/shader/Package.cpp)). There is no separate public minimize, restore, focus, or wallpaper-change animation event in that ABI; do not infer support from underlying Hyprland callbacks. Window movement is gated by `window.movement.enabled`, which covers both move and resize; open and close have independent gates. A built-in selected by `window.style` and an independently selected external effect for each of the four window events are different routes. An empty effect or zero effect duration uses the native path. Workspace effects require `workspace.enabled`; `workspace.effect` selects the generic shader route over the selected built-in style, whose curve and capture/HUD policy still matter. Wallpaper has a generic `wallpaper.effect` route, **no separately selectable built-in wallpaper style**; Bubble and Burn do, however, draw native wallpaper-adjacent effects as part of their window styles. See [shader selection and environment](shaders.md#select-effects-independently).

| Public event | Native availability and reference | Lifecycle/qualification requirement |
|---|---|---|
| `open` | All eight built-in window styles below have an opening path; subject to eligibility, settings and usable capture. | Map/open owns the current raster; a real independent move/resize can interrupt an exclusive shader opening. Preserve native fade, geometry, capture/blur policy and a visually continuous handoff. |
| `close` | All eight have a close path, but may decline ownership and leave Hyprland's fadeout in charge. | Closing can interrupt opening or motion; acquire the correct retained fadeout, not a stale/reused identity. Fullscreen, protected/locked, unusable geometry or unsupported blur/capture can require native fallback. |
| `move` | All eight have some movement behavior; see per-style row. | Translation samples and release/settle matter, not just normalized progress. Workspace movement has separate policy. |
| `resize` | Paper, Smoke, Burn and Construction explicitly react to resize; Liquid, Cloth, Swarm and Bubble trigger their movement on **translation**, not resize alone. Resize may still change their input geometry. Construction's `native` variant explicitly opts out. | A held resize takes precedence over move for independently selected shader events; kind changes interrupt the previous instance. Test anchored edges and simultaneous translation/resize, not just a synthetic scale. |
| `workspace` | Four built-ins: Rotation, Planet Hop, Cube and Lava, including their variants below. Navigation and gestures use compositor capture/turn machinery. | Preserve both endpoints, direction, queued third destination, reverse/cancel and interactive gestures; include multi-output and special-workspace policy. |
| `wallpaper` | Generic package only, independently initialized per output; native background remains visible below it. Native Burn ground and Bubble wake/vestige are window-driven additions, not `wallpaper` packages. | Continuous duration 0 keeps evaluating; positive duration settles and stops scheduling. Respect source authorization, output recreation, lock, layer order, replay without advancing, and optional reactive environment. |
The internal `window.style = "shader"` entry is the **generic package adapter**, not a ninth native reference effect or a built-in visual style ([`ShaderStyle.hpp`](../src/window/shader/ShaderStyle.hpp), [`ShaderLiveStyle.cpp`](../src/window/shader/ShaderLiveStyle.cpp)). It adapts package instances to `open`, `close`, `move`, and `resize`, pins program generations to active animations, and has mapped-source/protected-close eligibility checks. It is part of the native runtime, but must not be counted as an already migrated native style; the package ABI additionally exposes workspace and wallpaper in their own routes.

Routing and eligibility are implemented in [`WindowAnimationsMapped.tpp`](../src/window/WindowAnimationsMapped.tpp), [`WindowAnimationsClose.tpp`](../src/window/WindowAnimationsClose.tpp), [`WindowTracker.cpp`](../src/window/WindowTracker.cpp), and [`WorkspaceAnimation.cpp`](../src/workspace/WorkspaceAnimation.cpp). Tests are evidence of intended cases, not an assertion that the current build or a future port passed: [`WindowAnimationsTests.cpp`](../tests/WindowAnimationsTests.cpp), [`WorkspaceTurnTests.cpp`](../src/workspace/tests/WorkspaceTurnTests.cpp), and [`PackageTests.cpp`](../src/shader/tests/PackageTests.cpp).

## Native window styles

Each row describes the normal built-in path, not a universal guarantee for every configuration. `CPU` includes host-side control and geometry; `GPU simulation` identifies persistent simulation rather than ordinary vertex/fragment shading. Unless otherwise indicated, a current per-style comparative migration benchmark is **unmeasured**. References name entry points as well as representative mechanics/renderers; tests live beside the corresponding style and in `tests/`.

| Style and events | CPU/state and GPU simulation | Render passes, geometry, dependencies | Migration gaps / proposed qualification |
|---|---|---|---|
| **Liquid** — open edge pop, close edge drain/splash, translated move; resize-only not a motion trigger. | CPU `LiquidMesh` tracks translation, spring/viscosity/inertia and settling; `EdgeTransition` chooses screen/work-area and origin/nearest edges. No portable GPU simulation is used. | Deformable window mesh and edge liquid/splash, with screen geometry and neighbouring-window placement; [`LiquidLiveStyle.cpp`](../src/window/liquid/LiquidLiveStyle.cpp), [`LiquidMesh.cpp`](../src/window/liquid/LiquidMesh.cpp), [`EdgeTransition.cpp`](../src/window/liquid/EdgeTransition.cpp), [`LiquidPose.cpp`](../src/window/liquid/LiquidPose.cpp). | Reproduce deformation, first/last window edge selection and splash outside capture, plus interrupted open→motion→close and zero-strength native fallback. A field-backed solver is a candidate only if transfer and visual results justify it. |
| **Cloth** — gathered opening, curtain exit, translated movement; resize-only not a movement trigger. | CPU cloth physics, fixed-step playback and worker publication; drag, gravity, flutter, collision and settling carry state. No portable GPU simulation. | Textured deformable sheet, folds/shading and screen-edge exit; [`ClothSimulation.cpp`](../src/window/cloth/ClothSimulation.cpp), [`ClothWorkers.cpp`](../src/window/cloth/ClothWorkers.cpp), [`ClothPlayback.cpp`](../src/window/cloth/ClothPlayback.cpp), [`SheetRenderer.cpp`](../src/window/shared/SheetRenderer.cpp). | A parallel field/constraint solver would need fixed-step, contacts, publication, edge and interruption equivalence, not merely a displaced quad. [`ClothReplay.md`](../src/window/cloth/tests/ClothReplay.md) describes displayed-state replay limits. |
| **Paper** — physical open/crumple close, live move **and** resize (`flutter`/`glide` and resize controls). | CPU worker solves stateful sheet folds, contacts and plastic bends; publishes completed poses, retaining state through reversal. No portable GPU simulation. | Depth-tested printed sheet with self-occlusion and directional shadow/light map; distinct live/scratch renderers; [`PaperLiveStyle.cpp`](../src/window/paper/PaperLiveStyle.cpp), [`PaperRenderMesh.cpp`](../src/window/paper/PaperRenderMesh.cpp), [`PaperMaterial.cpp`](../src/window/paper/PaperMaterial.cpp), [`PaperWorkers.hpp`](../src/window/paper/PaperWorkers.hpp). | Dense contact, topology, hidden preparation, worker cancellation, original UV orientation, shadowing and exact flat handoff exceed a simple fragment port; qualify fixed seeds, transitions and overload. Historical measurements and a detected long hold are in [Paper investigation](paper-crumpling-investigation.md), not proof of present parity. **Retired under waiver 2026-12-09: the bundled package is the default backend for Open/Close/Move/Resize (including fractional scale); native retained as the flag-selected fallback — see the dated retirement paragraph below and [unified-runtime](unified-runtime.md#references-and-retirement-gates).** |
| **Swarm** — agents assemble/disperse on open/close and loosen/reform during translation; resize-only not a movement trigger. | CPU seeded flock, spatial interaction and tile homes; fixed 1/120 s steering, up to 400 agents; held drag can wander until release. No portable GPU simulation. | Capture tiled among agents plus instanced creature sprite artwork; embedded sprite assets and optional surface presentation; [`Swarm.hpp`](../src/window/swarm/Swarm.hpp), [`Swarm.cpp`](../src/window/swarm/Swarm.cpp), [`SwarmRenderer.cpp`](../src/window/swarm/SwarmRenderer.cpp), [`SwarmSpriteLoader.cpp`](../src/window/swarm/SwarmSpriteLoader.cpp). | Ordinary package replay covers Open, translated Move, active resize and retained Close at device-aligned fractional scales, including bounded populations. See the qualification below and the [ordered rendering contract](unified-runtime.md#swarm-window-rendering-contract). Unaligned source crops, workspace-window tail interaction and comparative performance remain separate gates; retain native selection. |
| **Bubble** — formation/inflation open, rupture close, translated motion with trails; resize-only is not an independent motion event. | CPU seeded membrane/formation, rupture events, particles, moving wakes and vestiges; no portable GPU simulation. | Multiple membrane/curl/film and instanced droplet/microbubble draws, plus wallpaper wake/vestige under or around windows; [`BubbleFormation.cpp`](../src/window/bubble/BubbleFormation.cpp), [`BubbleDebris.cpp`](../src/window/bubble/BubbleDebris.cpp), [`BubbleRenderer.cpp`](../src/window/bubble/BubbleRenderer.cpp), [`BubbleWake.cpp`](../src/window/bubble/BubbleWake.cpp), [`BubbleWallpaper.cpp`](../src/window/bubble/BubbleWallpaper.cpp). | **Implemented on stock, not qualified.** The package has a v4 FIFO wake producer and an eight-producer drawable screen. The stock plugin host draws its wakes at native parity (source-free pass elements, under its owner while it draws and post-windows after, evidence issued/executed/presented, no exclusion proof); damage is the painted footprint (mean 7% of the output); wakes persist on their own clock, outlive their owner and retire, shown on stock Mesa VKMS. The full lifecycle witness (Open exact handoff, Move→Close, interrupted Open→Close, overlapping Move/Resize/Close, exact erase, zero native fallback) plus the stock-wake check pass on both drivers (2026-12-09: NVIDIA nested-wayland on renderD128 — 11 accepted, 9 under-owner draws, 97 post-windows draws; Mesa llvmpipe GLES 3.0 in the private VKMS guest — 14 accepted, 11 under-owner, 68 post-windows). Interrupted Close can use [compositor-owned posed blur](unified-runtime.md#interrupted-bubble-close-use-blur-on-stock) instead of reusing the native lower-scene crop. Exact retained refraction needs upstream scene validation and capture exclusion; the production detached output lease also remains blocked without an exclusion fence through final copy/submission. The private patched host is a parity control only; its ABI3 worker proof passes but its BODY route does not persist wakes. Resize-only geometry acceptance is not a Bubble resize motion effect. See [continuation design and gates](window-continuations.md). |
| **Smoke** — open condensation, close dispersal, move and resize with reforming/wisps. | CPU `Smoke` controls seeded transit, mass, velocity and lifetime; **GPU raster fluid simulation** uses persistent intermediate textures/passes, distinct from portable compute. | Fluid/material and source compositing over a bounded larger-than-window domain; [`Smoke.hpp`](../src/window/smoke/Smoke.hpp), [`SmokeLiveStyle.cpp`](../src/window/smoke/SmokeLiveStyle.cpp), [`SmokeMaterial.cpp`](../src/window/smoke/SmokeMaterial.cpp), [`SmokeRenderer.cpp`](../src/window/smoke/SmokeRenderer.cpp), [`shaders/`](../src/window/smoke/shaders/). | Map existing texture feedback and resolution, injection, advection/decay, source masks and trailing lifetime before considering field kernels. Preserve the captured source on close interruption and compare on both compute backends, not just the terminal image. |
| **Burn** — opening ignition, close `curl`/`consume`, moving/resizing wallpaper damage. | CPU front and detached debris plus independent per-output/workspace 96×64 damage/heat areas (maximum eight); healing and debris have their own clocks. No portable GPU simulation. | Depth-tested curling textured sheet, fragments, smoke/embers and under-window wallpaper ground passes; relies on rendered background and compatible retained fadeout, not per-flake snapshots. [`BurnDynamics.cpp`](../src/window/burn/BurnDynamics.cpp), [`BurnGround.hpp`](../src/window/burn/BurnGround.hpp), [`BurnGroundDraw.cpp`](../src/window/burn/BurnGroundDraw.cpp), [`BurnRenderer.cpp`](../src/window/burn/BurnRenderer.cpp); [Burn behavior](burn.md). | Needs screen-scoped state, background sampling and damage across workspace/output, occlusion/order, bounded residency and distinct burn/heal lifetimes. A generic per-window shader alone is insufficient. Test workspace switch, resize, long drag gaps, blur/protection and unload. |
| **Construction** — crew-built open; `native`, `crew_carry`, `crane`, `piece_by_piece` move variants; resize is native for `native`, intact crew stretch otherwise; regional implosion close. | CPU seeded jobs, worker/station choreography, region placement and close-site state; no portable GPU simulation. | Live client cuts or intact image, connected close mesh, crane/crew atlas and separate warped native blur matte; original embedded SVG/PNG art. Production native renderer removed 2026-12-11; the [`wasm-construction`](../examples/shaders/wasm-construction/README.md) package runs every event. [`ConstructionCloseSite.cpp`](../src/window/construction/ConstructionCloseSite.cpp), [Construction study](construction.md). | Preserve per-region live imagery, station scheduling, crop/blur, screen-edge routing and privacy; unsafe close during a posed opening/crane or unavailable source remains native. Its documented integration is experimental, not qualified by this inventory. 2026-12-09 closeout: matched 8-pair timing meets the adopted relaxed no-material-regression gate in absolute frame terms (p50 deltas +0.06 to +0.19 ms, cadence held; strict ±3% parity waived by recorded decision 2026-12-09); output-recreation soak 20/20 cycles with per-cycle receipts, zero stale draws and balanced C++ owners (package GL names/bytes unmeasured, named); allocation-retry and piece-by-piece combined capture verified; protected capture unqualified (native-baseline 104 px sentinel column). Native retained; no retirement claimed. |

The [ordinary Liquid candidate](unified-runtime.md#pre-paint-window-lifecycle-and-liquid)
now uses the shared CPU solver through WASM and passed numeric placement
and geometry comparisons plus private compositor open and movement draws.
An offscreen asymmetric-source raster comparison covered 80 opening and
49 translated-movement frames on NVIDIA GLES and Mesa GLES 3.0. On common
covered pixels the maximum RGB difference was 1/255 and alpha matched;
Mesa had one coverage-edge difference in each sequence. Retimed Open and
interrupted Open followed by Close matched within the same channel
envelope using a synthetic retained source. These comparisons do not
cover native blur or compositor capture. The [stock 0.57.2 live investigation](migration/liquid-burn-construction-closeouts.md#stock-liquid-recentered-close-investigation-2026-12-08)
observed off-centre recentered Close denied for uncertified snapshot exterior,
with ordinary compositor fallback, both with and without blur. Fixed Close
rendered from an isolated retained crop; only its blur-on case recorded
`native_unwarped`. Output screencopies were collected separately and do not
authorize recentered source access or qualify capture re-renders. The current
default uses fixed Close for the [qualified cases](#package-default-dispositions); built-in Liquid remains selectable and serves recentered Close.

The current [stock blur adapter](shaders.md#native-blur) pairs package color
and native-shape coverage for synchronous and worker mapped effects, including
the Liquid, Cloth and Paper candidates. Authorized fixed Close can select posed
native blur; recentered authorization, capture re-render and exact scene-receipt
limitations remain separate. This capability does not retire a native style.

The opt-in Cloth packages now share the native solver for
[Move](../examples/shaders/wasm-cloth/),
[Resize](../examples/shaders/wasm-cloth-resize/), and
[Open/Close](../examples/shaders/wasm-cloth-transition/). Motion publishes a
bounded Cloth-owned checkpoint with the successfully drawn pose and velocity;
Open-to-Close retains the last drawn checkpoint rather than speculative work.
Open/Close use the shared gathered-curtain and screen-edge transition solver,
including the bounded obstacle snapshot. Native selections remain the default.
Qualification remains incomplete. On actual Mesa GLES 3.0, the v3 transition
replay passed interrupted Open, Move and Resize handoff tracks and synthetic
held-fade Move/Resize-to-Close comparisons, including exact bridge, first Close
and erasure in the latter ([logs](/tmp/hyprimate-cloth-v3-mesa-20261129-NVKpwc/)).
These are offscreen, truncated or fixed-opacity cases, not live fade or
scene-acceptance witnesses. The full replay failed its fresh Close silhouette
comparison ([log](/tmp/hyprimate-cloth-v3-mesa-20261129-NVKpwc/replay-transition-staged.log)).
At the supported scale-1 normalized configuration, strict Move/Resize raster
parity and actual-Cloth fault isolation now pass on both NVIDIA GLES (default
EGL) and Mesa GLES 3.0 via the registered `shader-cloth-move-replay-*`,
`shader-cloth-resize-replay-*` and `shader-cloth-fault-*` tests (Move: 63
poses, max RGBA channel error 2, zero edge pixels; Resize: 6 poses in three
shading modes, max channel error 2, zero edge pixels; trap, one-unit-fuel and
bad-pose faults retire the instance with the target untouched and a healthy
sibling rendering). Current private lifecycle qualification is closed
(below); native selections remain the default pending the retirement flip.
On stock Hyprland 0.57.2, the 2026-12-08 fade-on runs (fresh Close, interrupted
Open-to-Close, Move-to-Close, Resize-to-Close) passed, and the 2026-12-09 held
Move-to-Close fade-on rerun captured the first confirmed Close marker
immediately after the last accepted Move marker, with same-pose continuity
under the fade-on flat-relative predicate, distinct progression, and exact
final erasure outside the receipt marker (NVIDIA GLES 3.2; see the Cloth
passage in [unified-runtime](unified-runtime.md#references-and-retirement-gates)). This
closes only that continuity subgap. Host-call-budget injection closed on
2026-12-09 (80 repeatable `parameter` reads against the 64-per-tick budget
in the real Move/Resize guests, with an 8-read rendering differential;
instance retired unrendered, sentinel byte-identical, sibling unaffected, on
NVIDIA GLES 3.2 and Mesa GLES 3.0). Private lifecycle evidence is
closed below.
On a fresh private NVIDIA build, standalone Move and Resize witnesses passed,
as did fresh Close with fade off. Fade-on fresh Close and the interrupted
Open, Move and Resize Close cases failed or timed out; motion-to-Close runs
did not establish a scene-accepted predecessor. See the
[case logs and captures](/tmp/hyprimate-cloth-v3-nvidia-20261130T021115Z.C1fCSL/resume/).
On current source (2026-12-09, stock Hyprland 0.57.2, private
receipt-marker build, NVIDIA RTX 2070 SUPER GLES 3.2) private lifecycle
qualification is closed: Move, Resize, held Move and held Resize to
Close under fade-off and held Move under fade-on pass same-pose
continuity, shader ownership, progression and exact erasure. The
fade-off failures that preceded the fix were a one-tick checkpoint lag
at Close admission (selection returned the previous serial while the
handoff carried the newest committed pose; see the Cloth passage in
[unified-runtime](unified-runtime.md#references-and-retirement-gates)).
The Mesa GLES 3.0 private route remains harness-blocked here (drm-vkms
modeset denied under the desktop-owned vkms card), a harness limitation,
not an animation result; Mesa unit-level replay and fault evidence above
still passes.

The opt-in [Paper crumple package](../examples/shaders/wasm-paper-crumple/)
continues the native solver across worker invocations. `PaperInteraction`
has versioned snapshot/restore; restored continuation is bitwise-equal to
uninterrupted execution
([implementation](../src/window/paper/PaperInteraction.hpp)). PIH1 v3
carries v2 geometry plus a solver snapshot (15,304 bytes); v2 remains
decodable
([format](../src/window/paper/PaperInteractionHandoff.hpp)). Move and
Resize publish and consume v3, and Resize uses the worker lifecycle.

The opt-in manifest `window_lifecycle: "presentation_checkpoints"` (3–8)
provides generic frame confirmation for any window-worker package. The
host pairs each successful owner draw's serial, monitor and frame with that
monitor's next present; capture, snapshot, read-only and workspace passes,
and privacy-blocked draws never confirm. A monitor pass also copied for
screencopy/mirroring is still presented and confirmable. It retains at most
N checkpoints. On interrupted Close or handoff, it uses the newest confirmed
checkpoint no more than two frames older than the latest draw, otherwise
fails closed without restarting flat. Patched-host exact scene receipts are
authoritative; stock-host confirmation is best-effort. Paper crumple, Move
and Resize opt in. See the [generic lifecycle contract](wasm-effects.md).

The crumple package allows 1,006 faces (native High topology bound
`2·520−2−32`), 12,072 vertices and a 512 KiB worker packet. It pads the
capture by 64 px per side (128 px total cap); poses beyond that padding are
clipped and counted, not faulted. This handles a seeded 444×304 fresh Close
that previously overhung by 32.04 px. Across the 180-run matrix, native
overhang maxima were L/T/R/B 16.4/28.2/13.5/20.9 px
([measurements](../build/paper-regression-hunt/overhang.log)).

Workers cooperatively continue each lane with 128M fuel per quantum, at
most 16 quanta, a 750 ms deadline and an accounted 2 MiB fiber stack.
The guest is built `-O3` with WASM SIMD. Resumptions are not spaced like new
jobs: the host keeps at most 50 ms of unsent time, dropping and counting
excess (live profiler counter and rate-limited log). If wall time exceeds
4× requested duration, the host completes to native Open or erased Close,
not a fault. Publication occurs only when the worker returns; Close cancels
a pending invocation while preserving its last drawn checkpoint
([worker runtime](../src/wasm/)).

The replay matrix
([observations](../build/paper-brief-b-q5/replay/observations.json)) used NVIDIA RTX 5060 Ti
GLES 3.2 and Mesa llvmpipe GLES 3.0. Low, Medium and High seeds 1–10
all exited 0 on both backends (60/60); native and package completion
serials match: 202, except High seeds 1, 5, 6, 7, 9 and 10 at 243 after
flattening. Maximum faces were 467 (limit 1,006).
Low seed 41 Open and fresh/interaction Close raster replay passed at scales
0.75 and 1.5 on both backends
([fractional observations](../build/paper-brief-b-fractional/observations.json)).
Paper Move and Resize to Close at fractional output scale is verified in a private
nested stock Hyprland 0.57.2 session on an NVIDIA RTX 5070 Ti: at scales 0.75
(1200×960 output), 1.25 (1280×960) and 1.5 (1440×960), with fade off and on, plus a
scale-1 control with fade off and on. Hyprland only accepts a scale whose logical
extent is integral, so each scale used an output mode that divides evenly. Each
preceding motion produced one scene-confirmed handoff, Close worker rasters followed
it, and there was no refusal, native fallback or flat intermediate frame. This is
lifecycle and visual evidence, not phase-matched native parity. The same eight
scale and fade cases also passed on Mesa llvmpipe GLES 3.0 in the private KVM guest
on vkms (1920×1440 output; `tests/nested/private_vkms_hypr_evidence.py --paper`),
using periodic physical snapshots instead of a lossless recording, so a flat frame
between samples cannot be excluded there. One case (scale 1, fade on) failed its
first run on a snapshot-timing precondition and passed on rerun
([NVIDIA nested observations](../build/paper-brief-b-fractional-close/);
[Mesa guest evidence](../build/paper-brief-b-fractional-close/mesa-gles30-vkms/);
`tests/nested/paper_close_package_evidence.py --scale`).
Motion handoff/replay evidence and malformed v3 rejection are recorded in
([handoff logs](../build/paper-brief-b-handoff/)).

Native High settling now has a safe final flattening phase in the shared
native/WASM solver ([implementation](../src/window/paper/PaperCrumple.*)).
It starts only after nominal Open end and 50 ms of consecutive quiet,
contact-constrained ticks with current and previous poses within 0.25 px
of rest and both projections passing the existing safety check. It blends
to rest over 125 ms, safety-checking each candidate before commit; a
rejected candidate returns to physical solving, and reversal clears the
phase. Same-math traces are bitwise identical in cases that do not enter
it. Instrumented entry measured 0.10–0.21 px displacement, 0.04–0.27 rad
hinge and at most 0.22 px/s; safety held at every blend step
([instrumentation](../build/paper-brief-b-flatten/instrument/)).

Live witnesses
([witness](../build/paper-brief-b-q5/witness/)) passed interrupted
Open→Close and Move→Close, stock and patched, at fade 0 and 1: all eight
cases passed with zero flat intermediate frames. Patched provenance is
exact (Open serials 420/419, Move 112/79); stock provenance is best-effort
(Open 424/256, Move 77/76). Fresh Close and Resize→Close were not rerun in
this round; their last passes are in
([prior witnesses](../build/paper-brief-b-q3/)).
The patched Hyprland aid is private, not upstream
([patches](../tests/nested/fixtures/continuation_witness/)).

The inline shared 3D hypot reduced math imports per slice from 51,755 to
7,617; matched late-Close WASM cost fell from 11.3 to 7.9 ms/slice, versus
about 4.7 ms native. A full shared-libm plus contact-loop cutover reached
6.3 ms/slice and exact native/guest parity but was reverted: rendered
visual proxies exceeded the old-math range (max edge strain 0.49 versus
0.33 for Low seed 41 Open; residual hinge 0.239 rad for High seed 1 Open)
([visual evidence](../build/paper-brief-b-throughput/visual/)). Fuel
metering remains enabled (~11% cost). Paced fresh 5-second Close measured
7.28 seconds in an earlier quieter single run and 10.5–14.6 seconds over
three runs at load average ~12; timing is load-dependent
([paced runs](../build/paper-brief-b-q5/paced/)). Close still stretches
because native late-Close slices also exceed the 4.17 ms real-time budget.
Close cadence under CPU load (WASM about 1.7× native) and native blur
remain open. `paper-crumple-tests` failed 1,576 checks before this
work. A bounded stall fallback now ends an Open that contact leaves at rest
short of flat, and `test_opening_material_trajectory` bounds the worst-probe
error at 75/85/95% of the opening; the suite passes. Native Paper and default
selections remain unchanged.

**Re-measurement (2026-12-06).** `paper-close-cost` on the current tree
(after the Dec 5 contact-edge cache, render-normal reuse and index-prefix
changes; 320×240 seed 41, 5 s Close, `RelWithDebInfo`, Wasmtime 51, CPU only)
measured serials 1057–1120 three times at 64 slices each: native 6.9–7.7 ms
(p95 7.8–8.7) versus WASM 11.7–13.2 ms (p95 14.4–15.6), a ratio of
**1.69–1.71×**, unchanged from the earlier ≈1.7×. Serials 300–320 measured
2.36× (0.55 ms versus 0.23 ms) and the full Close (serials 2–1201) 1.88×
(WASM 6.68 ms average, p95 17.5 ms; native 3.56 ms, p95 9.9 ms). The machine
was at load average about 15 on 12 threads, so absolute milliseconds are not
comparable to the quiet-machine 7.9/4.7 ms figures; only the ratios are.
Native late-Close slices still exceed the 4.17 ms real-time budget, so Close
still stretches. The ratio is unchanged, so the gap to native is not closed.
No before/after was taken at matched load, so the absolute effect of the
contact-edge cache (shared by the native and guest solvers) is unmeasured. The
scheduler is unchanged: the host still caps unsent time at 50 ms and
completes at 4× duration. The cadence gate remains open.

**Package-local build and sweep changes (2026-12-08).** The contact sweep now
sorts 24-byte keys instead of 56-byte boxes and keeps a compact interval list
(same candidate order and predicates, so the same features), and the Paper
guest is built without `-ffreestanding` (which made `std::sqrt` a call
instead of `f64.sqrt`) and with bulk-memory and non-trapping float-to-int
operations. Interleaved at one load, serials 1057–1120 measured WASM
9.2–9.7 ms against 9.8–10.3 ms for the previous guest (about −7%), and guest
fuel fell from 5.768 G to 5.485 G (−4.9%). Native late-Close slices remain
above the 4.17 ms budget, so the gate remains open. Remaining cost is the
~7,800 swept feature tests per slice, which is shared solver work; with the
32 MiB memory reservation Wasmtime likely keeps explicit bounds checks; a
trial 8 GiB reservation looked faster but was not measured at matched load
and was not adopted (a shared runtime setting). The shared scheduler is unchanged.

**Fade-phase solver changes and the remaining p95 (2026-12-08).** In the
package build only (`HYPRIMATE_PAPER_COMPACT_CLOSE_CONTACT`), once a Close
passes 88% of its duration the contact solve runs 20 elasticity sweeps instead
of 32 (about 3% silhouette difference), and a Close of at least 1 s runs each
solver step over two ticks, with the last four ticks at the normal step so
completion lands on the same tick. The double step shifts folds: silhouette XOR
against the 1× solver reached about 19% in the worst case and was judged
acceptable from a side-by-side render of the shaded Close. The replay gates
for 600 ms Closes do not cover this; `paper-open-package-replay --long-close`
replays a 5 s fresh and bent Close with its own limits (centroid ×2, silhouette
allowance ×1.5, mean colour 32, p95 100), set from measurement because a 5 s
Close already missed the 600 ms limits without the double step.
`paper-close-cost` takes an optional fifth argument, a batch size, that
publishes every Nth slice as the host does when it offers several per tick.

Interleaved at load average 4–5, serials 1057–1120 measured guest fuel
4.55 G → 2.40 G, WASM 7.2 → 3.7 ms average and native 5.1 → 2.6 ms average
(batch 4: WASM 3.4 ms). The averages are inside the 4.17 ms budget; the p95
is not: WASM p95 is about 7.6 ms and native about 5.4 ms. With doubled steps a
step slice costs 4–7 ms native and the slice between steps about 0.05 ms, so
p95 is the cost of one solver step. In the fade a step is narrowphase CCD 56%
(two passes; about 255k swept tests over the 64-tick window, ~4 iterations
each, ~640 instructions per edge-edge iteration), broadphase 17%, contact
impulse iterations 14%, hard-core guard `resolve_impacts` 10%, elasticity 2%.
Step cost varies by about 2.7× with the chaotic crumple state. Tried and not
kept: reusing broadphase candidate pairs across calls (13% more fuel, 15%
slower: re-filtering and re-sorting cost more than the box tests saved), a
single contact pass in the fade (step slices about 2× slower through the
`resolve_impacts` fallback), half the impulse iterations (about 8% silhouette
drift, gain unproven), and hoisting the CCD roundoff bounds (no per-iteration
saving, changes every bit). Not attempted: splitting a step across its two
ticks (would roughly halve p95, but needs a resumable step and delays the
displayed pose by one tick) and caching narrowphase rejections across steps
(at most about 20% of a step). The cadence gate is therefore left open on p95
by decision; the shared scheduler is unchanged.

**Paper retired under waiver (2026-12-09).** Under the accepted relaxation (Close-cadence p95 gate left open by decision; averages inside the 4.17 ms budget; shared scheduler unchanged), the bundled paper package is now the default backend for Open/Close (`window.open|close.options.paper.backend` default `package` in `config/settings.json`) and, through the derived shared default, for Move/Resize (`window.options.paper.backend`). The native Paper renderer remains intact as the flag-selected fallback (`backend = "native"`); no native code was deleted. Verification on the flipped private build (stock Hyprland 0.57.2): `paper_close_package_evidence.py` fresh/Open/Move/Resize passed at fade 0 and 1 (scale 1) and at fractional scale 1.25 fade 1 on NVIDIA GLES 3.2 ([fade-0](/var/tmp/paper-retire-evidence/nvidia-scale1-fade0b/observations.json), [fade-1](/var/tmp/paper-retire-evidence/nvidia-scale1-fade1/observations.json), [1.25 fade-1](/var/tmp/paper-retire-evidence/nvidia-scale125-fade1/observations.json)); Mesa GLES 3.0 (llvmpipe, private VKMS guest) passed Move/Resize-to-Close at 1.25 fade 1 after one first-run Resize handoff-receipt miss that passed on rerun ([guest evidence](/var/tmp/hyprimate-hypr-vkms-vm-ta6pex5e/evidence/summary.json)). A backend-default nested probe confirmed the `package` defaults read back with no backend keys set, the explicit `native` round-trip, and native fallback (with one-time warnings) for a hidden and for a corrupted bundled crumple WASM ([probe](/var/tmp/paper-retire-evidence/backend-default/probe.json)). Cadence spot-check (`paper-close-cost` serials 1057–1120, batch 4): WASM averages 3.55–3.99 ms inside the 4.17 ms budget, p95 7.6–9.8 ms (native p95 also over budget), at load average 7.6–10.8 on 12 threads — a load-affected regression check, not a quiet-machine requalification and not a re-litigation of the p95 waiver.

The [Swarm candidate](../examples/shaders/wasm-swarm/) has same-seed,
same-driver native/package replay for Open, translated Move, fresh Close,
and Close interrupted from Open or Move. Coverage includes capture growth
and shrinkage during motion, tile re-layout without a new population,
and Open motion followed by Close. Native keeps the Open solver during
that motion; a new Move event must not restart its formation.

The earlier [NVIDIA GLES 3.2 replay](/var/tmp/hyprimate-swarm-full.EyqHjp/replay-native-math-nvidia/)
and [Mesa GLES 3.0 replay](/var/tmp/hyprimate-swarm-full.EyqHjp/replay-native-math-mesa/)
preserve expanded-mesh references at scales **0.75, 1, 1.25 and 1.5**.
The current [compact-instance replay](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/originfix-correctness-summary.json)
passes 148 native-raster comparisons per backend, including fractional-origin
Open→Close and Move→Close. CPU uploads match bitwise across backends;
native bounds/status/body and field-instance counts remain checked.
The guest uses bounded native math for binary64 steering, with 6,145
full-state snapshots per variant against native and frozen-source controls.
Renderer-only sizing, trig and piece transforms use existing GLES 3 vertex
instancing; they do not change physics/RNG or require compute extensions.

Resize alone still starts no native Swarm movement; resizing an active
Open or Move re-cuts its tile homes. There is no separate Swarm Resize
effect or native workspace style to port. Workspace transition alone must
not spawn agents; optional window tails during a workspace switch remain
outside this qualification. Fractional device-pixel origins are supported.
Fractional capture extents are **not qualified for retirement** (prompt #1 closed by the bounded-fringe relaxation below, confirmed by the user 2026-12-09; this is not a qualification pass): the shared target extent
helper accepts and truncates fractional dimensions, while the Close bridge and
native Swarm surface retain integral-size constraints. A fixed-scale 1.25×
Move→Close replay sampled at every step leaves isolated antialiased fringe
pixels beyond the 8/255 perceptual limit (at most three pixels, worst single
pixel 88/255, every other pixel within 1/255, identical on NVIDIA and
llvmpipe), so those variants use a bounded-fringe gate (at most six pixels
over 8/255, maximum 128/255, same mean and coverage limits) instead of the
perceptual gate; Open is pixel-exact. Monitor scale changes within one lifecycle
remain unsupported. The [private 1.25× live witness](/var/tmp/swarm-fractional-live-focused-staged/observations.json)
exercised a 551.25×376.25 device-pixel Move→Close on the RTX 5060 Ti:
85 Close draws, no fallback, and exact wallpaper erasure. This witnesses
lifecycle behavior, not phase-matched live visual parity. The exact texture,
layer order and blend factors are documented in the
[runtime contract](unified-runtime.md#swarm-window-rendering-contract).
Earlier [private-compositor qualification](unified-runtime.md#swarm-full-event-qualification)
includes native/package NVIDIA 0.75× Close and six private Mesa software
cases on guest VKMS, including interrupted and protected-source controls.
The current [two-window Move→Close witness](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/originfix-live-summary.json)
passes at 1×/1.25× with fractional origins, no fallback, survivor rearming
and wallpaper erasure. The 32-workload live population comparison is
Move-only, not an Open/Close or paired frame-time proof.

The [actual-native draw comparison](unified-runtime.md#actual-native-swarm-draw-acceptance)
passes all ten visual/lifecycle cases on RTX 5060 Ti and software Mesa.
The latest timed vertex renderer passes all ten Mesa timing cases but
only **8/10 NVIDIA p95 cases**; Open and Move at 440×300 remain outside the
unchanged strict p95 gate. Old wrong-GPU NVIDIA timings are excluded.
The user-approved small raster tolerance does not relax binary64 physics,
security or exact-empty-frame requirements. The user separately accepted
the two small timing differences as non-blocking and closed the
[full-coverage plan](migration/swarm-full-coverage.md); the original strict
timing gate is unchanged. These results do not establish a production native
fallback for the already package-backed Swarm style.

Burn has a **stock-Hyprland** portable package path judged against the
[revised closeout gates](migration/liquid-burn-construction-closeouts.md#revised-burn-closeout-gates),
not the earlier native-parity bar. The user approved the Open motion and found
the updated Close and Move comparisons satisfactory; the human motion review
is complete. There is no separate implemented Burn Resize effect to review.
Stock evidence covers capture exclusion, session lock, output scoping,
stale-work rejection, output removal/recreation, overlap denial, replacement
and repair of painted pixels; unsupported or protected routes fail closed
without falling back to built-in Burn. The package can sample an eligible
original wallpaper source but not lower-scene pixels; it is not claimed to
reproduce all native detached paint. Mapped shader blur for Open, Move and
Resize is refused by the host and uses ordinary compositor presentation. No
further performance optimization is required absent a regression. Native Burn
is not retired.

## Native workspace styles

All rows below are the `workspace` event, not wallpaper events.
[`WorkspaceTurn.hpp`](../src/workspace/WorkspaceTurn.hpp) and
[`WorkspaceTransition.hpp`](../src/workspace/WorkspaceTransition.hpp)
own turn identity, presented position/velocity, retargeting and capture
lifetime. Capture is constrained by monitor, layer ordering, privacy and
output lifetime. Package-qualification details are in the
[runtime report](unified-runtime.md#focused-planet-hop-package);
the table describes the native workloads.

| Style / variants | CPU/state and GPU simulation | Rendering / dependencies | Migration gaps and qualification |
|---|---|---|---|
| **Rotation** — `still`, `morph`, `background`, `wallpaper` gap fills; optional static overlays. | CPU direction, journey progress and curve; no persistent GPU simulation. | Circular rigid workspace geometry, wallpaper bridge or background/color/blur fill, optional native HUD; [`RotationRenderer.cpp`](../src/workspace/rotation/RotationRenderer.cpp), [`RotationGeometry.cpp`](../src/workspace/rotation/RotationGeometry.cpp), [`GapFill.hpp`](../src/workspace/rotation/GapFill.hpp). | Qualified phase-locked on NVIDIA GLES 3.2 and exact Mesa GLES 3.0: all four gap fills (still coverage reconstruction, morph wallpaper bridge, background colour, wallpaper blur) in both wallpaper identities and directions, with and without static-HUD replay over HUD-excluded captures; endpoints exact (240 pairs/context). Live static HUD is request-timed NVIDIA evidence only. Live HUD popups and HUD backdrop blur during turns are witnessed live on NVIDIA GLES 3.2 for all four gap fills (recorder phase-aligned offset search; mapped popover pixel-identical in the aligned box, Top-panel blur transition on both routes; see the runtime report). Live Mesa popup/blur remains unwitnessed. Non-1x scales verified live on NVIDIA at 1.25x and 1.5x (all gap fills) and 2.0x (still); below 1x and above 2x unverified. Per-style timing measured on NVIDIA (draw-interval p50 within 3% for all fills; p95 within for morph/wallpaper, inconclusive for still/background; submission p50 native 0.043-0.046 ms vs package 0.101-0.132 ms) and in the private vkms guest on Mesa llvmpipe (diagnostic scope only: package draw-interval p50 outside the 3% margin for still/morph/background, inconclusive for wallpaper). Retirement-grade presentation timestamps are not obtainable on the available routes (nested NVIDIA: zero timestamped samples; vkms: guest-kernel flips under llvmpipe only). |
| **Cube `solid`** | CPU path, tilt and zoom from variant-specific settings; no GPU simulation. | Source and destination composite textures on outside faces of a solid cube using mesh/material and perspective; [`CubeMesh.cpp`](../src/workspace/cube/CubeMesh.cpp), [`CubeMaterial.cpp`](../src/workspace/cube/CubeMaterial.cpp), [`CubeRenderer.cpp`](../src/workspace/cube/CubeRenderer.cpp). | Preserve outer face orientation, seams, winding, direction, mid-turn zoom/tilt and endpoint handoff; measure capture and GPU draw separately. |
| **Cube `inside_out`** | Same turn owner, but its own tilt/zoom settings; no GPU simulation. | Inner room walls, not merely an alias for the outer solid cube; same Cube mesh/material files. | Validate room-facing geometry, texture orientation, clipping, perspective, reversal and endpoint continuity separately from `solid`; comparative performance unmeasured. |
| **Planet Hop** — layouts `focused`, `monitor`, `all`, `solar_system`; window `surface`/`floating`/`fade`, overlay `world`/`hud`/`fade`. | CPU workspace inventory, scene/camera and curved journey, thumbnail scheduling and endpoint refresh; no portable GPU simulation. | Layered wallpaper, shells, surface mesh, separately captured floating windows, optional stars, atmosphere, lighting, clouds and depth; optional libpng depth map. Inactive previews are GPU thumbnails, at most one capture per output frame and two million texels per journey. [`PlanetScene.cpp`](../src/workspace/planet_hop/PlanetScene.cpp), [`PlanetGlPasses.cpp`](../src/workspace/planet_hop/PlanetGlPasses.cpp), [`WorkspacePreviews.cpp`](../src/workspace/WorkspacePreviews.cpp), [Planet Hop internals](style-internals.md#planet-hop-capture-safety--renderer-profiling). | Requires multi-world inventory and multi-pass/layer capture beyond two static endpoint samplers. Preserve live boundaries, native HUD/blur, capture protection, output ownership, spring response and third-destination queue; test all layouts and quality/feature combinations. Offscreen profile command exists below, no migration comparison. |
| **Lava** — `cooling_flow`, `basalt_flow`, `pahoehoe`, `crust_plates`; `melt_with_workspace` or `burn_up`. | CPU inherits `workspacesIn` timing/direction and packs material parameters; shader-generated flow is not a persistent fluid simulation. | Full-scene endpoint textures and procedural fragment material; `burn_up` additionally uses before/after-window and overlying-coverage capture planes. [`LavaStyle.hpp`](../src/workspace/lava/LavaStyle.hpp), [`LavaCapture.cpp`](../src/workspace/lava/LavaCapture.cpp), [`LavaRenderer.cpp`](../src/workspace/lava/LavaRenderer.cpp), [`LavaShaders.hpp`](../src/workspace/lava/LavaShaders.hpp), [Lava internals](style-internals.md#lava-capture--renderer-inspection). | Qualified on 2026-12-08: paired four-variant native/package RGBA8 matches on NVIDIA GLES 3.2 and exact package endpoints on Mesa GLES 3.0 across both modes, both directions and six phases; `burn_up` uses before/after-window and full-shell capture planes, live-witnessed with protection and queued-turn controls. Preserve all four materials, both directions and behaviors, native spring/Bezier timing and special-workspace restrictions. Cutover checks (2026-12-09, stock Hyprland 0.57.2 nested, `burn_up` package, [`lava_cutover_evidence.py`](../tests/nested/lava_cutover_evidence.py); [/tmp/lava-cutover-nvidia-main3](/tmp/lava-cutover-nvidia-main3/observations.json), [/tmp/lava-cutover-nvidia-larger](/tmp/lava-cutover-nvidia-larger/observations.json)): on NVIDIA GLES 3.2, scale (1.25) and transform (90°) changes mid-turn landed with 17/16 authored frames in the interrupted leg and full 86-frame turns after restore; presentation callbacks fired throughout (86 samples, p50 16.68 ms) but were untimestamped in the nested route, so no presentation-timing claim follows; plugin unload/load mid-turn landed via native fallback in flight (0 authored frames, unload receipt logged) and the reloaded runtime drew the next turn (50 frames) — stock Hyprland exposes no direct EGL context-loss injection, so context replacement is verified only to that extent (plus second-output creation during a turn, below); an interactive gesture completed through the package (50 frames) while the cancel-retreat leg used Hyprland’s native gesture completion (0 authored frames) and stayed on the source; a protected (`no_screen_share`, verified true) source declined the authored capture (0 frames, native landing) and the following turn drew again (50); a special-workspace toggle showed/hid cleanly and the next turn drew (50); at 1920×1440 burn-up drew 87/86-frame turns, and a second output turned concurrently drew 171 frames with both monitors landed on their destinations. On Mesa GLES 3.0, the same checks all passed in the existing private KVM/vkms route via `private_vkms_hypr_evidence.py --lava-cutover` ([guest evidence](/var/tmp/hyprimate-hypr-vkms-vm-vp4i6vs5/evidence/observations.json)): scale/transform legs landed and subsequent turns drew 20/27 frames; callbacks had 20 timestamped presentation samples and zero untimestamped events; reload fell back natively in flight and the reloaded runtime drew 27 frames; the completed gesture drew 23 frames while cancel-retreat used native completion; protected capture declined and recovered (0 then 20 frames); the special-workspace case recovered (20 frames); 1920×1440 turns drew 9/15 frames and concurrent second-output turns drew 64 frames. The guest second output was headless after Wayland-output creation was unavailable on its DRM route; this is software/vkms, not physical-display evidence. Retain the native renderer; NVIDIA nested timestamped presentation, direct context-loss injection and authored gesture-retreat frames remain limitations carried into Brief I. |

The `scene_stack` profile now gives Planet Hop wallpaper-only images,
per-stage coverage and bounded refresh history for each endpoint.
`window_coverage` cannot substitute for it: the `before_windows` image
already contains the bottom shell, which Planet Hop lights and positions
independently from the wallpaper. Named private depth supports the native
opaque/body and read-only foreground ordering. The live-layer variant matches
stationary HUD for focused surface and fading windows. The Planet scene/item
path additionally has phase-locked native/package replay for wider layouts,
anchored windows and visible inactive previews on NVIDIA GLES 3.2 and Mesa
GLES 3.0. Private Hyprland witnesses cover all three layouts and monitor HUD,
including output removal, queued navigation and late protection denial.
Wide-layout material parity is now at the same level as focused (both wide
manifests declare the 18 material parameters; parameterized package-locally
and verified phase-locked on NVIDIA GLES 3.2 and Mesa llvmpipe GLES 3.0,
2026-12-09). Animated HUD blur/popups during a hop have host live-layer
replay (Bottom -> Blur -> Top -> Overlay -> Popups) but no phase-locked live
evidence on either driver; stationary live shells are witnessed live, and
unsafe or non-opted-in HUD falls back to native presentation (see the
runtime report, Wide material parity section). The hardware floor for pixel
equivalence is software GLES 3.0 (Mesa llvmpipe, 1.13x offscreen
package/native at 160x100); nothing below GLES 3.0 is claimed. End-to-end
performance parity remains a separate gate; retain the native renderer.

## Timing, state, safety and candidate design

* Native open/close and workspace durations are milliseconds, with zero skipping the plugin transition; Liquid and Swarm can retain natural timing. Defaults and overrides are documented in the [Wiki Configuration Reference](https://github.com/JustinBacher/hyprimate/wiki/Configuration-Reference) and `config/settings.json`. Burn's debris/ground and Bubble/Smoke tails can outlive the window timeline; stop scheduling only when the independent visual state settles. Window `step_clock` rejects invalid/long elapsed intervals and repeated stalls rather than blindly catching up ([`WindowAnimationClock.cpp`](../src/window/WindowAnimationClock.cpp)).
* One mapped presentation owns a raster/timeline at a time. Movement or resize can end an opening; closing can retain existing style state or interrupt and reacquire another style. Resize precedence, reload generation pinning, held versus settled motion, same-frame handoff and read-only capture/replay are observable behavior, not cosmetic details. [`0003-window-animation-state-ownership.md`](adr/0003-window-animation-state-ownership.md) documents deferred release while draws borrow state.
* Workspace reversal is based on the **last presented** position and velocity, not an unpresented speculative frame; source/destination bindings remain stable. Third-workspace requests queue legs. Planet Hop uses an 800 ms default total journey independent of skipped workspace count; Lava inherits native animation timing. Capture failures, session lock, `no_screen_share`, output changes, stale queued passes, protected fadeouts and blur incompatibility must preserve compositor ownership or the documented safe fallback, never expose retained protected pixels. See [Planet Hop capture and safety](style-internals.md#capture-and-safety) and [Lava capture behavior](style-internals.md#capture-behavior).
* Generic v1 packages provide typed private persistent/transient fields, ping-pong and initialize/update kernels; rendering samples fields. Native GLES compute and the GLES 3.0 SLIBS raster route share the portable kernel ABI, with no host readback required for presentation. Kernels lack scatter writes, atomics, shared memory and barriers; resource budgets and context ownership apply ([compute guide](compute.md)). These constraints are material for neighbourhood contact, variable topology, choreography, cross-window/screen state and compositor-owned captures. A built-in can remain CPU/stateful or use existing raster feedback where that is the better fit; benchmark instead of assuming GPU wins.
* Proposed qualification: inventory and retain the reference, specify per-event inputs/outputs and authorized resources, prototype only representable passes, then compare seeded intermediate frames, geometry, alpha/blur, layer ordering, endpoint and native handoff under normal and interrupted timelines. Exercise reverse/cancel/third destination, multiple outputs/scales, protection/lock, resize, reload, stalls and unload. Measure cold setup separately from warm CPU submission, GPU completion, capture, memory and presentation cadence; record resolution, GPU/driver, workload, sample counts, percentiles, uncertainty and failed controls. No current qualification result is implied.

### Geometry migration constraints

| Native workload | Actual index behavior | Package requirement |
|---|---|---|
| Cloth | Grid connectivity is fixed, but `project_sheet` reorders 6,272 triangles by depth. The indexed path streams 37,632 index bytes every draw. | Preserve the order. Expanded vertices work but increase the window payload from 89,616 to 301,056 bytes before the shade pass. Measure the compact path with validated mutable indices rather than assuming expansion is equivalent. |
| Construction close | Floor culling and crop clipping rebuild and compact the emitted triangles. Up to 66,912 bytes of 16-bit indices are submitted per mesh. | Preserve compact ordered uploads and the active index prefix. Open/move already fit instanced quads. |
| Paper | Open/close can split or collapse simulation faces; the material expands four draw triangles per published face and submits no indices. | CPU connectivity belongs in guest simulation state. Rendering can use the same expanded mesh and draw prefix, or immutable repeated local indices. |
| Burn | Flat/curl topology is fixed; debris changes the active draw/instance counts, not index values. | Use fixed geometry and dynamic draw counts. Environment and independent debris lifetime remain separate gaps. |

### Window lifecycle is a separate migration gate

* **Liquid** can render with the existing indexed mesh and a 0-or-576-vertex
  meniscus prefix. It cannot yet reproduce native visual ownership: the
  240 Hz solver drives the real opening window before layout/damage, carries
  the current pose into close, relocates the presentation over an authorized
  fadeout and settles on physical state rather than a mandatory fixed timer.
  Host-side placement must remain separately authorized from sampling.
* **Swarm** preserves its agents and RNG across sampled Open motion,
  active Move resize and retained Close; replay also checks natural regrouping
  and exact docking after translation. The
  [rendering contract](unified-runtime.md#swarm-window-rendering-contract)
  specifies source-over pieces, additive standing fields, destination-alpha
  masking, bounded instancing and the native `2 × rounded width + 2` layer.
  Native projection and the package share
  [`SwarmGeometry.hpp`](../src/window/swarm/SwarmGeometry.hpp)
  without copying vertex streams. The edge-set ABI supplies seeded spawn
  and departure sides. Remaining source-crop, workspace-tail and timing
  limits are listed in the qualification above.
* **Bubble** can reuse its native 512×32 thin-film table as an ordinary
  [RGBA16F asset](unified-runtime.md#half-float-material-tables). Its window
  material needs bulk Project-owned uniform blocks and exact
  destination-over for companions behind the membrane. Existing mesh
  inputs can carry the original droplet, curl, and microbubble geometry.
  These are separate from two host integration limits:
  * Stock Open and Move can use a bounded, repainted lower-scene crop at the
    owner's z-position, not original or processed wallpaper. A native Close
    from rest has no such image; an interrupted native Close can retain the
    last mapped copy. The portable stock route does not reuse it across Close.
    See [stock Bubble backdrop](unified-runtime.md#stock-bubble-backdrop).
  * CPU-emitted glass deposits and wakes survive their window pose. They draw
    below a live owner or after windows otherwise on independent monitor
    clocks. Source-free wakes are witnessed; a production detached output
    lease remains gated by capture exclusion and retirement requirements.
    See the [continuation contract](window-continuations.md) for placement,
    replay and trust boundaries.
* **Smoke** retains its ordinary 22-pressure-iteration raster candidate and
  native renderer. The reproducible offscreen fixture now compares all 988
  frames of Open, inset Open, Move, Resize and Close at two output sizes
  against the unchanged native material on the required RTX 5060 Ti and
  actual Mesa GLES 3.0. See the metrics, exact-source manifests and limits in
  [the retirement ledger](unified-runtime.md#smoke-retirement-gate).
  This qualifies that synthetic material comparison, not live workspace,
  fractional-scale, clipping/protection or presentation behavior.
  Historical stock-Hyprland fractional and workspace witnesses retain their
  route/state scope, but their request-timed captures are not phase-locked
  visual comparisons; the loaded-plugin-to-current-source provenance is
  also incomplete. They do not close the current-source visual gates.
  A separately pinned, unpublished integration candidate also passed
  offscreen private capture, pending-newer committed replay and complete
  natural Open/Move/Resize/Close comparisons at 1.0, 0.75 and 1.5 on both
  backends. The ledger distinguishes these component proofs from live
  compositor qualification; capture runtime publication remains pending.
  The historical RTX 5060 eight-pair timing cohort missed the 3% gate;
  newer same-process package A/B measurements remain diagnostics, not a
  replacement confidence interval. Stock-host workspace/live fractional
  verification, concurrent costs, capture/completion, presentation,
  missed-refresh and peak-memory gates remain open. Pressure-12 is an
  approximate experiment, not the default or a qualified replacement.
  A newer [5070 Ti / Mesa component cohort](unified-runtime.md#smoke-retirement-gate)
  rebuilt the GLES core with the current storage/private-header pair. On each
  backend, 1,386 true-native frame comparisons passed at 1/0.75/1.5 with max
  RGBA8 error 1/255; 2/4/8-owner isolation and five private workspace/replay
  controls passed. Three workspace controls were exactly empty on both routes;
  only next/staged were nonempty visual witnesses. This is not complete host
  publication, live workspace/scaled qualification or concurrent-cost proof.
  The N=8-per-state draw measurements still miss performance targets: p95
  passed only 1/6 on the 5070 and 2/6 on Mesa; no paired 3% CI is established.
  A separately pinned complete plugin also passed stock-0.57.2 **headless**
  5070 fractional lifecycle/four-owner survivor controls and all 12 native/package
  workspace policy/forward/reverse/cancel controls. These verify route and geometry,
  not phase-locked pixels, current complete host publication or native-relative
  performance; a headless output supplies no kernel presentation clock.
  **Do not retire native Smoke or change the defaults.**

  **User decision (2026-12-04):** NVIDIA GLES timing is accepted as
  sufficient for Smoke; the user directed that remaining effort go to Mesa. This
  records acceptance of the RTX 5070 Ti timing result (p95 passed 1/6 cases),
  as with Swarm's accepted exceptions. It waives no other gate and does not
  change the strict p95 criterion, which Mesa also still misses (2/6). Mesa
  timing, live phase-locked visuals, hardware presentation, concurrent cost,
  missed-refresh and peak-memory gates remain open.

**Proper Mesa remeasure (2026-12-08):** at 417 paired samples per
case with interpolated percentiles and a native A/A control, Mesa
p95 passes 4/6 bins and no bin's p95 exceedance is statistically
distinguishable from native-vs-native variation (see
unified-runtime.md#smoke-retirement-gate). Criterion unchanged;
native Smoke not retired.

  **User decision (2026-12-08):** the Mesa-llvmpipe p95 criterion for
  Smoke is waived, as NVIDIA timing was accepted on 2026-12-04,
  based on the proper remeasure above (no bin's p95 exceedance
  statistically distinguishable from native A/A variation). Other
  Smoke gates remain open; native Smoke is not retired.

  **Live phase-locked visuals and hardware presentation (measured
  diagnostic, 2026-12-09):** stock Hyprland 0.57.2 nested on the RTX
  2070 SUPER with the frozen capture-v3/capture22 pair recorded
  screencopy Open/Close around a static fixture window; drawn frames
  149/149 and 131/132 native/package with 0 late draws, alignment
  derived by a sharp offset search (off-by-one 3-5x worse), aligned
  mean differences 0.041/255 (Open) and 0.117/255 (Close) with
  pixel-identical settled frames. No NVIDIA hardware presentation
  clock was obtained (0 timestamped samples nested/headless; no
  connected outputs on the 5070 Ti/5060 Ti; 2070 outputs owned by the
  desktop; host VKMS blocked on EGL matching/DRM master). Evidence:
  `/var/tmp/smoke-live-phase-locked-v1/report.md`. Native Smoke is
  not retired.

**Prompt closure:** #17 was closed in-session (2026-12-09) for live Open/Close visuals plus presentation-clock blocker documentation; Move/Resize phase-lock and the hardware presentation clock remain retirement sub-gates.

  **Current-source live phase-locked visuals (measured diagnostic,
  2026-12-09):** distinct from the frozen capture-v3/capture22 record
  above, all four phases were re-recorded on current builds (plugin
  `646cd0f7...` at commit `3e82237`, freshly built ordinary package) —
  Open/Move/Resize/Close in one lifecycle per route under stock
  Hyprland 0.57.2 nested on the RTX 2070 SUPER (NVIDIA GLES 3.2).
  Drawn frames native/package were 149/149, 260/260, 320/273 and
  131/132 with 0 late draws; offset-search aligned mean differences
  (/255) were Open 0.118 (worst 0.280), Move 0.304 (worst 3.022,
  early-translation frames), Resize 0.368 (worst 1.930, early frames;
  273 compared) and Close 0.888 (worst 2.537, mid-dispersal, from the
  resized 690x385 geometry); settled frames are pixel-identical in all
  phases. Early Move/Resize and mid-Close divergence on current source
  remains open and is not a parity pass. Mesa GLES 3.0 live phase-lock
  is blocked (nested es30 renderer-constructor abort; host vkms device
  matching/DRM-master permission). Accepted NVIDIA timing and the
  Mesa-llvmpipe p95 waiver are unchanged. Evidence:
  `/var/tmp/smoke-live-current-v1/report.md`. Follow-up diagnosis
  (2026-12-09) fixed a shared `Smoke.cpp` subnormal-tail bug on
  `m_pending`/`m_resize_pending` (rebuilt plugin `985c8515...`,
  `simulation.wasm` `08ff97ae...`, regression test in `SmokeTests.cpp`)
  that kept native Resize stuck active and contaminated v1 Close, and
  isolated the remaining Move/Resize spikes to multi-step IPC sweep
  jitter and single-frame `>50px` teleportation across `4 * SUBSTEP_SECONDS`.
  Post-fix RTX 2070 SUPER reruns settled cleanly on all four phases:
  single-dispatch Resize dropped to 0.155 mean / 0.747 worst (250/251
  draws, v2) and Close to 0.026-0.106 mean / 0.336-0.569 worst (131/132
  draws, 0 leftover Resize draws, v2/v3); with stock `windowsMove`
  enabled (v4), drawn frames matched within 1 across Open 149/149 (mean
  0.072), Move 255/254 (mean 0.190, median 0.043), Resize 266/267 (mean
  0.401, median 0.171) and Close 132/132 (mean 0.343), with
  pixel-identical settled frames and early Move/Resize peaks (3.48/3.21)
  coinciding with 1 late draw interval on package. Native Smoke is not
  retired.

  Concurrent-owner cost, missed refresh and peak memory were measured
  diagnostically from the historical RTX 5060 Ti eight-pair cohort
  (see [the retirement ledger](unified-runtime.md#smoke-retirement-gate)):
  package/native frame-CPU p50 ratios at 1/2/4/8 owners were
  1.077x/1.111x/1.180x/1.136x, timestamped missed refreshes were
  unavailable on both routes (0 timestamped samples; late draw intervals
  5/8,906 native versus 4/8,906 package), and peak sampled compositor RSS
  differed by a 1.003-1.004x median ratio at 1/2/4/8 owners with the GPU
  resource peak unmeasured. These are descriptive ratios, not a 3% gate
  result, and physical presentation/VRAM gates remain open.

**Prompt closure:** #16 was closed in-session (2026-12-09) on this historical-cohort diagnostic basis; the physical presentation/VRAM sub-gates above remain open.

  Later changes not otherwise reflected above (2026-12-05): a reentrant Close
  advancement fix in the window animation core (`177c29d`); Bubble optical
  scaling derived from generated film-table metadata for both portable
  packages with the native comparator aligned (`9874d3b`); Planet Hop package
  capture reconstruction shared across package variants (`5ba1c00`); and Swarm
  parameter-update and replay-layer sizing fixes (`90bd1c7`, `e963713`,
  `143ddff`). None of these change a qualification status or retire a native
  renderer.

## Evidence and reproducible entry points

These are existing commands/artifacts, **not commands run for this inventory**. They require matching built artifacts, drivers and the dependencies described in their source documentation; use fresh private output directories and inspect their provenance and failed cases. Do not infer current parity from an older or synthetic result.

```sh
# Private window visual exploration; Alt+drag and Alt+right-drag drive move/resize.
tests/nested/run.sh --no-build --style burn
# Burn private captures and optional recording.
/usr/bin/python tests/nested/burn_evidence.py build/burn-review --record
# Construction blur: opening, carry, resize, close.
python3 tests/nested/construction_blur_evidence.py /tmp/construction-blur-proof --plugin /absolute/path/hyprimate.so
# Workspace keyboard, forward/reverse/cancel/interruption/continuous; native/disabled/rotation only.
python3 tests/nested/workspace_swipe_evidence.py --plugin build/hyprimate.so --probe build/workspace-swipe-probe.so --out /tmp/hyprimate-swipe-evidence
# Synthetic workspace renderer captures/profiles, excluding compositor capture and display.
EGL_PLATFORM=surfaceless build/lava-renderer-tests --capture /tmp/hyprimate-lava
EGL_PLATFORM=surfaceless build/lava-renderer-tests --profile
EGL_PLATFORM=surfaceless build/planet-renderer-tests --profile 2560 1440 120
# Private generic package/window and wallpaper integration, not native-effect parity.
python3 tests/nested/shader_evidence.py build/shader-window-evidence --plugin build/hyprimate.so
python3 tests/nested/wallpaper_evidence.py build/shader-wallpaper-evidence --plugin build/hyprimate.so
python3 tests/nested/environment_evidence.py build/shader-environment-evidence --plugin build/hyprimate.so
# A/B indexed versus expanded native window mesh, with a private parent and selected device.
tests/nested/indexed_mesh_bench.sh --style cloth --rounds 3 --seconds 20 --windows 1 --private-kwin /dev/dri/renderD128 --out /tmp/hyprimate-indexed-bench
```

* [Paper investigation](paper-crumpling-investigation.md) records historical native and prototype timings, memory, nested clips and limitations. For example an intermediate 1280×720 physically crumpled pose measured 0.142 ms CPU submission / 0.195 ms GPU query per draw for one window on RTX 2070 SUPER, excluding simulation, capture, final host composite and vsync; it is not a current end-to-end frame time. The investigation also records a 433 ms displayed hold missed by endpoint checks.
* [Construction internals](style-internals.md#construction-art-blur--private-review) identifies paired native recordings, scale, hashes, blur and privacy limitations; [Burn internals](style-internals.md#burn-portable-package--private-desktop-review) describes private PNG/video and `measurements.json` outputs. Root demo videos are visual examples, not controlled parity baselines.
* [Portable compute benchmarks](compute-benchmarks.md) report a bounded offscreen stencil/particle microbenchmark with validated rows, not timings for native styles. Its nested one/four-instance comparison and matched unused-feature baseline failed noise/drift gates; no accepted native regression or physical-display latency result follows. [Shader benchmarks](shaders.md#architecture-and-performance) concern generic packages, not built-in migration. Other per-style comparative performance and parity remain unmeasured unless a specific cited report says otherwise.

### Current Smoke material reference

The native CPU solver test passed. The same deterministic material fixture
passed on NVIDIA GLES and Mesa forced to GLES 3.0, saving 841 frames per
backend. [Selected edge, interior, and resize frames](/var/tmp/hyprimate-native-smoke.wmSMRH/oracle/native-paired-material.png)
and [pixel deltas](/var/tmp/hyprimate-native-smoke.wmSMRH/oracle/material-pixel-deltas.json)
compare native against native. The 99th-percentile maximum RGB-channel
delta across each of the four selected frames was 1–17 out of 255 over
the union of non-backdrop pixels. This shows native floating-point
differences across drivers, not tolerance for reducing solver or trail
quality.

The fixture's synchronized 1920×1080 material step plus composite averaged
0.31 ms/frame on NVIDIA and 38.05 ms/frame on software Mesa over five
samples. These are offscreen reference measurements, not compositor
timings or a qualification threshold. Reproduce with
`EGL_PLATFORM=surfaceless build/smoke-material-tests --capture-dir <existing-directory>`;
use disk-backed storage for the full capture.

### Current Bubble material reference

The deterministic native material fixture saved 15 top-down RGBA frames
per driver on NVIDIA GLES 3.2 and Mesa llvmpipe with actual GLES 3.0.
It covers several moving membrane aspect ratios with and without a
synthetic backdrop, a four-hole/seventh-mask rupture, a formation
companion, independent and combined film/microbubble draws, and four
opening samples at 0.25 s intervals (seed 42). The fixture preserves
alpha for comparison rather than adding a solid background.

[Visual pairs](/var/tmp/hyprimate-native-bubble.OnX2fu/native-cross-driver.png)
and [numeric comparison](/var/tmp/hyprimate-native-bubble.OnX2fu/native-cross-driver.json)
are native versus native, not package parity. At the 99th percentile of
the per-pixel maximum RGBA channel delta over nonzero-alpha pixels, the
formation companion differed by 2/255, but individual moving cases
differed by up to 79/255. Compare a future package with the native
reference on the **same** driver. A raw fixture does not certify lower
scene authorization, z-order, output lifetime, or private compositor
frame time.

```sh
cmake --build build --target bubble-material-tests
mkdir /tmp/bubble-ref
EGL_PLATFORM=surfaceless build/bubble-material-tests --capture-dir /tmp/bubble-ref
```

For the Mesa lane, also set `MESA_GLES_VERSION_OVERRIDE=3.0`,
`LIBGL_ALWAYS_SOFTWARE=true`, and `__EGL_VENDOR_LIBRARY_FILENAMES` to the
local Mesa EGL vendor JSON, then pass `--require-es30`.
