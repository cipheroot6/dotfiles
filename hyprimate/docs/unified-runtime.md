# Unified effect runtime: qualification milestones

The [native capability and migration matrix](unified-native-matrix.md) lists the references to preserve. The package runtime supports WASM CPU stages, portable compute, private depth, dynamic geometry and authorized workspace capture. Cube, Lava, no-HUD Rotation, focused Planet Hop, scoped Liquid and Smoke, device-aligned Swarm Open/Move/active resize/Close, and worker-backed Cloth movement have ordinary package candidates. **Paper is retired under its accepted waiver (2026-12-09): the bundled paper package is the default backend for Open/Close/Move/Resize, including fractional scale, and every normal build installs it (since 2026-12-11); the native renderer remains intact as the flag-selected fallback (final removal is a later step). Liquid is retired only for its qualified cases (2026-12-10): standard-edge Open, translated Move and fixed Close default to the package, and built-in Liquid remains for recentered Close, custom edge rules and independent Resize. Swarm was already package-only. Construction is retired package-only (2026-12-11): every event runs through its bundled package, with no built-in renderer or backend switch in production ([record](#construction-package-only-cutover-2026-12-11)). Bubble, Burn, Cloth, Cube, Lava, Planet Hop, Rotation and Smoke keep their native defaults for the reasons in the [scoped package-default review](#scoped-package-default-review-2026-12-10).**

**Evidence links:** This qualification log references temporary `/tmp` and `/var/tmp` artifacts from the original local runs. Those files are not included in the repository, so the absolute links will not resolve for other readers; this document records the qualification narrative, not checked-in copies of that evidence.

```mermaid
flowchart LR
    A[effect.json and assets] --> B[Package validation and program preparation]
    B --> C[Independent instance]
    C --> D[Live tick: initialize once, then update]
    D --> E[Ordered WASM, compute and raster passes]
    E --> F[Render from committed simulation state]
    C -->|Read-only capture| F
    E -->|Fault| G[Retire instance; adapter applies safe fallback]
```

The [stock compositor-owned blur adapter](shaders.md#native-blur) now covers
synchronous, worker and normalized-worker mapped color/shape pairs, plus
authorized fixed posed Close. Only raster replay is duplicated; simulation,
uploads, worker promotion and handoff remain single-owner. Hyprland owns the
backdrop, blur and final composition. This does not add stock recentered source
proof, normalized Close, blurred worker-predecessor handoff, capture re-render
qualification or an exact scene receipt. Historical measurements below retain
their original build scope.

## Contract and ownership

* **One schedule.** The version 2 CPU stage extends the existing phase order. It publishes typed parameters, complete buffers and compute fields, or a validated index-stream prefix. Rendering uses the existing GLES meshes and raster stages. Portable dispatch, hazards, backend selection and field sampling stay in the compute library; WASM sees no GL object names and cannot request readback. Version 1 and GLSL-only content do not instantiate WASM.
* **One owner per instance.** The prepared GLES program generation holds the immutable compiled module. Each instance owns its store, parameters, declared mutable GPU resources and current phase state. Synchronous CPU output bytes are borrowed through the host call. The opt-in [worker profile](wasm-effects.md#window-worker-profile-v1) instead seals a bounded packet and leaves upload and commit to the compositor. Ping-pong swaps occur after a producing invocation succeeds. There is no guest-memory snapshot.
* **Live versus replay.** Initialization and update consume only a live authorization. Duplicate or older ticks are ignored; replay skips the entire simulation schedule and uses committed frame uniforms, parameters and resources. A fault after a write is **not** rolled back by copying buffers or guest memory; the whole effect instance becomes unusable. A new successful allocation may replace it. Existing compositor adapters remain responsible for source authorization, protected content, fallback and keeping an already-submitted host target from being drawn over on failure.

* **Explicit source samplers.** For window-source raster shaders,
  `hypr_sample_source(vec2 uv)` remains the high-precision one-argument helper.
  The distinct two-argument overload
  `hypr_sample_source(lowp sampler2D src, vec2 uv)` samples an explicitly bound
  low-precision source; package authors declare that binding as
  `uniform lowp sampler2D u_window;` and map it to the named `source` input.
  Both forms retain the runtime's source authorization, privacy, crop, snapshot,
  alias, lock and export guards.
* **Resize and retirement.** Keeping the same resolved resource extents preserves the instance. Ordinary storage-changing resize or context replacement uses a fresh instance; release destroys the store without a guest callback. Synchronous window lifecycles can resize transient raster textures on an owning draw without replacing their WASM store or dynamic buffers. The extent comes from the projected capture and scale, not rounded frame uniforms; replay keeps committed storage. Persistent histories, worker profiles and compute-dependent storage do not gain a generic state-preserving resize path. Workspace and wallpaper still use the existing target-specific authorization and capture policies. No package can opt into more resources based on its installation path.
* **GL lifetime.** GPU objects remain owned and retired on the active GLES context as before. Typed uploads reuse portable field storage; generated vertex/instance buffers use a restored generic GLES buffer binding. Guest callbacks cannot issue arbitrary GL commands. No normal-path readback, filesystem read, or shader/module compilation occurs during a tick.

See [WASM authoring](wasm-effects.md) for the manifest, ABI and dynamic topology, and [depth-tested geometry](shaders.md#depth-tested-geometry) for package-owned private depth. Remaining gaps in the matrix include richer depth/layering and window lifecycle, additional authorized scene inputs, and environment publication. The worker packages cover fixed-size translation, a normalized Resize profile, and scoped Paper Open; they do not replace all native Cloth or Paper paths.

### Isolated window capture projection

Synchronous window lifecycle v1 packages may opt in to
`window_lifecycle.capture_projection`. Its `project` names an exported
`() -> i32` CPU function; `model_parameters` names existing typed parameters
written by Observe, and `history_parameters` names existing typed parameters
private to capture. Names are unique, and history is disjoint from the model
and normal Project outputs. Observe must write every declared model value;
the host publishes the complete validated model and observation atomically
after Observe succeeds, before any owner Project or promotion. Capture can
therefore use the latest successful observation even when an owner frame is
still staged. Parameter reads use absolute manifest indices. Writes use
invocation-local output slots: Observe uses its declared output order, and
capture Project uses normal Project outputs first, followed by history in
declaration order. Existing type, range and finite-value checks apply.

This capability is limited to synchronous lifecycles with GPU-owned mutable
graphs; worker or normalized lifecycles, continuation producers, and mutable
CPU-generated mesh or buffer outputs are not admitted. A lazy private WASM
store and GPU lane share immutable prepared assets with the owner, but not
the owner's mutable guest or GPU state. History starts at manifest defaults.
Capture Project reads the actual authorized capture observation and the
published model; it stages its outputs, pose and private history. They commit
only after a successful private raster and state restoration. A projection
or draw failure discards the entire private lane, including its store and
history; a later permitted capture starts fresh. Program, context or resource
invalidation resets the lane, and owner retirement destroys it.

Capture is a distinct internal draw role, not an owner draw or a replay
promotion. It creates no owner proof, receipt, continuation or notice, and
adds no guest imports. Existing owner and Replay behavior, source and target
authorization, alias and query checks, export and lock restrictions, protected
content handling and fallback remain in force.

An opted-in module must declare a linear-memory maximum of at most 16 MiB;
both stores are charged at their bounded maxima and together fit the existing
32 MiB linear-memory ceiling. Owner and capture also share the existing
128 MiB instance-accounting ceiling, including all existing CPU and GPU
charges, simultaneous old and new allocations, ancillary, depth and retired
storage. Shared immutable assets are counted once; actual duplicates are
charged separately. Existing table, fuel and host-call limits remain. These
are admission/accounting limits, not a measurement of physical VRAM.

## References and retirement gates

* Historical native windows/workspaces: the local `.benchmarks/animation-memory-2026-11-23-QRhrS5/` snapshot has native plugin hashes and a methodology receipt, scene images, frame samples and summaries. It predates this change and is useful as a scene/coverage reference only. Build the exact native and candidate inputs in private build trees and recapture matched controls for retirement. See the [matrix](unified-native-matrix.md#evidence-and-reproducible-entry-points) for the individual harnesses.
* Captured a fresh **standalone Lava native reference**: 101 phases at 640×360 for each of four variants and both window modes. [Contact sheet](/tmp/hyprimate-unified-vimZxv/lava-native/native-contact-sheet.png); [raw renderer profile](/tmp/hyprimate-unified-vimZxv/lava-native/profile.csv). The profile is 120 completed draws per case at 1920×1080 on NVIDIA RTX 5060 Ti / GLES 3.2 (`615.78.08`); p95 ranged from 0.2735 to 0.3847 ms. Renderer SHA-256: `db306e21ec320ab385200f857d1cd4c4ad8f17591456305971d3ca639bc5dc58`. No compositor capture, present, or migrated comparison is included.
* Captured a fresh **native Burn window** on a private 1280×960 NVIDIA RTX 5070 Ti output: [opening](/tmp/hyprimate-unified-vimZxv/burn-configured-reference/opening.png), [curl closing](/tmp/hyprimate-unified-vimZxv/burn-configured-reference/closing.png), [provenance](/tmp/hyprimate-unified-vimZxv/burn-configured-reference/reference.json). The generic Burn harness initially timed out waiting for its first frame; the explicit-mode private harness succeeded. This is a visual reference for one window and close variant, not a comparative timing or coverage of all variants.
* Captured a fresh **native Liquid window** on a private 1280×960 NVIDIA RTX 5070 Ti output: [timestamped samples and plugin hash](/tmp/hyprimate-unified-vimZxv/liquid-native-settled-reference/observations.json), [movement](/tmp/hyprimate-unified-vimZxv/liquid-native-settled-reference/move-04.png). The configured opening, move and origin-edge close used one window and yielded 181 sampled native Liquid draws before the scene returned to the settled background. This is not a controlled performance or cross-variant baseline.
* Captured **native Smoke** on a private 1280×960 NVIDIA RTX 5070 Ti output: 117 opening, 172 translation, 171 resize, and 131 retained close draws. The close interrupted a real move and the scene returned to the settled wallpaper. [Motion wake](/tmp/hyprimate-unified-vimZxv/smoke-native-settled/move-01.png), [interrupted close](/tmp/hyprimate-unified-vimZxv/smoke-native-settled/move-to-close-02.png), and [provenance and frame samples](/tmp/hyprimate-unified-vimZxv/smoke-native-settled/observations.json). Regenerate with `tests/nested/smoke_native_evidence.py`; it waits for the wallpaper to cover the resized private output before recording the first frame. This is a native reference for one configuration, not a packaged timing comparison.
* Captured a fresh **native Planet Hop** reference on a private 1280×960 NVIDIA RTX 5070 Ti output with overlapping windows, translucent bottom and top shells, and three real workspaces. The [focused/surface/fade](/tmp/hyprimate-unified-vimZxv/planet-native-modes-settled/focused-early.png) and [monitor/floating/HUD](/tmp/hyprimate-unified-vimZxv/planet-native-modes-settled/wide-outbound.png) configurations recorded 132 and 133 draws across outbound and reversed legs, with both returned endpoints matching their settled source. [Timed samples and provenance](/tmp/hyprimate-unified-vimZxv/planet-native-modes-settled/observations.json). This did not compare a migrated effect or multi-output performance.
* Captured **native Rotation** with asymmetric windows and translucent shell panels on a private 1280×960 NVIDIA RTX 5070 Ti output. The `morph`, `background`, `wallpaper`, `still`, and `still` with static overlays cases drew 114, 111, 111, 115, and 110 frames respectively through outbound and reversed legs. [Timed native references and profiles](/tmp/hyprimate-unified-vimZxv/rotation-native-reference/). The live HUD reference pins the panels to their screen corners; the ordinary workspace stack does not substitute for that behavior.
* The prior Cloth experiment used **Wasmtime 51 / Cranelift**, WASM SIMD and fuel, with an independently compiled WASI reactor. Its 57×57 settled-hang solver-only result was bit-identical over 600 ticks (`08263a405a5a43ea`); the improved WASM build recorded 5.59 ms p50 / 7.12 ms p99, versus 4.222 ms / 4.707 ms for the re-timed native SIMD build. Source/benchmark artifacts were local (`/tmp/cloth-port`, `/tmp/cloth-simd-fix`); these were not matched compositor workloads. The numbers are not evidence for the 3% retirement gate, and production guest packages do not get WASI.
* Rebuilt the current **native Cloth** deterministic replay and compared 1,874 displayed-state samples with the frozen fixture: [trace](/tmp/hyprimate-unified-vimZxv/cloth-native-deterministic/display-trace.csv), [comparison result](/tmp/hyprimate-unified-vimZxv/cloth-native-deterministic/comparison.txt). The [replay procedure and tolerances](../src/window/cloth/tests/ClothReplay.md) cover three opening durations, movement/reversal, resize and option changes, movement-to-close handoff, and clear/obstructed closes at each monitor edge. This establishes a fresh numerical reference, not live visual parity, worker p99 timing, or a migrated result.
* Captured **native Bubble, Swarm and Cloth** via `tests/nested/smoke_native_evidence.py --style` on the private 1280×960 RTX 5070 Ti output. Open/translation/interrupted-close draw counts were 85/146/96 for [Bubble](/tmp/hyprimate-unified-vimZxv/bubble-native-settled/), 80/124/87 for [Swarm](/tmp/hyprimate-unified-vimZxv/swarm-native-settled/) and 88/56/58 for [Cloth](/tmp/hyprimate-unified-vimZxv/cloth-native-settled/). Each accepted the requested 690×385 resize and returned to the settled wallpaper after close. Resize-only captures verify client geometry, not an independent native resize effect. The samples cover one unpaired configuration each; draw counts are not presentation timings. Bubble’s historical [package witness](../tests/nested/bubble_package_evidence.py) is likewise limited to window-local client pixels: it excludes refraction and detached effects, so it is not a lower-scene lease or independent-output safety witness.
* Captured **native Paper** with first-begin seed `8241` in a private 1280×720 RTX 5070 Ti session. The [lossless recording](/tmp/hyprimate-unified-vimZxv/paper-native-reference/seat-isolated-native/capture.mkv) includes the 620×620 printed-sheet opening and closing and a close during the second opening. The settled sheet matched native rendering pixel-exactly; the harness recorded 487 frames and no changed-frame stalls over 100 ms. [Events and endpoint comparison](/tmp/hyprimate-unified-vimZxv/paper-native-reference/seat-isolated-native/events.json), [cadence](/tmp/hyprimate-unified-vimZxv/paper-native-reference/seat-isolated-native/changed-cadence.json). Regenerate with `tests/nested/paper_evidence.py --quick --replay-seed 8241`. Recorder timestamps are not solver, GPU, or physical-display timing.
* Captured **native Construction** with blur enabled in the private compositor. [Capture](/tmp/hyprimate-unified-vimZxv/construction-native-baseline/output.mkv) and [checks](/tmp/hyprimate-unified-vimZxv/construction-native-baseline/result.json) cover opening, worker carry, intact resize, regional close and tiled opening. The applicable settled frames matched the native presentation exactly, and the close returned to the tiled background with no changed pixels. This covers a particular blur workload, not every movement variant, privacy case, or compositor timing.
* [Portable compute evidence](compute-benchmarks.md) distinguishes a true GLES 3.0 offscreen proof from nested compatibility and records the accepted standalone measurements. It cannot substitute for qualification of different effects or for an unchanged GLSL-only A/B.
* **Paper retired under waiver (2026-12-09).** The bundled paper package is now the default backend for Open/Close/Move/Resize (the shared `window.options.paper.backend` default, derived from the Open/Close defaults in `config/settings.json`, is `package`); the native renderer is retained intact as the flag-selected fallback and is not deleted. Basis: the accepted relaxation in [Brief I](migration/retirement-config-migration-docs.md#accepted-relaxations-and-waivers-user-decisions-2026-12-09) — Close-cadence p95 gate left open by decision, averages inside the 4.17 ms budget, shared scheduler unchanged. Verification on the flipped build (private `RelWithDebInfo` build under `/var/tmp/hyprimate-paper-retire-20261209/`, stock Hyprland 0.57.2): `paper_close_package_evidence.py` passed fresh/Open/Move/Resize at fade 0 and 1, scale 1, and at fractional scale 1.25 fade 1 on NVIDIA GLES 3.2 (RTX 2070 SUPER; `/var/tmp/paper-retire-evidence/nvidia-scale1-fade0b/`, `nvidia-scale1-fade1/`, `nvidia-scale125-fade1/`); the Mesa GLES 3.0 guest route passed Move/Resize-to-Close at 1.25 fade 1 on llvmpipe (`/var/tmp/hyprimate-hypr-vkms-vm-ta6pex5e/evidence/`, after one first-run Resize handoff-receipt miss that passed on rerun). A backend-default nested probe read back `package` for open/close/shared with no backend keys set, round-tripped explicit `native` and back, and completed with native fallback after the bundled crumple WASM was hidden and after it was corrupted (one-time fault warnings in the compositor log; `/var/tmp/paper-retire-evidence/backend-default/`). Cadence spot-check (`paper-close-cost`, serials 1057–1120, batch 4, three runs): WASM averages 3.55–3.99 ms (inside the 4.17 ms budget) with p95 7.6–9.8 ms (native p95 5.4–6.2 ms also over budget); the machine was not quiet (load average 7.6–10.8 on 12 threads), so these are load-affected regression values, not a quiet-machine requalification, and the p95 waiver is not re-litigated. `backend-selection-tests` and `config-inheritance-tests` pass.

For every migration, compare reference and replacement **in motion** with the
same source, event, scale, parameters and comparable phases. Use the same
seed where both routes expose one. Include reversals, interruptions,
concurrent instances and output changes where applicable. The replacement
should look and feel like the same effect; it need not reproduce identical
pixels, meshes, solver trajectories or tessellation. Use numerical deltas
to find visible regressions, not as standalone visual pass/fail criteria.
Appearance, direction, layering, characteristic motion and continuity
matter more than small local raster differences. A single mid-frame image
does not establish motion parity. Keep authorization, correct ownership,
fault isolation and cleanup strict regardless of visual tolerance.

Compare private native/candidate builds in alternating runs only in a reserved quiet lane. Gate on a provisional 3% steady-state margin for meaningful end-to-end metrics: the upper bound of a predeclared confidence interval for the paired effect must fit the margin, with absolute timing reported so negligible microsecond changes are not overinterpreted. Record p50/p95/p99 submission and frame/presentation intervals separately; report startup/compilation, CPU simulation, host calls and uploads, GPU timer availability, missed-refresh counts, peak memory and single/concurrent workloads. Insufficient confidence, drift, altered visible workload or a missed-frame/tail regression blocks retirement. Preserve the native style and hold the public configuration cutover while any required migration is unqualified.

### Scoped package-default review (2026-12-10)

Paper remains retired under waiver (2026-12-09), with its built-in renderer
retained as fallback. Since 2026-12-11 every normal build installs the Paper
packages; before that they required `HYPRIMATE_BUILD_SHEET_SHADERS` or
staging, so a default install used built-in Paper after a one-time
unavailable-package warning. Liquid's default changed only for the qualified window
cases below (2026-12-10). Swarm was already package-backed in production and
has no built-in fallback there. The [Brief I waiver ledger](migration/retirement-config-migration-docs.md#accepted-relaxations-and-waivers-user-decisions-2026-12-09)
is authoritative for accepted limitations. Completing an evidence prompt does
not approve a cutover or waive a failed stock fallback.

**Paper normal-install witness (2026-12-11).** A private normal install
(`hyprimate` target plus `cmake --install`, no staging or Cloth option) on
stock Hyprland 0.57.2 with NVIDIA GLES (RTX 2070 SUPER, `renderD130`) and no
backend or effect keys drew Paper Open / Move / Resize / Close through the
installed packages: 20 / 87 / 52 / 33 shader frames, zero built-in Paper
frames and no unavailable-package warning. With `wasm-paper-crumple` hidden,
Close drew 35 built-in Paper frames, Move and Resize stayed on their packages,
and the log carried one unavailable warning each for Open and Close. The Open
stage of that control still counted 20 shader frames and no built-in Paper
frames; this missing-package Open route is unexplained. Evidence:
`/var/tmp/paper-default-install-evidence-20261211/`.

**Paper large windows (2026-12-11).** The Paper crumple and resize guests and
their handoff rejected extents over 960 logical pixels, so a full-output
Paper Open faulted its worker and drew nothing; the same packages failed on
the previous HEAD. They now share a 16,384-pixel bound with fixed-size mesh
and handoff storage. Stock NVIDIA tiled Open/Close drew 69/35 frames at
1280×960, 55/32 at 2560×1440 and 85/31 at 2560×1440 scale 1.5, with no
fallback warnings. A floating 2000×1100 Move and Resize drew 79 and 59 frames;
that window's Close recorded none and remains unverified. Evidence:
`/var/tmp/paper-large-evidence/`.

| Effect | Recorded scope and cutover blocker |
|---|---|
| Liquid | **Scoped package default under waiver (2026-12-10).** Standard-edge Open and fixed Close, and translated Move, use the installed package. With the default backend, a recentered Close selects built-in Liquid before snapshot admission. Since the explicit no-substitution change (2026-12-10, `af67f27`), an explicit recentered package path keeps the event and leaves the ordinary compositor Close; both routes warn once. Built-in routing remains for custom edge rules and independent Resize; the native backend can also be selected explicitly. |
| Swarm | Existing trusted package route unchanged. [Device-aligned and fractional-origin evidence](#swarm-full-event-qualification) and the bounded-fringe waiver do not authorize a broader default. Fractional capture extents and a monitor-scale change within the same lifecycle require built-in fallback, but the native adapter is test-only and the production package still allows lifecycle rebind. The missing-package stock Open drew no Swarm frames. |
| Construction | **Retired, package-only (2026-12-11).** Open, Move, Resize and Close run through `bundled:wasm-construction/effect-unified` for every transport, with no built-in substitution and no backend switch; see the [cutover record](#construction-package-only-cutover-2026-12-11). Protected sources leave ordinary presentation, as the built-in renderer also declined them. The 104-pixel protected-capture sentinel remains a compositor residual. |
| Bubble | Native default retained. A fault before the first Open draw now retries built-in Bubble. Stock Open, translated Move, interrupted Close and source-free wakes have lifecycle witnesses. Independent Resize has no bundled case; a production output lease, lower-scene refraction and capture exclusion remain outside the stock wake proof. |
| Cloth | Native default retained. The [prompt 4 evidence below](#references-and-retirement-gates) records host-call-budget isolation in the real Move/Resize guests and current private NVIDIA lifecycle passes, including fade-on and interrupted transitions. Private Mesa lifecycle remains harness-blocked; the budget fault is offscreen evidence, not a stock first-event fallback witness. Brief I records no scoped cutover disposition for those limits. |
| Rotation | Native default retained. Prompt 9 records qualified gap-fill/static-HUD replay and scoped NVIDIA live popup, blur and scale witnesses. NVIDIA hardware presentation timing is still inconclusive; the Mesa guest timing misses the margin for most fills, and its live popup/blur matrix is not witnessed. Brief I does not waive the remaining combinations. See [Rotation evidence](#rotation-package-candidate). |
| Cube | Native default retained. [Prompt 10](#cube-output-evidence-disposition-2026-12-10) records NVIDIA functional coverage and emulated HDR activation, not physical HDR10 or retirement-grade presentation timing. Mesa functional parity is distinct from diagnostic guest timing. The open evidence limits are not waived in Brief I. |
| Lava | Native default retained. [Prompt 11](migration/workspace-qualification.md#outcome) records the four qualified variants and scoped prerequisite probes on both drivers. Among the limits are untimestamped NVIDIA nested callbacks, gesture cancel/retreat using native, no stock EGL context-loss injection, and no claim beyond the sampled larger/concurrent workloads. Brief G carries the limitations forward, but there is no Lava disposition in Brief I's waiver section. |
| Burn | Native default retained. [Prompt 12](migration/liquid-burn-construction-closeouts.md#revised-burn-closeout-gates) witnessed one live-owner protection toggle and repeated inner-screencopy repair; broader transports and unsampled tail/particle edges remain unqualified. The motion waiver does not cover those cases. The current selector cannot distinguish those workloads before admission. After a package draw starts, an unsupported route must still fail closed, never draw built-in Burn. |
| Planet Hop | Native default retained. [Prompts 7/8](#focused-planet-hop-end-to-end-compositor-performance-2026-12-09) measured focused-layout NVIDIA hardware cadence at 1.000× with zero missed refreshes, but whole-output CPU p50 rose from 0.801 to 1.011 ms (1.262×) and terminal GPU completion p50 from 0.297 to 0.349 ms (1.174×). On Mesa the per-frame timer improved from 39.29 to 38.63 ms (0.983×). The record does not clear the unwaived end-to-end gate; animated HUD blur/popups are not phase-locked, and wide layouts and hardware below GLES 3.0 are outside the measured focused scope. |
| Smoke | Native default retained for all four events. Prompts 5/6 have [current-source and physical evidence](#smoke-retirement-gate), not a full phase-lock pass: live Mesa remains blocked and the NVIDIA Move/Resize early-frame differences remain. Physical presentation and missed-refresh measurements exist; heap excludes guest mmap and VRAM is a device-scoped diagnostic. Brief I accepts NVIDIA timing and waives Mesa timing p95 only, not the residual lifecycle or physical-memory limits. |

**Stock first-Open verification.** The [private nested witness](../tests/nested/first_open_fallback_witness.py)
ran on stock Hyprland 0.57.2 with NVIDIA GLES. It injects an `observe` trap
in a private copy of each Open package. The failed opening's same window
now draws through the built-in renderer on the next render tick, provided
no package pose has drawn and the window remains eligible. A later window
uses the latched built-in route, a missing manifest also uses the built-in
route, and healthy packages still draw on both the same and another style.
Each run has one Open fault-latch warning and one missing-manifest warning.
These were explicit package requests, not a cutover of the defaults.

| Open effect | Built-in draws, first trap | Built-in draws, next window | Built-in draws, missing manifest | Shader draws, healthy package |
|---|---:|---:|---:|---:|
| Liquid | 45 | 32 | 32 | 32 |
| Construction | 33 | 33 | 33 | 34 |
| Bubble | 32 | 33 | 33 | 35 |

The separate [Liquid witness](../tests/nested/liquid_package_evidence.py) on
the same stock route drew 57 package Open, 53 translated Move and 54 fixed
Close frames with exact Close erasure. In the recentered run the native
control drew 54 Close frames; the package arm drew neither shader nor
built-in Liquid Close frames. It still erased the window, but that is not a
built-in Liquid fallback. These are route receipts,
not a phase-locked comparison or verification of a new default.

**Liquid default verification.** On stock Hyprland 0.57.2 with NVIDIA GLES,
the privately installed, fixed package drew Open / translated Move / Close
at unset backend settings: 79 / 56 / 54 frames with blur off and 75 / 54 / 55
with blur on. The blurred fixed Close used native unwarped pre-blur.
Replacing only the manifest's Close placement with recentered, both blur
modes and the explicit recentered path drew 54 built-in Liquid Close frames,
zero shader Close frames and one pre-admission warning per run. The
explicit-path result predates `af67f27`; the witness now expects an explicit
recentered Close to draw neither shader nor built-in Liquid frames, which
this review did not rerun. All Closes
erased exactly. An independent resize in each default run drew zero shader
frames; protected-source controls also drew zero. The recentered waiver
does not grant access to any additional retained pixels.

### Construction package-only cutover (2026-12-11)

Construction is the first effect retired without a native fallback, per the
[cutover plan](migration/package-only-runtime-plan.md#construction-package-only-cutover).
The user approved crew-carry (2026-12-08) and crane and piece-by-piece
(2026-12-11) side-by-side videos. Every normal build installs
`wasm-construction`, and every event uses `effect-unified.json`, so one guest
carries Open through Move/Resize into Close. `window.movement.options.construction.variant`
maps onto the package `transport`. The production native renderer
(`ConstructionLiveStyle`, `ConstructionRenderer`, `ConstructionStyle`) and the
three `window.*.options.construction.backend` keys are removed; shared
simulation sources remain because the guest compiles them. A missing,
denied or faulting package leaves ordinary compositor presentation with a
one-time warning.

Coverage added for this cutover: the opt-in `window_lifecycle.partial_close_source`
capability copies only the visible intersection of a partially off-output
Close into a cleared crop; the guest admits fractional scales, clipped fresh
Close with the native crop rules, the motion changes the native motion site
admitted, and Close after a seated Open tail from the freshly authorized
snapshot. Offscreen replay compares the package against the former native
raster at 1.25 and 1.5 for every transport. A package Open that ended early
no longer lets its layout interpolation start built-in base-style motion.

Stock Hyprland 0.57.2, NVIDIA RTX 2070 SUPER (`renderD130`), no backend keys;
package / built-in frames:

| Case | Frames |
|---|---|
| Scale 1: tiled Open, Move, Resize, Close | 36/0, 69/0, 52/0, 52/0 |
| Crane Move, Resize | 211/0, 52/0 |
| Piece by piece Move, Resize | 195/0, 52/0 |
| Scale 1.5: tiled Open, Move, Resize, Close | 35/0, 68/0, 53/0, 52/0 |
| Partially off-output Close (440×300 at x=−170) | 52/0, erased exactly |
| Close during a seated Open tail | 52/0 |
| Protected source (and former native control) | 0/0 (0/0) |
| Missing package, all four events | 0/0, one warning per event |
| Trapped Open, then a second window | 0/0, then 36/0 |

Liquid and Paper default Opens in the same build still drew through their
packages. Evidence: `/var/tmp/construction-default-stock-20261211/` and
`/var/tmp/construction-retire-evidence/`. Limitations: a mid-event output
scale change interrupts into ordinary presentation, because the host refuses a
lifecycle source whose scale changed; the host partial copy is witnessed on
stock but has no direct unit test; Mesa replay was not run (the context
selected NVIDIA).

### Configuration migration contract

The [per-effect backend selector and parameter mapping](migration/retirement-config-migration-docs.md#2-configuration-migration-contract)
are active. The separate slot-key consolidation below is not active.

#### Proposed slot-key consolidation

Each window event, workspace transition and wallpaper slot will use
`style`, `duration` (milliseconds) and `parameters` (a typed object).
An empty window event `style` inherits the window-wide selection; an
empty workspace style uses its default, and an empty wallpaper style
leaves the background unmodified. Event enable flags still gate the
resolved style. Resolve inheritance and style before choosing the
style's defaults or applying event-specific options.

| Existing slot key | Key after cutover | Behavior to preserve |
|---|---|---|
| `effect` | `style` | Prefer a registered bundled name, otherwise resolve an explicit manifest path. A missing or invalid bundled selection does not fall through to a lookup in the working directory. |
| `effect_duration` | `duration` | Zero disables an external window Open/Close override in favor of the compositor's animation; for Move/Resize it disables the external slot. Workspace zero uses the default transition. Wallpaper zero runs continuously; a positive duration holds the last frame. |
| `effect_parameters` | `parameters` | Validate keys and types against the resolved package. The active animation keeps its prepared generation across reload; a failed replacement keeps the last valid selection. |

An explicit manifest path disambiguates a file whose name matches a
bundled style. Bundled manifests must resolve within the installed
package root; unqualified names are not a discovery mechanism for
arbitrary files. The cutover must test empty/inherited styles, name/path
collisions, invalid event and parameter selections, all zero meanings,
and failed reloads. Remove the obsolete keys together only after the
bundled replacements are qualified. Until then, the current documented
selectors, native defaults and explicitly selected native styles remain
unchanged.

The window-package matrix distinguishes seeded phase comparisons on
NVIDIA GLES 3.2 and actual Mesa GLES 3.0 from live lifecycle witnesses on
private NVIDIA Hyprland. Current Cloth v3 replays cover Move, Resize and
Open to Close on both drivers. An earlier live 0.57.0 Open handoff differed
by 1/255 at 3,900 pixels and failed its byte-exact check.
A [read-only private diagnostic](/var/tmp/hyprimate-cloth-diag.JHMk74/layer-dump/)
found byte-identical 444×304 source FBOs at another selected handoff,
but 21 of the 404×264 precomposite layer pixels still differed by one
RGB unit with identical alpha. That isolates a remaining difference to
the effect render, not the source bytes. The experimental sampler did not
meet exact parity and is not enabled.
In the [lossless live Open-to-Close sequence](/var/tmp/hyprimate-cloth-live.KO50IN/witness/open-fade-0/frames/),
frames 45–48 contain no RGB change above one code outside the receipt marker;
46–48 are identical there. Frame 49 shows the ensuing Close movement. This
supports a one-code visual tolerance for matching poses, not a general
handoff qualification. The live sequence does not prove exact alpha,
Move/Resize interruptions, or fade-on behavior.

The newer stock Hyprland 0.57.2 run passed
[fresh Close](/var/tmp/hyprimate-cloth-visual-attributed.o50Zni/evidence/fresh-fade-0/result.json)
and [interrupted Open-to-Close](/var/tmp/hyprimate-cloth-visual-attributed.o50Zni/evidence/open-fade-0/result.json)
with fade off. The interrupted case matched the last accepted Open worker
serial on the same owner; every intervening frame and the first accepted
Close stayed within one RGB code outside the receipt marker. Both cases
showed further Close movement and exact, stable wallpaper erasure. The
scripted Move case hit the worker queue limit and fell back before its
predecessor check. At that point, held Move/Resize and fade-on coverage remained open.

The stock [held top-left Resize-to-Close run](/var/tmp/hyprimate-scaled-live-and-resize.pFsTqk/cloth/held-resize-fade-0/result.json)
also passed with fade off: it selected the last accepted Resize serial,
matched the first Close pose within one RGB code, and erased exactly.
The fade-on case exhausted the movement worker's queue and lost its
predecessor before Close. A separate [held Move recording](/var/tmp/hyprimate-cloth-held.4g7mvy/evidence/held-move-fade-0/frames/)
showed a wallpaper-only frame between the accepted Move and first Close,
even though the two owning poses matched. The cross-package worker starts
only after the verified snapshot is bound; its pending interval needs
the authorized predecessor pose, not a wider image tolerance.

The 2026-12-08 stock Hyprland fade-on runs passed
[fresh Close](/tmp/hyprimate-cloth-close-2026-12-08/live-final4-fresh-fade-on/fresh-fade-1/result.json),
[interrupted Open-to-Close](/tmp/hyprimate-cloth-close-2026-12-08/live-final4-open-fade-on/open-fade-1/result.json),
[Move-to-Close](/tmp/hyprimate-cloth-close-2026-12-08/live-final3-move-fade-on/move-fade-1/result.json), and
[Resize-to-Close](/tmp/hyprimate-cloth-close-2026-12-08/live-final4-resize-fade-on/resize-fade-1/result.json).
Fresh Close reached `advance-completed`; every case showed distinct Close
progression and exact final erasure outside the receipt marker. Open and
Resize have captured same-pose continuity evidence. Move passed its lifecycle
checks, but its final recording missed the first confirmed Close marker, so
same-pose continuity is unsupported for that run rather than inferred. The
2026-12-09 held Move-to-Close fade-on rerun on stock Hyprland 0.57.2 (NVIDIA
GLES 3.2) captured it: the [result](/tmp/hyprimate-cloth-held-move-2026-12-09/run4-held-move-fade-on/held-move-fade-1/result.json)
records the last accepted Move marker (serial 60, id 31, best-effort
provenance) in the decoded frame immediately before the first confirmed Close
marker (serial 1, tick 2, id 32; frame 118 after predecessor frame 117),
distinct Close progression with no flat or black frame, and exact final
wallpaper erasure outside the receipt marker. The full transition replay and
its held exact/best-effort Move and Resize arms also passed. Fade-on continuity
uses pose identity relative to the flat fallback (mean RGB delta 0.86 versus
5.79 to flat for the first Close frame); it is not a claim of byte-exact
native-fade rendering.

The scoped private held Move run (`--cases held-move --fade off`) reused the
matched Hyprland and Hyprimate binaries with stock Aquamarine. It used only
the lossless recording during the gesture and Close. The
[receipt trace](/var/tmp/hyprimate-held-move-only.7Oiv2a/evidence/hyprland.log#L201)
shows Close selecting Move serial 53, the last scene-accepted serial on the
same output and owner generation. The
[recording](/var/tmp/hyprimate-held-move-only.7Oiv2a/evidence/held-move-fade-0/output.mkv)
shows deformed Move serial 52, then Close, but misses the selected serial's
marker (67). Close stayed package-owned and the final wallpaper matched
exactly outside the receipt marker. The run did not prove visual continuity
from serial 53 or exercise a newer unaccepted Move raster.

Other scoped evidence includes Paper Flutter/Glide Move and variable
capture Resize, Swarm Open/Move/fresh and retained Close, Burn window-local
Open and Close, and Construction Open/Move/Resize/Close with blur
configured for all three transports. The private live Construction check
does not cover changing pre-blur opacity. Bubble's detached material lacks
not a qualified production output lease. Stock Hyprland 0.57.2 lacks the
exclusion fence through final copy/submission. Lower-scene Bubble refraction
also needs a pre-owner color checkpoint and a validated lease through the
mapped color transform; the available lower-scene owner checkpoint is not
available on the pinned host. A production detached output additionally
requires independent output-incarnation/target identity, revalidation at
deferred paint, protection/lock/export revocation, bounded damage and final
erase, and safe retirement across output changes. Do not treat the private
patched ordinary source-free PostWindows witness or synthetic first-copy
results in [the continuation design](window-continuations.md) as this lease:
they explicitly do not authorize BODY, lower-scene refraction, or production
detached output.

The continuation v2 publication receipt now correlates producer batches with
broker enqueue or a terminal failure; it is not a presentation receipt
([contract](wasm-effects.md#continuation-declarations)).
The Bubble package has a v4 FIFO wake producer (up to eight outstanding batch
IDs) and a screen consumer that packs up to eight producers per output. A host
that cannot take a sample for a tick (no route, receipts outstanding, a
workspace in motion) drops that tick's wake samples and the body keeps
rendering; a sample is never retimed or published under another owner.
Offscreen replay on NVIDIA GLES 3.2 and Mesa GLES 3.0 covers the broker-backed
producer, ingress, receipts and drawable screen.

**Stock Hyprland host.** The shipped plugin draws package wakes on stock 0.57.2
with no patch ([design and limits](window-continuations.md#stock-hyprland-host)).
The safety bar is native parity: source-free pass elements, sampling no window
pixels. A pass element queued at `RENDER_PRE_WINDOW` places the wake under its
owner while the owner draws, as native's `queue_under` does; after the owner is
gone the wake draws at `RENDER_POST_WINDOWS`. Evidence is the weaker
issued/executed/presented class, never exclusion proof. Stock Mesa VKMS
([captures](../build/bubble-lifecycle-evidence/stock-under-owner/)) shows 22
under-owner draws while the owner was live, 101 post-windows draws after it
closed and one terminal notice, with no draw or damage after retirement. The
host damages the union of the painted clips and the previous footprint (a mean of
7.0% of the 1280×960 output over 125 painting frames, 2 whole-output frames;
before, the whole output on every frame). Open, Move→Close, Open→Close and an overlapping
Move/Resize/Close stay package-owned with exact erase. The native control's
Close is not required there: the one-second stale-bind gate can refuse it on
the software guest. This compositor run is not hardware or refraction evidence.

2026-12-09 re-run of the same witness (`tests/nested/bubble_package_evidence.py`,
diagnostics plugin sha256 `3cc95a1b…`): NVIDIA nested-wayland on renderD128
(RTX 5060 Ti, GLES 3.2) passed the full lifecycle and the stock-wake check —
11 accepted owners, 9 under-owner draws, 97 post-windows draws (8 after
close), one terminal retirement, and footprint-limited damage over 127 frames
(mean 4.67%, max 5.75% of the output). The Mesa GLES 3.0 leg passed in the
private VKMS guest: 14 accepted, 11 under-owner draws, 68 post-windows draws
(6 after close), 83 damage frames (mean 4.68%). The host `drm-vkms` Mesa route
was unusable during this run — loading `vkms` under the running desktop let
the desktop compositor claim it as DRM master, so modesets failed with
`EACCES` (see [display-timestamped evidence](#display-timestamped-evidence-on-a-vkms-output));
the guest route carries its own vkms and needs no host device. Scope is
unchanged: ordinary-render, window-local evidence, not exclusion, refraction,
or hardware-timing proof.

Offscreen native parity is measured separately by `bubble-wake-parity-tests`
([method and gates](window-continuations.md#native-parity-and-draw-time)): the
same wake scenarios rendered by the native material and by the package through
the real consumer. On NVIDIA GLES 3.2 and Mesa llvmpipe GLES 3.0 all six
scenarios met the visual gate (worst pixel 23/255, mean at most 0.0039/255, at
most 0.0098% of pixels over 8/255) and the timing gate (package p50 and p95
within +0.10 ms of native; the p95 gate was relaxed from strict, see the
window-continuations doc). The measurements drove three changes:
uploading only the used vertex prefix, no per-sample Progress notice (which
halved the sampling rate), and clearing only the clipped draw region.

The private patched host is a parity control only: its ABI3 VKMS worker proof
([captures](../build/bubble-lifecycle-evidence/private-abi3-worker-proof/))
still passes all four cases (body, body-control, body-owner-loss repair,
worker-revoke) after the shared-host refactor. Its BODY route draws a wake once
and does not persist it; that is a limitation of the synthetic fixture, not of
the stock host. The private checkpoint is not a stock capture fence. Native
Bubble's input is a pre-window copy of the scene below it, not wallpaper alone.
A ~30 Hz replay of the committed layer was measured as imperceptible
offscreen but made stock scopes stall intermittently, so it was dropped; the host
simulates every frame. The stock captures are not phase-locked to native, so they
do not show the wake behind the owner's edge; the draw counts do.

The historical private NVIDIA [`bubble_package_evidence.py`](../tests/nested/bubble_package_evidence.py)
witness is deliberately window-local: it demonstrates package-owned Open,
translated Move→Close, interrupted Open→Close, and exact erase of the client
against an unchanged background. It disables detached wakes/beads and omits
refraction; matching wallpaper is not treated as a lower-scene source. It
does not establish detached-output safety, lower-scene refraction, resize
motion, native/package parity, or completion. Resize-only native captures
elsewhere establish client geometry acceptance only, not an independent
Bubble resize effect; Bubble motion is triggered by translation, not
resize-only. Keep native Bubble selected.

### Stock Bubble backdrop

The portable package now opts into the live lower-scene input for Open and
translated Move. The stock provider follows [Hyprglass's repaint and coverage
approach](https://github.com/hyprnux/hyprglass/blob/5800533c964d9ad0c54f2111ecd9f859cfc6321c/src/GlassPassElement.cpp#L63-L98):
keep the relevant background from being skipped, verify damage covers the
padded crop, and copy only that crop. No Hyprland patch or Hyprglass dependency
is required. The stock provider does not grant a crop on Close, replay,
capture, or known export routes, or when the scene contains a protected window,
layer, or fadeout. The effect still runs if its optional input is absent.

`tests/nested/bubble_backdrop_witness.py OUTPUT --plugin build/hyprimate.so
--package build/wasm-bubble/effect.json --render-node /dev/dri/renderD130`
compares native and package display in a private stock session and runs a
synthetic shader through the real package lifecycle. The probe distinguishes
Open and Move, bends a marker from a separate lower window, verifies a changed
marker after a repaint, then marks that lower window as protected. On stock
Hyprland 0.57.2 ( 11cbc6c5 ), an RTX 2070 SUPER (GLES 3.2), and a 1280×960
output at 1×, both events sampled the marker 35 pixels left of its original
edge; the next Move sampled the new color. The protected marker was absent
from the sampled output and the package reported the backdrop unavailable.

**Capture limit:** Inner output screencopy still contained the synthetic
effect marker, even though the probe did not receive a lower-scene texture on
that path. This is evidence that the composited effect is not excluded. It is
not evidence of a protected-pixel leak in that case or proof that all capture
paths are safe. See the [Bubble Wiki warning](https://github.com/JustinBacher/hyprimate/wiki/Bubble).
The protected screencopy contained 34,631 synthetic Move marker pixels and
zero pixels matching the protected lower-window sentinel in that run.

The live A/B is not phase-locked visual parity. Offscreen lifecycle and wake
parity tests cover NVIDIA and Mesa GLES 3.0. Stock refraction across fractional
scales and transforms, retained refraction in interrupted Close, and the
production detached output lease remain unqualified. Native Bubble remains
the default.

#### Interrupted Bubble Close: use blur on stock

For interrupted Close, use a light compositor-owned blur in place of the
last mapped refraction. Keep the film, curls, and droplets, and fade the
blur with the intact membrane as it tears. Blur softens the scene instead of
bending it; that difference is acceptable for the short Close animation.

The portable Bubble package uses the [fixed posed Close blur path](shaders.md#native-blur)
when stock Hyprland admits native pre-blur. It supplies light coverage that
follows the intact window membrane, not the curls or droplets. The compositor
samples the backdrop; the guest does not receive scene pixels during Close.
From-rest Close supplies zero coverage. If pre-blur is unavailable, the film
fades without a backdrop rather than borrowing a stale crop or a wallpaper cutout.
The screen-sharing warning still applies.

`tests/nested/bubble_close_blur_witness.py OUTPUT --plugin build/hyprimate.so
--package build/wasm-bubble/effect.json --render-node /dev/dri/renderD130`
compared the production matte with a zero-coverage control at identical native
blur settings, and ran the package again with blur off. On stock Hyprland
0.57.2 (11cbc6c5), NVIDIA RTX 2070 SUPER, and 1280×960 at 1×, early backdrop
edge transfer dropped by 18.7% of the unoccluded reference after Open and
4.7% after translated Move. The host submitted posed pairs on both interrupted
paths. With blur off, there were no posed submissions; the package still drew
Close. All arms erased back to the exact underlay without native Bubble draws.
These slowed captures are not phase-locked. Offscreen GLES 3.2 and Mesa GLES
3.0 replay verified coverage erodes after either interruption, is zero from
rest, and leaves the color raster in parity with native when no backdrop is
available. Live Mesa, fractional scale and transformed outputs were not tested
for this blur witness.

Preserving **true retained scene refraction** with the required privacy
guarantees would require Hyprland changes: a compositor-issued backdrop
receipt that can be revalidated across the mapped-to-fadeout handoff, and
capture exclusion for the derived paint even when capture copies a completed
frame. The blur fallback does not need that receipt or exclusion fence for
sampling, and it does not change the compositor's capture policy.

The opt-in [Cloth Move](../examples/shaders/wasm-cloth/) and
[Resize](../examples/shaders/wasm-cloth-resize/) packages use normalized v3
workers and publish the rendered pose, velocity and alpha in a Cloth-specific
handoff. These motion packages have no continuation declarations and use the
[bounded v3 motion scheduling exception](wasm-effects.md#window-worker-profile-v1):
queue pressure alone keeps the last drawn pose available against a verified
current source. Deferred inputs do not replace the drawn Close handoff.
The [Open/Close worker](../examples/shaders/wasm-cloth-transition/)
shares native stepping and playback, resolves its exit edge at event admission,
and consumes either a drawn motion handoff or its own last-drawn Open
checkpoint. No native default has changed. A current
[Mesa GLES 3.0 replay](/tmp/hyprimate-cloth-v3-mesa-20261129-NVKpwc/)
passed interrupted handoff tracks and fixed-opacity held Move/Resize Close
bridge, first-Close and erasure comparisons. These do not establish live fade,
scene acceptance or strict Move/Resize raster parity. The full replay
[failed its fresh Close silhouette comparison](/tmp/hyprimate-cloth-v3-mesa-20261129-NVKpwc/replay-transition-staged.log).
A [diagnostic rerun](/tmp/hyprimate-cloth-v3-mesa-20261129-NVKpwc/replay-diagnostic.log)
found both native and package images had zero covered pixels at the failing
sample; the replay requires more than 32 on each side. Whether both sheets
had legitimately left the viewport remains unverified. A later offscreen run
of the registered Move/Resize replays and the actual-Cloth fault tests passed
on both NVIDIA GLES and Mesa GLES 3.0 at scale 1, the only scale normalized
v3 workers accept (Move max RGBA error 2 over 63 poses; Resize max 2 over 6
poses per shading mode; zero edge pixels in both). The fault cases narrow the
real packages (trap at the guest entry, one-unit worker fuel, mesh vertex
count below the published indices): each retired its instance with the target
byte-identical, refused Owner/Replay draws, and left a healthy sibling
rendering. A 2026-12-09 host-call-budget fault case now narrows the real
Move/Resize guests further: an unrolled preamble after the guest's own job
read repeats the side-effect-free `parameter` host import 80 times against
the 64-per-tick budget (the 8-read differential renders normally), so budget
exhaustion is the only trap source, before any output is staged. On both
NVIDIA GLES 3.2 and Mesa GLES 3.0 (`--require-es30`) each package's instance
ended unrendered with sentinel pixels byte-identical, refused Owner and
Replay draws, and left a healthy sibling rendering; the exact 64-call stop
is asserted in `shader-wasm-runtime-tests`. Host-call-budget injection is
therefore closed as a qualification gate ([evidence](/tmp/cloth-hostcall-evidence-2026-12-09/fault-nvidia.log),
[evidence](/tmp/cloth-hostcall-evidence-2026-12-09/fault-mesa-es30.log)).
Private lifecycle evidence is now closed as a qualification gate. The
first 2026-12-09 rerun (stock Hyprland 0.57.2, private receipt-marker
build, NVIDIA RTX 2070 SUPER GLES 3.2) passed fresh Close (both fades),
interrupted Open-to-Close, and the fade-on Move/Resize/held-Resize cases,
but failed every fade-off motion-to-Close case at the intervening
same-pose predicate. Diagnosis (promote/hash instrumentation in a
throwaway private build, since removed): the Close handoff delivered the
newest committed serial, but checkpoint selection at admission still
returned the previous serial because that draw's present event had not
landed, so retirement failed and the first Close pose was one settling
tick ahead of the last presented predecessor. The fix confirms the
newest drawn checkpoint at Close admission
(`PresentationTracker::newest_pending`, `Instance::pending_drawn_serial`)
only when it is the committed serial and matches the candidate raster;
the retired bridge presents that exact pose before the first Close
raster, so continuity is preserved. Two harness predicates changed with
it: predecessor acceptance now uses the raster log plus pixel continuity
(a present-event marker can be dropped when the transformer detaches for
Close, and receipt stamps lag frame content by one accept), and the
fade-off predicate bounds changed pixels (up to 8 pixels over one code,
with the flat-relative mean guard) instead of the single worst pixel,
which flaked on one antialiased pixel at delta 2 where a true one-tick
lag changes tens of thousands of pixels. On the clean private build,
Move, Resize, held Move and held Resize under fade-off and held Move
under fade-on all pass same-pose continuity, shader ownership,
progression and exact erasure
([evidence](/tmp/cloth-hostcall-evidence-2026-12-09/clean-move-fade0),
[evidence](/tmp/cloth-hostcall-evidence-2026-12-09/clean2-resize-fade0),
[evidence](/tmp/cloth-hostcall-evidence-2026-12-09/clean-heldmove-fade0),
[evidence](/tmp/cloth-hostcall-evidence-2026-12-09/clean-heldresize-fade0),
[evidence](/tmp/cloth-hostcall-evidence-2026-12-09/clean-heldmove-fade1)).
The Mesa GLES 3.0 private route could not boot here (drm-vkms atomic
modeset denied while the desktop session owns the vkms card), a harness
limitation, not an animation result; Mesa GLES 3.0 unit-level replay
and fault evidence above still passes. Earlier v1/v2 measurements are
historical, not qualification of v3.

The historical queue-limit logs report only an ADVANCE offer failure or
queued-motion limit; they do not distinguish the specific limit. The current
bounded-motion path defers Full and AdvanceLimit offers while retaining the
last drawn pose, but historical logs cannot prove the current held fade cases
pass. A pending Close bridge can also be absent immediately after fadeout bind
until the next frame stamp; the historical wallpaper-only recording does not
establish that this state caused its gap. Do not treat either issue as resolved
without current scene-accepted live witnesses; the 2026-12-09 clean
reruns above now witness held Move and held Resize under both fades,
closing the private lifecycle gate for Cloth.

A fresh private NVIDIA RTX 5070 Ti run built the current WASM-enabled plugin.
Its standalone Move and Resize witnesses passed, as did fresh Close with fade
off. Fresh Close with fade on failed its stable-erasure check; interrupted Open
timed out waiting for visibility; Move/Resize-to-Close failed to retain shader
ownership or lacked an accepted predecessor; held Resize timed out. These are
failed or incomplete cases, not evidence of a successful last-accepted-serial
handoff. [Logs and captures](/tmp/hyprimate-cloth-v3-nvidia-20261130T021115Z.C1fCSL/resume/).

The opt-in [Paper crumple package](../examples/shaders/wasm-paper-crumple/)
continues the native solver across worker invocations. `PaperInteraction`
provides versioned Snapshot/restore, with restored continuation bitwise-equal
to uninterrupted execution
([implementation](../src/window/paper/PaperInteraction.hpp)). PIH1 v3 adds a
15,304-byte solver snapshot to v2 geometry; v2 remains decodable
([handoff format](../src/window/paper/PaperInteractionHandoff.hpp)). Move and
Resize publish and consume v3; Resize uses the worker lifecycle.

The generic opt-in manifest `window_lifecycle: "presentation_checkpoints"`
(3–8) confirms successful owner draws for any window-worker package by pairing
serial, monitor and frame with that monitor's next present. Capture, snapshot,
read-only and workspace passes, and privacy-blocked draws never confirm; a
monitor pass also copied for screencopy/mirroring is presented and can confirm.
At most N checkpoints are retained. Interrupted Close/handoff uses the newest
confirmed checkpoint no more than two frames older than the latest draw, else
fails closed without restarting flat. Patched-host exact scene receipts are
authoritative; stock-host confirmation is best-effort. Paper crumple, Move
and Resize opt in. See the
[window-worker lifecycle contract](wasm-effects.md#window-worker-profile-v1).

The crumple package now supports 1,006 faces (native High topology bound
`2·520−2−32`), 12,072 vertices and a 512 KiB worker packet. Its 64 px padding
per side fits a 128 px total cap; poses beyond it are clipped and counted,
not faulted. This fixes a seeded 444×304 fresh Close that overhung by 32.04 px.
Native overhang maxima across 180 runs were L/T/R/B 16.4/28.2/13.5/20.9 px
([measurements](../build/paper-regression-hunt/overhang.log)).

Workers use cooperative per-lane continuation: 128M fuel per quantum, at most
16 quanta, a 750 ms deadline and a 2 MiB fiber stack accounted. The guest is
built `-O3` with WASM SIMD. Resumptions no longer have new-job spacing; the
host keeps at most 50 ms unsent time and drops and counts excess, with a live
profiler counter and rate-limited log. If wall time exceeds 4× requested
duration, the host completes to native Open or erased Close, not a fault.
Output is published only on return; Close cancels a pending invocation and
preserves its last drawn checkpoint
([worker code](../src/wasm/)).

Replay used NVIDIA RTX 5060 Ti GLES 3.2 and Mesa llvmpipe GLES 3.0
([observations](../build/paper-brief-b-q5/replay/observations.json)).
Low, Medium and High seeds 1–10 all exited 0 on both backends (60/60);
native and package completion serials match: 202, except High seeds 1, 5,
6, 7, 9 and 10 at 243 after flattening. Maximum faces were 467 (limit
1,006). Low seed 41 Open and fresh/interaction Close raster replays passed
at scales 0.75 and 1.5 on both backends
([fractional observations](../build/paper-brief-b-fractional/observations.json));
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
Motion handoff and v3 rejection evidence:
([handoff logs](../build/paper-brief-b-handoff/)).

Native High settling now has a safe final flattening phase in the shared
native/WASM solver ([implementation](../src/window/paper/PaperCrumple.*)).
It enters only after nominal Open end and 50 ms of consecutive quiet,
contact-constrained ticks with current and previous poses within 0.25 px of
rest and both projections passing the existing safety check. It blends to
rest over 125 ms, checking each candidate before commit; a rejected
candidate returns to physical solving, and reversal clears the phase.
Same-math traces are bitwise identical in cases that do not enter it.
Instrumented entry measured 0.10–0.21 px displacement, 0.04–0.27 rad hinge
and at most 0.22 px/s; safety held on every blend step
([instrumentation](../build/paper-brief-b-flatten/instrument/)).

Live witnesses
([witness](../build/paper-brief-b-q5/witness/)) passed interrupted
Open→Close and Move→Close, stock and patched, at fade 0 and 1: all eight
passed with zero flat intermediate frames. Patched provenance is exact
(Open serials 420/419, Move 112/79); stock provenance is best-effort
(Open 424/256, Move 77/76). Fresh Close and Resize→Close were not rerun in
this final round; their last passes are in
([prior witnesses](../build/paper-brief-b-q3/)).
The patched Hyprland aid is private, not upstream
([patches](../tests/nested/fixtures/continuation_witness/)).

The inline shared 3D hypot reduced math imports per slice from 51,755 to
7,617; matched late-Close WASM cost fell from 11.3 to 7.9 ms/slice, versus
about 4.7 ms native. A full shared-libm plus contact-loop cutover reached
6.3 ms/slice and exact native/guest parity but was reverted because rendered
visual proxies exceeded the old-math range: max edge strain 0.49 versus
0.33 for Low seed 41 Open, and residual hinge 0.239 rad for High seed 1
Open ([visual evidence](../build/paper-brief-b-throughput/visual/)).
Fuel metering remains enabled (~11% cost). Paced fresh 5-second Close
measured 7.28 seconds in an earlier quieter single run and 10.5–14.6
seconds over three runs at load average ~12; timing is load-dependent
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
2.36× and the full Close (serials 2–1201) 1.88× (WASM 6.68 ms average, p95
17.5 ms; native 3.56 ms, p95 9.9 ms). The machine was at load average about 15
on 12 threads, so absolute milliseconds are not comparable to the
quiet-machine 7.9/4.7 ms figures; only the ratios are. The ratio is unchanged,
so the gap to native is not closed. No before/after was taken at matched load,
so the absolute effect of the shared contact-edge cache is unmeasured. The
cadence gate remains open.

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
by decision; the shared scheduler is unchanged. Prompt #7 is closed on that
decision basis (averages inside budget; p95 gate left open by decision), not
as a p95 pass.

The [Burn diagnostic ground replay](../examples/shaders/wasm-burn/) matched
the native RGBA8 field, ordered opening records and debris on both GLES
drivers. Two independent Stores replayed an approved diagonal Move/Resize
sweep over both output origins using separate seeded streams; the replay also
covered interruption and terminal healing. The current window-local package
matched 140 Open and 928 Close frames on each driver. The diagnostic does not
sample wallpaper or authorize detached paint.

The revised Construction unified replay passed on both GLES drivers for the
scenarios it admits, including regional Close and event handoffs. Seven
targeted native Construction regressions passed after the capture, timing and
artwork fixes. Neither result is a private compositor blur or output-ownership
receipt.

Construction's remaining evidence was closed 2026-12-09 without claiming
native retirement: a matched 8-pair phase-bounded run (Open/Move/Resize/Close,
~1,530 wall samples/arm/phase, native A/A controls, NVIDIA GLES 3.2) meets
the adopted relaxed no-material-regression gate in absolute frame-time terms
(p50 deltas +0.06 to +0.19 ms, cadence held at 16.63-16.67 ms, no drops;
strict ±3% parity is waived for Construction by recorded decision
2026-12-09 - Move/Close p50 are `outside` that inherited diagnostic
with passing controls). The output-recreation soak
completed 10 cycles/backend with per-cycle draw receipts, zero stale draws
and balanced tracked C++ owners; package GL names/bytes and driver
reclamation remain explicitly unmeasured. Allocation-retry and
piece-by-piece combined capture are verified; protected capture remains
unqualified at the native-baseline bound (104 px sentinel column; the
package adds none). See the
[Construction closeout](migration/liquid-burn-construction-closeouts.md) for
numbers and scope.

The [continuation test report](window-continuations.md) includes the
first ext-image-copy request, first native mirror after export,
protected-window and session-lock repair, and two-output scale and
rotation repair on the pinned private compositor. These are scoped
synthetic witnesses; production continuations remain disabled.

### Display-timestamped evidence on a vkms output

Aquamarine's nested Wayland backend emits present events without timestamps. The optional
`HYPRIMATE_EVIDENCE_BACKEND=drm-vkms` route in `tests/nested/compute_evidence.py`
instead runs on the kernel's `vkms` virtual display with Mesa software GLES 3.0.
It gets kernel page-flip timestamps without a physical monitor. This does not measure
hardware GPU timing; use the default nested Wayland backend for private hardware-GLES
parity and live checks.

The private DRM session uses a libseat `noop` seat and masks `/dev/input` with `bwrap`.
It requires a free vkms DRM master: loading the module on this machine while the desktop
is running allowed the desktop compositor to claim it. The paired Cube runs captured
`Virtual-1` at 1280×960 and exceeded 100 timestamped presentation intervals per
observation. The NVIDIA-rendered variant did not produce frames: without the shim,
Aquamarine could not initialize a secondary renderer for vkms, and with it Hyprland
could not obtain an output renderbuffer.

When the host card is busy, the private KVM harness needs no host DRM device
or compositor socket:

```sh
python tests/nested/private_vkms_evidence.py --timeout 30
python tests/nested/private_vkms_hypr_evidence.py --plugin /path/to/hyprimate.so --timeout 110
```

The [direct probe](/var/tmp/hyprimate-vkms-vm-_57kja95/result.json) recorded
12 monotonic guest-kernel flips. The [private Hyprland run](/var/tmp/hyprimate-hypr-vkms-vm-50izha4r/result.json)
recorded 97 diffusion shader draws, 96 timestamped presentations, zero
unstamped presentations and 95 interval samples using Mesa llvmpipe and
guest vkms. Aquamarine emitted renderer-state errors; the retained log
records them. These timestamps measure concurrent output-wide cadence,
not per-image scanout or the paired hardware retirement gate.

The [private Cube preflight](/var/tmp/hyprimate-hypr-vkms-vm-rl3n7n67/cube-results.json)
used the same plugin and two mapped clients in both fresh compositors. It
recorded 340 native Cube draws and 323 package shader draws, with 336 and 319
timestamped intervals, respectively, and no untimestamped events. An earlier
preflight had no workspace draw receipts because the guest did not provide
the shell and `nm` needed for Hyprland's workspace hook lookup. The preflight
checks route attribution only; it does not compare timing or memory.

## Observed verification for this milestone

The Wasmtime-enabled plugin passed the link/import check. Three focused CTest cases passed: the standalone WASM sandbox, the combined package on NVIDIA GLES 3.2 (native and SLIBS), and the combined package on exact Mesa GLES 3.0 (SLIBS). The render tests cover CPU field and vertex uploads, typed parameters reaching kernels and raster stages, independent instances, duplicate ticks, replay, target preservation on parameter and real GL upload faults, and per-instance budget rejection. The WASM-only tests cover invalid signatures (including `v128` in an ABI entry point), expanded-local limits, out-of-range pointers, memory growth, traps, fuel, and host-call/byte budgets. The WASM-disabled build passed the targeted manifest, GLSL and compute example cases; the symlink admission check passed there as well.

The mixed package also passed two private nested Hyprland sessions on NVIDIA
GLES 3.2, one forced native and one forced SLIBS. Both captured the authored
geometry shift, the normal client restored after unload with an active
instance, and the shift after a second plugin load in the same compositor.
Hyprimate's DSO unmapped after unload; only the Wasmtime dependency remained
mapped. The compute receipts recorded 36 dispatches on each requested route
and no field readbacks. [Visual sequence](/tmp/hyprimate-unified-vimZxv/accepted-nested-native/lifecycle-contact-sheet.png);
[native observations](/tmp/hyprimate-unified-vimZxv/accepted-nested-native/observations.json),
[SLIBS observations](/tmp/hyprimate-unified-vimZxv/accepted-nested-slibs/observations.json).
This does not constitute nested GLES 3.0, protected-content or first-party visual parity qualification.

One standalone `shader-runtime-bench --package` sample per route used the combined example, 1920×1080, eight warm-up and 120 measured frames. Values are microseconds. A submission sample includes WASM, uploads, dispatch and raster submission; neither submission nor completion is a display-present interval. `Prepare` includes module and GPU program preparation; no stage-specific attribution is implied.

| Context / route | Prepare | Instance creation | First submit | Warm submission p50 / p95 / p99 | Mean completed |
| --- | ---: | ---: | ---: | ---: | ---: |
| NVIDIA RTX 5060 Ti, GLES 3.2, native | 60,713 | 1,651 | 232 | 20.44 / 25.91 / 33.73 | 44.53 |
| Mesa llvmpipe, GLES 3.0, SLIBS | 6,805 | 216 | 31,639 | 2,371 / 2,651 / 2,750 | 2,353 |

Raw samples: [NVIDIA](/tmp/hyprimate-unified-vimZxv/bench-native.json), [Mesa GLES 3.0](/tmp/hyprimate-unified-vimZxv/bench-es30.json). Each sample reported 16 upload bytes per measured frame and no runtime-counted GL allocations or copies in those frames. Do not use these different devices to compare backends, infer memory totals from GL-only counters, or apply the native-effect retirement gate. Cold preparation on configuration change and first use can still be noticeable.

Eight alternating, matched offscreen runs of the GLSL-only fade compared the same source with WASM compiled out and enabled. Paired median differences (enabled minus disabled) were −0.015 µs at p50, −0.061 µs at p95 and +0.140 µs at p99 for submission; mean completion differed by +0.020 µs. The p99 paired range was −3.339 to +1.080 µs. [Raw pairs](/tmp/hyprimate-unified-vimZxv/glsl-opt-in-pairs.json). This did not show a material steady-state cost in the offscreen fixture. It does not establish equivalence in Hyprland or qualify a native workload.

`shader-runtime-bench --wasm-profile build/wasm-compute/effect.json` attributes only the measured frames; preparation, creation, first submission and warm-up remain uninstrumented. The combined example made 120 guest entry calls and 840 admitted host calls, with 28,800 validated ABI bytes in both [NVIDIA GLES 3.2](/tmp/hyprimate-unified-vimZxv/wasm-opt-in-profile/nvidia.json) and [exact Mesa GLES 3.0](/tmp/hyprimate-unified-vimZxv/wasm-opt-in-profile/gles30.json) runs. These include frame/parameter metadata; only 1,920 bytes reached GPU uploads. Measured mean inclusive/host time per entry was 4.855/3.532 µs on NVIDIA and 27.119/23.990 µs on Mesa. The difference includes the Wasmtime bridge, not just guest instructions, and the clock reads perturb these small samples. This is stage attribution, not a controlled backend or native-animation comparison. The normal command retained its output with WASM enabled or disabled.

## Private-depth rendering milestone

Manifest v2 now supports depth-tested raster geometry in private intermediates.
The runtime reuses scratch renderbuffers by extent, charges their storage in
the instance budget, and clears depth each iteration. The caller's depth buffer
is never attached to an authored pass. The [shader-only depth example](../examples/shaders/depth/effect.json)
needs neither WASM nor compute.

The package validator and GLES tests passed with WASM disabled on NVIDIA GLES 3.2
and exact Mesa GLES 3.0. The GLES checks cover occlusion for `less` and
`less_equal`, replay with a newer frame pending, budget rejection, and restoration
of caller state on successful and failed draws. Both contexts also verified
rejection of nondefault clip control and active depth clamping, without changing
the caller's controls. The Wasmtime-enabled plugin passed the import check and
both mixed-package regressions.

In a private NVIDIA Hyprland session, the example visibly changed which quad
occluded the other. [Captured frames](/tmp/hyprimate-unified-vimZxv/final-depth-window/contact-sheet.png)
and [observations](/tmp/hyprimate-unified-vimZxv/final-depth-window/observations.json)
record the result. This qualifies the new primitive, not the native Paper, Burn,
or Planet Hop visual behavior.

## Dynamic draw counts milestone

Manifest v2 can bind integer parameters to the active vertex/index and
instance prefixes of a mesh. The validator budgets the full declared draw
capacity; WASM can update the counts and upload vertex or instance data with
the existing ABI. A zero count issues no draw, and advancing a pending tick
does not change the counts seen by a read-only replay. This does not add
mutable indices or variable-size buffer allocation.

The [WASM mesh example](../examples/shaders/wasm-mesh/effect.json) passed the
indexed prefix, instancing, capture replay, and zero-draw target preservation
checks on NVIDIA GLES 3.2 and exact Mesa GLES 3.0. The Wasmtime-enabled plugin
passed its import check and the seven focused package/GLES/WASM cases passed.
A private NVIDIA Hyprland session showed
[one](/tmp/hyprimate-unified-vimZxv/qualified-wasm-mesh-window/one.png),
[two](/tmp/hyprimate-unified-vimZxv/qualified-wasm-mesh-window/two.png), and
[three](/tmp/hyprimate-unified-vimZxv/qualified-wasm-mesh-window/three.png)
instances at the authored phases with no compute dispatch.

## Cube package candidate

Both Cube variants are [an ordinary GLSL-only workspace package](../examples/shaders/cube/effect.json).
One GLES 3.0 draw generates the exterior bevels or six interior room faces
from the vertex ID, sampling the two named `composite` views. The interior
uses a subpixel guard band to close cracks at independently clipped face edges.
It does not alter capture resolution, endpoint mapping, mesh density, or filtering.

The native material and the real loader/runtime matched on 936 RGBA8 frame
pairs per context on NVIDIA GLES 3.2 and exact Mesa GLES 3.0. This covers
13 phases, three aspect ratios, both directions, both variants and tilt/zoom
extrema. Endpoints matched exactly; interior room-edge differences are
accepted only within one pixel and when the candidate matches the nearby
native face. Uncovered candidate pixels and alpha differences fail the test.
Read-only replay retained the prior pose with a newer tick pending.
[Matched native/package frames](/tmp/hyprimate-unified-vimZxv/cube-matched-pairs/matched-contact-sheet.png).

In four private 1280×960 NVIDIA RTX 5070 Ti sessions, both paths visibly
turned and returned to the original workspace when interrupted. The authored
Cube path presented 140 solid frames and 141 inside-out frames.
[Private workspace captures and raw scope reports](/tmp/hyprimate-unified-vimZxv/cube-authored-live/).
These nested screenshots are not phase-locked; use the offscreen pairs for
pixel comparisons.

| Variant / route | Draw scope wall p50 / p95 / p99 (µs) | Draw interval p50 / p95 / p99 (ms) |
| --- | ---: | ---: |
| Solid / native | 36.1 / 70.3 / 86.6 | 16.678 / 16.945 / 17.114 |
| Solid / package | 82.6 / 117.3 / 143.1 | 16.681 / 17.004 / 17.380 |
| Inside-out / native | 29.7 / 73.6 / 90.7 | 16.691 / 16.893 / 17.169 |
| Inside-out / package | 80.8 / 107.6 / 131.3 | 16.678 / 16.921 / 17.291 |

These diagnostic scopes are not a performance acceptance test. Both paths
refresh workspace scenes, but the native path reports its material and final
display as separate samples. This fixture has no timestamped display
presentation; see the later coverage and evidence disposition below.
The native Cube remains selectable and is not replaced by the candidate.

```sh
cmake --build build --target cube-package-tests
ctest --test-dir build -R '^cube-package(-es30)?-tests$'
EGL_PLATFORM=surfaceless build/cube-package-tests examples/shaders/cube/effect.json /tmp/cube-pairs
/usr/bin/python tests/nested/cube_package_evidence.py /tmp/cube-private \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package examples/shaders/cube/effect.json
```

### Paired Cube solid cadence

Eight native/package and eight interleaved native/native pairs used
the same plugin and a private 1280×960, 60 Hz NVIDIA RTX 5070 Ti output.
Each observation warmed up two turns and measured two 1,400 ms linear
turns at −20° tilt and 0.25 zoom. All observations recorded 172–173 draws.
[Raw profiles, controls and machine receipts](/tmp/hyprimate-unified-vimZxv/cube-solid-timing-matched/).

| Draw interval | Native median (ms) | Package median (ms) | Paired ratio interval (99.2% coverage) |
| --- | ---: | ---: | ---: |
| p50 | 16.670 | 16.668 | 0.9995–1.0003 |
| p95 | 16.850 | 16.884 | 0.9936–1.0075 |
| p99 | 17.140 | 17.075 | 0.9904–1.0054 |

All cadence intervals fit the provisional ±3% margin. Callback arrivals also
fit, but the callbacks carry no display timestamps. Draw-scope medians were
34.3/69.8/82.4 µs native and 90.5/120.0/143.0 µs for the package
(p50/p95/p99); these scopes cover different work. Total compositor time,
observable startup, missed refreshes, concurrency, and the inside-out
variant are not qualified by this run.

```sh
/usr/bin/python tests/nested/workspace_package_bench.py --plugin build/hyprimate.so \
  --render-node /dev/dri/renderD128 --out /tmp/cube-timing \
  --behavior cube_solid --pairs 8 --legs 2 --warmup 2
```

### Coverage: queued turns, gestures, HDR, full presentation cost

`tests/nested/cube_coverage_evidence.py` covers queued turns and HDR attempts
native/package on both variants; gestures use the cube configurations of
`tests/nested/workspace_swipe_evidence.py` (`--configurations
cube-native-solid,cube-package-solid,cube-native-inside_out,cube-package-inside_out`,
6 cases each: keyboard, forward, reverse, cancel, interrupt, continuous).
On Mesa the same swipe boot runs inside the private vkms guest
(`tests/nested/private_vkms_cube_guest.py` via `--cube-coverage`).

Results (2026-12-09):

- Gestures: all four cube configurations pass 6/6 on NVIDIA (host swipe
  harness) and 6/6 in the Mesa guest.
- Queued turns: chained A→B→C cube turns settle at each leg endpoint
  (capture distances) native and package, both variants, on NVIDIA and in
  the Mesa guest.
- Simulated HDR: the offscreen RGBA16F check in `cube-package-tests` passed on
  NVIDIA GLES 3.2 and Mesa llvmpipe GLES 3.0. It exercised unclamped
  destination values up to 2.5, with pixel-exact endpoints and a native/package
  mid-turn comparison. That is render-target evidence, not an output range.
- Full presentation cost (paired `workspace_package_bench.py`, 8 pairs,
  RTX 2070 SUPER, locked clocks): package/native ratios of medians are
  ~1.00 for both variants (draw p50 0.999/1.000, draw p95 0.999/1.001,
  callback p50 1.000/1.000; bench verdicts within the ±3% margin at p50/p95,
  p99 inconclusive). These are draw and callback intervals, not timestamped
  display presentation. The earlier ~2× draw
  figure came from diagnostic draw scopes, which cover different work.
- Mesa vkms pairs are diagnostic scope only (llvmpipe guest): draw p50
  ratios 1.010 (solid) / 0.997 (inside_out), p95 1.380 / 0.792, peak
  RSS/PSS ratios 1.040/1.044 (solid) and 0.975/0.973 (inside_out); all
  verdicts inconclusive. Not a performance pass and not retirement
  qualification (`retirement_qualified: false`).

Evidence: `/var/tmp/cube-results/nvidia-cost-solid/summary.json`,
`/var/tmp/cube-results/nvidia-cost-inside/summary.json`,
`/var/tmp/cube-results/nvidia-queued2/`, `/var/tmp/cube-results/nvidia-swipe/`,
`/var/tmp/hyprimate-hypr-vkms-vm-wnl967ce/evidence/summary.json`.

#### Cube output evidence disposition (2026-12-10)

**Physical HDR10 — blocked by the available sinks.** The recorded NVIDIA
nested and Mesa VKMS guest attempts report `hdr_active=false` for native and
package, in both variants. The current connected physical outputs
(`card3-DP-8`, `card3-DP-9`, `card3-HDMI-A-3`) have no CTA HDR Static
Metadata block or PQ support in their EDIDs. The disabled, forced-on
`card2-HDMI-A-2` exposes the same SDR EDID as `card3-HDMI-A-3`;
`card0-Virtual-1` has no EDID and is not a physical sink. No physical
range was measured. Closing the physical test requires a real PQ/HDR10 sink
on an HDR-capable DRM output and calibrated capture or measurement of the
extended range under matched settings with HDR active in both arms.

**Emulated sink — HDR activation verified on NVIDIA DRM.** A temporary
synthetic EDID advertising BT.2020 RGB and HDR10/PQ on the spare RTX 5070 Ti
`card2-HDMI-A-2` let private stock Hyprland select `colorManagementPreset=hdr`
(PQ) and the 10-bit `XBGR2101010` format. The preset was active during and
after profiled turns for both Cube variants: solid drew 116/117 frames and
inside-out drew 115/115 frames (native/package). The original SDR override
and the connector's exposed SDR EDID were restored and verified. The nested
Wayland control selected a 10-bit format but stayed in `srgb`, so bit depth
alone does not establish HDR activation. This verifies compositor HDR
activation against an emulated sink, not physical scanout, emitted range,
or visual parity in HDR. Mesa's HDR evidence remains offscreen simulation
only.

HDR activation receipts: `/var/tmp/cube-hdr-edid.2Yku3Q/probe/hdr.json`
(solid arms), `/var/tmp/cube-hdr-edid.cIlNLj/probe/native/hdr.json` and
`/var/tmp/cube-hdr-edid.z6P2jw/probe/package/hdr.json` (inside-out arms).
Nested control: `/var/tmp/cube-hdr-emulated.yNgG1g/probe/hdr.json`.

**Presentation timing — inconclusive.** Yields below are native/package for
the same variant, not draw or callback counts unless marked untimestamped.

| Route | Timestamped presentation intervals retained | Interpretation |
|---|---|---|
| NVIDIA nested Wayland, 8 pairs per variant | 0/0 for both variants | All events untimestamped: 2,758/2,760 solid, 2,759/2,757 inside-out; native/native controls also yielded zero timestamped intervals. |
| Mesa llvmpipe KVM/VKMS, 8 pairs per variant | 2,625/2,416 solid; 2,436/2,556 inside-out | No untimestamped events. Guest kernel software page-flip timestamps are output-wide, not physical scanout measurements. Both verdicts were inconclusive (`retirement_qualified=false`). |
| Mesa llvmpipe KVM/VKMS route-attribution preflight | 336/319 | No untimestamped events. Software-only; confirms route attribution, not comparative timing. |
| Host Mesa VKMS (historical) | More than 100 per observation | Virtual kernel flips, not hardware timing. Host VKMS is currently held by the desktop; prior private modesets while occupied failed with `EACCES`. |
| Host NVIDIA-rendered VKMS (historical) | 0; no frames | Secondary-renderer initialization failed without the shim; with it, the output renderbuffer was unavailable. |
| Direct NVIDIA DRM on the forced connector | No matched Cube timing run | This route yielded hardware timestamps for Smoke. The synthetic-EDID Cube run checked HDR activation and draw attribution, not presentation timing. |

Guest pair receipts: `/var/tmp/hyprimate-hypr-vkms-vm-_azgei94/cube-results.json`
and `/var/tmp/hyprimate-hypr-vkms-vm-qp1doow8/cube-results.json`. See also
[host VKMS evidence](#display-timestamped-evidence-on-a-vkms-output).

**Mesa scope.** Qualified for functional parity only: actual GLES 3.0
offscreen render/replay (936 matched RGBA8 pairs, both variants), RGBA16F
simulated HDR, and the private guest's live queued-turn endpoint settlement
and gesture checks (6/6 in each native/package variant). The llvmpipe
guest timing, memory, and software presentation measurements are diagnostic
only. Neither physical HDR10 nor hardware presentation timing is qualified;
these results do not qualify Cube for retirement.

```sh
python3 tests/nested/cube_coverage_evidence.py --plugin build/hyprimate.so \
  --render-node /dev/dri/renderD130 --package examples/shaders/cube/effect.json \
  --probe build/workspace-swipe-probe.so --out /tmp/cube-coverage --check queued
/usr/bin/python tests/nested/workspace_swipe_evidence.py --plugin build/hyprimate.so \
  --probe build/workspace-swipe-probe.so --out /tmp/cube-swipe \
  --configurations cube-native-solid,cube-package-solid,cube-native-inside_out,cube-package-inside_out
```

## Authored workspace views and Lava

The [workspace capture profiles](shaders.md#authored-workspace-captures)
lease only named, full-output inputs from the current turn. The legacy snapshot
contract still works without the manifest opt-in. Raw view bindings are
render-only, have no exported handle, and are validated before simulation or
presentation. Coverage refers to aggregate pass coverage, not an individual
window or layer. A new profile does not grant another workspace or output.

The [Lava packages](../examples/shaders/lava/README.md) retain four materials,
with `melt.json` sampling opaque composites and `burn-up.json` sampling the
before-window, after-window, and full-shell views. Both request native timing.
The native and package renderers matched on 96 controlled RGBA8 pairs across
both modes, all four materials, both directions and six phases on NVIDIA
GLES 3.2. Endpoints were exact; interior differences were at most two RGB
levels. Both packages also rendered exact endpoints on genuine Mesa GLES 3.0.
The native burn fixture needs GLES 3.1 texture-level queries, so it was not
used as the comparator on 3.0. A separate GLES test verified that a named
view preserved RGB above 1 in an FP16 input on both contexts.

In the final private 1280×960 NVIDIA run, the packages presented 118 melt and
119 burn-up frames across a turn and reversal, with **Rotation** as the
configured native style. The queued tests presented 171/172 frames and
verified `A → B` followed by `B → C` in the completed log. Both packages
declined a subsequent turn with protected content (zero package frames).
[Final captures, protection and queue receipts](/tmp/hyprimate-unified-vimZxv/lava-authored-qualified/).

The Lava qualification was signed off on 2026-12-08: `lava-package-tests` passed on NVIDIA GLES 3.2 (RTX 2070 SUPER, driver 620.73.04), `lava-package-es30-tests` passed on Mesa llvmpipe GLES 3.0 (Mesa 26.3.1), and `workspace-turn-tests` (forward/reverse, cancellation, protection, queued turns) and `workspace-transition-tests` passed. The Lava workspace-qualification criterion is met; the cutover and retirement caveats below still apply.

The following earlier, matched-fixture profiles are from
[the visual comparison run](/tmp/hyprimate-unified-vimZxv/lava-package-live/comparison-contact-sheet.png).

| Mode / route | Draw scope wall p50 / p95 / p99 (µs) | Draw interval p50 / p95 / p99 (ms) |
| --- | ---: | ---: |
| Melt / native | 31.5 / 77.4 / 103.6 | 16.672 / 16.910 / 17.197 |
| Melt / package | 80.5 / 110.9 / 127.8 | 16.676 / 16.842 / 16.974 |
| Burn-up / native | 32.2 / 80.6 / 92.0 | 16.671 / 16.956 / 17.228 |
| Burn-up / package | 70.7 / 88.4 / 102.5 | 16.675 / 16.886 / 17.093 |

Like Cube, this is scope-level evidence coupled to a visual test, not proof
of the steady-state performance margin. Output scale/transform, live callbacks,
reload, context replacement, gestures, and boundary revocation were checked
per item on 2026-12-09 on NVIDIA GLES 3.2 and on Mesa GLES 3.0 in the
private KVM/vkms guest (see the Lava row in
[unified-native-matrix](unified-native-matrix.md)). NVIDIA nested timestamped
presentation, direct EGL context-loss injection, and authored gesture-retreat frames
remain limitations carried into Brief I.

```sh
cmake --build build --target lava-package-tests
ctest --test-dir build -R '^lava-package(-es30)?-tests$'
/usr/bin/python tests/nested/lava_package_evidence.py /tmp/lava-private \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --packages examples/shaders/lava
```

### Paired Lava melt cadence

Eight native/package pairs and eight interleaved native/native controls
ran serially on the same plugin and private 1280×960, 60 Hz output.
Each observation warmed up two turns and measured two turns in a fresh
compositor with the same clients and `crust_plates` material. Each timed
observation drew 172–173 frames; no screenshots were taken in the timed
interval. [Raw profiles and machine receipts](/tmp/hyprimate-unified-vimZxv/lava-paired-melt-observed/).

| Draw interval | Native (ms) | Package (ms) | Exact paired package/native interval |
| --- | ---: | ---: | ---: |
| p50 | 16.667 | 16.671 | 0.9995–1.0007 |
| p95 | 16.878 | 16.888 | 0.9909–1.0049 |
| p99 | 17.151 | 17.213 | 0.9839–1.0168 |

The table reports medians of the observation percentiles. Same-route
control drift was below 0.08%, and the exact confidence bounds (at least
95% coverage) were within the provisional 3% margin for draw intervals.
Backend callback cadence also passed that margin, but every callback was
untimestamped. No physical presentation, missed-refresh, or display
latency conclusion follows. The native draw scope's p50/p95/p99 was
35.6/70.4/86.6 µs and the package scope's was 82.4/114.7/136.3 µs;
these scopes surround different work and are not a whole-frame
CPU comparison. Burn-up concurrent and larger-output (1920x1440) workloads
were measured separately in the 2026-12-09 cutover checks (see the Lava row
in [unified-native-matrix](unified-native-matrix.md)); they were not part of
this paired melt run. This does not pass the retirement gate.

```sh
/usr/bin/python tests/nested/workspace_package_bench.py --plugin build/hyprimate.so \
  --render-node /dev/dri/renderD128 --output /tmp/lava-paired-melt \
  --behavior melt_with_workspace --pairs 8 --legs 2
```

## WASM-driven index topology

A v2 mesh can reserve and publish a bounded `u16` or `u32` index prefix
independently of its vertex and instance data. The element buffer lives
with the instance; a CPU upload validates the whole prefix before issuing
a single buffer update. Replay uses the already-published draw count and
indices. Cloth and Construction no longer require a fixed superset of
indices to express topology changes, but their native engines are unchanged.

The [streamed-index example](../examples/shaders/wasm-indexed/effect.json)
and focused tests passed on NVIDIA GLES 3.2 and exact Mesa GLES 3.0. Tests
cover both widths, topology changes at constant index count, an empty
upload, replay, out-of-range values, independent instances and transfer
accounting. A private nested NVIDIA Hyprland run observed the same
left/right/empty sequence in [presented frames](/tmp/hyprimate-unified-vimZxv/wasm-indexed-qualified/).

## Swarm full event qualification

The earlier [NVIDIA GLES 3.2 evidence](/var/tmp/hyprimate-swarm-full.EyqHjp/replay-native-math-nvidia/)
and [Mesa GLES 3.0 evidence](/var/tmp/hyprimate-swarm-full.EyqHjp/replay-native-math-mesa/)
retain **127 paired raster samples per driver** for the former expanded-mesh
renderer. They compared native mesh prefixes, bounds, status and pixels;
maximum channel differences were 5/255 and 2/255. These remain historical
references, not the current compact instance layout.

Seeded cases cover scales **0.75, 1, 1.25 and 1.5**, initial captures
**440×300 and 520×356**, and active growth/shrink through **520×356 and
400×270** physical pixels. They exercise simultaneous translation/resize,
resize-only samples during active Move, natural regrouping, exact docking,
fresh Close, and Close after sampled Open motion or Move resize.
Future seeded meshes and departure choices match the retained native
solver and differ from a rebuilt control; this verifies position, velocity
and RNG continuity observationally, without exporting private RNG state.
The original native solver and sprite assets are unchanged.

The current [RTX 5060 Ti replay](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/check-candidate-originfix/replay-nvidia/)
and [Mesa GLES 3.0 replay](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/check-candidate-originfix/replay-mesa/)
each pass **148 native-raster comparisons**, including ten fractional-origin
Open→Close and Move→Close samples. Maximum channel differences are 6/255 and
2/255 under the user-approved bounded raster policy below. Compact CPU
instance uploads are byte-identical across backends; they are not compared
with native expanded triangle arrays. Native status, bounds, body packets
and actual field-instance counts remain checked.

Actual field draw probes verify populations **1, 17 and 400**: observed
instance maxima equal those populations, with zero-body frames in each
track and no draw beyond the 400-agent declaration. Growth/shrink keeps
the same WASM store and dynamic buffers while replacing only transient
raster storage on the owning draw. Focused lifecycle tests also cover
replay, duplicate ownership, allocation failure, Store progress and caller
GL bindings.

Reproduce the seeded comparison with
`shader-swarm-package-replay EFFECT_JSON ATLAS_METADATA --output DIRECTORY`;
use `--require-es30` in an actual Mesa GLES 3.0 context. Build the guest with
`examples/shaders/wasm-swarm/build.sh`, which also stages the native atlas.
Its steering functions use the bounded native scalar-math imports: local
WASI libm differences had amplified into different crowd interactions.
The [math ABI](wasm-effects.md#window-worker-profile-v1) admits the same
pure operations to synchronous lifecycle calls, with a shared
2,097,152-operation limit and an independent same-sized host-crossing
limit per tick, plus finite argument/result checks. Swarm
explicitly requests the existing 128-million lifecycle fuel ceiling; the
runtime default remains 32 million and worker budgets are unchanged.
The [NVIDIA catch-up replay](/var/tmp/hyprimate-swarm-live-gaps.vCExIw/catchup-probe.log)
and [Mesa catch-up replay](/var/tmp/hyprimate-swarm-live-gaps.vCExIw/replay-mesa.log)
also compare 400-agent held/released Move at alternating 0.125/0.25-second
deltas. Both pass with zero bounds error and a measured peak of 1,004,976
math calls in one Observe/Project tick. This accommodates bounded catch-up
work; it is not a solver optimization or a real-time performance claim.

The guest build enables standard WebAssembly SIMD with `-msimd128`;
the host already admits this feature. It enables neither fast-math nor
relaxed SIMD, and scalar host-math imports remain scalar. The
[SIMD NVIDIA replay](/var/tmp/hyprimate-swarm-live-gaps.vCExIw/replay-simd-nvidia/)
and [SIMD Mesa replay](/var/tmp/hyprimate-swarm-live-gaps.vCExIw/replay-simd-mesa/)
each pass 129 paired raster samples with the same mesh, bounds, status and
RGBA checks. The current SIMD guest also passes private Mesa
[held Move/Resize](/var/tmp/hyprimate-hypr-vkms-vm-5mvms6ce/evidence/summary.json)
and [0.75× Close](/var/tmp/hyprimate-hypr-vkms-vm-qcyxovh9/evidence/summary.json),
including interrupted and protected controls. This is compatibility/parity
evidence, not a measured SIMD speedup.

An [additional concurrent VM trial](/var/tmp/hyprimate-hypr-vkms-vm-z6ac3sdc/evidence/close-075/)
failed its native Open-to-Move outside-pixel assertion before reaching the
package route. The serial rerun above passed; the failed trial does not
establish whether native completion or host contention caused the missing
pose. It remains preserved rather than attributed to SIMD or omitted.

The [final-router private NVIDIA captures](/var/tmp/hyprimate-swarm-full.EyqHjp/nvidia-private/observations.json)
verify that resize alone starts no Move owner, active resize stays
package-owned, and release hands back the exact flat client. Both native
and package runs erase exactly after resized Move-to-Close, with no fallback.
The [520×356 Close run](/var/tmp/hyprimate-swarm-full.EyqHjp/nvidia-private/close-router-final/)
also covers Open→partial Move→Close and protected source refusal.
Separate physical 0.75×/1.5× Open and 1.5× Close captures passed with the
preceding plugin build; the index records those artifact hashes separately.

Private compositor captures are a separate lifecycle witness, not seeded
frame parity. The [private Mesa run](/var/tmp/hyprimate-hypr-vkms-vm-izu9yu15/evidence/summary.json)
passes all six cases: Open and Close at 0.75×/1.5×, and Move and Resize at
1×, including interrupted Close and protected-source controls. The actual
compositor reports GLES 3.0 llvmpipe on guest VKMS. Fractional cases use the
available 1920×1440 mode. The isolated KVM guest exports neither host DRM
nor input devices or networking; only its staged runtime is mounted
read-only and its evidence directory writable.
[Provenance and staged hashes](/var/tmp/hyprimate-hypr-vkms-vm-izu9yu15/evidence/provenance.json)
accompany physical-pixel captures and contact sheets. This is software
compositor evidence, not Mesa hardware or presentation-timing qualification.
Reproduce it with `tests/nested/private_vkms_hypr_evidence.py --swarm
--plugin PLUGIN --swarm-package EFFECT_JSON --timeout 450`.

The [private NVIDIA 0.75× Close rerun](/var/tmp/hyprimate-swarm-live-gaps.vCExIw/nvidia-close-075-final/)
now passes both native and package controls. Native Swarm keeps the captured
window's placement when sampling the monitor-sized fadeout snapshot,
instead of recentering that crop outside the client at fractional scale.
The [held-Move resize rerun](/var/tmp/hyprimate-swarm-live-gaps.vCExIw/nvidia-resize-final/observations.json)
also passes on NVIDIA and Mesa: a real Move grab remains held through
growth/shrink, so slow capture cannot let the control naturally dock before
the active-resize sample. Both tracks retain the exact flat/erase and
no-fallback assertions. The native solver and artwork remain unchanged.

### Exact-preserving math work reduction

Swarm now prunes provably out-of-range crowd candidates and batches the
remaining native `hypot` calls without changing binary64 inputs, force-sum
order or sequential agent updates. A single remaining pair uses the scalar
import. Native Swarm remains on the scalar path. The reusable
[`hyprimate_math_v1.batch` SDK primitive](wasm-effects.md#window-worker-profile-v1)
supports the eight existing native functions, with separate sine and cosine
implementations, at most 512 operations per request, checked/disjoint guest
ranges, finite values and operation-based quotas. Empty requests also consume
the independently bounded host-crossing budget. No whole-array host copy or
temporary heap array is needed; Swarm's bounded guest stack scratch is
11,200 bytes.

Render projection uses the SDK's existing instanced meshes and ordinary
GLES 3 vertex shaders rather than expanding clipped triangle fans in WASM.
The guest packs tile-relative inputs, subtracting home positions in double
precision; sprite sizing/trigonometry and piece transforms run in the vertex
stage. This is renderer-only float arithmetic, not a change to binary64
steering, force accumulation, RNG or lifecycle state. No compute extension
or new SDK ABI is required. Authors can reuse the
[`effect.json`](../examples/shaders/wasm-swarm/effect.json) attribute layout
and [`projection.hpp`](../examples/shaders/wasm-swarm/projection.hpp) packing
pattern without a new cache or optimizer framework.

| Declared six-stream capacity | Bytes |
|---|---:|
| Former expanded vertices | 430,688 |
| Compact instances | 142,640 |

Sprites use 80-byte records, pieces 48-byte records and cuts 32-byte records.
The unchanged field record is 20 bytes. Project makes no native scalar-math
calls; physics retains its bounded native-math imports. Four-sample
[interleaved microbenchmarks](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/vertex-micro-summary.json)
show case-dependent Project CPU reductions, not whole-frame qualification.
The initial compact projection also reduces
[active transfer volume](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/micro-summary.json)
by roughly 58–62%; host callback count/time is not claimed to improve.

The [CPU benchmark provenance](/var/tmp/hyprimate-swarm-opt.VLU1ip/provenance.json)
records a Ryzen 5 5600X, GCC 16.2.1, WASI Clang 19.1.5 and Wasmtime 51.0.0.
These CPU-solver measurements keep SIMD settings identical across variants;
no fast-math, relaxed SIMD, guest-libm replacement or approximate steering
function is introduced. The following
are median empirical percentiles over two runs of three repetitions, each
with 30 timed fixed-input CPU steps, in microseconds:

| Agents | Scalar p50 | Scalar p95 | Scalar p99 | Prune/batch p50 | Prune/batch p95 | Prune/batch p99 |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 2.99 | 3.07 | 3.10 | 2.99 | 3.07 | 3.17 |
| 17 | 42.01 | 46.80 | 47.61 | 30.67 | 34.51 | 35.23 |
| 250 | 685.10 | 948.97 | 977.56 | 441.82 | 550.84 | 566.72 |
| 400 | 931.65 | 1202.73 | 1225.82 | 620.88 | 745.82 | 756.17 |

[Both final micro runs](/var/tmp/hyprimate-swarm-opt.VLU1ip/final-micro-1.log)
and the [independent repeat](/var/tmp/hyprimate-swarm-opt.VLU1ip/final-micro-2.log)
retain scalar, pruning-only, batching-only and combined measurements.
The [math-only measurements](/var/tmp/hyprimate-swarm-opt.VLU1ip/final-crossings-labeled.csv)
separate native packing/evaluation baselines from actual runtime calls and
zero-work crossings. Packing rows count work items, not evaluated functions;
empty rows use nanoseconds per invocation. Runtime residuals include VM,
validation and initialization costs, not pure marshalling alone. Full Swarm
timings include its actual gather, packing and result-consumption work.

Per-step transit caching was tested and found bitwise correct, then removed:
its marginal incremental benefit did not justify its extra invalidation
paths and 3,600-byte scratch. The
[rejected six-mode experiment](/var/tmp/hyprimate-swarm-opt.VLU1ip/rejected-cache/)
and [measurements](/var/tmp/hyprimate-swarm-opt.VLU1ip/swarm-micro-3.jsonl)
remain archived. No cache framework is added to the SDK.

`swarm-cpu-parity` compares 6,145 fieldwise snapshots per variant against
the native scalar model and an additionally compiled frozen-source guest.
It includes RNG, all agent fields, timing, geometry and hash contents, not
padding or allocation addresses. The extended case runs 4,096 active held
steps with translation, resizing and retuning before release and Close.
An additional 463 commands exercise Open→Close at a quarter/half-device
origin and Move→Close with fractional logical placement and translation.
Signed-zero, pause-boundary, reset and catch-up cases also pass. Runtime
tests cover scalar/batch bit equality, malformed ranges/signatures/counts,
finite values, overlap, shared quotas, empty-request exhaustion, resets,
sibling stores and worker execution.

The [relocatable SDK proof](/var/tmp/hyprimate-swarm-opt.VLU1ip/sdk-proof-complete.log)
compiles a C consumer with the checkout hidden, then executes all eight
operations through the real runtime: 64 operations, 40 crossings, and
bitwise equality with scalar imports. The
[NVIDIA raster replay](/var/tmp/hyprimate-swarm-opt.VLU1ip/raster-nvidia/)
and [Mesa raster replay](/var/tmp/hyprimate-swarm-opt.VLU1ip/raster-mesa/)
retain the existing mesh, bounds, status and RGBA tolerances against a
test-only raster reimplementation, not the shipped native renderer. They
are regression checks, not true-native visual or draw-time qualification.
The 400-agent catch-up peak is now 614,819 mathematical operations; resource
ceilings are not increased.

The [historical live CPU-scope measurements](/var/tmp/hyprimate-swarm-opt.VLU1ip/live-final/comparison.json)
cover 1/17/250/400 agents, one/two independently addressed clients and three
repetitions, with no fallback and exact final wallpaper erasure. For two
concurrent clients, median per-instance update-thread CPU scope times are:

| Agents per client | Scalar p50 ms | Prune/batch p50 ms | Scalar p99 ms | Prune/batch p99 ms |
|---:|---:|---:|---:|---:|
| 1 | 0.02265 | 0.01710 | 0.06627 | 0.04350 |
| 17 | 0.13168 | 0.09593 | 0.17994 | 0.12937 |
| 250 | 3.27204 | 1.49472 | 4.82711 | 2.16255 |
| 400 | 5.50646 | 2.41098 | 7.27859 | 3.31973 |

These live seeds/phases are not matched. CPU scopes are not whole-frame
times; output cadence is shared by concurrent clients. The full profiles
retain output-interval percentiles and whole-compositor RSS samples, which
must not be presented as per-style heap measurements. The
[retained Move/Resize-to-Close witness](/var/tmp/hyprimate-swarm-opt.VLU1ip/private-lifecycle-final/observations.json)
also passes with the selected guest. This is a measured CPU-work reduction
on the recorded system, not a universal frame-rate or native-retirement claim.

Those live runs used the RTX 5070 Ti, not the required RTX 5060 Ti, and
are excluded from current GPU performance qualification. They are not
evidence that the 5060 timing gates pass. The CPU-only microbenchmarks and
separately identified offscreen 5060 measurements remain distinct.

The [current RTX 5060 Ti live comparison](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/live-5060-vertex/comparison.json)
passes 32 **Move-only** workloads: 1/17/250/400 agents, one/two independent
clients and two repetitions per group and variant. Open and Close are
disabled in this harness. Shader routing, no fallback, visible clients and
exact wallpaper cleanup pass. Its
[style CPU scopes](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/vertex-live-summary.json)
have short, independently seeded samples; large-population trends are not
a universal speedup or whole-frame p95 claim.

The separate [two-window Move→Close proof](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/originfix-live-summary.json)
passes at scales 1 and 1.25, including fractional device-pixel origins.
Both have no fallback or other-route draws, advance the surviving shader
owner after rearming, erase the first source interior, and restore the
terminal wallpaper outside the helper marker. This is actual controller
lifecycle evidence, not worker receipts or bitwise selected-pose proof.

### Actual native Swarm draw acceptance

The private `swarm-native-pass-probe` uses test-only `SNativeSwarmModule` as
the unchanged native reference renderer in a real stock Hyprland 0.57.2 render
context; it is not the shipped production Swarm draw path. Its native side
includes native mesh generation, layer/filter and final pieces. Both paths use
premultiplied RGBA source, scale 1, and full isolated canvas: 440×300 with
250 agents and 1280×720 with 400 agents. Cases cover Open, held Move, fresh
Close, retained Open→Close and retained Move→Close. No source capture,
protection/lock/export bypass or compositor-presentation receipt is claimed.

Draw timings include native mesh generation or guest Project, uploads,
isolated output acquisition, rasterization and `glFinish`. Model advance /
guest Observe, readback and reporting are excluded. Native/package order
alternates; each case retains 87–88 measured draws after eight warmup draws.
The strict gates remain package p50 ≤ native p50 + 0.10 ms and package p95
≤ native p95. The explicitly user-approved raster gates are maximum RGBA
error ≤ 8/255, mean per-pixel maximum error ≤ 0.25/255, and fraction of pixels
exceeding 5/255 ≤ 0.001. A fully zero native frame requires an exactly zero
package frame. Physics-state equality, security checks and timing margins
are unchanged; reports retain the distribution statistics.

Native final pieces inherit the caller's blend state. The probe now installs
the normal compositor premultiplied entry state (`GL_ONE`,
`GL_ONE_MINUS_SRC_ALPHA`) for RGB and alpha and asserts it before every native
draw, outside the clocks. Its former default raw-material bracket disabled
blending: transparent overlapping walker rectangles then overwrote the
standing layer. The earlier 249–255/255 failures therefore used an incorrect
native caller precondition, not a demonstrated package material mismatch.
Neither the shipped native renderer nor the simulation was changed to fix
this comparison.

The [corrected evidence](/var/tmp/hyprimate-swarm-drawfix.L7GQaz/evaluation-final.json)
retains the complete reports, rejected experiments and final checks. NVIDIA
GLES 3.2 uses an RTX 5070 Ti / driver 620.73.04; actual Mesa GLES 3.0 uses
clean stock Hyprland 0.57.2 in a private vkms guest, llvmpipe / LLVM 23.1.5
and two renderer threads. The corrected native comparisons pass the visual
gate at both sizes on both backends, with worst max RGBA error 2/255.
Mesa is software guest evidence, not hardware or physical-presentation
performance evidence.

Composition continues directly in the linearly sampled mask layer. The SDF
pass writes only the standing half, reads only the field, and is omitted at
zero smoothing; it never samples its own destination. The source pass clips
the unused standing quad when no visible standing agent exists. The field
stores only its consumed red channel in R16F, preserving half precision and
additive accumulation order.

Against the preceding seven-pass graph, this removes the separate RGBA8
smooth texture and three unused half-float field channels:

| Canvas / agents | Transient texture bytes removed |
|---|---:|
| 440×300 / 250 | 1,853,928 |
| 1280×720 / 400 | 12,918,408 |

The previous [Mesa comparison](/var/tmp/hyprimate-hypr-vkms-vm-xsiyxusg/evidence/swarm-acceptance/probe/observations.json)
passed all ten timing and visual gates. Earlier
[NVIDIA runs](/var/tmp/hyprimate-swarm-timing-close.65eRQS/evaluation-current.json)
used the RTX 5070 Ti, which hosts an independent AI workload, rather than
the required RTX 5060 Ti; their timings remain excluded. The
[first correct-device comparison](/var/tmp/hyprimate-swarm-timing-close.65eRQS/native-5060-final/probe/observations.json)
passed visual checks but failed all ten strict timing cases, without
reproducing the reported 15× render-cost increase.

The latest vertex-renderer [RTX 5060 Ti native run](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/native-5060-vertex/probe/observations.json)
passes all ten visual/lifecycle cases and all p50 gates, but only **8/10 p95
gates**. Its [Mesa GLES 3.0 native run](/var/tmp/hyprimate-hypr-vkms-vm-bmu2udks/evidence/swarm-acceptance/probe/observations.json)
passes all ten timing and visual/lifecycle cases. Each case has 87–88 paired
samples; large software-VM tails are not desktop presentation performance.

| Remaining RTX 5060 Ti case | Native p95 ms | Package p95 ms |
|---|---:|---:|
| Open, 440×300 | 0.445545 | 0.531911 |
| Move, 440×300 | 0.463684 | 0.468423 |

Those timings precede the fractional-origin admission fix; no new timing
qualification is claimed for that fix. The retained final staged package
is byte-identical to the functionally validated origin-fix package.
The user accepted the two small p95 differences as non-blocking and closed
the [full-coverage plan](migration/swarm-full-coverage.md). The original strict
NVIDIA timing gate still fails those two cases; this is accepted plan
completion, not a strict timing-parity pass. Native Swarm is not retired.
The runner rejects the wrong PCI device before launch, checks the actual
RTX 5060 Ti renderer, and attributes only its own compositor's DRM file
descriptors. No GPU process enumeration, global process snapshot or AI
workload query is used.

A per-Project size cache was rejected for mostly 0–6% median CPU gains.
A full-source sampling shortcut was also removed: stable Mesa gains were
only about 0–5%, and NVIDIA jitter prevented a robust portable claim.
An exact reduced-angle fast path passed all bitwise tests and the complete
CPU upload-tape comparison, but its
[incremental measurements](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/angle-micro-summary.json)
were mixed/overlapping across backends, so it was removed rather than tuned
against noise. The transient first-writer clear remains mandatory. Source
admission, timing margins and execution quotas are unchanged; no speculative
SDK abstraction was retained.

## Swarm window rendering contract

The [Swarm package](../examples/shaders/wasm-swarm/effect.json) is a window
Open/Close/translated-Move candidate, not a workspace effect. Native
[`SSwarmModule::moves`](../src/window/swarm/SwarmLiveStyle.cpp) requires
translation to start movement. Once Open or Move is active, motion samples
also re-cut tile homes after resize; they do not rebuild the population or
reseed its RNG. Motion during Open keeps the Open solver, rather than starting
a new Move event. Retained Close continues that solver at its last sampled
capture/body placement. A rest-only geometry change is not a motion sample.
Without an explicit Resize selection, active synchronous translation
lifecycles keep their Move owner while processing resize samples. An
independently selected Resize effect still takes precedence; workers retain
their existing event/handoff rules.

The ordered stages reproduce
[`SwarmRenderer.cpp`](../src/window/swarm/SwarmRenderer.cpp) and
[`SwarmSurface.cpp`](../src/window/swarm/SwarmSurface.cpp):

| Stage | Target and blend equation |
|---|---|
| Silhouette mask | Clear transparent RGBA8 layer; overwrite with atlas silhouettes, blending disabled. |
| Walking disc cuts | Same layer, no clear; destination-in: `0 × source + source-alpha × destination`. |
| Standing field | Clear R16F field; additive `source + destination`, one four-vertex strip per active standing body. Only red is consumed; native half-float precision and accumulation order are retained. |
| Surface filter | Overwrite only the standing half of the same RGBA8 layer, without clearing or sampling that layer; derive coverage from the field and rounded window boundary. Skip this draw at zero smoothing radius. |
| Standing creatures | Same layer, no clear; premultiplied source-over: `source + (1 − source-alpha) × destination`. |
| Window source | Same layer, no clear; source-in: `destination-alpha × source + 0 × destination`. Omit the standing source primitive when no visible agent stands. |
| Final pieces | Premultiplied source-over onto the authorized output; tile UVs address the composed layer directly, without a separate smooth texture or identity copy. |

All blend equations apply to RGB and alpha with additive blend equations.
The source and Cairo-generated sprite atlas contain premultiplied RGBA.
The atlas uses linear filtering and eight measured creature frames plus two
shape cells; the source may be an authorized 8-bit or half-float capture.
For a device-space source rectangle, round its edges outward to a layer
of width `2 × rounded-width + 2` and rounded height. The two-pixel gap
separates walking and standing halves; the standing field has only the
rounded source width and height. The final composed lookup is linear and
clamped to active half-texel bounds, not unused backing texels.

The package requires positive, finite capture dimensions that become
integral device-pixel widths/heights at a fixed monitor scale. Capture
origins may be fractional in device pixels: projection is capture-local,
and the SDK owns output placement. Quarter/half-device origins now pass
seeded replay and real two-window Move→Close at scale 1.25 without fallback.
Nonfinite origins, scale changes and inconsistent retained placement remain
rejected; this is not a general crop-policy waiver. Fractional device extents
are accepted and truncated by the shared target extent helper, but remain
unqualified: the Close bridge and native Swarm surface retain integral-size
constraints. A fixed-scale 1.25× Move→Close replay sampled at every step leaves
isolated antialiased fringe pixels beyond the 8/255 perceptual limit (at most
three pixels, worst single pixel 88/255, identical on NVIDIA and llvmpipe); it
is gated by a bounded-fringe limit (at most six pixels over 8/255, maximum
128/255) rather than the perceptual gate.
The declared field maximum is 400 instances, with a five-float/20-byte
body record. Each published pose supplies its actual body count and finite
mesh prefixes, including empty prefixes; backing capacity is not a draw count.

Swarm does not implement a native workspace event and the package does not
declare one. A workspace transition alone must not spawn a new flock.
The controller's optional `during_workspace_switch` policy and native
window tails are distinct from a workspace style; they do not establish
package workspace-motion parity. Existing workspace selection and capture
policy remain unchanged.

## Private raster blending

Version 2 [private blend modes](shaders.md#private-raster-blend-modes)
cover Swarm's additive accumulation and mask operations, and Bubble's
behind-parent compositing. These modes affect only authored textures;
the final compositor target retains the existing blend contract.
Pixel and caller-state checks passed on NVIDIA GLES 3.2 and exact Mesa
GLES 3.0. A [private Hyprland run](/tmp/hyprimate-unified-vimZxv/private-blend-live/)
showed the overlap brighter than either contribution, clipped pixels
retaining the underlay, and the other window pixels composited normally.
This qualifies the operations, not either native style replacement.

## Shared private depth

Named D24 scratch is cleared in each phase that uses it. Later raster
passes can load the same attachment and test without writing depth. It
is never attached to the compositor's target or exposed as a sampler.
This supports Planet Hop's opaque body and translucent foreground
ordering without a second depth buffer or a color-encoded approximation.

The [layered GLSL package](../examples/shaders/depth/layers.json) passed
the raw GLES 3.2 and exact GLES 3.0 color, replay and caller-depth probes.
The [private compositor capture](/tmp/hyprimate-unified-vimZxv/shared-depth-live/foreground-occlusion.png)
showed the opaque body hiding the back of the strip and the foreground
patch remaining visible above its read-only near half. This qualifies
shared depth, not the Planet Hop package migration.

## Liquid solver portability

The existing C++ mesh, edge and pose code compiled with the WASI SDK's
Clang 19.1.5 using its target headers and static math library. The module
was built with `-nostartfiles`, `--no-entry`, and exported linear memory.
It did not need WASI imports: the production sandbox admitted the 39,995-byte
module with only the frame and parameter imports. In an 85-tick seeded
open/translate/interrupted-close scenario, the sampled bounds and meniscus
height matched the native calculation exactly after conversion to `f32`.

This is a numerical and toolchain result, not window presentation or
performance qualification. Both native Liquid suites still fail on the
unchanged native source as well: the low-speed-drag case reports a settled
mesh, and the close style fixture reports a compensation mismatch.
[Native control logs](/tmp/hyprimate-unified-vimZxv/liquid-native-control/).
The WASM candidate still needs the compositor-authorized pre-paint
placement, damage, handoff and retained-close contracts.

## Workspace layer stack and bounded history

The `scene_stack` profile leases four current planes per endpoint:
wallpaper, bottom-shell accumulation, window accumulation, and the final
scene. Complete boundary captures establish provenance; workspace-event
callbacks alone do not. Stage coverage lets shaders recover the native
foreground contributions without requesting individual client images.
Refresh can retain one prior bank per role within existing capture
budgets. A queued draw holds only receipts, not stale texture references.
The current pair must still be authorized at presentation. A discarded
replacement can clear its owned output but cannot clear another submission
or one for which the native scene was already queued.

Eleven focused package, GLES, workspace, Cube and Lava tests passed, including
the stack test on exact Mesa GLES 3.0 and NVIDIA GLES 3.2. The private
NVIDIA RTX 5070 Ti Hyprland run drew 444 package frames; 427 receipts were
available in the completed log. The fixture verified distinct stage colors,
transparent patches, source and destination refresh, reversal, and the queued
third workspace. Protected content produced no package draw.
[Rendered layer/history witness](/tmp/hyprimate-unified-vimZxv/scene-stack-trust-final/scene-stack-moving-live-boundary.png)
and [observations](/tmp/hyprimate-unified-vimZxv/scene-stack-trust-final/observations.json).
A separate private probe changed `no_screen_share` at `RENDER_LAST_MOMENT`,
after the turn had drawn 14 package frames. The revoked frame drew no package
presentation, used full damage, and the five sampled work-buffer pixels
were black. The test restored the marker's rule and the next native scene
matched the sampled wallpaper baseline.
[Late revocation receipt](/tmp/hyprimate-unified-vimZxv/workspace-late-revocation-finalized/observations.json).
This checks the sole queued replacement, not a later native owner or another
output. Client frame-callback cadence, procedural wallpaper comparability,
individual window images and inactive preview inventory remain outside this
verification.

```sh
cmake --build build --target hyprimate shader-workspace-stack-tests
ctest --test-dir build -R '^shader-workspace-stack(-es30)?-tests$'
/usr/bin/python tests/nested/workspace_stack_evidence.py /tmp/stack-private \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128
```

### Live compositor layers

An ordinary scene-stack package can opt in to native layer-shell
presentation after its scene is drawn. It gets the same four capture
planes with the live layers omitted, not a new compositor texture.
The private Rotation fixture loads the checked-in
[`effect-live-layers.json`](../examples/shaders/rotation/effect-live-layers.json)
without rewriting it or enabling the native HUD setting. It observed a
stationary translucent Bottom and Top repaint during the same moving
package turn. The repaint changed 4,896 and 4,992 sampled pixels inside
the panels and zero outside. Late protected-content revocation yielded
no package presentation and black at all six samples across the Bottom
and Top footprints, with full damage. The next native draw recovered
the original panel color exactly at the Bottom probe.
[Moving repaint](/tmp/hyprimate-unified-vimZxv/rotation-live-manifest-verified/live-after-repaint.png)
and [revocation measurements](/tmp/hyprimate-unified-vimZxv/rotation-live-manifest-verified/observations.json).
The non-opted-in scene stack passed the same six-point revocation check.
The fixture does not qualify animated blur, popups, or all native HUD styles.

```sh
/usr/bin/python tests/nested/workspace_live_layers_evidence.py /tmp/live-layers-private \
  --plugin build/hyprimate.so --probe build/workspace-revocation-probe.so \
  --render-node /dev/dri/renderD128
```

## Rotation package candidate

The [ordinary GLSL package](../examples/shaders/rotation/effect.json)
renders all four gap fills when native overlays are not held static.
It uses a single full-screen draw. Still mode reconstructs aggregate
foreground coverage per texel before bilinear filtering; multiplying
the filtered stage alphas instead would misrender overlapping edges.

The real package and native raw renderer matched on 120 RGBA8 frame pairs
per context (NVIDIA GLES 3.2 and exact Mesa GLES 3.0), covering all fills,
both directions, matching and distinct wallpaper identities, translucent
layer overlap, colored gaps and wallpaper blur. Endpoints were exact.
In a matched private Hyprland fixture, each native/package route drew
111–115 frames through outward and reversed legs; all eight returned
pixel-exactly to the settled source. The [side-by-side captures](/tmp/hyprimate-unified-vimZxv/rotation-matched-compositor/visual-pairs.png)
are timed by requests, not phase-locked. [Capture observations](/tmp/hyprimate-unified-vimZxv/rotation-matched-compositor/observations.json)
record the actual intervals, route and native-fallback counts.

For stationary shells, the live-layer variant passed all four gap modes against
native static HUD in private NVIDIA Hyprland. Fixed Bottom and Top footprints
were witnessed over both wallpaper and moving client pixels. Outbound,
reversed, and interrupted turns returned pixel-exactly to the expected
workspace. These [live captures](/var/tmp/hyprimate-rotation-hud.qOhYVC/evidence/observations.json)
are request-timed, not phase-matched. Animated HUD blur, popups, other output
scales, and controlled end-to-end performance are not qualified.

Re-run on 2026-12-09 (RTX 2070 SUPER, renderD130, plugin `b61d6eea`):
[observations](/var/tmp/hyprimate-rotation-hud-v3/observations.json) again show
all four modes settling pixel-exactly (888–936 package shader draws per mode)
after outbound, reversed and interrupted turns. One earlier attempt in the
same session failed on a load-induced clock-stall fallback and was rerun
clean; the raw both-driver results below are unaffected.

The raw package test also covers the static-HUD capture contract phase-locked
on both contexts: authorized planes exclude the panels and the same fixed
panels are replayed over native and package frames (120 additional pairs per
context; 240 total), for every gap fill including wallpaper blur and
background colour, both wallpaper identities and both directions. Replayed
endpoints are exact against the settled workspace plus panels, and the scene
is witnessed moving beneath the static panels between phases 0.2 and 0.8.
This models host HUD-replay compositing in the harness; the real host replay
is the live NVIDIA evidence above.

Unsupported or unwitnessed combinations, dispositioned 2026-12-09 rather than
faked (the four gap fills and static-HUD replay parity above stay qualified):

- **Live HUD popups and live HUD backdrop blur during a turn:** witnessed
  live on NVIDIA GLES 3.2 (2026-12-09, `tests/nested/rotation_popup_blur_evidence.py`):
  a layer-shell fixture with a mapped Gtk popover over a translucent Bottom
  panel and a translucent Top panel under a `blur` layerrule (`hl.layer_rule`,
  namespace `rotation-popup-top`, `blur=true`, `ignore_alpha=true`). For all
  four gap fills the magenta popover is present mid-turn on both routes
  (1055 px at scale 1, pixel-identical in the aligned popup box, MAD 0.0) and
  the Top panel shows a blurred backdrop transition as the rotating edge
  crosses it (transition-band fraction 0.37-0.39 of the panel interior on
  both routes at scale 1; 0.31 at 1.25x, 0.27-0.29 at 1.5x). Aligned
  full-frame MAD was 0.45-1.59 at scale 1. Live Mesa popup/blur remains
  unwitnessed (no live Mesa route has been run for this fixture).
- **Non-1x output scales:** verified live on NVIDIA for the same fixture at
  scales 1.25 (all four gap fills) and 1.5 (all four gap fills), and at
  scale 2.0 (still mode): popover witnessed on both routes (1677 px at 1.25x,
  2342 px at 1.5x), blurred Top transition on both routes, aligned MAD
  remaining <= ~2.2 mean absolute difference. Supported scale range is
  therefore 1x-2x at the tested points; scales below 1x, between 1.5x and
  2x beyond the tested grid, and above 2x are not verified.
- **Phase-locked live capture:** applied to Rotation with the
  wf-recorder offset-search alignment method (Smoke precedent): native and
  package recordings of the same turn align at frame offsets between -2 and
  +4 frames with the MADs reported above, and return-leg endpoints are
  pixel-exact on both routes. This is recording-phase alignment, not a
  presentation-timestamp lock (see the presentation determination below).
- **Live Mesa session and Mesa per-style timing:** run 2026-12-09 in the
  private vkms guest (`tests/nested/private_vkms_rotation_guest.py`, mode
  `--rotation-pairs`; all four gap fills through `workspace_package_bench`,
  8 matched pairs per style with interleaved native/native controls, under
  the host timing lock; evidence at
  `/var/tmp/hyprimate-hypr-vkms-vm-j0mys9rz/evidence/`). Scope is Mesa
  llvmpipe software rendering on guest vkms only (Cube guest-pairs
  precedent): diagnostic, not hardware timing. Native/native controls
  passed for nearly every comparison (CV <= 0.053). Package/native
  draw-interval p50 was **outside** the 3% margin for still (median ratio
  1.097), morph (1.956) and background (1.960), and inconclusive for
  wallpaper (1.032, interval crossing the margin); p95 was outside for
  still (1.460), morph (1.113) and background (1.251) and inconclusive for
  wallpaper (control gate failed). CPU submission wall p50 under llvmpipe
  was seconds-scale slower for the package route in absolute terms
  (native 2.31-3.19 ms vs package 4.61-11.99 ms per style; scopes differ
  between routes, reported absolute, not comparable). Guest timestamped
  presentation intervals were retained (`timestamped_presentation_sufficient`
  true, zero untimestamped events) but are guest-kernel output-wide flips;
  `retirement_qualified` is false for every style. Live Mesa popup/blur
  visuals remain unwitnessed: the guest bench is a timing workload, not a
  live-layer visual fixture. Follow-up profiling (isolated llvmpipe draws of
  `rotation.frag` at 1280x960, 4 threads) shows the fragment shader is not
  the cliff: full morph/background cost 0.68/0.53 ms batched (2.8/1.9 ms
  with a finish per frame) vs 0.49 ms content-only, and an 8-texture
  rebind + draw costs 2.5-2.8 ms synced (12.7 ms single-threaded) before
  Hyprland's own frame work. The misses are structural: per frame the
  package route pays the generic runtime draw (view leasing twice,
  validation, 8 sampler binds) where native rotation is one fullscreen
  draw with 4 binds, all on a fence-synced llvmpipe pipeline in a
  contended 4-vCPU guest. That crosses the 16.7 ms budget only where
  native sustains 60 fps (morph/background); still (coverage
  reconstruction) and wallpaper (25-tap blur) already miss vsyncs
  natively, masking the package overhead there. Captures themselves are
  endpoint-once, not per-frame.
- **Controlled end-to-end performance** beyond the single-workload bench
  below: not qualified.

Per-style timing on NVIDIA (RTX 2070 SUPER, 1280x960, 1400 ms linear,
8 matched pairs per style with interleaved native/native controls;
[summary](/var/tmp/hyprimate-rotation-bench-v1/still/summary.json)): draw
intervals are refresh-cadence bound (~16.7 ms). Package/native draw-interval
p50 was within the 3% margin for every style (median ratio ~1.000); p95 was
within for morph and wallpaper and inconclusive for still and background
(median ratios 1.016 and 1.003, intervals crossing the margin); p99 was
inconclusive for all styles (medians 1.005-1.045). Presentation-timestamp
intervals were insufficient (untimestamped events in the nested session),
so the harness does not qualify retirement timing. CPU submission wall time
(scopes differ between routes, reported absolute): native p50 0.043-0.046 ms
vs package 0.101-0.132 ms per style; the absolute delta is at most ~0.09 ms
against a 16.7 ms frame. Mesa per-style timing was run separately in the
private vkms guest (see the disposition above): llvmpipe diagnostic scope
only, with package draw intervals outside the 3% margin for most styles.

Presentation timestamps (determination, reusing the NVIDIA bench record):
retirement-grade presentation evidence is **not obtainable on the available
routes**. The nested NVIDIA bench retained zero timestamped samples
(`timestamped_presentation_sufficient=false`, all timestamped p50/p95/p99
null in the still summary above); the populated
`presentation_callback_intervals` are untimestamped callback-arrival
cadence, not display presentation. The guest vkms route does produce
kernel page-flip timestamps (Cube preflight: 336 native / 319 package
intervals, zero untimestamped), but those are output-wide guest-kernel
flips under llvmpipe software rendering, not hardware presentation of the
target GPU, and host vkms is unavailable while the desktop owns the card
(see Display-timestamped evidence section). Draw-interval cadence is
therefore the strongest timing evidence available, and it does not
qualify retirement timing.

Gate 19 is closed on this evidence: phase-locked visual parity on both
drivers (240 pairs per context, including static-HUD replay), pixel-exact
live NVIDIA HUD runs, and NVIDIA per-style timing at cadence parity. The
unwitnessed combinations above remain recorded as such; closing the gate
does not qualify native retirement.

```sh
cmake --build build --target hyprimate rotation-package-tests
ctest --test-dir build -R '^rotation-package(-es30)?-tests$'
/usr/bin/python tests/nested/rotation_package_evidence.py /tmp/rotation-private \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package examples/shaders/rotation/effect.json
/usr/bin/python tests/nested/rotation_hud_evidence.py /tmp/rotation-hud-private \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128
/usr/bin/python tests/nested/workspace_package_bench.py --plugin build/hyprimate.so \
  --render-node /dev/dri/renderD130 --behavior rotation_still \
  --output /var/tmp/hyprimate-rotation-bench-v1/still --pairs 8
# repeat with rotation_morph, rotation_background, rotation_wallpaper
```

## Immutable sampled volumes

Any manifest-v2 package can bind a [read-only R8 volume](shaders.md#texture-resources-and-ping-pong-state)
as an ordinary `sampler3D`. This preserves the native Smoke material's
periodic trilinear noise lookup without adding software sampling work or
an animation-specific host call. The volume shares the prepared program's
asset lifetime and is subject to the same allocation admission. Packages
with no volumes do not touch the caller's 3D texture bindings.

Package validation, raw NVIDIA GLES 3.2 and exact Mesa GLES 3.0 sampling
passed. The tests cover exact asset length, confinement, immutable type
checks, trilinear/repeat behavior, budget rejection, pixel-unpack and
sampler-state restoration. The mixed WASM/compute packages still passed on
both contexts. A file-backed volume produced the expected interpolated
red gradient in a [private wallpaper draw](/tmp/hyprimate-unified-vimZxv/volume-private-wallpaper/volume-wallpaper.png).
This qualifies the asset capability, not Smoke simulation or window
lifecycle parity.

### Half-float material tables

A manifest-v2 package can load a [finite RGBA16F 2D asset](shaders.md#texture-resources-and-ping-pong-state)
without reducing numeric material data to eight bits. It shares the
ordinary immutable asset owner and budgets. Nearest and interpolated
samples distinguished values much closer than one RGBA8 step on both
NVIDIA GLES 3.2 and actual Mesa GLES 3.0. A private wallpaper witness
loaded the native Bubble 512×32 thin-film table as a package asset and
reproduced all four expected pixel samples exactly, independently of
Bubble's native renderer.
[Rendered table samples](/tmp/hyprimate-unified-vimZxv/bubble-film-asset-verified/native-optics-table.png)
and [pixel receipts](/tmp/hyprimate-unified-vimZxv/bubble-film-asset-verified/observations.json).

## File-backed static index topology

Manifest v2 can load a package-relative little-endian `uint32` index asset.
This lets dense static topology fit under the manifest size limit without
expanding indexed geometry into per-triangle vertices or running a guest
to construct an immutable mesh. It uses the same range checks, index
buffer and prepared-generation lifetime as inline indices.

Seven focused package, GLES, WASM and compute tests passed on NVIDIA
GLES 3.2 and exact Mesa GLES 3.0. A private Hyprland wallpaper package
loaded indices from disk and drew the
[selected rectangle](/tmp/hyprimate-unified-vimZxv/packed-index-wallpaper/file-index-draw.png)
without drawing the unused vertices' triangle. This tests the asset route,
not parity of a migrated geometry-heavy style.

## Focused Planet Hop package

The [GLSL-only candidate](../examples/shaders/planet-hop/effect.json)
combines authorized current/previous scene stacks, a 4×1 camera pass,
opaque relief and material, and a shared read-only foreground depth test.
It implements focused layout with surface or fading windows and world-space
or fading shells. Both options default to the original surface/fade modes.
It preserves the 64×64 chart with 8,450 unique vertices across both
hemispheres. The opaque pass uses 49,152 immutable indices; the
foreground uses 24,576 front indices because back-hemisphere fragments
are always discarded. The ordinary package loader owns both assets.

The native renderer and real package matched 108 RGBA8 pairs per mode per
context on NVIDIA GLES 3.2 and exact Mesa GLES 3.0. Each combination checks
both directions, descending progress without reassigning roles, three
history weights and nine phases, with exact endpoints and separate replay
checks. Independent image witnesses distinguish the material mode choices.
The comparator requires mean RGB error at most 0.5 and at most 0.2% of
pixels over 24 levels in an interior frame.
[Indexed phase-locked frames](/tmp/hyprimate-unified-vimZxv/planet-indexed-pairs/).

A matched private Hyprland scene with overlapping windows and translucent
bottom/top shells completed outward and reversed legs with 58 native
and 59 indexed package draws. No native effect substituted for the package;
both routes returned pixel-exactly to the starting workspace.
[Captured pairs](/tmp/hyprimate-unified-vimZxv/planet-indexed-matched-nested/visual-pairs.png)
and [observations](/tmp/hyprimate-unified-vimZxv/planet-indexed-matched-nested/observations.json).
These live images are request-timed, not phase-locked.

The [focused-variant live run](/var/tmp/hyprimate-planet-focused-live.0Yos21/evidence/observations.json)
selected the installed `bundled:planet-hop` package and exercised all four
mode combinations against the native routes. Both directions showed
motion and returned pixel-exactly to the settled workspace in each case;
the authored turn receipts also retained consistent capture identities.
Reproduce with `tests/nested/planet_focused_evidence.py --effect bundled:planet-hop`
or with a direct manifest path.

The [stationary-HUD manifest](../examples/shaders/planet-hop/effect-live-layers.json)
matched shell-free native interiors for both window modes on both GLES
contexts. Its ABI endpoints exactly reproduced the shell-free captures;
the native internal recomposition differed by at most one RGB level.
The [private HUD run](/var/tmp/hyprimate-paper-planet-live.hrOMPR/planet/observations.json)
repainted both stationary translucent panels inside an active turn in
each direction, with moving world pixels outside the panels and exact
settled output. Run the same harness with `--hud`.

 The tested GLES 3.0 driver supports the private RGBA32F and RGBA16F formats;
 GLES 3.0 alone does not guarantee them.

 Material parity (2026-12-09): the focused package exposes the native material
 controls as effect parameters — star density/parallax, atmosphere
 intensity/thickness, light direction, night/indirect brightness, cloud
 coverage/opacity/speed, procedural or PNG depth relief (`depth_png` with the
 bundled `depth.png`), sampling quality (package chart snapped to the native
 24/40 grids), planet coverage, rotation, elevation and fade. Phase-locked
 `planet-package-tests` comparisons pass on NVIDIA GLES 3.2 (RTX 2070 SUPER)
 and Mesa llvmpipe GLES 3.0 for the defaults, an all-materials-off case, an
 alternate material case, the depth-PNG case, and sampling qualities 0 and 1.
 Matched offscreen timing at 160×100 (108 frames × 5 repetitions, render only,
 readback excluded): NVIDIA native 0.139 ms/frame vs package 0.189 ms
 (1.36×); Mesa native 8.25 ms vs package 9.29 ms (1.13×). These are launcher-
 overhead/CPU-bound figures, not end-to-end compositor measurements.

### Focused Planet Hop end-to-end compositor performance (2026-12-09)

Matched native-versus-package end-to-end timing was measured on stock Hyprland
0.57.2 (`build/hyprimate.so` RelWithDebInfo, SHA-256 `985c8515…`, commit
`a4cc173e…`) for the **focused layout** (`curve="linear"`, `duration=1400`,
`overlay_mode="fade"`, `window_mode="surface"`, two 440×300 clients on
workspaces 1 and 2). Every run used 8 interleaved pairs of native A/A controls
(`control_a`/`control_b`) and matched `native`/`package` sessions in alternating
order, fresh compositors per observation, 2 warmup legs + 4 measured legs per
observation, on a quiet lane (load average ~2.5 on 12 threads; idle RTX 5070 Ti
at 0% util).

**Scope separation (launcher/CPU-bound vs GPU phases):**
* **Capture / setup (`cpu.setup`)** and **live-boundary refresh / scene update
  (`cpu.update`)** are compositor CPU+capture phases (framebuffer allocation,
  scene-stack boundary captures across `live_boundary=0.22`).
* **Draw submission (`cpu.draw`)** is calling-thread CPU submission (native
  opens two scopes per frame, `RENDER` + `DISPLAY`; package opens one outer
  scope covering `advance` + `render_workspace` + `DISPLAY`, so matched
  per-frame means use `total_ms / drawn_frames`). The remaining ~51 µs package
  delta on NVIDIA is CPU-bound pass-binding/launcher overhead (5 package passes
  and 18 samplers in `foreground_layers` vs native's 2–3 passes), not shader
  ALU cost.
* **GPU phases** are measured both by non-blocking `GL_EXT_disjoint_timer_query`
  (summed across workspace capture + draw scopes per frame, unperturbed) and by
  separate `HYPRIMATE_OUTPUT_TIMING=1` runs (`thread_cpu` whole-output CPU and
  `terminal_finish_wall` `glFinish` GPU completion, filtered to active
  transition frames; kept separate because `glFinish` perturbs cadence).
* **Presentation cadence** is unperturbed hardware DRM page-flip timestamps on
  RTX 5070 Ti (`card2-HDMI-A-2`, 1280×960@60 Hz) and timestamped VKMS DRM
  intervals on Mesa llvmpipe GLES 3.0 (private KVM guest, 1024×768@60.004 Hz).

**Package-local optimization triggered by baseline regression:** The pre-optimization
8-pair NVIDIA GLES 3.2 nested baseline (`/tmp/planet-e2e-nv-baseline-cadence/`)
exposed a material GPU regression: total GPU timer query was native `0.267 ms`
vs package `0.476 ms` (**`1.786×`**, +0.210 ms, 95% CI `[1.505, 2.049]`; pilot
`terminal_finish_wall` p50 `0.243` vs `0.628 ms`, `2.58×`). Four package-local
changes in `examples/shaders/planet-hop/` (no native changes) eliminated it:
(1) switching the transient `scene` target in `effect.json` and
`effect-live-layers.json` from `rgba16f` to `rgba8` (halving framebuffer
bandwidth); (2) culling invisible (`opacity <= 0`) foreground instances in
`planet-foreground.vert` before geometry/relief noise or rasterization;
(3) guarding 3-octave relief noise in `planet-geometry.glsl` with
`if (depth_enabled && mask > 0.0)`; and (4) hoisting per-instance frame and
lighting invariants from `planet.frag` to `planet-opaque.vert`. Both
`planet-package-tests` (NVIDIA GLES 3.2) and `planet-package-es30-tests` (Mesa
GLES 3.0) passed 100% after the edits. On the matched nested 8-pair re-run
(`/tmp/planet-e2e-nv-opt-cadence/`), package GPU time dropped from `0.476 ms`
(`1.786×`) to `0.295 ms` (`1.165×`, +0.042 ms, A/A `1.003×`).

**Post-optimization NVIDIA GLES 3.2 — direct DRM (`card2-HDMI-A-2`, RTX 5070 Ti,
driver 620.73.04, 1280×960@60 Hz, 8 interleaved pairs):**
* **Unperturbed cadence + GPU timers** (`/tmp/planet-e2e-nv-drm-opt-cadence/`):
  * Hardware `presentation_intervals`: p50 native `16.667 ms` vs package
    `16.666 ms` (**`1.000×`**, 95% CI `[1.000, 1.000]`, A/A `1.000×`); p95
    native `16.690 ms` vs package `16.690 ms` (**`1.000×`**, CI `[0.998, 1.003]`,
    A/A `1.000×`). **2,782 native / 2,783 package hardware-timestamped flips
    (11,123 total including controls), 0 untimestamped, 0 late, 0 missed
    refreshes.**
  * `draw_intervals`: p50 `16.662` vs `16.661 ms` (`1.000×`); p95 `16.876` vs
    `16.933 ms` (`1.003×`, CI `[1.002, 1.008]`, within 3%).
  * GPU timer query (`gpu` total per frame): native `0.253 ms` vs package
    `0.269 ms` (**`1.063×`**, `+0.016 ms`, A/A `1.003×`, CV `0.028`, CI
    `[1.004, 1.139]`).
  * Draw submission CPU (`cpu.draw` per-frame mean): native `0.164 ms` vs
    package `0.214 ms` (**`1.310×`**, `+0.051 ms` pass-binding overhead = 0.3%
    of 16.67 ms budget; A/A `0.983×`, CV `0.033`, CI `[1.256, 1.482]`); wall
    `0.167` vs `0.217 ms` (`1.302×`).
  * Capture/setup (`cpu.setup` wall): native `7.54 ms/leg` vs package
    `7.86 ms/leg` (`1.042×`, +0.32 ms/leg, A/A `1.005×`, CV `0.022`).
    Live-boundary refresh (`cpu.update` wall): native `27.51 ms/leg` vs package
    `29.19 ms/leg` (`1.061×`, +1.68 ms/leg, A/A `0.989×`, CV `0.025`).
* **Output-timing whole-frame run** (`HYPRIMATE_OUTPUT_TIMING=1`,
  `/tmp/planet-e2e-nv-drm-opt-ot/`, 0 missed refreshes across all 32 sessions):
  * Whole-output `thread_cpu` p50: native `0.801 ms` vs package `1.011 ms`
    (**`1.262×`**, `+0.210 ms`, A/A `1.011×`, CV `0.062`).
  * Terminal `glFinish` GPU completion p50: native `0.297 ms` vs package
    `0.349 ms` (**`1.174×`**, `+0.052 ms`, down from `2.58×` pre-optimization);
    non-blocking GPU timer `0.233` vs `0.264 ms` (`1.136×`, A/A `0.982×`).

**Post-optimization Mesa GLES 3.0 — `llvmpipe` on private KVM/vkms guest
(1024×768@60.004 Hz, 4 vCPU, 8 interleaved pairs, `/tmp/planet-e2e-mesa-opt-cadence/`):**
* Software-rasterized GPU timer (`gpu` total per frame): native `39.29 ms` vs
  package `38.63 ms` (**`0.983×`**, `-0.66 ms`, A/A `1.003×`, CV `0.034`).
* Draw submission wall (includes llvmpipe worker sync): native `33.83 ms` vs
  package `33.43 ms` (**`0.988×`**, `-0.39 ms`, A/A `0.997×`, CV `0.035`);
  calling-thread CPU `17.51` vs `14.55 ms` (**`0.831×`**, `-2.96 ms`, A/A
  `0.984×`, CI `[0.508, 0.929]`).
* Timestamped VKMS `presentation_intervals`: p50 `49.997` vs `49.997 ms`
  (`1.000×`, A/A `1.000×`); p95 `83.328` vs `66.663 ms` (**`0.800×`**, one full
  refresh faster at p95, A/A `1.000×`). `draw_intervals` p50/p95: `50.20/76.70`
  vs `48.18/71.05 ms` (`0.960×/0.926×`); total drawn frames `928` native vs
  `1,015` package (+9.4%).
* Capture/setup (`cpu.setup` wall): native `16.45` vs package `19.80 ms/leg`
  (`1.203×`, A/A `1.042×`, CV `0.085`). Live-boundary refresh (`cpu.update`
  wall): native `98.30` vs package `95.71 ms/leg` (`0.974×`, A/A `0.999×`).
  (A 1-pair `HYPRIMATE_OUTPUT_TIMING=1` pilot `/tmp/planet-e2e-pilot-mesa/`
  confirmed `terminal_finish_wall` is `0.00 ms` on llvmpipe because software
  rasterization flushes synchronously inside `draw`.)

**Measured scope and remaining limits:** Focused-layout end-to-end compositor
performance is now measured on stock Hyprland 0.57.2 across NVIDIA GLES 3.2
(direct DRM hardware presentation + GPU timers + output timing) and Mesa GLES
3.0 (`llvmpipe` KVM/vkms): hardware presentation cadence is within 3% (`1.000×`,
0 missed refreshes), GPU completion overhead is `+0.016–0.052 ms` on NVIDIA and
faster (`0.983×`) on Mesa, and the `+0.051 ms` NVIDIA CPU draw delta is
launcher/pass-binding overhead (0.3% of a 60 Hz frame). Wide layouts
(`monitor`/`all`/`solar_system`), multi-output, and animated HUD blur/popups
remain outside this focused-layout timing scope; retain native Planet Hop until
those gates are decided.

The separate `effect-wide.json` and `effect-wide-live-layers.json` candidates
request an experimental Planet scene/item extension to `scene_stack`: it
retains individual window capture pairs alongside the aggregate boundaries and
borrows the existing turn inventory for previews. It requires the Planet Hop
native style settings and private named depth. The normal candidate draws
world/fading overlays and the live-layer candidate requires HUD mode.

The expanded native/package replay passed on NVIDIA GLES 3.2 (615.78.08,
RTX 5060 Ti) and Mesa llvmpipe GLES 3.0 (26.2.5), using both directions,
reversed phase order, monitor/all/solar-system camera paths, shell-free HUD
and synthetic floating capture pairs. Each layout includes an assertion that
preview pixels actually change an interior frame. These are 160×100
phase-locked comparisons; end-to-end performance requires separate
evidence (wide-layout material parity is recorded below).

### Wide material parity, HUD scope and hardware floor (2026-12-09)

Both wide manifests now declare the same 18 material parameters as the
focused candidate, and the wide shaders are parameterized package-locally:
sky star density/parallax, geometry sampling-quality chart snapping
(24/40/64), depth-PNG/noise relief (depth_png, depth_strength,
depth_enabled), and core lighting, clouds and atmosphere in both the
opaque-world and preview passes. The parameter defaults reproduce the
previous hard-coded wide material, so default wide rendering is unchanged.
planet-package-tests gained wide material-off, depth-PNG, alternate
material (coverage 0.45, elevation 0.55, fade 0.45, rotation limit 1.2)
and sampling-quality 0/1 cases; the full focused+wide suite passes
phase-locked native/package comparisons on NVIDIA GLES 3.2 and exact Mesa
llvmpipe GLES 3.0 (ctest -R '^planet-package(-es30)?-tests$', 2026-12-09).

Animated HUD blur/popups: no Planet-local blur path was added because the
shared host already replays the full native HUD sequence
(Bottom -> Blur -> Top -> Overlay -> Popups) for authored live_layers
packages after the scene draw, including a local preblur of the animated
scene behind blurred shells, gated by the native-HUD safety facts. The
focused and wide live-layer candidates declare that opt-in. Live evidence
on 2026-12-09 (private Hyprland, RTX 2070 SUPER) for focused surface/fade
and wide solar_system surface/floating/fade hops repainted the
stationary Bottom/Top shells inside their footprints only (0 changed
outside) with exact settled endpoints in both directions
(/tmp/planet-hud-live-20261209/observations.json,
/tmp/planet-wide-live-20261209/observations.json). Limitation: there is
no phase-locked live evidence for animated backdrop blur on blurred HUD
shells or for popups during a hop on either driver — live fixtures are
request-timed, use stationary translucent shells without backdrop blur,
and do not exercise popups; a live Mesa session is unavailable (llvmpipe
nested sessions need the private vkms guest), so Mesa coverage remains the
exact GLES 3.0 raw harness with static-HUD replay. Observed fallback: a
popup without the live-layer opt-in, or an unsafe HUD (retiring shell,
fadeout), refuses capture/presentation and the ordinary native compositor
draw presents the turn with native HUD, blur and popups; protected pixels
are never exposed.

Minimum hardware: the package requires GLES 3.0 (--require-es30), and
the lowest tested tier is Mesa llvmpipe software GLES 3.0, where exact
phase-locked parity (including the wide material cases above) holds. The
recorded matched offscreen timing at 160x100 on llvmpipe is native
8.25 ms/frame vs package 9.29 ms/frame (1.13x, launcher-bound). Equivalence is therefore claimed down to software GLES 3.0 rendering; it is not
claimed below GLES 3.0. Focused-layout end-to-end compositor performance is now
measured at both tiers above (NVIDIA GLES 3.2 direct DRM: 1.000× hardware
presentation cadence, 0 missed refreshes, 1.063× GPU timer / +0.016 ms; Mesa
llvmpipe GLES 3.0 KVM/vkms: 0.983× GPU timer, 0.800× p95 presentation
interval); wide-layout end-to-end compositor timing remains unmeasured.

The [private Hyprland 0.57.0 monitor witness](/var/tmp/hyprimate-planet-warm-retry.95iF5l/monitor/observations.json)
exercised native and package routes for surface/floating/fade windows with
world and fading overlays, outbound and reverse, two private outputs and
inactive inventory. It recorded 43–46 draws per sampled leg and exact
settled endpoints. A secondary output was removed after 15% turn progress;
the destination client region remained pixel-exact after recovery. A separate
reversal produced decreasing presented progress, ten history-bearing frames
(eight with an intermediate mix), and a third request produced a new queued
leg. The [late protection witness](/var/tmp/hyprimate-planet-witness.dOzxUP/protected/observations.json)
recorded 21 prior shader frames, zero scene-stack presentations after same-frame
`no_screen_share` revocation, six black work-buffer samples and native wallpaper
recovery. This output-removal witness does not prove full-frame equivalence:
the wallpaper layer migrated when the output disappeared.

Private NVIDIA Hyprland 0.57.0 runs also exercised the same matrix for
[`all`](/var/tmp/hyprimate-planet-warm-retry.95iF5l/all/observations.json) and
[`solar_system`](/var/tmp/hyprimate-planet-warm-retry.95iF5l/solar_system/observations.json),
and [monitor HUD](/var/tmp/hyprimate-planet-layouts.xCns0j/monitor-hud/observations.json)
with surface/floating/fade windows. The HUD run repainted stationary top and
bottom layers during both directions. These compositor samples establish
ownership, moving intermediate pixels and exact settled endpoints, not
phase-matched intermediate native/package equivalence. Each run removed a
secondary output, recovered the exact destination client region, reversed,
blended refreshed endpoint history and queued a third destination.
Separate same-frame protection witnesses for
[`all`](/var/tmp/hyprimate-planet-qualified.0VRqHd/all-protected/observations.json)
and [`solar_system`](/var/tmp/hyprimate-planet-qualified.0VRqHd/solar_system-protected/observations.json)
recorded 21 and 22 prior authored frames respectively, no subsequent
scene-stack presentations, six black work-buffer samples, and exact native
wallpaper recovery.

```sh
cmake --build build --target planet-package-tests
ctest --test-dir build -R '^planet-package(-es30)?-tests$'
HYPRIMATE_PLANET_FRAME_DIR=/tmp/planet-pairs EGL_PLATFORM=surfaceless \
  build/planet-package-tests examples/shaders/planet-hop/effect.json
```

## Pre-paint window lifecycle and Liquid

The [opt-in v1 window profile](wasm-effects.md#window-pre-paint-profile-v1)
delivers a bounded observation before placement, re-reads the actual
post-placement capture, then stages the project result. Only an authorized
physical draw can upload and commit the new pose. Captures use the previous
GPU geometry and parameter bank, without another guest call. There is no
guest-memory snapshot or monitor-texture lease.

The isolated parser and Wasmtime checks passed. The real pre-paint GLES
fixture passed on NVIDIA GLES 3.2 and exact Mesa GLES 3.0: first-owner
promotion, stale and duplicate receipts, changing event values and
geometry across missed draws, read-only replay, clipping/clearing, separate
stores, and recovery after a forced failure of the second upload. The
existing mixed package remained functional on both contexts.

The [ordinary Liquid candidate](../examples/shaders/wasm-liquid/) uses the
shared native solver and fixed-span geometry through the public ABI.
A standalone replay compared proposed body placement, capture-local
bounds and terminal ticks against the native solver at a `1e-5` logical
pixel tolerance. On both contexts it projected 80 natural opening,
58 retimed opening, 71 interrupted open/close, and 49 movement frames and
observed colored source output. Closing in this fixture borrows a
synthetic source; it does not establish compositor close authorization.
[NVIDIA](/tmp/hyprimate-unified-vimZxv/liquid-package-replay-evidence/nvidia.log)
and [Mesa GLES 3.0](/tmp/hyprimate-unified-vimZxv/liquid-package-replay-evidence/gles30.log).
The existing native close-compensation assertions still fail on both the
unchanged control and shared-solver build; the assertions were not loosened.

The same-driver unblurred RGBA replay uses an asymmetric synthetic source.
It covers 80 natural Open frames, 58 retimed Open frames, 18 interrupted
Open frames, 53 ensuing Close frames, and 49 translated Move frames.
NVIDIA GLES 3.2 and Mesa GLES 3.0 matched alpha and differed by at most
1/255 in RGB on common covered pixels. Coverage matched exactly on
NVIDIA; Mesa had at most two coverage differences over any one sequence.
The synthetic Close result does not change the live admission limit below.

A private 1280×960 RTX 5070 Ti compositor rendered 57 authored opening
and 53 authored movement draws, against 62 and 56 for the native route.
Both reached the same settled visual endpoint. The production recentered
close drew no package frames and returned to the unchanged background.
[Request-timed image pairs](/tmp/hyprimate-unified-vimZxv/liquid-native-package-live/visual-pairs.png)
and [geometry and renderer receipts](/tmp/hyprimate-unified-vimZxv/liquid-native-package-live/observations.json).
Frame counts do not measure latency or establish phase-locked parity.
Changing only the private diagnostic copy to `close_placement: "fixed"`
produced 54 authorized package close draws (54 native controls) and the
same settled background. This verifies the fixed owner path, not the
native Liquid recenter behavior. The independent affine sampling fixture
also checked backing-edge clamp, a fractional transparent crop tap, and
invalid crop rejection on both GLES contexts.

The updated seeded, phase-locked replay also uses a 192×128 transparent
backing with a 96×64 asymmetric source crop at (37,25), presented off
centre through moving subpixel positions near (45,30). It compares native and
package blur-shape replay at each pose as well as color and terminal ticks,
without rerunning guest calls or uploads for a matte. For this diagnostic
Close uses the posed matte; the production package selects native_unwarped.
On NVIDIA GLES 3.2, the 53 synthetic Close frames had one aggregate coverage
difference and at most 1/255 color and alpha error; the 80/58/71/49 matte
frames had no coverage differences and at most 1/255 RGB error. Mesa GLES 3.0
had three aggregate Close coverage differences, at most 1/255 color and
alpha error, and at most four aggregate matte coverage differences in one
sequence with RGB error at most 1/255.
[NVIDIA](/var/tmp/hyprimate-liquid-completion.LWQt71/replay-nvidia-current.log)
and [Mesa](/var/tmp/hyprimate-liquid-completion.LWQt71/replay-mesa-current.log).
These are synthetic framebuffer comparisons, not native compositor blur
quality, presentation timing, or a proof that a real snapshot is authorized.

A private stock Hyprland 0.57.0 NVIDIA RTX 5070 Ti witness enabled blur,
22-pixel rounding and 0.82 opacity. The production recentered package drew
66 Open and 53 Move frames but no Close frames and explicitly reported the
uncertified snapshot exterior. Separate fixed-placement diagnostics drew
54 package Close frames each and reported the selected `posed` or
`native_unwarped` blur route. Both close endpoint and later stable images
were pixel-identical to the background; the protected-source control drew
zero shader frames in each run.
[Stock recenter](/var/tmp/hyprimate-liquid-completion.LWQt71/stock-recenter-blur/observations.json),
[fixed posed](/var/tmp/hyprimate-liquid-completion.LWQt71/stock-fixed-posed/observations.json),
[fixed native blur](/var/tmp/hyprimate-liquid-completion.LWQt71/stock-fixed-native-recovered/observations.json).
These private request-timed runs establish routing and exact erase, not
phase-locked compositor-blur parity or performance qualification.

A private capable Hyprland 0.57.0 build with matching plugin and the same
NVIDIA hardware rendered 54 off-centre recentered package Close frames for
each of the `native_unwarped` and diagnostic `posed` policies. Both runs
certified the snapshot paint within the isolated 444×304 crop, recorded their
requested blur route, restored the background exactly in terminal and later
stable RGB captures, and drew zero shader frames for the protected control.
[Native blur](/var/tmp/hyprimate-liquid-completion.LWQt71/capable-recenter-after-fix/observations.json)
and [posed matte](/var/tmp/hyprimate-liquid-completion.LWQt71/capable-recenter-posed/observations.json).
This witnesses that specific capable-host path, not stock recentered support
or the broader visual and performance retirement gates.

The [2026-12-08 stock-host investigation](migration/liquid-burn-construction-closeouts.md#stock-liquid-recentered-close-investigation-2026-12-08)
supersedes the open stock recentered-authorization question for its tested
off-centre case: stock 0.57.2 rejects the uncertified snapshot exterior, with
ordinary compositor fallback, blur off and on. Fixed Close renders with the
retained owner crop; its blur-on case records native-unwarped blur submission.
The checked-in candidate now selects fixed placement. Source authorization,
native blur submission and output screencopy are recorded separately; the
historical capable-host result above is not a stock solution.

The same single-instance diagnostic captured CPU scopes, material GPU
queries, and time between draw submissions. Values are median / p95 /
p99 in milliseconds:

| Route | CPU update | CPU draw | Material GPU | Draw interval |
|---|---:|---:|---:|---:|
| Native open | 0.137 / 0.172 / 0.182 | 0.360 / 0.796 / 0.892 | 0.260 / 0.726 / 0.805 | 16.670 / 17.533 / 17.671 |
| Package open | 0.047 / 0.091 / 0.097 | 0.218 / 0.708 / 0.736 | 0.125 / 0.663 / 0.741 | 16.663 / 17.283 / 17.386 |
| Native move | 0.075 / 0.088 / 0.094 | 0.088 / 0.546 / 0.584 | 0.006 / 0.339 / 0.353 | 16.666 / 17.327 / 17.638 |
| Package move | 0.043 / 0.082 / 0.085 | 0.139 / 0.408 / 0.463 | 0.007 / 0.298 / 0.344 | 16.679 / 17.086 / 17.607 |

These scopes exclude parts of capture and final presentation; none of the
presentation callbacks provided display timestamps. There was one trial
per route, no paired order rotation, and no aligned full-workload, cold
startup, peak-memory, or concurrent-instance result. This is not evidence
that Liquid meets the 3% qualification threshold.

After [staging the candidate](../examples/shaders/wasm-liquid/README.md),
reproduce the open/move and close-admission observations in a fresh private
output directory:

```sh
TMPDIR=/var/tmp/hyprimate-compiler-tmp /usr/bin/python tests/nested/liquid_package_evidence.py /var/tmp/liquid-private \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package /absolute/path/to/staged/effect.json --runtime-root /var/tmp
```

Use `--expect-fixed-close` to require the fixed manifest, or pass a recentered
copy to verify the one-time denial warning: the explicit path then draws no
Liquid Close, while `--backend-default` draws built-in Liquid. A normal install
ships the fixed manifest; pass its path and `--backend-default` to exercise
the three unset backend defaults rather than explicit paths. Add `--blur`
to test native blur at 0.82 opacity. The witness checks zero shader draws
for protected sources and pixel-exact erasure at Close.
`--runtime-root` must be an absolute existing directory; use a short path
because Hyprland's Unix socket includes its long instance signature. The
runner creates and removes its own unique `hc.*` child there.

After the shared viewport/replay change, the same
[private Liquid regression](/var/tmp/hyprimate-liquid-mapped-viewport.Pwe6GQ/evidence/observations.json)
recorded 63 package opening and 56 package movement draws with no
logged fallback; recentered close still recorded no package draws.
This confirms the mapped draw route and unchanged close admission, not
parity or new timing evidence.

### Paired opening timings

The [paired run](/tmp/hyprimate-unified-vimZxv/liquid-open-paired-set/summary.json)
collected eight independent private compositors, each with two native
controls and an order-balanced native/package pair. Each observation
measured one retimed 880 ms opening after warming the same route.
Across the eight native observations, the medians of per-opening
p50/p95/p99 draw intervals were 16.656/17.433/17.843 ms; across the package
observations they were 16.667/17.214/17.424 ms. No physical presentation
timestamps were available. The 56–63 draws per opening did not reach the
100-sample gate, and seeds and exact poses were not synchronized. These
data are diagnostic: they do not demonstrate performance equivalence.

A second [eight-pair run](/var/tmp/liquid-open-2200/summary.json) used
`--duration-ms 2200` so each opening drew 131–132 frames and cleared the
100-sample gate. Draw-interval p50/p95/p99 were 16.667/17.441/17.703 ms native and
16.659/17.231/17.588 ms package (paired ratios 0.999, 0.989 and 0.989, all
within 3%); callback arrival intervals were within 3% as well. The package's
labeled GPU scope was lower than native (p50 0.110 against 0.246 ms, p95
0.554 against 0.884 ms), but the two scopes surround different work, so that is
not a speed claim. Seeds and exact phases are still uncontrolled, so the
harness still marks every verdict inconclusive, there were no timestamped
presentation intervals, and this covers opening only.

```sh
/usr/bin/python tests/nested/liquid_package_bench.py \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --manifest /absolute/path/to/staged/effect.json --output /tmp/liquid-paired
```

Stock Hyprland 0.57.0 cannot certify the final paint extent for an
off-centre recentered close; such closes fall back unless every bilinear tap
stays inside the isolated crop. Hyprimate can use the optional patched
compositor's snapshot paint contract only with an exact build-time ABI
match, a verified monitor backing and paint inside the crop, and no other
loaded plugin that could supply desktop-derived backdrop. The package now
declares a native blur-mask replay; this does not override privacy or native
blur policy. The [scoped Liquid default](#scoped-package-default-review-2026-12-10)
uses fixed Close; requested recentered Close for Liquid selects built-in
Liquid without using these optional snapshot capabilities. Offscreen draw
counts and upload volume are not timings.

## Host opening fade admission

The window profile can request finishing the native opening fade
channel, without supplying an alpha value. The model tests verify the
ordering Observe → placement → Project → settle → attach, no action
after denial or on replay, and tracked-window growth during the host
callback.

Two otherwise identical ordinary packages ran against a private
two-second linear Hyprland fade. At 0.54 seconds, the distance from
background in the sampled client patch was 22.5% of its settled value
with the native fade preserved, and 100% with settlement requested.
Both routes drew 33 package frames before sampling and reached the same
endpoint image. These are opacity observations, not timing qualification.
[Preserved fade](/tmp/hyprimate-unified-vimZxv/window-open-fade-verified/preserve-early.png),
[settled fade](/tmp/hyprimate-unified-vimZxv/window-open-fade-verified/settle-early.png),
and [measurements](/tmp/hyprimate-unified-vimZxv/window-open-fade-verified/observations.json).

### Configurable edge preference

Open and close can independently read a bounded, configured direction
from their immutable parameter banks. This uses the same edge resolver
as native Smoke; the package only receives the selected frame. Direct
manifest tests cover invalid bounds, types, references and conflicts
with the existing `side` policy. Legacy Liquid still passed its four
numerical replay cases.

A two-stage witness encoded the selected ABI edge as a rendered
color. It opened and closed an ordinary package during the same active
instance for three configurations: default Inside → Bottom, explicit
Left → Right, and Top → Inside. Every configured selection appeared in
the actual rendered frame and all three outcomes returned to the
unchanged baseline on close.
[Edge samples and counts](/tmp/hyprimate-unified-vimZxv/window-edge-preference-final/observations.json).

## Projected material tables and private compositing

Pre-paint Render can bind a Project buffer as a float `std140` uniform
block. Reflection validates the active type and required byte prefix.
Replay preserves the uploaded packet until a new authorized owner draw.
The lifecycle's isolated alpha-bearing output can also put a companion
pass behind the accumulated layer with `destination_over`.

Raw tests on NVIDIA GLES 3.2 and genuine Mesa GLES 3.0 verified exact
packet replacement, replay of the previous packet, rejection of a
`packed` block, and no upload or promotion when the private framebuffer
lacked alpha. The same staged material in a private Hyprland fixture
produced RGB `(78,157,32)` for source-over and `(141,94,32)` for
destination-over; both were within one channel value of the predicted
composite over the sampled background. This qualifies the reusable
mechanisms, not Bubble's full material or backdrop.
[Private sample receipts](/tmp/hyprimate-unified-vimZxv/window-material-final/observations.json).

## Smoke package candidate

The material and live runs below retain their historical candidate scopes.
They do not qualify later runtime edits. The
[retirement ledger](#smoke-retirement-gate) identifies current reproducible
material evidence and the gates that remain open.

Earlier NVIDIA live-compositor workspace, fractional and paired captures in
this section used RTX 5070 Ti rather than the required RTX 5060. They are
diagnostic only, not RTX 5060 qualification. The separately identified
RTX 5060 live, offscreen, owner and cost evidence uses the required device.

The [ordinary Smoke example](../examples/shaders/wasm-smoke/) compiles the
original CPU model as WASM, stages the native GLSL, and uses the original
noise volume, seven logical solver textures, format, extent, and 27
raster steps per positive simulation frame. The staged shaders preserve
the native `sampler2D` precision explicitly; inheriting the lifecycle
preamble's `highp` default changed the resulting fluid on the same
driver. This is raster feedback, not portable compute. It requires
renderable half-float attachments, as native Smoke does.

Smoke's `--capture-state` build option enables the isolated workspace
capture projection; it is not enabled by default. The opted-in manifest
uses 61 typed parameters: the original 41, 15 Vec4 model values, one
signed integer preserving the color bits, and four Vec4 history values.
The capture field has its own history and uses the actual capture size.
The ordinary 22-pressure-iteration preset remains the default.

Against the real native material, the strict capture-22 oracle passed on
[NVIDIA GLES 3.2](/var/tmp/smoke-remaining-gates-20261203/capture-integration-v2/nvidia-capture22.log)
and [Mesa GLES 3.0](/var/tmp/smoke-remaining-gates-20261203/capture-integration-v2/mesa-capture22.log)
for first, repeated, subsequent, newer-staged and retry captures. Across
these cases the largest channel difference was 1/255; exterior alpha
matched. The short capture-12 comparison also passed, but does not
qualify its full lifecycle. These are material/runtime comparisons, not
compositor authorization or presentation evidence.

Phase-locked native/package replay passed on NVIDIA GLES 3.2 and genuine
Mesa GLES 3.0. Move → missed Project/replay → retained Resize → Bottom
Close used the same 320×297 grid and **4,347 solver draws** per route,
27 for each of 161 positive owners. Prime and zero-delta close entry
ran none; replay matched the prior image exactly and ran no updates.
Both routes completed on tick 165, 2.2 seconds into the host close
interval. The native fixed-step model closed within that interval at
2.191667 seconds. The worst active-region mean RGBA-channel error was
0.002/0.003 out of 255 on NVIDIA/Mesa, with maximum channel errors of
3/2, respectively. [NVIDIA raw proof](/var/tmp/hyprimate-smoke-raw.Aw9Rcu/nvidia-final.log)
and [Mesa raw proof](/var/tmp/hyprimate-smoke-raw.Aw9Rcu/mesa-final.log).

Inside Open and configured Bottom Open each compared the prime plus 83
phase-matched positive frames, with 27 solver draws per positive frame
on both routes. The maximum RGBA channel difference was 1/255 on NVIDIA
and 2/255 on Mesa GLES 3.0. This checks the unblurred offscreen material,
not the compositor opening fade channel.
[NVIDIA Open replay](/var/tmp/hyprimate-smoke-open.q80DJQ/nvidia.log)
and [Mesa Open replay](/var/tmp/hyprimate-smoke-open.q80DJQ/gles30.log).

A private NVIDIA run of configured Bottom Open used a 440×300 client
on a 1280×960 output. Native Smoke and the package both changed over
14,000 pixels in the lower witness strip in each of the first three
captures, and none in the upper control strip at those samples. Both
owned the opening without fallback and returned pixel-exactly to their
unanimated flat reference. This verifies edge ingress and handoff, not
phase-matched live pixels, fade-channel behavior, or timing.
[Native](/var/tmp/hyprimate-smoke-bottom-live.7ov3wg/native/observations.json)
and [package](/var/tmp/hyprimate-smoke-bottom-live.7ov3wg/package/observations.json).

In one private 1280×960 native/package comparison, the same fixture ran
Inside Open, a translation sweep, Resize, and a translation interrupted
by Bottom Close. Native/package drew 119/118, 173/172, 172/171,
and 132/132 frames in those phases, without native effect draws in
the package route. The retained close returned to the background.
The comparisons used matched request times, not matched animation
ticks. The sampled full-output mean RGB-channel difference was 0.03–2.37
out of 255, including unchanged background; this is not an
active-region threshold.
[Visual pairs](/var/tmp/hyprimate-smoke-pair.I855t5/visual-pairs.png),
[native observations](/var/tmp/hyprimate-smoke-pair.I855t5/native/observations.json)
and [package observations](/var/tmp/hyprimate-smoke-pair.I855t5/package/observations.json).

The same screen-capture runs recorded these scope timings in microseconds
(native → package). Screenshots were taken during profiling; one run per
route and no physical presentation timestamps are insufficient for a
performance verdict.

| Workload | CPU update p50 | CPU draw p50 | GPU scope p95 |
| --- | ---: | ---: | ---: |
| Open | 3.8 → 18.2 | 182 → 214 | 150 → 134 |
| Move | 3.2 → 17.7 | 189 → 224 | 666 → 1097 |
| Resize | 3.3 → 20.1 | 180 → 227 | 194 → 449 |
| Interrupted Close, close scope | 4.6 → 31.2 | 183 → 225 | 219 → 781 |

The observed GPU tails justify repeated matched measurements, not a
retirement decision or a claim that the runtime's overhead is negligible.

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-smoke/build.sh /tmp/smoke-package
cmake --build build --target smoke-package-replay
EGL_PLATFORM=surfaceless build/smoke-package-replay --package /tmp/smoke-package/effect.json
/usr/bin/python tests/nested/smoke_native_evidence.py /tmp/smoke-native \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128
/usr/bin/python tests/nested/smoke_native_evidence.py /tmp/smoke-ordinary \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package /tmp/smoke-package/effect.json
```

An optional **pressure-12** preset stages 12 pressure-solver iterations
instead of the ordinary 22, reducing the pressure pass from 27 draws to
17 per positive simulation frame. This is a performance/visual tradeoff,
not a new default: it retains the same warm start and remains portable to
GLES 3.0; native Smoke and the ordinary 22-iteration package are unchanged.
Build the ordinary WASM package first, then restage its shaders and manifest
with `stage.py` (do not rebuild the guest):

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-smoke/build.sh /tmp/smoke-package
python3 examples/shaders/wasm-smoke/stage.py /tmp/smoke-package --pressure-iterations 12
cmake --build build --target smoke-package-replay
EGL_PLATFORM=surfaceless build/smoke-package-replay --package /tmp/smoke-package/effect.json
/usr/bin/python tests/nested/smoke_native_evidence.py /tmp/smoke-pressure12 \
  --plugin build/hyprimate.so --render-node /dev/dri/renderD128 \
  --package /tmp/smoke-package/effect.json
```

In balanced quiet-lane runs across ten cases (two client sizes × Open,
inset Open, Move, Resize and Close), the table gives the **median of the
ten per-case quantiles**, native → package, in milliseconds. These are
aggregates across cases, **not percentiles pooled from raw frames**.

| Backend, pressure iterations | p50 | p95 | p99 |
| --- | ---: | ---: | ---: |
| NVIDIA GLES 3.2, 22 | 0.249 → 0.2685 | 0.345 → 0.3415 | 0.423 → 0.379 |
| NVIDIA GLES 3.2, 12 | 0.2525 → 0.2195 | 0.3075 → 0.277 | 0.3695 → 0.3545 |
| Mesa GLES 3.0, 22 | 17.352 → 18.1355 | 24.074 → 25.482 | 30.9205 → 30.45 |
| Mesa GLES 3.0, 12 | 16.951 → 15.5245 | 22.33 → 20.414 | 28.46 → 23.568 |

The [balanced summary](/var/tmp/smoke-perceptual/results/balanced-summary.json)
contains all per-case p50/p95/p99 values for both settings and backends.
The [Open-inset](/var/tmp/smoke-perceptual/compare-Open-inset.png),
[Move](/var/tmp/smoke-perceptual/compare-Move.png),
[Resize](/var/tmp/smoke-perceptual/compare-Resize.png), and
[Close](/var/tmp/smoke-perceptual/compare-Close.png) comparison sheets show
the inspected pressure-12 captures. On NVIDIA, worst-case max channel error,
mean channel error, and p99 channel error were 250/255, 2.1908/255, and
172/255; Mesa GLES 3.0 measured 251/255, 2.0549/255, and 168/255. Thus both
backends exceed the old strict maximum/mean/p99 limits (2/255, 2/255, 8/255):
pressure-12 fails that strict numerical gate. Static visual inspection found
the overall effect recognizable, with slight differences an untrained eye
may not notice, but it is not temporal inspection and does not qualify the
preset or replace protection/qualification gates. Retain the 22-iteration
default.

Pressure-12 remains an approximate, report-only experiment: its
full-lifecycle visual gate fails despite the recognizable static samples
and the passing short capture comparison. Neither result qualifies it as
a replacement for the default or for native Smoke.

A later [private two-window run](/var/tmp/hyprimate-smoke-concurrent.UxG6kX)
observed owning shader draws and exact first source-interior and terminal
wallpaper erase at both 1.0 and 1.25 output scale, with no fallback. This
witness does not attribute both windows' last displayed poses to exact
Close successors. Workspace capture and matched end-to-end performance
still gate native retirement.

The stricter `concurrent_window_evidence.py --style smoke --mode package
--strict-smoke` witness then passed on private NVIDIA Hyprland at
[1.0](/var/tmp/hyprimate-smoke-sync.CBCR0m/scale-1/observations.json) and
[1.25](/var/tmp/hyprimate-smoke-sync.CBCR0m/scale-1.25/observations.json).
Each client's first synchronous Close retained its own last accepted Move
or Resize state while the other client continued rendering. In the separate
protection control, the protected owner retired without a package Close;
the still-public resized owner continued and closed on the package route.
Both controls returned to the exact wallpaper. This is isolated lifecycle
evidence, not physical scanout, workspace-capture, or performance evidence.

### Paired Smoke timing

The historical NVIDIA paired measurements in this timing section used an
RTX 5070 Ti, not the required RTX 5060. They are retained as diagnostics
only and are excluded from RTX 5060 qualification.

Eight independent private 1280×960, 60 Hz sessions on an RTX 5070 Ti
used the same plugin and a 440×300 client, zero variation, one warm-up
and interleaved native/native controls and native/package observations
with alternating order. The measured scopes were inside Open and
fixed Bottom Close, with no screenshots during profiling. All trials
used the intended route. Each profile retained 141–142 Open GPU
samples or 131–132 Close GPU samples.

The table reports medians of per-profile quantiles across the eight
pairs. Times are native → package, in milliseconds.

| Workload and scope | p50 | p95 | p99 |
| --- | ---: | ---: | ---: |
| Open GPU query | 0.130 → 0.134 | 0.137 → 0.146 | 0.138 → 0.149 |
| Bottom Close GPU query | 0.159 → 0.170 | 0.170 → 0.809 | 0.171 → 0.897 |
| Open CPU draw wall | 0.186 → 0.237 | 0.312 → 0.356 | 0.375 → 0.483 |
| Bottom Close CPU draw wall | 0.186 → 0.268 | 0.251 → 0.719 | 0.330 → 0.777 |

Bottom Close exceeded the 3% margin at all three GPU quantiles. The
paired p95 ratio was 4.76× (interval 4.46×–5.57×), about 0.64 ms of
absolute difference in the profiled scope. Close CPU p50 was also outside
the margin; its tails and the Open CPU figures failed the same-route
noise gate. Open GPU equivalence is inconclusive, not a pass. Draw and
presentation callback cadence were within 3% in this nested workload
(Close draw p99: 17.03 → 17.25 ms), but there were no timestamped
presentation intervals. These are style scopes, not physical scanout or
a whole-compositor latency result. Keep the native implementation. The
attribution and the Close canvas change below followed this measurement.

The close timing scope starts after retained source admission. The
isolating snapshot copy is outside it; the solver, material draw,
private target acquisition, and final composite are inside. In the
first paired session, the ordinary Close logged one isolated source
copy and 55 sized-workbuffer allocations. The native Close did not
show that burst. The pinned workbuffer pool matches exact extents;
the ordinary path sizes its target from the monitor-clipped moving
box, whereas the native Smoke material sizes from its unclipped box.
This is a concrete allocation-path difference, not per-frame GPU
attribution. Reusing a larger backing must also prove sampling does
not reach stale padding: the stock linear sampler clamps at the
physical texture edge, not a cropped viewport.

A second [eight-pair Close run](/var/tmp/hyprimate-smoke-warm-timing.3H0PR6/report/)
tried reusing only already-idle, same-format, slightly larger backings. It
did not remove the tail: GPU p95 was 0.170 ms native versus 0.785 ms
package (paired ratio 4.59×, interval 4.04×–5.40×); GPU p99 was 0.171 versus
0.896 ms. The compositor still logged 37–45 sized workbuffer creations in
each package trial and 0–4 in each matching native trial. The temporary
route reused at least one backing per timed package instance, but did not
exercise the cropped path in the [deterministic image comparison](/var/tmp/hyprimate-close-backing-visual.JngEdg/paired-scale-1/).
Those equal images do not qualify cropping. The trial was not retained;
the benchmark can select `--phase close` and records the creation logs.

#### Close tail attribution and stable canvas

A trace of every Close pass in a private session showed the cause. The
guest publishes constant-size bounds of 1202.8×1062.8 px that slide
across the 1280×960 output (from (−285, −285) to (−422, 574)), with
brief size changes while the head moves (up to 1209×1094). The native Close
uses the unclipped box and requests one extent. The ordinary Close clipped
that box to the output, so the work-buffer extent changed on nearly every
frame: 58 distinct sizes across two Closes, 166–169 sized-workbuffer
creations per compositor. The pinned pool keeps at most eight buffers and
matches exact extents, so each new size resized an idle buffer in place.
Holding the backing extent fixed removes the tail: a temporary constant
1280×960 backing (not retained; exact viewport, no compositing change)
cut package GPU p95 from 0.889 to 0.338 ms. That run also raised p50 to
0.296 ms, so it was an attribution probe, not a candidate.

The retained change gives an ordinary, unblurred Close an output-contained
canvas that covers the visible part of the box and whose extent depends
only on the box size, rounded up to 64 px classes
(`stable_canvas`, [geometry](../src/window/WindowAnimationGeometry.cpp)).
It reuses one buffer through the recorded slide and the size changes, and
it needs no texture cropping, because the canvas is the texture. A blurred
Close keeps the exactly snapped visible box. A shader that follows the
documented contract (`hypr_window_uv()`, not `gl_FragCoord`) renders the
same visible pixels: a fixture that encodes window-relative pixels and
asymmetric source marks produced bit-identical 1280×960 frames from the
exact-canvas and stable-canvas plugins at three client placements,
including one whose bounds cross the right and bottom output edges. A
same-plugin control at that placement was identical only after the window
geometry settled for three seconds; with 350 ms, two sessions of the same
plugin differed by one pixel.

The padded canvas exposed an existing bug. A Close pose clip was placed
from the bottom row (`height − bottom`), but target row zero is the top for
every window package target. With an exact canvas the fixture's clips were
offset +2 px and 0 px in y against −2 px in x, which its 2 px tolerance
hid. A larger canvas moved the clip down by the added height (43 px and
27 px). Clips now use the top row, and the offsets are the same (−2, −2) in
both phases and axes. This changes Close clip placement for any package
that publishes an asymmetric clip, toward the documented orientation.

Eight fresh paired sessions of the final plugin (native → package, ms):

| Bottom Close scope | p50 | p95 | p99 |
| --- | ---: | ---: | ---: |
| GPU query | 0.159 → 0.165 | 0.171 → 0.183 | 0.172 → 0.185 |
| Paired ratio | 1.037× (1.025–1.071) | 1.071× (1.038–1.080) | 1.075× (1.038–1.210) |

The tail ratio fell from 5.17× at p95 and 5.96× at p99 in the traced
baseline session (4.76× at p95 in the first untraced run). Package p95 and
p99 remain outside the 3% margin by about 12–13 µs absolute; p50 is
inconclusive against it. Draw interval and presentation callback
percentiles were within 3% in all three quantiles, and sized-workbuffer
creations fell from 166–169 to 57–62 per compositor, the same floor as the
constant-backing probe. As before there were no timestamped presentation
intervals, so no display-latency claim follows. These runs are about the
Close scope only. The native Smoke remains the default and is not retired.

Move was timed the same way (`--phase move`: ten programmatic 22 ms
translations to (135, 305), then 2.35 s of trail). It shows no
package-specific tail. The host plans a growing, output-clipped canvas for
both routes (66 distinct mapped extents in one traced package session), and
the native route also logged 64 sized-workbuffer creations in its measured
slice against 52 for the package. GPU p50 was 0.162 native and 0.172
package (1.064×, outside the margin by 10 µs). p95 was 0.797 and 0.877 and
p99 0.981 and 1.130, but the same-route control gate failed at both, so
those are inconclusive; the native tail is itself about 5× its median.
Draw and callback cadence were within 3%. Resize was not timed.

[Provenance and paired samples](/var/tmp/hyprimate-smoke-benchmark.ofcKtH/report/)
include masks for noise and sample gates, absolute CPU/GPU scope values,
and per-run fallback checks. Reproduce with:

```sh
/usr/bin/python tests/nested/smoke_package_bench.py \
  --plugin build/hyprimate.so --manifest /tmp/smoke-package/effect.json \
  --render-node /dev/dri/renderD128 --out /tmp/smoke-paired --pairs 8
```

### Smoke retirement gate

Native Smoke has a separate workspace-source fluid field. The default
`window.during_workspace_switch = false` suppresses window effects during
a switch; enabling it makes workspace capture part of qualification, not
an out-of-scope feature. Native Smoke and the ordinary 22-pressure-iteration
default remain unchanged and selectable.

#### Reproducible native material comparison

The committed `smoke-visual-qualification` fixture compares the package
against the unchanged native material, not an adjusted or mirrored
reference. Its [exact-source and command manifests](/var/tmp/smoke-remaining-gates-20261203/qualification-publication-v1/)
pin the executable, native sources and freshly built package. Both
backends completed 988 frames across Open, inset Open, Move, Resize and
Close at 440×300 and 1280×720, including 14 expected native-empty frames
and six natural terminals.

Errors below use full-output RGBA **byte** values. Mean is weighted by
channel-sample count; p99.9 is the largest per-frame percentile of the
pixel-maximum channel error, **not** a pooled percentile. Both
over-threshold fractions are zero in every frame, not merely after rounding.

| Backend | Maximum | Mean | Worst frame p99.9 | Pixels over 2/255 | Pixels over 8/255 |
| --- | ---: | ---: | ---: | ---: | ---: |
| RTX 5060 Ti, GLES 3.2 | 1 | 0.000009753 | 1 | 0 | 0 |
| Mesa llvmpipe, GLES 3.0 | 2 | 0.000225754 | 1 | 0 | 0 |

See [the aggregate and per-case results](/var/tmp/smoke-remaining-gates-20261203/qualification-publication-v1/visual-summary-v1.json)
and the `nvidia-visual-v1` / `mesa-visual-v1` raw reports. This is synthetic,
opaque, offscreen material evidence. It does **not** qualify live capture,
workspace transitions, fractional scales, clipping/protection, compositor
opening fade, draw timing or physical presentation.

The manual target is excluded from the default build and is not registered
as an unbuilt CTest executable. With a WASM-enabled testing build and a
fresh ordinary package, its entry points are:

```sh
cmake --build build --target smoke-visual-qualification -j 2
EGL_PLATFORM=surfaceless build/smoke-visual-qualification --qualify \
  --package /absolute/path/to/smoke/effect.json --skip-timing \
  --timing-json /absolute/path/to/nvidia-visual.json \
  --require-nvidia \
  --render-node /dev/dri/by-path/pci-0000:0a:00.0-render \
  --require-pci 0000:0a:00.0
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe \
  MESA_GLES_VERSION_OVERRIDE=3.0 \
  __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json \
  build/smoke-visual-qualification --qualify \
  --package /absolute/path/to/smoke/effect.json --skip-timing \
  --timing-json /absolute/path/to/mesa-visual.json --require-es30
```

#### Selected capture integration and natural replay

A separately pinned, **unpublished runtime integration candidate** passed
the isolated capture and replay oracles below on the required RTX 5060 Ti
GLES 3.2 and forced Mesa llvmpipe GLES 3.0. Capture used the
[v2 source manifest](/var/tmp/smoke-remaining-gates-20261203/capture-host-integrated-v2.manifest.json);
natural replay used the [v3 source manifest](/var/tmp/smoke-remaining-gates-20261203/capture-host-integrated-v3.manifest.json),
which extends the Open test schedule without changing the effect.
[Observations with exact commands](/var/tmp/smoke-remaining-gates-20261203/capture-host-natural-open-v3/observations-v3.json)
identify the latter runs. Neither result qualifies every outstanding
worktree change or implies that the capture runtime has been published.

The five private-capture cases cover first, repeat, subsequent, newer-model
while an owner is pending, and rejected-then-retried capture. They preserve
the live owner's image, solver state and pending successor. Against the
unchanged native capture field, worst full-output RGBA byte metrics were:

| Backend | Maximum | Worst reported frame mean | Worst frame p99.9 | Pixels over 2/255 | Pixels over 8/255 |
| --- | ---: | ---: | ---: | ---: | ---: |
| RTX 5060 Ti, GLES 3.2 | 1 | 0.000005 | 0 | 0 | 0 |
| Mesa llvmpipe, GLES 3.0 | 1 | 0.000059 | 0 | 0 | 0 |

See the [capture/replay observations](/var/tmp/smoke-remaining-gates-20261203/capture-host-guarded-oracles-v2/selected-scope-summary-v1.json).
Capture timing was skipped; its timing records are empty, not zero-cost
measurements. The original Mesa ordinary-replay attempt timed out and is
retained as incomplete. The complete replay subsequently passed with the
same source, assertions and 45-second cap using an optimized test driver;
this is not a product-performance comparison.

The Open oracle now follows actual native/package natural completion,
not only the nominal 1.4-second schedule. Both Inside and Bottom Open
rendered prime plus 148 positive frames and retired their receipts at tick
150, elapsed 2.483 seconds, at every scale on both backends. Each case
compared 462 frames across both Open routes, Move, Resize, Close and replay.
Worst per-frame full-output byte metrics, not pooled percentiles, were:

| Backend | Scale | Maximum | Worst reported frame mean | Worst frame p99.9 |
| --- | ---: | ---: | ---: | ---: |
| RTX 5060 Ti | 1.0 | 1 | 0.000015 | 0 |
| RTX 5060 Ti | 0.75 | 1 | 0.000041 | 0 |
| RTX 5060 Ti | 1.5 | 1 | 0.000013 | 0 |
| Mesa llvmpipe | 1.0 | 1 | 0.000537 | 1 |
| Mesa llvmpipe | 0.75 | 1 | 0.000518 | 1 |
| Mesa llvmpipe | 1.5 | 1 | 0.000583 | 1 |

Fractions over 2/255 and over 8/255 were zero in every frame. Means above
are the printed six-decimal values. The pending-newer replay preserves
the exact previously committed image on each route, runs neither solver,
advances no update/transfer/allocation counters, and retains both the old
committed receipt and newer stage. This does not require native and package
images to be byte-identical to each other.

The same v3 binary also passed six bounded **owner-isolation controls**:
2, 4 and 8 owners on each backend, each paired with an independent package
store. Owners and controls advance in opposite orders for two Owner frames;
pending-newer replay preserves pixels without solver, upload or allocation
advancement. Releasing one owner leaves the others unchanged; fresh stores
inherit no ghost field or receipt. Final live allocated-byte accounting is
zero. See the exact commands and
[NVIDIA](/var/tmp/smoke-remaining-gates-20261203/capture-host-owner-isolation-v3/nvidia-result-v1.json)
and [Mesa](/var/tmp/smoke-remaining-gates-20261203/capture-host-owner-isolation-v3/mesa-result-v1.json)
results. These compare independent package stores, not native images, and
measure neither physical memory release nor concurrent draw cost, timing,
long-lived churn or live-compositor ownership.

[Six labeled contact sheets and raw-frame hashes](/var/tmp/smoke-remaining-gates-20261203/capture-host-natural-open-v3/contact-sheet-manifest.json)
include the actual last drawable Open frame; the amplified difference
column is presentation only. These are **offscreen material/runtime**
proofs, not stock-compositor workspace gestures, live fractional placement,
protection/lock/export eligibility, physical presentation or timing gates.

#### Current repeated-pass runtime comparison

A later [read-only mixed-provenance snapshot](/var/tmp/smoke-remaining-gates-20261203/current-runtime-diagnostic-prep-v3.manifest.json)
includes the current repeated-pass binding optimization, rather than only
the earlier capture-core candidate. Rebuilt against its pinned headers,
it passed the same complete offscreen lifecycle and pending-replay schedule
at all three scales on both required backends. The
[raw per-frame metrics and exact commands](/var/tmp/smoke-remaining-gates-20261203/current-runtime-natural-visual-v1/observations-v1.json)
report these worst per-frame byte metrics across the three scales:

| Backend | Maximum | Worst reported frame mean | Worst frame p99.9 | Pixels over 2/255 | Pixels over 8/255 |
| --- | ---: | ---: | ---: | ---: | ---: |
| RTX 5060 Ti, GLES 3.2 | 1 | 0.000041 | 0 | 0 | 0 |
| Mesa llvmpipe, GLES 3.0 | 1 | 0.000583 | 1 | 0 | 0 |

Eight selected renderer/consumer correctness cases also passed across
separate batches: normal software GLES 3.2 and the strict GLES 3.0 lifecycle
case. Actual context identity was checked before shader work; two negative
guards rejected missing or mismatched expected versions. Failed setup
attempts remain recorded and are not counted as passing batches.

This is private component evidence only. Mixed ownership is preserved;
these runs do not publish the runtime, qualify the whole stock plugin,
measure a speedup or confidence interval, or close the live, privacy,
presentation, physical-memory or retirement gates.

#### Scope of older live and replay evidence

Historical stock-Hyprland 0.57.2
[RTX 5060 fractional witnesses](/var/tmp/smoke-remaining-gates-20261203/scene-5060-native-075/)
and [workspace route/policy controls](/var/tmp/smoke-remaining-gates-20261203/workspace-5060-capture-v1/)
retain their recorded lifecycle, forward/reverse/cancel and endpoint
results. Their captures are request-timed, not phase-locked. The loaded
plugin has not been tied completely to the current restored-native source;
these runs do not qualify current-source workspace or fractional visuals.
Historical Mesa VKMS results have the same limited route/state scope and
are software, not NVIDIA hardware evidence. Wrong-device RTX 5070 runs are
diagnostics only and must not be pooled with RTX 5060 qualification.

The [physical-placement Mesa regression](/var/tmp/smoke-remaining-gates-20261203/physical-main-head-v1/software-regression-v1/results.json)
executed committed-frame replay with a newer frame pending on actual
GLES 3.0. It checked exact committed pixels and no solver, update,
allocation or byte-counter advance while retaining the staged successor.
This is pinned to that selected-source manifest, not proof of subsequent
runtime edits, the NVIDIA replay case, or live workspace behavior.

#### Performance remains unqualified

The [historical RTX 5060 eight-pair cohort](/var/tmp/smoke-remaining-gates-20261203/final-evidence/5060-eight-pair-costs.json)
completed Open, Close, Move, Resize and 1/2/4/8-window workloads but missed
the predeclared 3% gate. Open GPU-query-sum package/native ratios were
1.053635 at p50 (interval 1.046866–1.060347) and 1.074425 at p95
(1.069594–1.183007). Close callback-window wall p50 was 1.115002
(1.048921–1.191442). These are historical-candidate results, not a verdict
on later runtime optimizations. Query sums are not whole-frame completion;
callback windows are not physical presentation.

New [same-process A/B component measurements](/var/tmp/smoke-remaining-gates-20261203/submission-ab-diagnostics-v2/)
alternate original and repeated-pass setup on identical package states,
with terminal `glFinish` and pixel comparison outside the timed section.
They cover early/middle/late Open at active ticks 23/75/127, derived from
the true native terminal rather than nominal duration. NVIDIA completed
four pairs per checkpoint at typical and large sizes with zero A/B pixel
differences. The [raw samples and p50/p95/p99](/var/tmp/smoke-remaining-gates-20261203/submission-ab-diagnostics-v2/nvidia-representative-v1/summary-v1.json)
separate bookkeeping, all 27 solver draws and the final composite.
GPU elapsed queries were **not measured**; finish-delimited wall time is
not pure GPU time. Four pairs do not establish a confidence interval or
the native-relative gate. Both Mesa attempts hit their caps; partial rows
remain diagnostics and must not be reported as complete timing runs.

**Opaque-interior shader shortcut and paired true-native Open draw split (diagnostic).**
The staged legacy package returns the opening window material before fluid/noise
shading when the native material already returns that same opaque interior later.
No native shader, solver math, module, field layout or safety check is changed.
These measurements use the same read-only mixed-source snapshot above, not
qualification of later shared-file integration or the capture-state package.

The [source-identified draw-group measurements](/var/tmp/smoke-pressure-fusion-probe-v1/draw-group-measurements-v4/draw-group-observations-v4.json)
separate velocity, divergence, 22 pressure draws, projection, advection, dye and
composite. Group wall time runs from first draw entry through final completion;
it excludes first-draw setup and includes inter-draw setup. Calling-thread CPU
and the outer sample residual are separate; the residual includes probe clocks,
validation and fence CPU, not production bookkeeping. Before the shortcut, the
composite was the largest group for large llvmpipe middle/late Open; pressure
was largest in the other sampled cases. This intrusive split is not pure GPU time.

**Same-state composite A/B.** The original package program and shortcut program
alternate one warmed, `glFinish`-fenced draw on identical committed inputs at
each selected early/middle/late state. All 96 pairs have zero RGBA8 error: max,
channel mean, p99.9 and fractions over 2/255 and 8/255. Control replay also
matches the actual canonical output exactly; all late original/optimized/canonical
images are nonempty. All three readbacks and pixel comparisons are outside timing.

Times below are milliseconds. Each window has eight pairs; nearest-rank p95
and p99 are the maximum, not established tails. Outliers are retained.

The historical harness re-uploaded only the candidate program's uniforms after
warming it. Deferred uniform/program validation may therefore contribute to
its draw clock. These timings are exploratory, not an isolated measurement of
shader work; the pixel and canonical-output witnesses remain valid. Symmetric
route-local priming and an identical-shader A/A control are still required.

| Backend | Output | Open | Original p50 | Shortcut p50 | Original p95/p99 | Shortcut p95/p99 |
|---|---|---|---:|---:|---:|---:|
| NVIDIA | 440×300 | early | 0.017620 | 0.017339 | 0.025039 | 0.803139 |
| NVIDIA | 440×300 | middle | 0.019499 | 0.019369 | 0.020609 | 0.020139 |
| NVIDIA | 440×300 | late | 0.019119 | 0.018230 | 0.022149 | 0.020010 |
| NVIDIA | 1280×720 | early | 0.035619 | 0.036528 | 0.043468 | 0.039078 |
| NVIDIA | 1280×720 | middle | 0.089877 | 0.089136 | 0.091826 | 0.095146 |
| NVIDIA | 1280×720 | late | 0.080357 | 0.042789 | 0.083327 | 0.056118 |
| Mesa | 440×300 | early | 0.438713 | 0.428654 | 0.476032 | 0.462932 |
| Mesa | 440×300 | middle | 0.873177 | 0.873037 | 0.975713 | 0.975763 |
| Mesa | 440×300 | late | 0.916335 | 0.691993 | 1.182725 | 0.930935 |
| Mesa | 1280×720 | early | 3.152002 | 3.193689 | 3.444000 | 3.659801 |
| Mesa | 1280×720 | middle | 13.749740 | 13.522169 | 17.089914 | 15.944377 |
| Mesa | 1280×720 | late | 12.073553 | 4.252129 | 14.697254 | 5.866998 |

[NVIDIA](/var/tmp/smoke-opaque-interior-ab-v1/measurements-witness-v3/nvidia-result-v3.json)
and [Mesa](/var/tmp/smoke-opaque-interior-ab-v1/measurements-witness-v3/mesa-result-v3.json)
link raw pairs, program identities, canonical/nonempty witnesses and calling-thread
CPU p50/p95/p99. These A/B timings do not yet isolate shortcut work from setup
cost or qualify native-relative or full-frame benefit.

**True-native visual comparison.** Unchanged native Smoke versus the staged
legacy shortcut passed all 2,772 full natural lifecycle/pending-replay comparisons.
Each scale/backend has 462 frames. Error components below are worst reported
per-frame full-frame RGBA8-byte values, not pooled means.

| Backend | Scale | Max | Channel mean | p99.9 | Pixels >2/255 | Pixels >8/255 |
|---|---:|---:|---:|---:|---:|---:|
| NVIDIA | 1 | 1 | 0.000015 | 0 | 0 | 0 |
| NVIDIA | 0.75 | 1 | 0.000041 | 0 | 0 | 0 |
| NVIDIA | 1.5 | 1 | 0.000013 | 0 | 0 | 0 |
| Mesa | 1 | 1 | 0.000537 | 1 | 0 | 0 |
| Mesa | 0.75 | 1 | 0.000518 | 1 | 0 | 0 |
| Mesa | 1.5 | 1 | 0.000583 | 1 | 0 | 0 |

[Raw visual commands/results and errors](/var/tmp/smoke-opaque-interior-ab-v1/native-visual-v1/native-visual-observations-v1.json)
cover inside/bottom Open, Move, Resize, Close and pending replay on the owned
RTX 5060 Ti / GLES 3.2 and forced llvmpipe / actual GLES 3.0. No adjusted or
mirrored native reference is used. This is offscreen legacy-package evidence,
not stock live workspace/source-publication/privacy qualification.

**Paired true-native full draw.** The unchanged native renderer and staged
package alternate at eight successive frames per early/middle/late checkpoint
along the genuine 148-positive-frame trajectory to terminal tick 150. Times
are finish-delimited milliseconds, not GPU-query time or physical presentation.

| Backend | Output | Open | Native p50 | Package p50 | Native p95/p99 | Package p95/p99 |
|---|---|---|---:|---:|---:|---:|
| NVIDIA | 440×300 | early | 0.275929 | 0.316808 | 0.411625 | 0.445014 |
| NVIDIA | 440×300 | middle | 0.242241 | 0.260780 | 0.251411 | 0.272030 |
| NVIDIA | 440×300 | late | 0.259240 | 0.277099 | 0.267630 | 0.296209 |
| NVIDIA | 1280×720 | early | 0.287999 | 0.298679 | 0.456913 | 0.484132 |
| NVIDIA | 1280×720 | middle | 0.283890 | 0.310948 | 0.325628 | 0.320909 |
| NVIDIA | 1280×720 | late | 0.285290 | 0.291679 | 0.292939 | 0.301869 |
| Mesa | 440×300 | early | 17.880770 | 18.760279 | 37.488109 | 30.339422 |
| Mesa | 440×300 | middle | 14.874522 | 15.728421 | 17.139519 | 17.872891 |
| Mesa | 440×300 | late | 13.932997 | 13.844400 | 16.161595 | 15.870795 |
| Mesa | 1280×720 | early | 17.432568 | 18.293696 | 26.936347 | 22.554299 |
| Mesa | 1280×720 | middle | 20.107369 | 21.359073 | 33.386550 | 30.164039 |
| Mesa | 1280×720 | late | 23.644159 | 20.047702 | 29.122017 | 24.682961 |

NVIDIA misses the p95 draw target in five of six windows, while all its p50
deltas fit native plus 0.10 ms. Mesa misses that p50 target in four windows
(early/middle at both sizes) and p95 in one (typical/middle). The draw gate
**remains open**. Eight-sample maxima and noisy paired measurements do not
establish the predeclared 3% confidence interval or complete a live/performance gate.

[NVIDIA raw commands/results](/var/tmp/smoke-opaque-interior-ab-v1/true-native-timing-v1/nvidia-result-v3.json)
and [Mesa raw commands/results](/var/tmp/smoke-opaque-interior-ab-v1/true-native-timing-v1/mesa-result-v3.json)
link full, 27-draw solver and composite wall/CPU p50/p95/p99 and all raw pairs.
CPU ends before the trailing finish. The model clock combines native model
and Wasm Observe/Project; sample residual includes fence/validation CPU:
neither is package-only production bookkeeping. Native references, source,
binary, modules, assets, modes and required arguments matched their pins
before and after successful runs. Setup failures are retained separately,
with no partial data promoted into timing evidence.

**Private preformation shader experiment (unadopted; diagnostic only).** Candidate `ab6cfb1e45ea13a03160285775f3f590c4bf8938ce1b42bb5140ef9cae6c6e89` changes only the candidate window shader: when `smoke >= 1` guarantees `formed == 0` for finite valid normalized R8 inputs, it skips opening-material noise calculations. It adds no approximation, API/field/ABI/iteration/safety change. Production composite shader `24634` and stage generator (SHA `d521`) are unchanged; native shader, native/runtime/solver/module and selected/default behavior are unchanged. No gate closed; adoption, live qualification, capture-runtime publication and retirement remain open (qualification counts remain 9/23/14 open). Source/mode hashes and leases are provenance, not gate qualification.

Visual: all six 462-frame runs passed preflight, postflight, guards and exit (2,772 total): strict original natural Inside/Bottom Open, Move, Resize, Close and pending replay at scales 1/.75/1.5 on RTX 5060 Ti GLES 3.2 and forced Mesa GLES 3.0. Full stdout was byte-identical to the prior production-shader baseline; worst candidate/native per-frame full-output error was 1/255, with zero pixels over 2/255 or 8/255. The per-scale metrics exactly match the visual table above; see [observations](/var/tmp/smoke-formed-interior-candidates-v1/true-native-visual-v1/observations-v1.json) rather than duplicating it. Exact command arrays and their plan SHAs: [NVIDIA plan](/var/tmp/smoke-formed-interior-candidates-v1/true-native-visual-v1/nvidia-plan-v1.json) (`cfc18bdacbcf60bc9e0328e5520ae4c3b240211e0b49f120211df35465b9fe98`), [Mesa plan](/var/tmp/smoke-formed-interior-candidates-v1/true-native-visual-v1/mesa-plan-v1.json) (`d5e453eff3a09bdc04aa26009a9c9b98e2b9e10cf3e879d4c8b61421bbfb3384`); [NVIDIA](/var/tmp/smoke-formed-interior-candidates-v1/true-native-visual-v1/nvidia-result-v1.json) and [Mesa](/var/tmp/smoke-formed-interior-candidates-v1/true-native-visual-v1/mesa-result-v1.json) result manifests identify raw stdout/stderr paths, hashes and successful exit status.

**True-native paired timing (diagnostic, not qualification).** The unchanged native renderer was measured by guarded true-native comparison harness binary SHA-256 `248d74d4304c91e6274e7588b3c0550b9a0fcaefeaf11ef8db098f8f7daf4e2a`; no symmetric helper was involved. Serial N=8 ABBA, `glFinish`-fenced, readbacks off-clock, same committed early/middle/late states; typical/large. Milliseconds, native / candidate; p99 equals p95 (N=8 nearest-rank maximum), outliers retained.

| Backend | Case/state | p50 native/candidate | p95 native/candidate | p99 native/candidate |
|---|---|---:|---:|---:|
| NVIDIA | typical / early | 0.368287 / 0.416825 | 0.461274 / 0.512993 | 0.461274 / 0.512993 |
| NVIDIA | typical / middle | 0.257581 / 0.287500 | 0.268910 / 0.350268 | 0.268910 / 0.350268 |
| NVIDIA | typical / late | 0.255331 / 0.273861 | 0.371157 / 0.341328 | 0.371157 / 0.341328 |
| NVIDIA | large / early | 0.276870 / 0.303889 | 0.435305 / 0.513762 | 0.435305 / 0.513762 |
| NVIDIA | large / middle | 0.388997 / 0.426405 | 0.408376 / 0.488043 | 0.408376 / 0.488043 |
| NVIDIA | large / late | 0.293289 / 0.307159 | 1.515227 / 1.474778 | 1.515227 / 1.474778 |
| Mesa | typical / early | 20.090826 / 17.895314 | 52.543551 / 48.241811 | 52.543551 / 48.241811 |
| Mesa | typical / middle | 20.141515 / 21.504538 | 49.367283 / 51.700610 | 49.367283 / 51.700610 |
| Mesa | typical / late | 18.790302 / 17.805997 | 34.357668 / 51.174939 | 34.357668 / 51.174939 |
| Mesa | large / early | 23.315524 / 22.704065 | 47.141030 / 35.508077 | 47.141030 / 35.508077 |
| Mesa | large / middle | 30.669187 / 28.241742 | 41.707890 / 42.032979 | 41.707890 / 42.032979 |
| Mesa | large / late | 29.293464 / 26.898998 | 37.235807 / 33.644562 | 37.235807 / 33.644562 |

All four timing runs passed guards and exited successfully; these are not performance-target passes. NVIDIA p50 passed 6/6, p95 missed 4/6. Mesa p50 missed only typical/middle (+1.363023 ms); p95 missed typical/middle, typical/late and large/middle (3/6). The native-model CPU measure combines native model and package Observe/Project helper, not package-only; sample residual includes diagnostic sample/validation/fence CPU, not production bookkeeping. These small cohorts are not a 3% confidence interval, whole-plugin or production-bookkeeping timing, or a causal shader-speed claim. The observations JSON holds these quantiles; exact command arrays, plan SHAs, raw/result paths and log hashes are in the adjacent NVIDIA and Mesa result manifests below.
The adjacent [NVIDIA result](/var/tmp/smoke-formed-interior-candidates-v1/true-native-timing-v1/nvidia-result-v1.json) and [Mesa result](/var/tmp/smoke-formed-interior-candidates-v1/true-native-timing-v1/mesa-result-v1.json) manifests record raw/result/log paths, hashes and exit status.

The separate symmetric-helper correction is [b4beb17bfa2f51df52981871d5763d0175645ea8c8bb27fdc2b336dca4da902c](/var/tmp/smoke-symmetric-shader-ab-v1/measurements-v1/parent-null-assessment-v1.json): both programs' uniform sets were ready before warming; B's captured uniforms were uploaded once, while A retained its canonical captured values. Each route was warmed, cleared and fenced before one timed draw, with a strict identical-shader null before candidate. All 192 null/candidate pairs had zero pixel and canonical error. The NVIDIA identical-shader null retains first-timed-route order bias; timings remain exploratory, support no shader-causal claim, and must not be null-subtracted. Parent assessment SHA-256: `4250646e6a70321e04a2ce7cb4eaefb75afab310dd410b8f973273145066a88d`.


**Byte-identical A/A phase attribution (intrusive diagnostic only).** The exact loaded package body `f2eb983f2e4f1b82734d44d752c85a576e3147c65bbcb84b60a29ba14e0ca429` is one leading newline plus raw composite shader `24634`: frozen `Package.cpp` lines 503–507 return helpers + `\n` + body. Prior A/A used the same raw file, but complete A/B compiler-input shader sources differed by that newline; this follow-up requires the same compiler-input fragment SHA-256 for A and B: `fd2d8b2abcfe1150c2d3967e9c4a75674c326055544590a73997ae39dba0a98c`.

The strict guard first failed before Program initialization/timing; failure v1 is retained. Only the new fixture was fixed, with no guard/code weakening or rebuild. CPU `-j2` build and six poison-parser guards passed. Corrected NVIDIA GLES 3.2 cases passed 48 pairs / 96 routes: all pixel/canonical errors zero, all three late-image witnesses nonempty, 149 Owner renders, 148 positive ticks and terminal tick 150 per case; budget and finite-enclosed-clock checks passed. Existing pre-finish/submission/final-finish wall and thread-CPU instrumentation added no GL calls or GPU timer queries.

Representative **same-sample** fence examples (not quantiles):

| Case | First sample / tick | Trailing `glFinish` wall (ms) | Thread CPU (ms) |
|---|---:|---:|---:|
| Large / middle | 74 / 75 | 1.615142 | 1.609237 |
| Typical / early | 21 / 22 | 5.615459 | 1.380501 |

Some long fence tails charge CPU, while the largest example has a large wall-minus-CPU gap; this establishes neither universal busy-waiting nor GPU time, nor an OS/vendor cause. The first pre-drain follows canonical Owner rendering plus route warm/clear; the second follows its own warm/clear after the first route finished. Both pre-drains are outside the timed total; the amount of prior queued work is not inferred, and no causal history effect is claimed. [NVIDIA plan v2](/var/tmp/smoke-fence-phase-null-v1/measurements-v1/nvidia-plan-v2.json) SHA-256 `5175ebd7ac986207f8e3168fbf4f66a7b26723b4919d2eaaaa1a19cbd738af55` and [result v2](/var/tmp/smoke-fence-phase-null-v1/measurements-v1/nvidia-result-v2.json) contain full raw evidence. Parent cross-checked 96 metric groups / 768 raw values, including min/max, p50/p95/p99 and ordinary median ([assessment](/var/tmp/smoke-fence-phase-null-v1/measurements-v1/phase-assessment-parent-v1.json), SHA-256 `fea4bfd831ea5942d4eec5a0a4c8731afd6a64468b2afd542d37ad3d3169760a`); no outliers were dropped.

This is not comparable to the prior cohort and establishes no shader benefit, native/full-frame result, 3% CI, qualification, adoption, live or capture publication, or retirement. Production composite shader `24634`, native/runtime3/VM, and qualification counts (9 of 23) remain unchanged.

**Stock 0.57.2 VM functional controls (not retirement qualification).** A complete private source epoch built with `cmake --build /var/tmp/smoke-stock-epoch-complete-build-v1/build --target hyprimate -j 2`; configure, link and stock symbol checks passed. [Build result](/var/tmp/smoke-stock-epoch-complete-build-v1/result-v1.json) pins plugin SHA-256 `77dc9cc33a6808075ee0babed29ce553883fc4fec377b0acb8ab1bd36a9b3051` and the [source manifest](/var/tmp/smoke-stock-epoch-complete-build-v1/source-manifest-v1.json). The epoch is frozen prep-v3 plus the existing real scope-revocation callback, not current-main publication or scoped-observation safety qualification; all four true-native control files remain byte-identical. The older retained plugin's one-argument shader helper was incompatible with the package's two-argument helper; no shader shim or safety bypass was added.

[Scaled lifecycle result v9](/var/tmp/smoke-stock-vm-safe-v1/result-v9.json) passed on guest VKMS + llvmpipe GLES 3.0, stock Hyprland 0.57.2, with no native/package route mixing. Fractional outputs were 1920×1440 (1024×768 at 0.75 is invalid on stock and rounds to 0.8). Move reached `(128,180)` and Resize reached `320×288`; package Move/Resize durations were explicitly set to 1400 ms rather than inheriting the native control's cleared zero. Observed draw counts:

| Route | Scale | Open | Move | Resize | Close |
|---|---:|---:|---:|---:|---:|
| Native | 0.75 | 23 | 1 | 22 | 26 |
| Package | 0.75 | 15 | 22 | 22 | 25 |
| Native | 1.5 | 33 | 15 | 14 | 15 |
| Package | 1.5 | 31 | 14 | 16 | 15 |

The same run's 1024×768 four-owner controls mapped four distinct addresses/PIDs, retained the exact two surviving owners after partial close, and left no mapped clients after final close. Counts establish selected-route activity and client lifecycle only, not independent fluid/GPU state, rendered cleanup, or scaling cost:

| Route | Four-owner Open | Partial Close | Final Close |
|---|---:|---:|---:|
| Native | 13 | 13 | 15 |
| Package | 11 | 14 | 15 |

The existing stock input-gesture probe built separately at `-j 2` ([result](/var/tmp/smoke-stock-workspace-probe-v1/result-v1.json)); it invokes actual swipe begin/update/end handlers and does not manufacture rendering receipts. All six [native controls](/var/tmp/smoke-stock-vm-safe-v1/evidence-v12/progress.json) and six [fresh package controls](/var/tmp/smoke-stock-vm-safe-v1/result-v14.json) reached forward/reverse/cancel destinations `2/1/1`. Each policy had Rotation capture-setup counts `4/4/1`. With package `during_workspace_switch=false`, isolated-capture draw witnesses were `0/0/0`; with `true`, they were `1/2/1`, including cancellation. Every package case retained the zero-native-route/fallback checks. A mixed existing-native-to-package cohort failed that check (one remaining native draw); fresh package-selected fixtures resolved the cohort contamination without weakening the assertion. Startup failures and failed cases remain retained.

These are synthetic guest functional/admitted-route controls, not phase-locked image comparisons, capture-local source identity or tick independence, rendered retirement, privacy/protection/lock/export qualification, NVIDIA live evidence, native-relative timings, or the paired 3% CI. QEMU children were pidfd-stopped/reaped; no host DRM/input/sockets/network were exposed. Runtime inputs were hash-checked before and after successful runs. **Qualification remains 9/23; Native Smoke is not retired.**

**RTX 5070 Ti and refreshed GLES-core component evidence.** The separately authorized GPU is PCI `0000:0b:00.0`, render node `renderD128`, NVIDIA GLES 3.2 driver 620.73.04. The fixture admits that exact GPU/model and rejects the older 5060 target before initialization; no native shader, solver, package default or safety gate was changed. All seven GLES core translation units were rebuilt with the current `GlesInstanceStorage.cpp` / `GlesRuntimePrivate.hpp` pair imported read-only into the frozen qualification source. This is not publication of the latest complete host integration. The [source manifest](/var/tmp/smoke-5070-current-core-v1/source.manifest.json), [build result](/var/tmp/smoke-5070-current-core-v1/build-result-v1.json) and [manifest-metadata rebuild](/var/tmp/smoke-5070-current-core-v1/metadata-build-result-v2.json) preserve provenance; the native reference files remain byte-identical. Both builds used parent-only `ninja -C /var/tmp/smoke-5070-current-core-v1 -j 2` (metadata rebuild adds `-f build-v2.ninja`), inside the recorded PID namespace/read-only-source wrapper.

The [5070 run result](/var/tmp/smoke-5070-current-core-v1/runs-result-v1.json) and [Mesa run result](/var/tmp/smoke-5070-current-core-v1/mesa-runs-result-v1.json) passed all requested component cases. Each backend compared 1,386 seeded frames across scales 1, 0.75 and 1.5, including Open, Move, retained Resize, Bottom Close and missed/replayed frames. Values below are full-frame RGBA8-channel differences in 0–255 units: mean and p99.9 are the **worst per-frame** reported values, not pooled percentiles.

| Backend | Scale | Frames | Max | Worst frame mean | Worst frame p99.9 | Max fraction >2/255 | Max fraction >8/255 |
|---|---:|---:|---:|---:|---:|---:|---:|
| RTX 5070 Ti | 1 | 462 | 1 | 0.000015 | 0 | 0.000000 | 0.000000 |
| RTX 5070 Ti | 0.75 | 462 | 1 | 0.000041 | 0 | 0.000000 | 0.000000 |
| RTX 5070 Ti | 1.5 | 462 | 1 | 0.000013 | 0 | 0.000000 | 0.000000 |
| Mesa ES 3.0 | 1 | 462 | 1 | 0.000537 | 1 | 0.000000 | 0.000000 |
| Mesa ES 3.0 | 0.75 | 462 | 1 | 0.000518 | 1 | 0.000000 | 0.000000 |
| Mesa ES 3.0 | 1.5 | 462 | 1 | 0.000583 | 1 | 0.000000 | 0.000000 |

Offscreen independent-owner/control comparisons also passed at 2, 4 and 8 instances on each backend. Five private workspace material/runtime comparisons passed per backend, including a pending newer frame and committed replay; max error was 1/255 and fractions over 2/255 and 8/255 were zero. Only `workspace-next` and `workspace-staged` contained native pixels; first/repeat/retry were exactly empty controls, not nonempty visual witnesses. Raw RGBA8 files and RGB preview contact sheets are linked in the [5070 observations](/var/tmp/smoke-5070-current-core-v1/observations-v2.json) and [Mesa observations](/var/tmp/smoke-5070-current-core-v1/mesa-observations-v1.json). These do not establish live workspace eligibility/source identity, live multiwindow cleanup or concurrent cost scaling.

Paired same-process full material-step plus composite timings below are **native / package**, milliseconds, with `glFinish`. The typical output is 440×300 (client 160×120); large is 1280×720 (client 640×360). Each early/middle/late state has N=8, so nearest-rank p95 and p99 are both the sample maximum. Raw records also report calling-thread submission CPU p50/p95/p99 separately; neither fenced wall nor wall-minus-CPU is pure GPU time.

| Backend | Output / Open state | Completion p50 | Completion p95 | Completion p99 |
|---|---|---:|---:|---:|
| RTX 5070 Ti | typical / early | 0.225702 / 0.257671 | 0.258231 / 0.349098 | 0.258231 / 0.349098 |
| RTX 5070 Ti | typical / middle | 0.218852 / 0.241331 | 0.293900 / 0.329159 | 0.293900 / 0.329159 |
| RTX 5070 Ti | typical / late | 0.234482 / 0.254001 | 0.275820 / 0.357738 | 0.275820 / 0.357738 |
| RTX 5070 Ti | large / early | 0.346459 / 0.358967 | 0.562321 / 0.486613 | 0.562321 / 0.486613 |
| RTX 5070 Ti | large / middle | 0.258211 / 0.282870 | 0.335918 / 0.378518 | 0.335918 / 0.378518 |
| RTX 5070 Ti | large / late | 0.249791 / 0.281970 | 0.352638 / 0.447435 | 0.352638 / 0.447435 |
| Mesa ES 3.0 | typical / early | 23.972352 / 20.123385 | 36.504719 / 61.872752 | 36.504719 / 61.872752 |
| Mesa ES 3.0 | typical / middle | 26.171785 / 29.952694 | 57.708395 / 54.300124 | 57.708395 / 54.300124 |
| Mesa ES 3.0 | typical / late | 23.886394 / 22.536941 | 56.677811 / 56.842145 | 56.677811 / 56.842145 |
| Mesa ES 3.0 | large / early | 19.985159 / 24.694306 | 112.250529 / 124.933061 | 112.250529 / 124.933061 |
| Mesa ES 3.0 | large / middle | 41.874612 / 38.691052 | 65.670250 / 67.101211 | 65.670250 / 67.101211 |
| Mesa ES 3.0 | large / late | 33.538261 / 29.919475 | 50.850732 / 49.897424 | 50.850732 / 49.897424 |

These are successful measurement runs, **not performance-target passes**: p50 ≤ native +0.10 ms passed 6/6 on the 5070 and 4/6 on Mesa; p95 ≤ native passed only 1/6 and 2/6 respectively. No 3% confidence interval is established by this N=8 diagnostic. Cold plugin setup, isolated WASM/upload cost, live capture/completion, missed-refresh, presentation and peak memory remain open. The separate four-variant 5070→VKMS bootstrap initialized NVIDIA GLES 3.2 but failed the VKMS secondary EGL/blit renderer; reversing device order aborted on a zero-sized framebuffer. This does not experimentally confirm the older LINEAR-buffer explanation. VKMS was left loaded because the existing desktop compositor holds it; no desktop process was stopped or module force-unloaded. **Retirement qualification remains 9/23; native Smoke and defaults remain unchanged.**

**Stock 5070 headless compositor controls.** VKMS is not needed to create a private NVIDIA-rendered scene: stock Hyprland 0.57.2 initialized the 5070 GLES 3.2 renderer with only the 5070 DRM nodes exposed, and `output create headless smoke-5070-test` created a real 1920×1080 headless output ([bootstrap](/var/tmp/smoke-5070-headless-bootstrap-v1/result-v1.json)). This supplies no kernel page-flip clock. The following controls used the separately pinned complete plugin `77dc9cc33a6808075ee0babed29ce553883fc4fec377b0acb8ab1bd36a9b3051`, not the refreshed-core offscreen binaries or latest complete host integration.

The [headless lifecycle result](/var/tmp/smoke-5070-headless-controls-v1/result-v1.json) passed Open/Move/Resize/Close at 0.75 and 1.5 on both native and package routes, with zero route mixing. Move reached `(128,180)`; Resize reached `320×288`. Four-owner controls preserved the two original survivors after partial close and left no mapped clients after final close. Draw counts are route/lifecycle witnesses, **not pixel or performance comparisons**:

| Route | Scale | Open | Move | Resize | Close |
|---|---:|---:|---:|---:|---:|
| native | 0.75 | 149 | 89 | 91 | 131 |
| package | 0.75 | 149 | 90 | 89 | 132 |
| native | 1.5 | 149 | 90 | 90 | 131 |
| package | 1.5 | 149 | 91 | 92 | 131 |

Two fresh [workspace cohorts](/var/tmp/smoke-5070-headless-controls-v1/workspace-result-v1.json) also passed all 12 native/package × policy × forward/reverse/cancel controls. Each policy reached workspace destinations `2/1/1` with Rotation setup counts `4/4/1`. Package isolated-capture witnesses were `0/0/0` with suppression and `1/1/1` when enabled, including cancellation; all native-fallback/other-route checks remained enforced. These are actual stock gesture, geometry and admitted-route controls, not request-timed screenshots posing as phase-locked parity, native-relative costs, source/lock/export qualification, or hardware presentation. All test namespaces/children stopped and were reaped; the desktop GPU and host input/IPC were hidden. **No retirement gate or default is relaxed by these controls.**

Still required on current source, on both backends: publish and verify the
runtime integration on stock Hyprland 0.57.2; phase-locked **live**
workspace forward/reverse/cancel and fractional Open/Move/Resize/Close
comparisons; native-relative single/concurrent costs and independent-owner
cleanup; cold setup, CPU/upload and serialized completion/capture costs;
presentation cadence, missed-refresh and peak memory; and the predeclared
paired 3% confidence interval. Also report native-relative draw p50/p95/p99
for typical and large outputs: p95 must not exceed native, and p50 must fit
native plus 0.10 ms. Reverify affected evidence when integration changes.
No gate is relaxed by the diagnostics. **Native Smoke is not retired.**

**User decision (2026-12-04):** NVIDIA GLES timing is accepted as sufficient
for Smoke; the user directed that remaining effort go to Mesa. This records
acceptance of the RTX 5070 Ti timing result (p95 passed 1/6 cases), as with
Swarm's accepted exceptions. It waives no other gate and does not change the
strict p95 criterion, which Mesa also still misses (2/6). Mesa timing, live
phase-locked visuals, hardware presentation, concurrent cost, missed-refresh
and peak-memory gates remain open. Native Smoke is not retired.

**Proper Mesa remeasure (2026-12-08):** a private variant of the
split diagnostic measured every positive tick from sample 10,
binned by progress thirds over 3 passes (fresh model, fields and
instances per pass; 417 paired samples per case, AB/BA order,
per-tick pixel parity retained) on Mesa llvmpipe GLES 3.0. Host
loadavg was 6.5-10.2 during the runs, so absolute times are
inflated; paired ratios and the native A/A control (split-field
vs full-field) are the evidence. Interpolated p95 package/native
passes 4/6 bins (large 3/3, typical late); typical early/middle
exceed on point estimate (+5.88/+0.73 ms) but every bin's paired
bootstrap CI (10,000 reps) for the p95 difference includes 0, and
A/A p95 ratios (0.89-0.99) deviate comparably. Paired median
ratios are 0.88-1.03 (typical early/middle 1.034). No bin shows a
statistically distinguishable p95 exceedance; the strict
criterion text is unchanged and this does not retire native
Smoke. Evidence: `/var/tmp/smoke-mesa-p95-v3/report.md` and
`analysis.json`.

**User decision (2026-12-08):** the Mesa llvmpipe p95 criterion for
Smoke is waived, as NVIDIA timing was accepted on 2026-12-04.
Basis: the proper remeasure above (417 paired samples per case)
shows no bin with a statistically distinguishable p95 exceedance
over native, with native A/A p95 variation of comparable
magnitude; the remaining gap is llvmpipe driver/threading
overhead, not package solver cost. This waives only the recorded
Mesa-llvmpipe p95 draw criterion. Live phase-locked visuals,
hardware presentation, concurrent cost, missed-refresh and
peak-memory gates remain open, and Native Smoke is not retired
by this decision alone. Prompt #15 is closed by this waiver.

**Concurrent cost, missed refresh and peak memory (measured diagnostic,
2026-12-09).** The measurements left open above were derived from the
historical RTX 5060 Ti eight-pair cohort
(`/var/tmp/smoke-remaining-gates-20261203/paired-5060-private-v1/`; plugin
`hyprimate-capture-v3.so`, capture22 package, `renderD129`, `--pairs 8
--phase all --concurrency 1 2 4 8 --output-timing`), re-aggregated from the
raw per-pair results in `/var/tmp/smoke-concurrent-missed-memory-v1/`. Values
are medians of the eight per-profile quantiles, native -> package; ratios
are descriptive only and no 3% gate verdict is claimed. Concurrent owners
are 280x220 moved in 10 batched 30x20 steps. Frame submission CPU p50 at
1/2/4/8 owners was 0.257 -> 0.277 ms (1.077x), 0.470 -> 0.522 ms (1.111x),
0.876 -> 1.033 ms (1.180x) and 1.892 -> 2.150 ms (1.136x), with p95 ratios
1.066x/1.056x/1.061x/1.113x. GPU query-sum p50 was 0.175 -> 0.194 ms
(1.107x), 0.387 -> 0.509 ms (1.316x), 1.047 -> 1.141 ms (1.090x) and
2.209 -> 2.365 ms (1.071x); p95 query-sum ratios were
1.070x/1.045x/1.094x/1.109x. Same-route frame CPU p50 scaling from
1 owner was 1.83/3.41/7.36x (native) and 1.89/3.73/7.77x (package) at
2/4/8 owners; per-owner draw scopes are not divided by owner count.
Timestamped presentation intervals had **0 samples on both routes**
(8,914 untimestamped presentation events per route), so the estimated
missed-refresh count is unavailable rather than zero. Late draw intervals
(over 1.5 refresh periods at 60 Hz) totalled 5/8,906 native and 4/8,906
package across all workloads: native open 1 and concurrent-8 4; package
concurrent-1 1 and concurrent-8 3; all other workloads 0 on both routes.
Peak sampled RSS (compositor-wide, 250 ms sampling) medians at 1/2/4/8
owners were 315.6 -> 316.9, 316.1 -> 317.2, 316.8 -> 318.1 and
317.8 -> 319.2 MiB (ratios 1.004x/1.003x/1.004x/1.004x, +1.1 to +1.4 MiB on
a ~317 MiB compositor): correlation, not style-owned heap. The tracked
known CPU resource peak was 1,032 B native versus 3,464 B package in every
workload; the known GPU peak was 0 on both routes, meaning unmeasured, not
zero VRAM. Physical presentation missed-refresh counts, style-owned peak
heap and physical VRAM residency remain unmeasured, and this historical
capture-candidate cohort is not current-source evidence. Native Smoke is
not retired.

**Prompt closure:** #16 was closed in-session (2026-12-09) on this historical-cohort diagnostic basis; physical presentation, style-owned heap and VRAM residency remain unmeasured retirement sub-gates.

**Live phase-locked visuals and hardware presentation (measured
diagnostic, 2026-12-09).** Live Open/Close visuals were recorded with
wf-recorder screencopy around a static 440x300 fixture window under stock
Hyprland 0.57.2 nested on the RTX 2070 SUPER (`renderD130`), using the
frozen capture-v3/capture22 pair; this updates the live-visual part of
the open gates above without qualifying current source. Profiler drawn
frames were 149/149 (Open) and 131/132 (Close), native/package, with 0
late draws. Alignment was derived by offset search: the minimum is
sharp at package = native + 3 recording frames, window onset is at the
same aligned index in both routes, and off-by-one controls are 3-5x
worse. Aligned full-frame mean abs differences were 0.041/255 (Open,
median 0.025, worst frame 0.135) and 0.117/255 (Close, median 0.093,
worst 0.296); settled frames are pixel-identical. Move/Resize live
phase-lock was not re-measured. No NVIDIA hardware presentation clock
was obtained: nested and headless routes yield 0 timestamped samples,
the 5070 Ti and 5060 Ti have no connected outputs, the 2070's outputs
are owned by the desktop compositor, and host VKMS attempts failed on
EGL device matching or DRM-master permission (the Mesa VM-guest VKMS
route does timestamp, software only). Evidence:
`/var/tmp/smoke-live-phase-locked-v1/report.md`. Native Smoke is
not retired.

**Prompt closure:** #17 was closed in-session (2026-12-09) for live Open/Close visuals plus presentation-clock blocker documentation; Move/Resize live phase-lock, the hardware presentation clock and current-source qualification remain retirement sub-gates.

**Current-source live phase-locked visuals (2026-12-09, measured
diagnostic).** The frozen-pair record above is historical and is not
current-source qualification. A current-source rerun recorded all four
phases per route in one lifecycle (Open at 96,96 440x300, dispatch-sweep
Move to 100,190, Resize to 690x385, then Close from the resized geometry)
under stock Hyprland 0.57.2 nested on the RTX 2070 SUPER
(`/dev/dri/renderD130`, PCI 0000:04:00.0, NVIDIA GLES 3.2), with the
current plugin (SHA-256 `646cd0f7...`, commit `3e82237`) and a freshly
built ordinary 22-iteration package (`effect.json` SHA-256
`300cc863...`), using wf-recorder screencopy and the prompt-17
offset-search alignment. Profiler drawn frames, native/package, were
Open 149/149, Move 260/260, Resize 320/273 and Close 131/132 (the native
Close profile also held 19 leftover shared Resize draws), with 0 late
draws on every phase and route and 0 timestamped presentation samples
(nested backend, as before). Aligned full-frame mean abs differences
(/255, mean-of-means / median frame / worst frame) and best offsets
(package = native + delta recording frames, anchors at the same effect
onset in both routes) were: Open 0.118/0.118/0.280 (delta -1; off-by-one
0.277/0.152), Move 0.304/0.037/3.022 (delta +1), Resize 0.368/0.137/1.930
(delta 0, 273 frames compared) and Close 0.888/0.763/2.537 (delta +4;
off-by-one only 1.003/1.183, so Close alignment is weakly sharp).
Settled last frames are pixel-identical (max 0) in all four phases.
Divergence is concentrated early: Move and Resize first-third means are
0.848/0.892 (worst frames 3.02/1.93, in the window region during initial
translation/resize) and fall to 0.059-0.175 and then 0.012-0.036 in later
thirds as reform completes; Close grows mid-dispersal (first/middle/
last thirds 1.783/0.875/0.026). Close here starts from the resized
690x385 geometry, unlike the frozen pair's 440x300 close, so its
magnitude is not directly comparable with the frozen 0.117 record.
These are current-source measurements, not a parity pass: early
Move/Resize and mid-Close divergence on current builds remains open.
Mesa GLES 3.0 live phase-lock is **blocked**: the nested es30 route
aborts Hyprland in the renderer constructor before the plugin loads
(Mesa-only EGL vendor environment against the nested NVIDIA dmabuf
parent), and the host vkms DRM route fails aquamarine renderer/device
matching for the vkms faux device among three renderD candidates with
atomic commits permission-denied under the desktop's DRM ownership.
Evidence: `/var/tmp/smoke-live-current-v1/report.md`,
`analysis-final.json` and `evidence-nvidia/` (Mesa attempts in
`evidence-mesa/` and `evidence-mesa-vkms/`). The accepted NVIDIA timing
(2026-12-04) and Mesa-llvmpipe p95 waiver (2026-12-08) are unchanged
and were not re-litigated. Native Smoke is not retired.

**Move/Resize/Close divergence diagnosis and subnormal-tail fix (2026-12-09).**
Follow-up investigation on the same RTX 2070 SUPER route traced the v1
divergences to three distinct causes: (1) a real shared-model bug in
`src/window/smoke/Smoke.cpp` where fractional `SUBSTEP_SECONDS`
(`1/240s`) accumulator remainders on 60 Hz intervals left `m_pending`
and `m_resize_pending` stuck at an IEEE 754 subnormal fixed point
(`~1e-322`), keeping `Smoke::active()` true indefinitely on native
Resize (320 draws plus 19 leftover draws during Close pre-roll) and
causing native Close to interrupt the stuck Resize (inheriting
`m_frame.time` and the pre-resize grid, which drove v1's 0.888/2.537
Close diff); (2) multi-step `hyprctl eval` IPC jitter in the 10-step
v1 sweep, shifting individual steps by 1 frame between routes; and
(3) a 1-microsecond boundary discontinuity at `4 * SUBSTEP_SECONDS`
(`16.666ms` vs `16.667ms`) when `windowsMove=false` teleports a window
past `MAX_SPEED * 1/60s` (`50px`) in one frame, which affects both
native and package symmetrically. Clearing sub-nanopixel (`< 1e-9`)
`m_pending`/`m_resize_pending` tails in `Smoke.cpp` (with regression
test `pending_motion_settles_with_fractional_substep_remainder` in
`SmokeTests.cpp`) and rebuilding both the plugin (SHA-256 `985c8515...`)
and ordinary WASM package (`simulation.wasm` SHA-256 `08ff97ae...`)
eliminated the stuck Resize and Close contamination: with single-dispatch
`windowsMove=false` (v2/v3), Resize settled cleanly on both routes
(250/251 draws in v2, mean 0.155, median 0.073, worst 0.747), Close had
0 leftover shared draws (131/132 draws; v2 mean 0.106/worst 0.569; v3
mean 0.026/median 0.017/worst 0.336), and Open held 0.040-0.042 mean
(worst 0.125-0.127). With stock `windowsMove` enabled (`speed=5`,
`bezier="default"`, v4, clean unload receipt), drawn frames matched
within 1 frame across all four phases — Open 149/149 (mean 0.072, worst
0.203), Move 255/254 (mean 0.190, median 0.043, worst 3.477 at frame 0;
middle/last thirds 0.050/0.015), Resize 266/267 (mean 0.401, median
0.171, worst 3.209 at frame 1; middle/last thirds 0.198/0.035) and Close
132/132 (mean 0.343, median 0.286, worst 1.104) — with pixel-identical
settled frames (max 0) in all four phases; the early v4 Move/Resize
peaks coincided with 1 late draw interval on package during initial
bezier frames. Evidence: `/var/tmp/smoke-live-current-v{2,3,4}/evidence-nvidia/`
and `/tmp/smoke-v{2,3,4}-analysis/`. Mesa GLES 3.0 live phase-lock and
the hardware presentation clock remain blocked; accepted NVIDIA timing
and Mesa-llvmpipe p95 waiver are unchanged; native Smoke is not retired.

**Smoke physical-measurement retirement ledger (attempted 2026-12-09).**
Per item: **measured** or **unavailable** with reason. Nothing below is zero;
every unavailable cell is unmeasured. No headless/nested timing or RSS was
substituted for presentation; RSS is only a labeled cross-check for heap.

| Item | Outcome | Reason / what was tried |
| --- | --- | --- |
| Hardware presentation intervals, native vs package | **Measured** (RTX 5070 Ti DRM) | See the hardware presentation table below. Unblocked without reboot by forcing `card2-HDMI-A-2` (`0000:0c:00.0`, RTX 5070 Ti) `status=on` with the 256-byte EDID from `card3-HDMI-A-3` via debugfs `edid_override`, then running stock Hyprland 0.57.2 directly on `/dev/dri/card2` (`HYPRIMATE_EVIDENCE_BACKEND=drm-hardware`, 1280×960@60 Hz). All 8 interleaved pairs across Open, Move, Resize and Close recorded 0 untimestamped presentation events (17,600+ hardware-timestamped intervals total), and all 12 `presentation_intervals` p50/p95/p99 paired comparisons passed within the 3% margin (CI upper bound ≤ 1.0034). |
| Missed-refresh counts, native vs package | **Measured** (RTX 5070 Ti DRM) | Derived from the hardware page-flip timestamps below. Open, Resize and Close recorded **0 late / 0 missed refreshes** on both native and package across all 8 pairs. The initial Move run (under host swap pressure, zram 100% full + 4.2 GiB on disk swap) recorded 1 late / 3 missed (native), 2 late / 5 missed (package) and 3 late / 6 missed (`control_a`); after freeing 13 GiB RAM and idling the 5070 Ti, an 8-pair Move rerun recorded **0 late / 0 missed refreshes** across all four groups (`control_a`, `control_b`, `native`, `package`; worst package interval 16.854 ms). |
| Style-owned heap peak | **Measured, malloc-scoped** (diagnostic) | See the footprint table below. glibc `mallinfo2` (arena + mmap in-use, process-wide) bracketed around each route's own calls. Wasmtime/guest linear memory is mmap'd outside malloc and is **not** included, so the package figure is a lower bound for total CPU-side ownership; VmRSS was read as a cross-check only and is page-granular. |
| Physical VRAM residency | **Measured, device-scoped** (diagnostic) | See the footprint table below. RTX 2070 SUPER, GLES 3.2. `GL_NVX_gpu_memory_info` is not exposed on the NVIDIA GLES context and per-process NVML lists are empty inside the sandbox, so the counter is NVML device-wide free memory, bracketed around each route's own calls with `glFinish`. An 80-sample idle control (no route work between samples) drifted by exactly 0 KiB. |

**Smoke footprint measurement (2026-12-09, RTX 2070 SUPER, driver 620.73.04,
GLES 3.2, quiet machine).** New opt-in probe
[`SmokeFootprint.hpp`](../src/window/smoke/tests/SmokeFootprint.hpp), enabled
only by `HYPRIMATE_SMOKE_FOOTPRINT=/abs/out.json` and `SMOKE_FOOTPRINT_PCI`,
wired into the same-context `smoke-visual-qualification` fixture (native
`CSmokeMaterial`/`CSmokeField` versus a freshly built ordinary 22-iteration
package, WASI SDK 25, Wasmtime 51; private build tree, not the shared one).
Each route's `initialize`/`simulate+draw`/`render_window`/`release` call is
bracketed; a route's attributed residency is the running sum of its own
bracket deltas, so read-back, output targets and the other route are
excluded. Peaks are the maximum of that running sum (sampled at call
boundaries; sub-call transients are not captured). Three consecutive runs
reproduced every VRAM figure exactly; heap peaks agreed within ~1 KiB.
Raw records (git-ignored, local): `.benchmarks/smoke-footprint-2026-12-09/run{1,2,3}.json`.

| Quantity | Package | Native |
| --- | ---: | ---: |
| Peak VRAM attributed to the route, per case (the 9 cases after the first of 10) | 5,440 KiB (5.31 MiB) | 5,440 KiB in the 6 cases where native retained nothing; 6,784 KiB (Resize 440x300) and 7,488 KiB (Move and Resize 1280x720) where it did |
| First case (Open 440x300), includes one-time setup | 5,632 KiB | 7,424 KiB (native material scratch, 1,984 KiB, persists) |
| Net VRAM still held after the route's release bracket | 0 KiB in 9 of 10 cases; 192 KiB in the first case | 0 KiB in 6 of 10; 1,344 KiB (Resize 440x300), 2,048 KiB (Move and Resize 1280x720) and 1,984 KiB (first case) retained, not growing |
| Peak malloc-visible heap above case start | 166-200 KiB per case (357 KiB first case) | 65-67 KiB per case (193 KiB first case) |
| Malloc net after release | +7.6 to +38 KiB per case (+198 KiB first case) | -12 to -3.7 KiB per case (+117 KiB first case) |
| RSS cross-check (page-granular) | up to 3.0 MiB in the first case and 4.0 MiB in Open-inset 1280x720 | at most 80 KiB |

The device counter has coarse driver allocation granularity (all figures
are multiples of 64 KiB) and is device-wide, so a concurrent allocation by
another process inside a bracket would be misattributed; the zero idle drift
and run-to-run identity indicate none occurred. These are style-scoped,
offscreen, single-owner diagnostics: they exclude compositor-owned textures,
the shared window source texture and Wasmtime/JIT memory, cover one owner
at a time (not concurrent), and are not a 3% gate verdict. The fixture's
`988/6` frame and terminal expectations no longer hold on current source
(this run saw 926 frames and 8 terminals because Resize now settles inside
32 samples after the subnormal-tail fix); visuals still passed per case, and
the probe relaxes only the "terminated before sampling window" guard when it
is enabled, so the fixture's final exit status is 1 in probe runs and the
counts need re-baselining before it is used as a gate again.

**Smoke hardware presentation measurement (2026-12-09, RTX 5070 Ti DRM,
driver 620.73.04, GLES 3.2).** Unblocked without reboot by writing the
256-byte EDID from `card3-HDMI-A-3` to `card2` (`0000:0c:00.0`)
`HDMI-A-2/edid_override` and setting `/sys/class/drm/card2-HDMI-A-2/status`
to `on`, then running `tests/nested/smoke_package_bench.py --pairs 8 --phase all`
with `HYPRIMATE_EVIDENCE_BACKEND=drm-hardware`,
`HYPRIMATE_DRM_CARD=/dev/dri/card2`, `HYPRIMATE_DRM_OUTPUT=HDMI-A-2` and
`--render-node /dev/dri/renderD129` (1280×960@60.00 Hz, stock Hyprland 0.57.2,
current-source `hyprimate.so` SHA-256 `8856c813...` built from `34c7801`,
ordinary 22-iteration package built with WASI SDK 25 / Wasmtime 51). Every
pair recorded `untimestamped_presentation_events = 0` on all four groups
(`control_a`, `control_b`, `native`, `package`). Values below are medians of
the 8 per-pair quantiles (`ms`), total sample counts, worst single interval,
and total late / estimated missed-refresh counts across all 8 pairs; paired
verdicts are from `summary.json` (≥ 99.2% CI, 3% margin, all native controls
passing). Raw records (git-ignored, local):
`.benchmarks/smoke-card2-presentation-2026-12-09/`.

| Phase | Route | Samples (untimestamped) | Pres. p50 / p95 / p99 (ms) | Worst max (ms) | Late / est. missed refreshes (8 pairs) | Paired `pkg/nat` CI high (p50 / p95 / p99) |
| --- | --- | ---: | --- | ---: | ---: | --- |
| Open | native | 1,122 (0) | 16.667 / 16.707 / 16.735 | 16.872 | 0 / 0 | 1.0000 / 1.0027 / 1.0032 (all `within`) |
| Open | package | 1,121 (0) | 16.666 / 16.715 / 16.735 | 16.991 | 0 / 0 | |
| Move | native | 1,115 (0) | 16.667 / 16.724 / 16.740 | 64.781 | 1 / 3 | 1.0002 / 1.0011 / 1.0013 (all `within`) |
| Move | package | 1,096 (0) | 16.667 / 16.724 / 16.736 | 71.309 | 2 / 5 | |
| Resize | native | 1,117 (0) | 16.667 / 16.729 / 16.738 | 18.256 | 0 / 0 | 1.0001 / 1.0007 / 1.0005 (all `within`) |
| Resize | package | 1,120 (0) | 16.666 / 16.729 / 16.739 | 16.759 | 0 / 0 | |
| Close | native | 1,041 (0) | 16.667 / 16.706 / 16.734 | 17.205 | 0 / 0 | 1.0001 / 1.0034 / 1.0006 (all `within`) |
| Close | package | 1,048 (0) | 16.666 / 16.689 / 16.736 | 16.755 | 0 / 0 | |

In the initial 4-phase run, Move's occasional ~65–71 ms stalls (and 19–79 ms
single-frame `cpu.update` spikes on the first native Move after a package run)
coincided with host swap pressure (31.3/31.3 GiB zram full, 4.2 GiB on
`/swapfile`, private Hyprland RSS dropping from ~308 MiB to 111–160 MiB
between phases) and occurred symmetrically on native `control_a` (3 late / 6
missed, max 65.794 ms). After freeing 13 GiB RAM and idling the RTX 5070 Ti
(`13 / 16,303 MiB` VRAM used), an 8-pair Move rerun on the same binary,
package and `card2-HDMI-A-2` output (`.benchmarks/smoke-card2-move-clean-2026-12-09/`)
recorded **0 late / 0 missed refreshes** across all 32 runs (4,474
hardware-timestamped intervals, 0 untimestamped): native 1,118 intervals
(`16.667 / 16.687 / 16.735 ms`, worst `18.060 ms`, `cpu.update` max
`0.028 ms`) vs package 1,119 intervals (`16.666 / 16.725 / 16.742 ms`, worst
`16.854 ms`, `cpu.update` max `0.067 ms`), with `control_a` (`17.004 ms` max)
and `control_b` (`16.768 ms` max) also at 0/0, and all three paired
`presentation_intervals` comparisons `within` 3% (CI highs
`1.0002 / 1.0032 / 1.0034`). Scope caveats: this uses the RTX 5070 Ti's
hardware DRM display-head flip clock on a forced-on connector (no physical
display cable attached) and covers single-owner workloads only;
concurrent-owner hardware presentation and Mesa GLES 3.0 live phase-lock
remain separate. Native Smoke is not retired.

## Portable compute in the pre-paint window profile

Window Project may now stage parameters that a portable kernel consumes
in the ordered GPU Update tail. The kernel reads and writes declared
persistent fields; final GLSL passes sample the fields directly. Only
a matching authorized owner draw can promote a stage. Replay and
duplicate owner receipts render the committed field without advancing
its kernel, submitting a host upload, or publishing a new pose. The
Update gate also supports a kernel-only tail.

The raw lifecycle test passed on NVIDIA GLES 3.2 with native compute and
Mesa llvmpipe with **actual GLES 3.0** and SLIBS. It checked three
iterations of `uvec2` feedback, gated zero/hold steps, staged-versus-
committed replay, duplicate and stale receipts, independent fields,
untouched caller GL bindings, and refusal during an active feedback
query. An injected native dispatch error left the private presentation
target untouched and retired the instance without a replayable receipt.
The ordinary GLES test also verified that a legacy private computation
can still draw into a framebuffer with an unused source at a disabled
color attachment.

The ordinary [Aperture package](../examples/shaders/wasm-window-compute/)
uses WASM for placement and parameters, a 64×64 persistent typed field
for the reveal edge, and GLSL for presentation. On an isolated RTX 5070
Ti Hyprland session it dispatched 90 native kernels or 90 forced SLIBS
kernels on the same GLES 3.2 context. Neither route recorded a field
upload, copy, or readback. The first sampled frame revealed the left
patch while leaving the right backdrop unchanged; both patches were
fully revealed at the endpoint, and the final erase matched the backdrop
exactly. [Native frames and receipts](/var/tmp/hyprimate-aperture.BoGQ3n/native/)
and [SLIBS frames and receipts](/var/tmp/hyprimate-aperture.BoGQ3n/slibs/)
are available. The forced Mesa nested session failed EGL display
initialization on this machine, before plugin load; actual GLES 3.0
qualification for this slice is the raw context, not that nested lane.

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-window-compute/build.sh /tmp/aperture
/usr/bin/python tests/nested/window_compute_aperture.py --plugin build/hyprimate.so \
  --manifest /tmp/aperture/effect.json --render-node /dev/dri/renderD128 \
  --out /tmp/aperture-native --backend native
```

### Private Render intermediates

The pre-paint profile can now render into declared transient color
attachments before its first `output` pass. This reuses the ordinary
pass validator and existing depth storage/budgets. First writes clear,
shared private depth is explicit, and Render cannot change a persistent
texture, field, or ping-pong side. The final presentation target cannot
borrow depth.

The same tests passed on native GLES and actual GLES 3.0. A near
Project-driven mesh occluded a later farther mesh that loaded named
depth; a later pose changed coverage. A fullscreen consumer made
uncleared old pixels observable, and replay recovered the committed
mesh/material instead of the staged pose. Invalid order, an uncleared
first write, and a ping-pong intermediate were rejected.

An ordinary [Aperture variant](/var/tmp/hyprimate-transient-render.MFENN7/package/effect.json)
draws the typed field into an intermediate coverage texture, then
uses it to modulate the window raster. Isolated compositor runs
displayed the reveal with [native compute](/var/tmp/hyprimate-transient-render.MFENN7/native/)
and [forced SLIBS](/var/tmp/hyprimate-transient-render.MFENN7/slibs/),
with no host field transfers or backdrop residue at retirement.

## Full-workload benchmark table: cold setup, warm submission, GPU completion, capture, presentation cadence

This is the [Brief H Scope 3 inventory](migration/runtime-hardening-wasm-workload.md#3-performance-verification-across-complete-workloads), not a retirement verdict. Each row selects one representative workload and labels replay, build and software-route limitations. Reported p50/p95 are medians of per-arm quantiles unless the source reports pooled samples. Values are **native → package** in milliseconds, p50 / p95 unless labeled otherwise. “Unavailable” means no attributable, comparable measurement, not zero. Draw and callback intervals are not display timestamps. A terminal `glFinish` is completion **wait**, not isolated GPU execution time; timer queries report GPU work in their named scope, not time to scanout.

| Effect and workload | Cold setup | Warm CPU submission | GPU completion or query | Capture cost | Presentation cadence |
|---|---|---|---|---|---|
| Cloth · worker Open [C] | Package executor only (see below) | Unavailable: no matched live submission timing; the older 57×57 solver-only experiment was 4.222 → 5.59 p50, 4.707 → 7.12 p99 | Unavailable: replays compare output, not paired GPU timing | Unavailable: handoff recordings do not time capture work | Unavailable: no matched timestamped run |
| Paper · 5 s Close, late slices [P] | Package Open executor only; no matched Close startup | Unavailable for submission; worker-only slice mean 2.6 → 3.7, p95 ≈5.4 → 7.6, same doubled-step comparison | Unavailable: CPU-only comparator | Unavailable: live Close witnesses do not isolate capture time | Unavailable: worker publication and recorder PTS are not presentation; Close p95 waiver unchanged |
| Swarm · Open, 250 agents [S] | Package executor only | Unavailable for matched submission; isolated package Project CPU 0.033 / 0.070 (no native equivalent) | Isolated render-path wall through completion 0.201 / 0.446 → 0.201 / 0.532; not GPU-only | Unavailable: probe excludes source capture | Unavailable: isolated timed pass has no presentation |
| Bubble · straight wake, scale 1 [B] | Package executor only | Unavailable: wake parity does not separate CPU submission or time the whole body + wake | Unavailable for the full effect; isolated synchronized wake has a reported paired range but no retained absolute for this case [B] | Unavailable: source-free wake does not exercise owner capture | Unavailable: live wake receipts establish attribution, not matched timestamped cadence |
| Smoke · Open [SM] | First fresh-compositor draw receipt (median, 8 pairs): 38.692 → 49.702; includes launch and IPC, not isolated setup. Package executor below | Attributed live window submission CPU 0.246 / 0.373 → 0.278 / 0.462 | Per-frame query sum 0.132 / 0.216 → 0.135 / 0.216 | Unavailable for this Open: no capture scope samples in these arms | Hardware DRM 16.667 / 16.707 → 16.666 / 16.715; 1,122/1,121 intervals, no missed refreshes |
| Burn · Open, 2400 ms [H] | Package executor only | Output thread CPU 0.733 / 1.418 → 0.657 / 1.337 | Terminal wait 0.078 / 0.173 → 0.162 / 0.203 | Unavailable: no retained capture scope; separate visual recordings are not capture cost | Hardware timestamps unavailable; interval proxy 16.664 / 17.221 → 16.659 / 17.182 |
| Liquid · Open, 2400 ms [H, L] | Package executor only | Attributed frame submission CPU 0.431 / 1.235 → 0.260 / 0.813 | Per-frame query sum 0.221 / 1.291 → 0.072 / 0.763 | Unavailable: no isolated capture scope; acquisition folded into later output-span diagnostics | Hardware timestamps unavailable; callback 16.660 / 16.833 → 16.671 / 16.796 |
| Construction · Open, 4000 ms [CO] | Package executor only | Output thread CPU 0.964 / 1.751 → 1.031 / 1.798 | Terminal wait 0.234 / 0.753 → 0.233 / 0.586; aligned workload profiler query sum (not cropped to common span) 0.023 / 0.459 → 0.024 / 0.517 | Unavailable: no isolated capture scope in the timing arms | Hardware timestamps unavailable; interval proxy 16.657 / 17.555 → 16.654 / 17.495 |
| Rotation · still, no HUD [R, O] | Package executor only | Whole-output thread CPU 1.560 / 3.587 → 2.010 / 3.838 | Terminal wait 1.006 / 2.790 → 1.028 / 2.850 | Unavailable: native and package endpoint capture not bracketed alike | NVIDIA callback 16.669 / 16.835 → 16.667 / 16.877; hardware timestamps unavailable; guest VKMS 33.333 / 33.334 → 33.334 / 50.000 |
| Cube · solid [CU, O] | Package executor only | Whole-output thread CPU 1.131 / 3.165 → 1.124 / 3.001 | Terminal wait 0.621 / 2.500 → 0.676 / 2.443 | Unavailable: timed per-route draws do not separate endpoint capture | NVIDIA callback 16.664 / 16.900 → 16.657 / 16.869; hardware timestamps unavailable; guest VKMS 16.666 / 16.666 → 16.666 / 24.998 |
| Planet Hop · focused [PH] | Package executor only | Draw CPU **mean** 0.164 → 0.214; separate whole-output thread CPU **p50** 0.801 → 1.011 | Query **mean** 0.253 → 0.269; separate terminal wait **p50** 0.297 → 0.349 | Setup incl. capture 7.54 → 7.86 ms/leg; live-boundary refresh 27.51 → 29.19 ms/leg (wall) | Hardware DRM 16.667 / 16.690 → 16.666 / 16.690; guest VKMS 49.997 / 83.328 → 49.997 / 66.663 |
| Lava · melt with workspace [H, O] | Package executor only | Whole-output thread CPU 1.100 / 2.894 → 1.105 / 3.828 | Terminal wait 0.622 / 2.413 → 0.637 / 3.347 | Unavailable: timed per-route draws do not separate endpoint capture | Hardware timestamps unavailable; NVIDIA callback 16.668 / 16.789 → 16.667 / 16.812 |

### Provenance and controls

- **Cold executor (all effects, package only).** Parse / prepare / allocate medians in **µs**, three fresh processes each: Cloth 531 / 135111 / 243; Paper Open 1414 / 87068 / 722; Swarm 5418 / 82913 / 765; Bubble 9674 / 220954 / 1407; Smoke 6299 / 73374 / 254; Burn 9513 / 123740 / 3932; Liquid 594 / 62781 / 207; Construction 2694 / 470115 / 385; Rotation 2946 / 9873 / 10; Cube 2418 / 11495 / 13; Planet Hop 19249 / 28514 / 522; Lava 7955 / 18757 / 18. RTX 2070 SUPER, 620.73.04/GLES 3.2, 2026-12-09, shared load 4.8–7.9; `build-wasm` RelWithDebInfo, Wasmtime 51 / WASI SDK 22, `04f6cb9f` with local shader-runtime changes. Local `.benchmarks/full-workload-2026-12-09/` retains `ColdBench.cpp`, `linkline.txt`, `cold-bench MANIFEST`, staged packages and `cold.jsonl` (window executor at 440×300), plus `raw.jsonl` (`shader-runtime-bench --package` at 1920×1080). No event seed applies to parse, prepare or allocate. The workspace executor reported those setup stages but exited 1 with no transition draws; none of its warm/cadence fields are used. Native has no matching parser/prepare/allocate probe; these values cannot be paired against startup, compared across workloads or treated as quiet-lane numbers.
- **[C] Cloth.** The [native/WASM solver-only comparison](#references-and-retirement-gates) predates the integrated candidate (57×57 grid, 600 ticks, Wasmtime 51 / SIMD / fuel, `/tmp/cloth-port`, `/tmp/cloth-simd-fix`). The more recent [stock transition evidence](#configuration-migration-contract-not-active) uses `tests/nested/cloth_transition_evidence.py` and is package lifecycle/visual evidence, not a timed native A/A comparison.
- **[P] Paper.** [Late-slice pairing](#references-and-retirement-gates) is CPU-only `paper-close-cost MANIFEST 1057 1120` (optional batch size; 320×240, seed 41, 64 late slices, 5 s Close, Wasmtime 51, shared load 4–5; no GPU/driver involved). This is the solver work before submission; not wall-paced cadence and no A/A series. The native renderer remains available under the [waiver](migration/retirement-config-migration-docs.md#accepted-relaxations-and-waivers-user-decisions-2026-12-09).
- **[S] Swarm.** [RTX 5060 Ti raw probe](/var/tmp/hyprimate-swarm-compact.qzlp6y9j/native-5060-vertex/probe/observations.json), GLES 3.2/620.73.04; 87 matched alternating ticks at 440×300, event seed `0x0fedcba987654321`, acquisition seed `0x123456789abcdef0`. Use `tests/nested/swarm_acceptance_evidence.py --backend nvidia --render-node /dev/dri/renderD128` with the staged plugin, package and native-pass probe. The matched Mesa Open comparison is 2.519 / 8.334 → 2.169 / 6.569 through completion ([guest raw](/var/tmp/hyprimate-hypr-vkms-vm-bmu2udks/evidence/swarm-acceptance/probe/observations.json)). No A/A or numeric load receipt; timings predate the fractional-origin admission fix. Both routes exclude Observe/model advance and readback, and include work-buffer acquisition and a finish.
- **[B] Bubble.** [Isolated wake parity](window-continuations.md#native-parity-and-draw-time), `bubble-wake-parity-tests build/wasm-bubble/effect.json --require-nvidia`, RTX 5060 Ti GLES 3.2 (separate `--require-es30` llvmpipe run), deterministic straight 640×480; no live seed, quiet-lane load or A/A receipt. The retained report gives six-scenario package/native p50 ranges of 0.62–2.4× (no more than +0.09 ms) on NVIDIA and 0.77–1.16× on Mesa, not the typical case's absolute values. See the [stock host scope](window-continuations.md#stock-hyprland-host) for why the live wake witness does not close full-effect timing or capture.
- **[SM] Smoke.** The fresh receipt comes from [cold raw](/var/tmp/smoke-cold-nvidia-exact/provenance.json), `smoke_cold_bench.py --pairs 8`, fresh private compositor/cache per arm, 440×300 on 1280×960@60 Hz, RTX 5070 Ti; no A/A arm, numerical host-load receipt or captured seed. The warm/GPU/present values are newer [direct DRM evidence](#portable-compute-in-the-pre-paint-window-profile) in `.benchmarks/smoke-card2-presentation-2026-12-09/`; exact arguments and hashes in `provenance.json`, `smoke_package_bench.py --pairs 8 --phase all --render-node /dev/dri/renderD129`, RTX 5070 Ti 620.73.04/GLES 3.2, 1280×960@60 Hz, 440×300 client, uncontrolled production seed, load average not retained. Native A/A Open p50/p95: CPU 0.246/0.403 and 0.244/0.400; query 0.132/0.214 and 0.132/0.215. Earlier 2070 SUPER shared-lane Open CPU was 0.202/0.386 → 0.215/0.421 and query 0.274/0.289 → 0.273/0.297 (Scope 3 raw, not pooled with DRM). Separate offscreen Smoke [memory attribution](#portable-compute-in-the-pre-paint-window-profile) measures only bracketed route residency, not whole compositor peak VRAM.
- **[H] Brief H historical cohort.** [Method, full results and controls](migration/performance-workloads.md): 2026-12-07, `e1008290`, RTX 2070 SUPER / 620.73.04 / GLES 3.2, 1280×960@60 Hz, one 440×300 client for window workloads and two for Lava, uncontrolled production seeds, shared load 1.8–7.8. Eight interleaved native A/A and N/P pairs. Local `.benchmarks/wasm-workloads-2026-12-07/` keeps `run.sh`, `run3.sh`, `v2run.sh`, `progress.log` in the run trees, and the `provenance.json` command arrays. Burn and Construction use `window_package_bench.py --style burn|construction --pairs 8 --duration-ms 2400` (Construction `effect-unified.json`); Liquid uses `liquid_package_bench.py --pairs 8 --duration-ms 2400` with the recentered manifest; Lava uses `workspace_package_bench.py --behavior melt_with_workspace --pairs 8`. The window span cadence is not a display timestamp. The separate [Burn static-sheet rerun](migration/performance-workloads.md#burn-close-keep-the-static-sheet-on-the-gpu) supersedes the pre-fix Close finding. A [later single pair](migration/liquid-burn-construction-closeouts.md#subsequent-burn-optimization-stage), not pooled with Scope 3, recorded Open wall 1.007 / 1.523 → 0.761 / 1.740 and Close body 1.616 / 8.523 → 1.459 / 3.876. Neither timed capture separately. Forced host Mesa GLES 3.0 nested startup aborted before plugin load; that failure does not apply to the private VKMS guest or offscreen routes.
- **[L] Liquid follow-up.** Later [NVIDIA and Mesa Open arms](migration/performance-workloads.md#nvidia-o3-affected-case-rerun-one-pair-not-qualification) measured synchronized whole-output cost 1.429 / 2.906 → 1.462 / 2.895 on NVIDIA and 4.864 / 8.920 → 4.705 / 7.023 on Mesa (seed 4471, 440×300, 4800 ms, one warmup, native A/A). They are not segregated submission/GPU/capture measurements and do not replace those Scope 3 cells.
- **[CO] Construction follow-up.** The [2026-12-09 Construction follow-up](migration/liquid-burn-construction-closeouts.md#construction-retirement-follow-up) uses `window_package_bench.py --style construction --phase all --duration-ms 4000 --pairs 8 --warmup 1 --render-node /dev/dri/renderD130` (RTX 2070 SUPER, 620.73.04/GLES 3.2; 1280×960@60 Hz, 440×300, seed uncontrolled, numerical load average not retained, 17% GPU at preflight). Exact command, manifest/plugin hashes and eight A/A pairs in `.project-manager/evidence/construction-timing-8pair-20261209/`. Open medians use the per-pair values from `summary.json` (3.2 s common span, submission CPU A/A drift/noise gate failed). Query sums use the full route-scoped profiles (1,795/1,793 samples, no disjoints), not the bounded output span. The [earlier Scope 3 run](migration/performance-workloads.md#burn-and-construction-2400-ms) is retained as historical evidence.
- **[R] Rotation.** [Per-style NVIDIA and Mesa observations](#rotation-package-candidate), `workspace_package_bench.py --behavior rotation_still --pairs 8`; RTX 2070 SUPER / 620.73.04 / GLES 3.2, 1280×960@60 Hz, two 440×300 clients, 1400 ms linear, two warmup and four measured legs, uncontrolled production seed, numeric load unavailable. [NVIDIA raw](/var/tmp/hyprimate-rotation-bench-v1/still/summary.json) and [llvmpipe GLES 3.0 private guest raw](/var/tmp/hyprimate-hypr-vkms-vm-j0mys9rz/evidence/rotation_still/summary.json). Eight A/A and N/P pairs per style. Guest timestamps are software output flips, not physical presentation.
- **[CU] Cube.** [Later NVIDIA cost cohort](/var/tmp/cube-results/nvidia-cost-solid/provenance.json), `workspace_package_bench.py --behavior cube_solid --render-node /dev/dri/renderD130 --pairs 8`, RTX 2070 SUPER / 620.73.04 / GLES 3.2, locked clocks, 1280×960@60 Hz, two 440×300 clients, 1400 ms linear, −20° tilt and 0.25 zoom, uncontrolled production seed, numeric load unavailable. Eight A/A and N/P pairs; source scopes differ. [Mesa solid guest](/var/tmp/hyprimate-hypr-vkms-vm-_azgei94/cube-results.json) has eight pairs plus A/A at 1024×768@60.004 Hz, two 984×728 clients, software llvmpipe/GLES 3.0 kernel flips only (2,625/2,416 intervals, p95 control failed); see [route-by-route disposition](#cube-output-evidence-disposition-2026-12-10).
- **[PH] Planet Hop.** [Focused end-to-end run](#focused-planet-hop-end-to-end-compositor-performance-2026-12-09), 2026-12-09, RTX 5070 Ti / 620.73.04 / GLES 3.2, direct DRM 1280×960@60 Hz, two 440×300 clients, 1400 ms linear, uncontrolled production seed, load ~2.5 on 12 threads and idle GPU at 0%. Eight pairs plus A/A per lane, two warmup and four measured legs. Raw `/tmp/planet-e2e-nv-drm-opt-{cadence,ot}/` and `/tmp/planet-e2e-mesa-opt-cadence/` (GLES 3.0 1024×768 software VKMS). The retained profiles and environment receipts identify the routes; the exact launch command was not retained there. Separate output-timing and unperturbed cadence arms were not pooled. CPU setup/update include other work besides capture; the hardware run recorded no missed refreshes.
- **[O] New missing output-cost cells only (2026-12-10).** One N/P pair and one interleaved native A/A pair per selected workspace workload using the existing `workspace_package_bench.trial`: two warmup and two measured turns on nested 1280×960@60 Hz with two 440×300 clients, uncontrolled production seed. RTX 5060 Ti / 620.73.04 / GLES 3.2 (`renderD128`), shared timing lock, no named compiler or benchmark competitors, initial selected GPU utilization 0–1%, one-minute load 2.76–3.55 (12 logical CPUs); clocks not locked. The desktop remained active on another GPU. Raw profiles, per-workload hashes/paths and launch script are local (use a new output directory for a replay):

  ```sh
  PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=tests/nested HYPRIMATE_OUTPUT_TIMING=1 \
    python3 /var/tmp/hyprimate-brief-h-completion-1796898243772.py \
    /var/tmp/hyprimate-brief-h-completion-1796898243772
  ```

  Nearest-rank quantiles of frames overlapping the first-to-last attributed draw envelope (can include inter-leg frames): 173–175 per arm; no output/profile drops. Whole-output `thread_cpu_ns` and `terminal_finish_wall_ns` are synchronized, not effect-only; they exclude initial drain and are not hardware GPU timers or presentation evidence. Lava uses native workspace easing; Rotation and Cube use 1400 ms linear (Cube −20°, zoom 0.25). A/A p50/p95 **A → B**, CPU; wait: Rotation 1.530/3.147 → 1.587/3.405; 0.988/2.494 → 1.045/2.774. Cube 1.171/3.168 → 1.152/3.131; 0.707/2.760 → 0.696/2.670. Lava 1.104/3.391 → 1.117/3.745; 0.674/2.901 → 0.521/3.185. One pair is diagnostic, not a confidence interval.

Uninstrumented lifecycle witnesses, GPU allocation accounting and screen recordings are not substitutes for paired capture timings, per-effect GPU timers or peak physical memory. No current harness isolates all five scopes for Cloth, Paper, Swarm or Bubble; taking another visual recording does not fill those cells. Peak physical memory is unavailable as a matched full-workload matrix: Scope 3 did not sample it, and the Smoke and Cube diagnostics measure different scopes. The selected workloads do not cover maximum-cost configurations, concurrent owners, every interruption, or the 3% retirement gate.
