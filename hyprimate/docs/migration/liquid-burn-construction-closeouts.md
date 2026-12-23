# Liquid, Burn and Construction package closeouts

## Contract and decision

The original package-local constraint remains applicable to Liquid. Burn and
Construction use the generic stock-Hyprland mapped-blur adapter for explicitly
opted-in Open/Move/Resize packages. Burn also uses the stock host's scoped
continuation as described below. Neither path permits patching Hyprland or
depending on a patched compositor. Solver simplification and package-local
optimizations are allowed.
The visual target is similarity in motion to an untrained eye, not pixel equality
or identical internal state.

Qualify each supported case separately. If existing host capabilities cannot
express a case, leave it unqualified, record the precise limitation and the
observed fallback, and do not imply that a package or native retirement covers
it. Do not claim unsupported capture, blur, output ownership or detached paint.
Native retirement is a separate decision requiring all cases it would replace
to be covered; a partial package qualification is not retirement approval.

## Existing evidence and its limits

* **Liquid:** The ordinary `examples/shaders/wasm-liquid/` candidate has
  placement and geometry comparisons, private compositor opening and movement
  draws, and offscreen asymmetric-source comparisons on NVIDIA GLES and Mesa
  GLES 3.0. Retimed Open and interrupted Open-to-Close comparisons used a
  synthetic retained source. These do not establish live recentered-close
  authorization, native blur or compositor capture coverage.
* **Burn:** The `examples/shaders/wasm-burn/` diagnostic replay matched native
  field and opening records and debris on both drivers; two independent Stores
  covered a seeded Move/Resize sweep at two output origins, interruption and
  terminal healing. The window-local package also has Open and Close frame
  comparisons. These do not establish lower-scene sampling or native-equivalent
  detached paint; later stock live continuation evidence is scoped below.
* **Construction:** Unified replay covers its admitted scenarios, including
  regional Close and event handoffs; targeted native regressions cover
  capture, timing and artwork. A private compositor capture exists for
  **native** Construction with blur enabled: opening, worker carry, intact
  resize, regional close and tiled opening for a particular workload. Separately,
  the private live **package** check covers Open/Move/Resize/Close with blur
  configured for all three transports, but does not establish mapped shader
  blur participation or changing pre-blur opacity. Neither is a general blur,
  privacy, output-ownership or performance receipt.
  Consult `docs/unified-runtime.md` and `docs/unified-native-matrix.md` for
  exact scope and provenance; a local `/tmp` capture is not a durable baseline.

## Stock Liquid recentered Close investigation (2026-12-08)

**Result: the tested off-centre recentered Close cannot be authorized from
stock Hyprland's retained-snapshot contract.** No Hyprland patch or source
authorization bypass was added. The checked-in Liquid manifest currently selects
`fixed`; the recentered diagnostic changes only `close_placement` to `recenter`.
Fixed Close is not a substitute qualification for recentered Close.

The private host was stock Hyprland 0.57.2 (`hyprland 0.57.2-2.1`), clean commit
`11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`, on NVIDIA RTX 2070 SUPER,
PCI `0000:04:00.0`, `/dev/dri/renderD130`, at 1280×960, scale 1. The fixture
settled at (480,330), size 440×300, before Close. Blur-on used 0.82 opacity,
22-pixel rounding, blur size 3 and two passes.

### Exact retained-source limitation

Stock `CWindowFadeout::create(window, snapshot, sourceAlpha, workspaceSnapshot)`
supplies a framebuffer, not its final post-transform paint extent. The installed
headers and exported symbol have no `SWindowSnapshotGeometry`, `paintBox()` or
`CRenderContext::m_snapshotGeometry`; the existing CMake snapshot-paint probe
rejects all three. The historical capable-host results below used a different
contract and do not establish a stock solution.

[`AnimationCloseAssociation.cpp`](../../src/window/hyprland/AnimationCloseAssociation.cpp)
can associate the actual monitor-snapshot producer with its owner and output.
That association does not certify transparent, owner-only pixels outside the
known source crop. Recentring this off-centre presentation needs that exterior;
[`WindowAnimationsClose.tpp`](../../src/window/WindowAnimationsClose.tpp) rejects
it before taking Close ownership. [`WindowRenderer.cpp`](../../src/shader/hyprland/WindowRenderer.cpp)
must isolate the exposed texture: guest GLSL can ignore the supplied UV range,
so giving it the full monitor framebuffer is not an authorization workaround.
Cropping or clearing guessed exterior cannot establish that the correct retained
paint was preserved. Reusing a mapped work buffer also lacks proof of final
scene acceptance and equality with the eventual Close snapshot
([`AnimationTransformer.cpp`](../../src/window/hyprland/AnimationTransformer.cpp)).
No existing stock receipt closes that gap; no synthetic proof or stale-source
substitution was introduced. This finding covers the tested off-centre route,
not a claim about every possible custom replacement of the host capture path.

### Observed cases: blur and capture are separate

| Package Close case | Retained compositor source | Observed Close | Native blur participation | Output screencopy |
| --- | --- | --- | --- | --- |
| Recenter, blur off | Snapshot observed; exterior not authorized | Zero shader and zero native Liquid frames; ordinary compositor fallback | Disabled | Captured fallback and exact erase |
| Recenter, blur on | Snapshot observed; exterior not authorized | Zero shader and zero native Liquid frames; ordinary compositor fallback | No package Close blur submission; fallback compositor blur not separately witnessed | Captured fallback and exact erase |
| Fixed, blur off | Isolated retained owner crop accepted | Shader Close rendered; no native Liquid substitution | Disabled | Captured shader Close and exact erase |
| Fixed, blur on | Isolated retained owner crop accepted | Shader Close rendered; no native Liquid substitution | `shader close blur queued: native_unwarped` receipt | Captured shader Close and exact erase |

Both recentered cases explicitly logged `recentered snapshot exterior is not
certified`. Their sampled Close output was already the background; this harness
disables the independent fade animation, so it does not witness a visible
fallback fade. All four Close endpoints and later stable RGB captures exactly
matched the pre-window background. Native Liquid Close remained a drawing
positive control. Blur-on native and package Open/Move both drew zero effect
frames; those mapped fallbacks are not native-blur effect passes.

Here **retained compositor source** means the window Close snapshot; **output
screencopy** means the harness's `grim` captures of the private compositor. A
screencopy neither grants source authorization nor proves a capture re-render
executed the effect. Workspace snapshots, portal capture, capture re-renders,
interrupted Close, fractional scales and other outputs were not qualified by
these cases. The native-unwarped receipt is routing evidence, not deformed-blur
fidelity or performance qualification.

Artifacts, staged fixed/recenter variants, profiles, logs, PNG hashes and exact
invocations are retained locally under
`.project-manager/evidence/liquid-recenter-stock-2026-12-08/`; use the
`final-*-blur-*` directories and their `observations.json`, not preliminary
`staged-results.json`. These local artifacts are not a versioned visual baseline.
The witness now permits the existing native mapped-blur fallback while keeping
the native Close positive control and protected-source checks, and validates
Close receipts from the finalized compositor log rather than a buffered live
log. Reproduce each route with `tests/nested/liquid_package_evidence.py`,
`--render-node /dev/dri/renderD130`, the corresponding staged `--package`, and
`--runtime-root /tmp`; add `--expect-fixed-close` for fixed and `--blur` for blur-on.

**Stock cutover recheck (2026-12-10).** Liquid now declines a recentered
Close package before snapshot admission and selects built-in Liquid,
with one warning. This supersedes the zero-Liquid-frame fallback in the
historical cases above without granting new snapshot authority. See the
[unset-backend and explicit-path results](../unified-runtime.md#scoped-package-default-review-2026-12-10).

## Stock compositor-owned package blur (2026-12-08)

Ten scoped native-compositor package blur cases succeeded on stock Hyprland 0.57.2 (`hyprland 0.57.2-2.1`, commit `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`), binary SHA173f27d769a7e0ea40236cda36a17cca0105dc99d09b01cb9fb1c61782056243, with plugin `f0247b6081b997f20ddcaff30ae9f40cbd227f99171777146157c5d5da75c933`. All ran on NVIDIA RTX 2070 SUPER (PCI `0000:04:00.0`, `/dev/dri/renderD130`) at 1280×960, opacity 0.82, rounding 22, blur size 3, two passes. Artifacts: `.project-manager/evidence/package-blur-stock-2026-12-08/native-cases/<case>/`.

| Case | Submission route | Phase | Shader frames queued / paired callbacks | Scale / transform | Native ref & exact restoration | Output screencopy | Capture re-render |
|------|------------------|-------|-----------------------------------------|-------------------|--------------------------------|-------------------|-------------------|
| lz | posed/native masked blur | close | 57 queued (ticks 1–57) | 1 / 0 | — | Session.snap/grim | not evaluated |
| lc | posed/native masked blur | close | 85 queued (ticks 1–85) | 1 / 0 | — | Session.snap/grim | not evaluated |
| cc | posed/native masked blur | close | 77 queued (ticks 3–79, duplicates) | 1 / 0 | — | Session.snap/grim | not evaluated |
| pc | posed/native masked blur | close | 39 queued (ticks 2–40, duplicates) | 1 / 0 | — | Session.snap/grim | not evaluated |
| c0 | mapped paired | move | 62 paired | 1 / 0 | — | Session.snap/grim | not evaluated |
| c1 | mapped paired | resize | 113 paired | 1 / 0 | — | Session.snap/grim | not evaluated |
| p0 | mapped paired | move | 58 paired | 1 / 0 | — | Session.snap/grim | not evaluated |
| p1 | mapped paired | resize | 54 paired | 1 / 0 | — | Session.snap/grim | not evaluated |
| p2 | mapped paired | open | 47 paired | 1 / 0 | — | Session.snap/grim | not evaluated |
| **pr** | mapped paired | move | 2 native repair | **1.25 / 1** | **captured; exact=true** | Session.snap/grim | not evaluated |

Counts and profiler samples differ from finalized queued receipts in lz (57 queued vs 56 close) and c1 (112 counts vs 113 paired); these are different samples, not errors.

**Parent visual inspection of `lz/close-active.png`:** a deformed circular patch blurs background lines and text with ZERO shader color and no retained-source glyphs. Actual native blur participation is witnessed, not fidelity or parity.

**Final rerun outcomes (2026-12-08, plugin `df53d2061680bcebb10e566f76b10c0f7038f6f174a764aab49b4a35bd6d37c6`):**

The originally failed cases `ln`, `l0`, `c2`, `lr` now pass. Artifacts: `.project-manager/evidence/package-blur-stock-2026-12-08/native-reruns/<case>/`.

| Case | Route | Outcome | Counts | Paired callbacks / native repair | Scale / transform | Native ref |
|------|-------|---------|--------|----------------------------------|-------------------|------------|
| ln | native_unwarped fixed Close | PASS | close: 85 | 1 native_unwarped receipt | 1 / 0 | — |
| lc | posed fixed Close | PASS | close: 85 | 85 queued ticks 1–85 | 1 / 0 | — |
| l0 | Liquid mapped (open+move+resize) | PASS | open:31, move:55, resize:44 | paired: 31/55/44 | 1 / 0 | — |
| lr | Liquid injected-matte rejection | PASS | open:1, move:1, resize:4 | native_repair: 1/1/4 | 1 / 0 | captured; exact |
| c2 | Cloth Open | PASS | open: 127 | paired: 127 | 1 / 0 | — |

**Recenter cases (r0, r1, r2, r3):** NOT package Close passes. All four logged explicit source denial: `shader close using native fallback: recentered snapshot exterior is not certified`. Blur off (r0, r2) and on (r1, r3). No new source authorization. Source recenter authorization remains unchanged from the investigation above.

The native/model fix tracks current preblur facts before first presentation without unfreezing the retained snapshot. Output screencopy is compositor output, not source proof; capture re-render eligibility was not evaluated. Native/Mesa scoped runtime, model and material checks passed; no retirement or performance claim follows.

## Latest closeout results and blockers

Historical results below do not by themselves qualify every case or authorize native retirement.

* The staged packages built with `/tmp/wasi`. Liquid, Burn and Construction
  GLES replay passed on NVIDIA GLES 3.2 and Mesa llvmpipe GLES 3.0. This is
  offscreen replay evidence, not proof of live compositor correctness or
  perceptual parity in motion.
* Liquid's earlier private live blur/fixed-close script passed (`/tmp/lq1`). That
  run did not test recentered Close; the stock-host investigation above now
  records its explicit authorization denial and observed fallback.
* Burn's earlier `/tmp/bu-scoped7`, `/tmp/bu-cases3` and `/tmp/bu-authority1`
  runs recorded no Close continuation paint, commit or terminal cleanup.
  With an owned Close, the native `CWindowFadeout` weak reference expires
  immediately while Hyprimate draws its retained snapshot; observations were
  never approved because `fadeout_facts` was null. The stock implementation
  now obtains owned-close facts from `CWindowAnimations::continuation_close_facts`.
* Close identity can predate the Close event producer. `close_producer()` admits
  only the newest producer for the same handle and program generation, avoiding
  stale Open-producer incarnation mismatches and allowing blur-on Close without
  a prior producer.
* `CHyprWindowPort::owner_privacy` reads the live `noScreenShare` rule at each
  check; `track_owner_privacy` uses the stock window `updateRules` listener to
  revoke immediately and the destroy listener to record the final rule state.
  After destruction no rule can apply; without a live window or destroy
  observation the state is unknown and fails closed. Protection revokes and
  interrupts a public close, preserving ordinary compositor presentation.
* When an owned close record ends after validated unprotected retained proof,
  `seal_observation` closes producer input. Only geometry, seed, progress and
  parameter records ever reached the continuation worker, not window pixels,
  WASM memory or GPU buffers. Each sealed frame revalidates host facts: unlocked
  session, output epoch/incarnation, geometry, scale, transform, regular and
  special workspace, footprint containment, producer generation and owner
  privacy. Protected or unknown privacy revokes. Native fadeout render and
  pre-blur boxes animate during owned close and are not compared in long-lived
  proof; footprint containment supplies the geometry bound. Comparing those
  boxes had recreated blur-on proof about eight times per close.
* The aggregate scope is shared per output and workspace, like native
  `CBurnGround` areas, and settles only after other windows stop contributing.
  If a sealed proof shares it, a mapped proof failing because its owner
  changed or departed is released (`scoped proof released
  reason=owner_changed|owner_departed`) rather than retiring the scope, provided
  that proof is not protected and has no host failure. Previously it retired
  the shared scope and present-time revalidation failed the output, bumping its
  incarnation and erasing the aftermath. Protection still revokes producers and
  the shared aggregate through acceptance and close paths.
* The unchanged stock `live_route` requires the normal output pass, no capture
  or snapshot re-render, an unlocked session, no zoom and the matching output.
  Before the later capture guard, ordinary output screencopy such as `grim`
  could include the aftermath. The current guarded stock path instead revokes
  the observation and repairs the output before permitting a copy. Re-rendered
  capture and snapshot passes remain excluded. A `render_begin not a live route` denial with
  `reason=zoom` on recreated monitor 2 was its startup zoom animation
  (`mouseZoomFactor != 1`); `reason=locked` during lock was also correct.
* Retirement on lock, output, workspace, geometry or producer changes, the
  60-second cap, or completion goes through cleanup debt and repair. A unit
  test checks that retirement leaves repair debt and a repair submission
  settles it.
* A sealed scope with committed material that is no longer running retires as
  `complete` when broker `scope_settled` finds it committed, not in flight and
  without retained work. Previously the idle scope later failed the stall guard
  and bumped the output incarnation. When work is pending but the last drawing
  footprint is empty, the stock host adds one pixel of damage so Hyprland runs
  the render pass and continuation ticks; without damage the pass does not run.
* The private nested stock Hyprland 0.57 package run `/tmp/bu-final4` on
  NVIDIA renderD129 observed both blur modes: approval, owner destruction,
  close-record end, sealed proof, draw and promoted results after sealing,
  retirement for `complete`, terminal retirement, and final background
  difference 0.0. Seal-to-retirement was 2.26 s blur-off and 2.19 s blur-on.
  Timed output captures after sealing differed from background by mean
  1.75→0.90→0.25 blur-off and 1.66→0.78→0.21 blur-on, showing a visible fading
  aftermath. In both modes a sealed scope retired for `lock`, with no draw or
  promotion after lock and unlocked background difference 0.0; blur-on harness
  correlation was fixed after this run.
* Protected blur-off recorded `owner_protected` revocation and denial and
  protected Close fallback (admission result 2); protected blur-on Close also
  used compositor fallback. Blur-off cross-output recorded overlap denial; in
  both modes spanning Close rejected the bind crop and used compositor fallback.
  Blur-on had no overlap receipt because mapped blur Open/Move is unsupported.
  Output removal and recreation succeeded with final background difference 0.0.
* The `/tmp/bu-final9` `aftermath-concurrent` phase opened a second window
  after sealing and moved it six steps. Both blur modes kept the sealed
  aftermath presenting: 114 promoted results during activity and zero
  disruptions. After that window closed the shared scope retired for
  `complete`, and the final capture matched the background (difference
  0.0). Plain close seal-to-retirement was approximately 2.0–2.4 s across runs.
  `tests/nested/burn_package_evidence.py` provides `--blur` and `--mode`
  selectors and phases `close`, `aftermath-concurrent`, `aftermath-lock`,
  `owner-revocation` and `cross-output`.
* `window-animations-tests` covers sealing and privacy; shader-package and
  continuation tests passed. Burn replay passed on NVIDIA GLES 3.2 and Mesa
  llvmpipe GLES 3.0. The source-free current-output layer samples neither
  wallpaper nor lower-scene pixels and does not establish native-equivalent
  wallpaper damage or debris. The timing and visual observations below do not
  establish perceptual similarity or independent visual confirmation.
* The earlier private patched-compositor detached-owner receipt and fence ABI
  proposal is superseded. Stock Hyprland is the supported basis; neither is a
  dependency or next step.
* Burn and Construction opt into the generic synchronous `shape`-matte adapter
  for Open/Move/Resize. Stock Hyprland refuses mapped shader blur for these
  cases, which fall back to ordinary compositor presentation; no workaround is
  used. This does not establish native-equivalent blur fidelity or posed Close
  support. Burn's `native_unwarped` Close policy remains separate.
* The historical Construction private live blur run failed (`/tmp/cn2`), waiting
  for opening shader frames. Its artifacts were unavailable for the follow-up,
  so its precise cause remains unconfirmed. A fresh reproduction also failed:
  Construction was not marked safe for mapped windows with native blur, so the
  transformer rejected its draws before the style callback. The stock Hyprimate
  fix admits active Construction and motion sites without relaxing protected
  source checks. The fresh `tests/nested/construction_blur_evidence.py` run
  passed at `/tmp/cn2-restored-gate-20261208`, with nonzero geometry for open,
  tiled open, carry and resize. This native-blur receipt does not establish
  mapped shader blur participation or broader qualification.

The earlier fixed-wall-clock `/tmp/bb2` Burn and `/tmp/cb1` Construction
profiles mix opening and idle time and are not comparable benchmarks.
Construction's matched phase-bounded Open diagnostic is measured below,
but it is not a complete-effect-path benchmark. Those single-pair
diagnostics and the aborted clean attempt are superseded by the 8-pair
matched run in the retirement follow-up below (`construction-timing-8pair-20261209`,
2026-12-09), which meets the adopted relaxed no-material-regression gate
in absolute frame-time terms (p50 deltas +0.06 to +0.19 ms, cadence held;
strict ±3% parity waived by recorded decision 2026-12-09 - see that
section for the disclosed diagnostic verdicts). Construction's visual review was approved by the user for the final
crew-carry videos. Output-recreation now has a 20-cycle soak with per-cycle
draw receipts, zero stale draws and a scoped leak verdict (package GL
names/bytes unmeasured, named below). Capture safety remains unqualified
solely due to the bounded protected-capture native-baseline sentinel column
below; the allocation-retry and piece-by-piece residuals are verified there.
Liquid's separate limitations
above remain unchanged. Other live lifecycle, interruption, concurrency,
output, blur/capture, fallback and cleanup gates remain unverified except
for explicitly scoped observations below. Local artifacts remain scoped
diagnostics, not durable qualification evidence.

### Construction phase-bounded Open timing diagnostic

A matched Open-only diagnostic used the package manifest's sole `open` event
on stock Hyprland with NVIDIA GeForce RTX 2070 SUPER (PCI `0000:04:00.0`,
`/dev/dri/renderD130`). It used one 440×300 light fixture at (96, 96), blur and
shadow off, 3000 ms duration, one warmup per phase/group and eight matched
pairs. Each pair used a fresh private compositor; native/native controls and
native/package trials alternated order across pairs. All eight pairs were
admitted with a 2.400 s common draw-bounded span. For each pair, control A,
control B and native each had 143 cadence intervals and 144 wall, thread-CPU
and terminal-finish samples; package had 143–144 cadence intervals and 144–145
samples for the other metrics.

The following p50/p95 values pool samples from all eight pairs. Counts are
pooled totals (cadence / wall, thread CPU and terminal finish):

| Group | Samples | Output cadence interval (ms) | Callback wall (ms) | Callback thread CPU (ms) | Terminal `glFinish` wall proxy (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Native control A | 1144 / 1152 | 16.662 / 17.759 | 1.016 / 2.052 | 1.004 / 1.991 | 0.217 / 1.008 |
| Native control B | 1144 / 1152 | 16.673 / 18.117 | 1.085 / 2.369 | 1.064 / 2.319 | 0.233 / 1.199 |
| Native | 1144 / 1152 | 16.666 / 17.836 | 1.077 / 2.098 | 1.066 / 2.074 | 0.228 / 1.126 |
| Package | 1145 / 1153 | 16.679 / 18.170 | 1.069 / 2.488 | 1.045 / 2.392 | 0.221 / 1.279 |

Pair-level ratios compare control B/control A for native A/A and package/native
for A/B. Each cell is the median across the eight pair-wise ratios of the
indicated p50 or p95 metric; values above 1 mean the second group was larger:

| Comparison | Metric | p50 ratio | p95 ratio |
| --- | --- | ---: | ---: |
| Native A/A | Output cadence interval | 1.002 | 1.024 |
| Native A/A | Callback wall | 1.070 | 1.198 |
| Native A/A | Callback thread CPU | 1.082 | 1.171 |
| Native A/A | Terminal `glFinish` wall proxy | 1.072 | 1.366 |
| Package/native | Output cadence interval | 1.002 | 1.005 |
| Package/native | Callback wall | 0.977 | 1.148 |
| Package/native | Callback thread CPU | 0.970 | 1.118 |
| Package/native | Terminal `glFinish` wall proxy | 0.954 | 1.218 |

The timing interval runs from after the initial pre-draw `glFinish` through
the terminal `glFinish` at `RENDER_POST`. These are draw-bounded callback wall
and thread-CPU measurements, not complete-frame CPU/GPU times, GPU-only
execution or physical presentation latency; terminal finish is only a
synchronization proxy. Production seeds were uncontrolled and identical seeds
were not established. The harness summary marks qualification false. No
perceptual or lifecycle qualification follows from these measurements.

Reproduction command:

```sh
python tests/nested/window_package_bench.py --style construction --phase open \
  --duration-ms 3000 --pairs 8 --warmup 1 \
  --plugin build/construction-clips-sdk24/hyprimate.so \
  --manifest /tmp/hyprimate-construction-timing-package/effect.json \
  --output .project-manager/evidence/construction-timing-open-2026-12-08-run2
```

The plugin SHA256 is `deba5c2d47e20e8037fb343c16faea2613f084ae2a0a34d802dd455f3352c790`;
the manifest SHA256 is `9fb9f3535d8ad74e42bd2222e25de4b364ef3fdb68eaf7fe4fd3a59e4dc4be7a`.
The retained `summary.json` and `provenance.json`, per-pair
`000`–`007/paired-result.json` and raw profiles are under
`.project-manager/evidence/construction-timing-open-2026-12-08-run2/`.

### Construction output removal and recreation

The `native-final-digest-coverage` and `package-final-digest-coverage` runs under
`.project-manager/evidence/construction-output-recreation-2026-12-08/` used a
private nested stock Hyprland session on the NVIDIA GeForce RTX 2070 SUPER and
removed/recreated the primary `WAYLAND-1` output (1280×720@60 at 1920,0) while a
Construction effect was active.

Both runs were active at the removal request (`active_at_remove_request`: true)
with recent draw receipts near it (15.40 ms native, 11.97 ms package). Both
lifecycles ended after the removal request but before the output disappeared.
Both recorded zero draw receipts after lifecycle end (`stale_draw_check_status`:
`no-post-end-receipts`) and no effect draw after recreation
(`post_recreation_draw_observed`: false). The settled captures matched the
pre-effect control (`settled_matches_pre_effect_control`: true).

Ownership snapshots cover C++ owner objects only, not GL names/bytes, borrowed
pools or driver allocations. Package observed a balanced target animation-owner
acquire/release (`package_animation_owner_balance_observed`: true) with
backend-global counts of zero live owners and zero resources after target release
(`package_global_live_owners_after_target_release`: 0,
`package_global_resource_count_after_target_release`: 0). Native's shared-cache
snapshot after target release showed one live owner and one resource
(`live_owners`: 1, `resource_count`: 1).

The package run also recorded a bundle digest consistency check: the digest
matched before and after the run, but it is caller-supplied and does not verify trusted
Construction package provenance (`provenance`: "caller-supplied digest; trusted
Construction package origin not verified").

Both runs carry verdict `unverified`; this is not a pass and does not claim
leak-free. Remaining limitations:

* The output-instance token is the live monitor object address, not an
  authoritative lifecycle epoch; address reuse cannot be ruled out
  (`output_instance_changed`: false, but `output_instance_attribution` is
  unverified).
* Owner counters cover C++ renderer/instance objects only, not GL names/bytes,
  borrowed pools or driver allocations, so they do not prove leak absence.
* Sparse receipts cannot rule out stale draws between frames.
* Bundle digest consistency does not verify trusted Construction package
  provenance (package run only).

Captures (`primary-before-effect.png`, `primary-recreated-during-effect.png`,
`secondary-after-recreation.png`, `primary-settled.png`), receipts and logs are
in `.project-manager/evidence/construction-output-recreation-2026-12-08/native-final-digest-coverage/`
and `.project-manager/evidence/construction-output-recreation-2026-12-08/package-final-digest-coverage/`.

### Construction paired Open capture

The paired Open recording is 620 ms at 800×550 on NVIDIA GLES 3.2, with
native on the left and package on the right. The runs are sequential and use
different seeds, so this is not matched-seed evidence. Human review is pending;
the recording is not a visual pass. The video, sources and `pair.json` are
colocated at `build/construction-clips-sdk24/evidence-paired-02/`; these
build-tree artifacts are local and non-durable.

### Construction sampled stale-after-end and GPU-memory checks

The sampled stale checks are `native-sampled-final-8` and
`package-sampled-final-3`. Their screenshot gaps were 200.24 ms and 157.81 ms,
respectively, so screenshots are sparse samples, not continuous observation.
There were no receipts after lifecycle end and no post-ready draw observed.
The package exit cleanup in these initial runs failed. A cleanup-fixed follow-up
used `native-sampled-cleanupfix-9` and `package-sampled-cleanupfix-4`; both exited
0 and each collected 60 samples at approximately 100 ms maximum intervals, with
one failure each. This follow-up is improved sampled evidence, not continuous
coverage or proof of absence of stale draws. The sampled stale cases remain
**unverified**, with no pass.

The scoped memory experiment `native-package-gpu-memory-cycles-4-2026-12-08`
used one warmup and two measured cycles for each of native and package, with
three idle samples on the same compositor. RSS changed from 266816 to 296404
KiB; global GPU memory changed from 2458 to 2483 MiB. Per-process GPU memory
was unavailable. These process/global readings do not isolate allocations or
attribute change to a renderer; no GPU-leak conclusion follows. All GPU-memory
leak cases remain **unverified**, with no pass. GPU instrumentation is under
test; it is not proof.

Follow-up Construction GPU-resource receipts `native-gpu-resource-seed0-final-2026-12-08`
and `package-gpu-resource-seed0-final-2026-12-08` both exited 0 on NVIDIA. The
native receipt tracked five allocations and five delete requests, and reported
zero tracked shared objects after teardown. Accounting is incomplete, and a
delete request does not establish driver reclamation. The package opening path
reported a coverage gap for shared-program/Instance resources and recorded no
allocations or deletes. Samples were taken at approximately 100 ms intervals,
with one failure in each run and no post-recreation receipts. Stale-draw and
physical GPU leak freedom remain **unverified**; these receipts are not proof.

### Construction output-recreation soak

A private NVIDIA RTX 2070 SUPER soak exercised 10 measured active output
removal/recreation cycles per backend after warmup, plus five idle controls per
backend. Each active cycle drew before removal and a fresh effect drew on the
recreated output. No post-end draw receipts were observed. Package animation
owners balanced, with zero tracked objects at plugin unload; these receipts do
not prove driver memory reclamation. Matched-idle RSS/PSS declined in the native
sequence and remained nearly flat in the package sequence. Device-wide GPU
memory is not process-attributed.

The run recorded pre-transition and fresh-effect segments for every measured
cycle. Human review remains pending; sample gaps and recorder termination mean
the clips are not continuous proof. Fifteen recorder stops required SIGKILL;
all recorded segments decoded and all launched process groups exited. The
renderer was the RTX 2070 SUPER on renderD130, though the private process group
also opened other render nodes. Evidence and the review checklist are in
`.project-manager/evidence/construction-output-recreation-2026-12-08/pragmatic-soak-2070s-160253573858200/`.

### Construction retirement follow-up

On NVIDIA GLES 3.2, the final crew-carry capture exercised Open, Move, Resize,
regional Close and tiled Open with 71, 66, 67, 85 and 79 package shader draws,
respectively, and no recorded native fallback. Sequential native and package
footage and side-by-side videos are in
`.project-manager/evidence/construction-native-package-video-2026-12-08/matched-final-all-events/`.
The user approved these videos for visual review. These local files are not
durable. The earlier separate piece-by-piece capture did not satisfy the native
Move lifecycle witness and was not a valid paired comparison; the rerun in
`construction-piece-rerun-20261209` (sealed plugin/package, NVIDIA) passed
analysis for both arms: native Open reached `native-seated` with zero
settled-endpoint pixel differences across Open/Move/Resize, and package
Resize ended at the expected final geometry with shader draws recorded for
Open/Move/Resize/regional Close/tiled Open and no native fallback lines.
That rerun's footage was not reviewed by a person. On 2026-12-11 the user
approved side-by-side crane and piece-by-piece videos (native left, package
right; NVIDIA RTX 2070 SUPER, current source, explicit `effect-unified.json`)
in `.project-manager/evidence/construction-crane-piece-review-20261211/review/`.
In those captures the floating Open was interrupted by a resize in both arms
and failed analysis, and the package Open lacked paired mapped-blur callbacks;
the approval covers the Move and Resize transports, with Open and Close
approved earlier from the crew-carry footage.

In `construction-live-safety-lockfix-20261209`, native and package both showed
active draws before dynamic capture revocation, redacted the observed
post-revocation source, and had no subsequent draw receipts. Two overlapping
effects retired independently without a stale receipt for the first. With the
lock-client state fixed, both backends captured only the lock surface and
recorded no draws while locked. Unlock was not tested. These are sampled or
receipt-bounded observations, not continuous proof of absence.

The native lifecycle capture `construction-native-lifecycle-final-20261208`
reported protected-capture and allocation-fallback discrepancies. The latter
were caused by plugin-reload notification overlays; after clearing them, the
`construction-native-lifecycle-clean-notices-20261209` denied-allocation
comparison passed. An earlier retry captured one matching active-seated
frame but missed the required second frame. The rebuilt fault fixture
(`tests/nested/link_construction_fault.py` relink of the instrumented
clean build denying the native work-buffer lease; hashes in
`construction-fault-fixture-20261209`) rerun in
`construction-allocation-retry-20261209` captured both active-seated
frames, each pixel-identical to the native control, so the retry portion
is verified. The run's only remaining discrepancies are the protected
sentinel cases below; the denied case exercises a null lease, not a host
driver allocation failure. A one-pixel edge matched the source sentinel in
protected captures; native control and protected-opening seat frames were
pixel-identical, so this is not established as a package regression, but
capture safety is not qualified by that observation.
Bound (2026-12-09 recheck): both seat frames are pixel-identical 1280x720
images; the sentinel RGB (71,13,250) appears in exactly 104 pixels, a
single column at x=895, y=245..348, in the effect-disabled native control
and the protected opening alike (0.011% of the frame). It is therefore a
native compositor blackout-baseline residual, not package leakage. The
fix, if pursued, belongs to the compositor's protected-capture path, not
this package; capture safety remains unqualified while any sentinel
pixel is visible.

The clean timing attempt `construction-performance-clean-20261208` stopped in
pair 2 when the native Resize arm supplied fewer than 100 draw samples. Some
earlier bounded arms also lacked enough samples. It does not establish the no
material regression gate; the previous full attempt was invalidated by a
package rebuild during measurement. Neither attempt is a timing pass.

The subsequent `construction-close-completepath-20261209` diagnostic used one
matched Close pair on NVIDIA with 217–241 active output samples per arm and
native A/A controls. Output callback plus measured outside-interval wall p50/p95
was 0.828/1.954 ms and 0.828/1.819 ms for the two controls, 0.758/1.741 ms
for native, and 0.965/2.009 ms for package. The package close-bind interval was
4.948 ms versus 0.022–0.031 ms in native arms. This single pair and its copied
temporary runner do not establish complete-path coverage, repeatability or the
other phases; it is diagnostic, not a no-material-regression pass.

The Open/Move/Resize diagnostics
(`construction-{open,move,resize}-completepath-20261209`, one pair each,
same protocol, preserved runner snapshot and input hashes in
`construction-timing-inputs-20261209`) collected 224-275 samples per arm.
Output callback plus measured outside-interval wall p50/p95 was, for
Open, 1.072/2.252 ms package versus 0.928/2.047 ms native (controls
0.973/1.884 and 0.915/2.093); for Move, 1.059/2.110 versus 0.950/1.872
(controls 0.990/1.614 and 0.903/1.908); for Resize, 1.445/2.977 versus
1.209/2.321 (controls 1.587/3.322 and 1.146/2.754, so Resize sits inside
the native A/A spread). Cadence p50 stayed at 16.64-16.67 ms in every
arm. The Open/Move/Close p50 deltas are roughly 0.1-0.2 ms, under 1.5%
of a 60 Hz frame. Limitations: one pair per phase, no continuation
cost/draw receipts in any arm, and Move/Resize recorded no outside
intervals (Open only a ~0.003 ms 'open'), so terminal/continuation
scope is unverified. This is consistent with no material regression at
held cadence but does not by itself qualify the gate.


The matched 8-pair run supersedes the single-pair diagnostics above and the
aborted clean attempt (neither was a pass). It ran on stock Hyprland with
NVIDIA GeForce RTX 2070 SUPER (`/dev/dri/renderD130`, GLES 3.2), 4000 ms
duration, one warmup, a fresh private compositor per trial, native/package
order alternated per pair, and a native A/A control in every pair:

```
python3 tests/nested/window_package_bench.py --style construction --phase all \
  --duration-ms 4000 --pairs 8 --warmup 1 --render-node /dev/dri/renderD130 \
  --plugin /var/tmp/hyprimate-liquid-p12-build/hyprimate.so \
  --manifest .project-manager/evidence/construction-performance-clean-20261208-assets/package/effect-unified.json \
  --output .project-manager/evidence/construction-timing-8pair-20261209
```

Plugin SHA-256 `3cc95a1bbfa34a9593ab8f03214fd24fc284b84b0c7a8f641e558a4bf2c9204a`,
manifest SHA-256 `79c74fe10f837ee72104ef60d2b324732ff70f4880cbacc42b56fb293b804157`.
All 8/8 pairs admitted for Open, Move, Resize and Close with a 3.2 s common
span; 1,528-1,538 wall samples/arm/phase pooled (~190/arm/pair). No outside
interval was assigned to any retained bounded frame, so the complete path
(`total_wall_ns` + assigned outside, including the `RENDER_POST` restoration)
tracks wall within roughly 0.01-0.09 ms. Pooled p50/p95 wall (ms):

| Phase | Native | Package | Δp50 | Pair-median pkg/native p50 (A/A) |
|---|---|---|---|---|
| Open | 0.978/1.982 | 1.042/2.007 | +0.064 | 1.083 (0.911) |
| Move | 0.892/1.673 | 1.069/1.893 | +0.177 | 1.217 (0.946) |
| Resize | 1.088/2.100 | 1.246/2.457 | +0.158 | 1.149 (0.965) |
| Close | 0.683/1.480 | 0.804/1.566 | +0.121 | 1.170 (0.990) |

Cadence p50 held 16.63-16.67 ms in every arm, no dropped samples occurred
(the bench aborts on drops), and terminal-finish p50 deltas were at most
0.034 ms. Gate call: under the adopted relaxed no-material-regression gate,
judged on absolute frame-time materiality against the native/native
controls, this shows no material regression (deltas are at most 1.1% of a
60 Hz frame). It is not strict parity: package callback cost is repeatably
higher in every phase (pair-median ratios above), the inherited ±3%
diagnostic verdict is `outside` for Move/Close wall p50 with a passing
control and inconclusive for the other phases, and the bench's Liquid-style
no-slower decision remains inconclusive (not applicable to Construction).

Waiver recorded 2026-12-09 (user decision): the strict ±3% diagnostic
and the Liquid-style no-slower decision are waived for Construction
chunk 4. Basis: the paired deltas above are +0.064 to +0.177 ms per
phase (pair-median ratios 1.083-1.217 against native/native controls
0.911-0.990) - outside ±3% on ratio, but at most 1.1% of a 16.67 ms
60 Hz frame, with cadence held in every arm and no dropped samples.
Scope: exactly this matched stock-Hyprland NVIDIA GLES 3.2
Open/Move/Resize/Close workload. The waiver claims no strict parity,
qualifies no other phase, backend or workload, leaves the terminal
aftermath unsupported as recorded above, and does not authorize
native retirement.
No package-local bug was exposed; the delta is uniform package dispatch
cost. Terminal aftermath in the bench's Burn-ground sense was inadmissible
in all 8 pairs (`missing native ground or correlated package draw/promotion
receipts`): Construction has no such receipts, and the measured terminal
segment is the post-restoration finish inside `total_wall_ns`. Recorded
unsupported, not a pass.

Output recreation (`construction-output-recreation-soak-20261209-run1`, same
plugin/manifest, renderD130) ran 10 measured cycles per backend plus a
warmup, each with the source animation active at removal. Every measured
cycle in both backends has pre-removal draw receipts and a fresh-effect draw
after recreation (10/10); stale draw cycles 0; cleanup findings 0. The
harness now emits a scoped leak verdict (`leak_verdict` in run.json),
limited to tracked C++ owner counters and intercepted GL
allocation/delete-request receipts: native ends at seed-0 live_owners 0 /
resource_count 0 with 5/5 intercepted GL allocations carrying delete
requests (1 coverage-gap record); package animation-owner balance held in
11/11 cycles, but package GL names/bytes are unmeasured (0 intercepted
allocations, 22 coverage-gap records) because package shared-program/Instance
allocations emit only coverage-gap receipts, so outstanding package GL
names/bytes cannot be counted. Driver reclamation, borrowed compositor pools
and physical residency are likewise unmeasured; a delete-request receipt is
not reclamation. The verdict is therefore `unverified` beyond the C++
owner-counter scope, with the missing measurements named - not a leak pass.

Capture-safety residuals rechecked 2026-12-09 against retained evidence:
(i) allocation retry - verified: fault-active, active-seated, following-frame
and settled-open seats are pixel-identical to the control (0/434,616 interior
mismatches, edge max 0), including the first frame after the denied
allocation. (ii) Piece-by-piece combined capture (native Open + package
Resize) - verified: both arms `failed: []`, the native seat is identical to
the normal seat, paired mapped-blur callbacks are present (move 252, resize
130), shader draws use the mapped-blur route (move 115, resize 71, regional
close 85), and the package arm has no screen-share or native-fallback lines.
(iii) Protected capture - bounded, still unqualified: the sentinel appears in
the protected-opening seat as a 104 px column and identically in the
effect-disabled native protected control; the two protected seat frames are
pixel-identical, so the package adds no sentinel pixels beyond the native
baseline. The observed fallback is ordinary compositor presentation with no
package effect draw over the protected region beyond baseline. Because the
native baseline itself bounds the guarantee, capture safety is not claimed
beyond this measured bound.

Status after the 2026-12-09 closeout: crew-carry visual review approved by
the user (not redone); matched 8-pair timing (above) meets the adopted
relaxed no-material-regression gate in absolute frame-time terms with
cadence held and no drops, with strict ±3% parity waived by the recorded
2026-12-09 decision above; allocation-retry
and piece-by-piece combined capture verified; output-recreation soak shows
per-cycle receipts with zero stale draws and balanced tracked C++ owners,
with package GL names/bytes and driver reclamation explicitly unmeasured;
session-lock capture observed with unlock untested; protected capture
remains unqualified due to the bounded native-baseline sentinel column.
Native Construction is retained; no retirement is claimed here - retirement
remains a separate decision requiring its own gate.

Chunk 4 is closed as of 2026-12-09 under that waiver, subject only to
the explicitly unmeasured or bounded items named above (package GL
names/bytes and driver reclamation, session-lock unlock, and the
protected-capture native-baseline bound); none is claimed as passed.

### Burn phase-bounded timing and visual comparison

One warm, single-pair diagnostic on stock Hyprland 0.57.2 used NVIDIA GLES 3.2
on `/dev/dri/renderD129`, blur and shadow off, a 440×300 window at (96, 96),
and 2400 ms durations for both routes. It included one warmup and native A/A
controls alongside native/package trials. The table reports per-frame wall and
render-thread CPU time in milliseconds, p50/p95, with native and package sample
counts. Each phase is bounded to a common span; the tail starts after the
actual last Close body draw.

| Phase | Span | Native / package n | Native wall p50/p95 | Package wall p50/p95 | Native CPU p50/p95 | Package CPU p50/p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Open | 1.920 s | 116 / 112 | 1.009 / 3.510 | 1.212 / 11.689 | 0.945 / 2.121 | 1.191 / 3.077 |
| Close body, exploratory | 1.920 s | 114 / 114 | 2.042 / 10.106 | 2.337 / 5.410 | 1.601 / 3.380 | 2.280 / 3.603 |
| Aftermath tail | 2.036 s | 122 / 122 | 0.842 / 2.906 | 1.065 / 1.589 | 0.828 / 1.475 | 1.058 / 1.562 |

The interval runs from after the pre-draw `glFinish` to the terminal
`glFinish` at `RENDER_POST`; wall and thread CPU are draw-bounded, not present
timestamps or GPU-only execution time. Terminal finish has a wall measurement
only. Close body is exploratory: control B had 84 frames, below the 100-frame
threshold, and its wall p95 was 35.218 ms. Lower package p95 in Close or the
tail is not reliable evidence of a speedup. Two preliminary warm 1400 ms pairs
also had higher package Open medians but fewer than 100 samples per group and
were not admitted. Seeds were uncontrolled; there is only one adequately sampled
run, no throughput, cadence, full GPU execution, blur-on or motion timing
claim. The Mesa nested compositor aborted at startup (exit -6), before plugin
measurement; offscreen GLES 3.0 replay passing is not a live benchmark.
Analysis and raw trial profiles and provenance are in
`/tmp/burn-timing-final.TQOaKY/nvidia/`, including `reanalyzed-phases.json`.

Duration-matched 1800 ms NVIDIA blur-off recordings initially showed a bright
warm native rim around the advancing tear and much denser textured wallpaper
char, versus a ragged pale package edge and much fainter gridded tint. The
package visual ground Y inversion was corrected and checked through asymmetric
GLES replay; the diagnostic atlas was unaffected. In the corrected stock capture
(`/tmp/burn-final-check.DUbDUE/motion`), both aftermaths stayed by the former
window and cleared, but the pale rim and transparent, less textured scorch
remained distinguishable. At that time the perceptual gate was not met and no
independent human trial had been run; native retirement remained unauthorized.

### Subsequent Burn optimization stage

The current package uses an inline warm Open rim, a source-free composed
textured scorch and procedural particle shapes. The optional window-local
scorch veil defaults to zero opacity. Ground rendering instances only affected
cells with clips; Close retains the exact indexed 96×96 triangle geometry.
The diagnostic oracle still receives Open, but production does not use a
separate Open ground continuation. A separate Open ground rim was discarded
because of its live cost, and adaptive tessellation was discarded because it
did not satisfy strict parity.

At fixed replay tick 48, geometry size fell from 3,096,576 to 982,912
bytes (68.3% less), with zero replay uploads in both cases. This is a byte
count, not a render-time measurement. Offscreen replay passed on NVIDIA GLES
and Mesa GLES 3.0; it does not establish live perceptual or performance parity.
The final stock pair repeated the 2400 ms, 440×300 NVIDIA workload with native
A/A controls. These are output render-callback wall times, not GPU execution
or presentation latency:

| Phase | Span | Native / package n | Native p50 / p95 | Package p50 / p95 |
| --- | ---: | ---: | ---: | ---: |
| Open | 1.920 s | 115 / 115 | 1.007 / 1.523 ms | 0.761 / 1.740 ms |
| Close body | 1.920 s | 115 / 115 | 1.616 / 8.523 ms | 1.459 / 3.876 ms |
| Aftermath | 1.766 s | 106 / 106 | 0.713 / 2.248 ms | 1.006 / 2.996 ms |

The Close body was faster on both wall percentiles in this pair. Open was
faster at p50 but not at p95, and aftermath was slower on both. The single
pair does not qualify performance parity. Raw results are in
`/tmp/burn-recycle-timing.wd8zYI/results/`.

Matched 1800 ms stock recordings show a warm rim and a localized, textured
scorch that fades where the window was. Native still retains wallpaper print
and has a less uniform, less saturated burn front; the source-free package
does not sample wallpaper. The comparison is not an independent perceptual
pass. See `/tmp/burn-terminal-control.zKG9xK/tuned/aligned-comparison.png`.

The stock layer cache now reuses idle capacity as clipped layers change size.
The strict lifecycle run observed owner destruction, close-record end,
post-seal paint and promotion, complete retirement and a zero final background
difference with blur off and on (`/tmp/burn-recycle-live.ymsvfX/results/`).
There is no independent native fadeout-destruction receipt.

### Burn aftermath cost attribution

In a separate stock NVIDIA run with `--phase close --after-cost`, the
package's matched aftermath had median compositor-thread CPU time of
0.425 ms in the consumer update (guest, upload and enclosing target access),
0.082 ms in private-layer raster submission, and 0.017 ms in stock
compositing. These scopes omit part of the output callback and are not GPU
execution timings. Raw samples are in `/tmp/burn-after-attrib.2L5Q0s/results/`.

The package now visits only conservatively occupied cells, skips inactive
channels and avoids heat computations guaranteed to round to zero.
Matching seeded offscreen runs retained 96 drawn frames, 36,960 median
uploaded bytes and completion on tick 301. The original update CPU p50 was
0.184–0.312 ms in two trials; the sparse version measured 0.041 ms.

Two uninstrumented stock pairs after this guest change measured native
aftermath wall medians of 0.626 and 0.657 ms, versus 0.756 and 0.744 ms for
the package. Raw results are in `/tmp/burn-sparse-timing.ZB0FP7/results/`.
The guest win did not by itself establish native-relative parity.

Stock Hyprimate also avoids resetting the full GLES state twice on warmed
CPU-only continuation updates and material submissions that already use the
runtime graphics-state guard. It still uses the full wrapper for initialization
and GPU updates, and still validates the route, target attachments and
submission identity. The follow-up attributed run measured package update,
raster and composite CPU p50 of 0.109, 0.059 and 0.013 ms, respectively.

| Stock aftermath pair | Native / package samples | Native wall p50 / p95 | Package wall p50 / p95 |
| --- | ---: | ---: | ---: |
| Uninstrumented 1 | 111 / 111 | 0.603 / 1.273 ms | 0.758 / 4.165 ms |
| Uninstrumented 2 | 104 / 104 | 0.640 / 1.529 ms | 0.712 / 1.208 ms |
| Attributed | 116 / 118 | 0.757 / 3.772 ms | 0.652 / 1.152 ms |

The attributed pair was faster than its native comparison, but its two
native A/A control medians were 0.599 and 0.621 ms. The package did not
consistently beat native. Raw results are in
`/tmp/burn-warm-guard-timing.z5JTYZ/results/` and
`/tmp/burn-warm-guard-attrib.ELm2vJ/results/`. A standalone CPU-only continuation
update that does not enter generic raster target validation is a candidate
for further attribution; these measurements do not establish its savings.

After the stock guard change, `--require-detached` passed with blur off and
on (`/tmp/burn-final-after-live.X6wK2t/results/`). Both runs observed output
submission after sealing, terminal retirement and zero residual scorch.
Both GLES body replays and the ground oracle replay passed.

### CPU-only continuation experiment

Stock Hyprimate can run warmed buffer-only updates without borrowing a
scratch framebuffer. The host revalidates the owning context, the output
submission and the continuation tick around the callback. Cold and
GPU-backed updates still use the framebuffer path, and both modes use the
same paint and promotion checks. The experiment is opt-in via
`HYPRIMATE_CONTINUATION_BUFFER_UPDATE=1` or the benchmark's
`--continuation-update buffer`; the default is `framebuffer`.

On stock NVIDIA, the same plugin and package were measured with
`--phase close --duration-ms 2400 --after-cost` in both modes. Update CPU
p50 dropped from 0.114 ms (framebuffer) to 0.077 and 0.074 ms (buffer).
Raster CPU p50 was higher in the buffer runs (0.090 and 0.091 ms versus
0.059 ms). Median CPU across all three measured scopes, joined by
submission, was 0.190 ms versus 0.182 and 0.188 ms.

| Update path | Native / package samples | Native aftermath wall p50 / p95 | Package aftermath wall p50 / p95 |
| --- | ---: | ---: | ---: |
| Framebuffer | 115 / 115 | 0.599 / 1.190 ms | 0.663 / 1.025 ms |
| Buffer, pair 1 | 117 / 118 | 0.638 / 2.849 ms | 0.746 / 1.396 ms |
| Buffer, pair 2 | 121 / 120 | 0.562 / 3.708 ms | 0.633 / 2.746 ms |

These runs do not establish an end-to-end speedup or native parity. The
buffer route passed strict detached lifecycle checks with blur off and on,
with no built-in Burn draws or residual scorch. Raw bounded samples, stage
receipts and build/device provenance are in `/tmp/burn-cpu-only-final.HN5jAE/`.

**Raster follow-up.** Four counterbalanced Close-only trials on stock
Hyprland (framebuffer, buffer, buffer, framebuffer) joined 301 post-body
rasters to accepted submissions; 298 reused pooled images. Restricting
the comparison to reused 512×384 images gave these thread CPU medians:

| Update path, in run order | Samples | Raster total | GLES render callback | Stock composite |
| --- | ---: | ---: | ---: | ---: |
| Framebuffer | 54 | 74.79 µs | 33.04 µs | 16.19 µs |
| Buffer | 51 | 87.47 µs | 43.58 µs | 14.37 µs |
| Buffer | 46 | 79.56 µs | 38.21 µs | 13.87 µs |
| Framebuffer | 39 | 66.97 µs | 28.60 µs | 14.33 µs |

Most of the difference was inside the private GLES render callback, not
in layer allocation or the final composite. Stock trials used the same
binary, package and geometry, but not a controlled guest seed. The
fixed-seed offscreen replay on the same RTX 5060 Ti did not reproduce the
stock gap: render CPU p50 overlapped at 24–26 µs and separately timed
post-update `glFinish` cost 25 µs wall in both modes. All six replays
drew all 96 samples, completed at tick 301 and matched the final
measured RGBA checksum. These observations do not demonstrate a driver
stall or justify adding synchronization. Keep the buffer route opt-in.

Stock receipts are in `/tmp/burn-stock-raster-abba-v2/`; the exact-device
replay log is `/tmp/burn-raster-split-micro.log`. Stock detail requires
`HYPRIMATE_BURN_TAIL_COST=1` and `HYPRIMATE_BURN_RASTER_DETAIL=1`. The
offscreen replay accepts `--tail-cost --tail-update=framebuffer` or
`--tail-cost --tail-update=buffer`; `--tail-finish-after-update` is an
attribution probe only.

The earlier package-only stock runs in `/tmp/burn-live-verified.5fnzMq` recorded zero
built-in Burn frames in both blur configurations, including protected and
spanning Close. Package Open drew with blur off, and package Close and
aftermath cleanup were observed with blur off and on. The Move and Resize
stages recorded no package draw; the blur-on spanning Close was rejected at
the snapshot crop gate, not the later overlap gate. Secondary output removal
and recreation succeeded in both runs.

Those earlier stock runs used inner screencopy to observe the effect; they
do not qualify ordinary capture exclusion. Keep display evidence separate
from captures taken inside the test compositor. The stock display fixture
must show pixels after detachment and after retirement, not just a clean
terminal image. The capture fixture must show that a request made after
visible paint excludes it and that the reused copy buffer has been repaired.

The subsequent independent-display probe on the current source-built package
observed owner and fadeout expiry, a later detached draw and matching promoted
submission, then a visible outer difference and clean terminal output. A
separate inner-copy request revoked the scope and received a repair receipt;
its inner image and the repaired outer image matched the background. The outer
image was sampled after promotion but cannot be attributed to that exact
submission. The scoped receipts and fixture images are retained in the
[stock evidence index](evidence/burn-stock-closeout/ffa941b6e7/index.json);
they are not a complete qualification.

On the same current package, an unculled reference matched six sampled tail
frames byte-for-byte in both framebuffer and buffer update modes. At the next
sample the reference frame was fully transparent and the candidate emitted no
draw. This does not cover all field or particle edge cases. Separate single-pair
stock timing diagnostics did not establish a repeatable culling benefit or
native-relative performance. At that time motion review was still outstanding;
the generated blinded stills were not a motion assessment.

### Revised Burn closeout gates

Burn remains a portable package on stock Hyprland. Capture exclusion, lock
handling, output scope, stale-work rejection, protected Close fallback and
repair of already-painted pixels remain required; unsupported routes fail
closed and do not fall back to built-in Burn. Liquid and Construction retain
their separate open gates.

For display evidence, the correlated post-destruction draw and promotion, a
visible outer frame while the scope remains live, and a subsequent clean frame
are sufficient. They do not establish that the image came from one particular
submission. The retained output-removal case additionally observes old-scope
retirement, a clean recreated output, and a new output identity. The retained
lock and capture cases show their respective revocation and cleanup; deterministic
broker tests cover revocation and stale work separately from live replacement.

**Coverage-gap closure (2026-12-09) — per-item status.** The earlier stock GTK
close and retained-client unmap probes destroyed the owner before continuation
admission. The three items below were then addressed on stock Hyprland 0.57.2
(NVIDIA GLES 3.2, `/dev/dri/renderD129`, blur off unless stated); motion review
and performance gates were not re-run.

1. **Live-owner protection change after admission: exercised live.** The
   owner-revocation phase of `tests/nested/burn_package_evidence.py` now drives
   a mapped Move until a current-output acceptance receipt names the owner
   (`scoped observation accepted reason=current_output owner=5 revision=1`)
   while the window is live and unprotected, then toggles `no_screen_share` on
   that same live window. Observed: revocation
   `scoped observation revoked reason=owner_protected owner=5`, no staged or
   accepted continuation for that owner after the toggle, zero built-in Burn
   frames in the phase, and a subsequent Close taking the protected fallback
   (`result=2`). Unsupported/protected routes still fail closed without
   falling back to built-in Burn.
2. **Capture exclusion completeness: extended within the inner-screencopy
   transport; other transports remain out of scope.** `burn_capture_exclusion.py
   --second-capture-cycle` repeats the sealed-tail inner screencopy in the same
   private session after the first repair. Display (outer KWin) and capture
   (inner screencopy) evidence are recorded separately. Cycle 1: seal
   `owner=1`, capture revocation, repair at frame 394, visible promoted outer
   difference `[89,88,535,408]`, inner ROI/background differences null,
   terminal outer region clean. Cycle 2 (opened after that repair): seal
   `owner=2`, native fadeout expiry, capture revocation, repair at frame 789,
   promoted outer difference `[234,185,389,303]`, inner ROI/background
   differences null, terminal outer region clean, and no first-scope draw or
   promotion after its revocation. This qualifies repaired-buffer reuse for a
   later capture in the same session on this transport only; it does not
   extend to other capture/mirror transports, which were not re-exercised.
3. **Tail/particle edge cases: sampled scope recorded exactly; not exhaustive.**
   `BurnPackageReplay` now accepts `--seed=0x...`. The default seed and seed
   `0x1` pass the full replay, which compares package versus native material
   per tick in Open and in Close for both consume modes across all four
   directions (including ticks after the front is consumed), plus body-capture,
   veil, interruption and rounded-corner sections. Two further seeds
   (`0x42`, `0x123456789abcdef0`) pass every package-versus-native comparison
   up to the veil section, then fail that section's sampling precondition —
   no `DRAW` tick with front progress 0 at the replay `DT` — with no mismatch
   reported; that precondition is seed-sensitive fixture calibration, not an
   observed product divergence. The rounded-corner probe now retries later
   ticks for a visible corner instead of requiring one at the first eligible
   tick (the end-of-loop `*_rounding_checked` requirements remain). Passing
   `burn-ground-tests`, `burn-dynamics-tests` and `burn-ground-routed-tests`
   cover the named edge cases deterministically: workspace-shifted drags burn
   no cross-workspace path, subpixel and repeated identical stamps are
   idempotent, slow/fast/subdivided tick cadences agree, clinging flakes keep
   a fixed source through reversal/cancel, expansion reveals nothing while
   shrinking on any side exposes its own strip, a saturated particle pool does
   not stop deposition, sources stay screen-logical across outputs, hidden
   workspaces age without discard, and movement healing does not alter a
   closing scorch at the same position. Residual limitation: the earlier
   six-frame culled-versus-unculled ground probe is not a checked-in test and
   was not re-run or extended; tail coverage beyond the configurations above
   (e.g. other seeds in the veil section) remains unsampled.

**Burn motion review: complete.** The user approved Open and found the updated
Close and Move comparison videos satisfactory. The review used blur-off stock
Hyprland recordings and judged convincing similarity, not pixel equality.
There is no separate implemented Burn Resize effect, so Resize is not a visual
review gate. The recordings are retained locally under
`.project-manager/evidence/burn-open-body-final/` and
`.project-manager/evidence/burn-current-review/`; they are not shipped evidence.
This sign-off does not qualify unsupported routes or authorize native retirement.

The previously attributed single pair measured package aftermath wall p50
0.652 ms versus native 0.757 ms, while native A/A controls were 0.599 and
0.621 ms. Instrumentation, uncontrolled seeds and run-to-run variation prevent
a general parity claim. No further performance optimization or extensive
benchmarking is required absent a regression.


The stock design separates simulation lifetime from permission to paint.
A package requests the capability, but Hyprimate admits only an approved
procedural observation on the owning output, then authorizes each live
submission separately. It does not carry the window image, the fadeout
texture, or window-guest memory into the detached renderer. The limited
observation (including bounds and procedural parameters) is still treated as
private. Ordinary capture and mirrors require a supported, version-checked
stock copy path; on that path a copy request retires the observation and
requires full-output repair before copying a previously painted buffer.
Missing copy enforcement disables detached observation rather than falling
back to native Burn or a private compositor ABI. These are implementation
requirements, not live qualification results.

The route rejections in the earlier stock lifecycle logs include session
lock and the explicit unsupported zoom case (including the animation back
to normal zoom). Neither denial implies that the continuation is reusing an
expired submission, and neither is a reason to relax the route predicate.

Reproduce with an already staged Burn package and a stock-built Hyprimate
plugin, substituting absolute paths and the available render node:

```sh
python3 tests/nested/window_package_bench.py --style burn \
  --manifest /absolute/path/to/effect.json --plugin /absolute/path/to/hyprimate.so \
  --render-node /dev/dri/renderD129 --output /tmp/burn-timing \
  --pairs 1 --warmup 1 --duration-ms 2400
python3 tests/nested/burn_motion_compare.py /tmp/burn-motion \
  --plugin /absolute/path/to/hyprimate.so --render-node /dev/dri/renderD129 \
  --package /absolute/path/to/effect.json
python3 tests/nested/burn_package_evidence.py /tmp/burn-evidence \
  --plugin /absolute/path/to/hyprimate.so --render-node /dev/dri/renderD129 \
  --package /absolute/path/to/effect.json --blur both --mode both --require-detached
python3 tests/nested/burn_perceptual_compare.py /tmp/burn-perceptual \
  --input /tmp/burn-evidence
python3 tests/nested/burn_capture_exclusion.py /tmp/burn-capture2 \
  --capture-exclusion --second-capture-cycle \
  --plugin /absolute/path/to/hyprimate.so --package /absolute/path/to/effect.json \
  --render-node /dev/dri/renderD129
build-wasm/shader-burn-package-replay /absolute/path/to/effect.json --seed=0x1
```

These commands collect new observations, not the identical uncontrolled seeds
or a guarantee of the recorded results. The perceptual comparison consumes
the staged evidence; review recordings in motion independently rather than
treating generated image comparisons as a perceptual pass.

## Execution

1. Inventory the existing package manifests, assets, host capabilities and
   evidence harnesses for each case below. Identify the actual selection,
   capture, blur and output-ownership paths before changing a package. Keep
   work package-local except for the stock Hyprimate Burn changes already
   described; record other unavailable capabilities as limitations instead.
2. Implement or simplify package behavior within those capabilities. Preserve
   safe interruption, resource cleanup and the host's existing fallback when
   a source, authorization or output is unavailable. Never fabricate an
   authorization, source image or successful receipt.
3. Capture matched native and package runs on NVIDIA GLES 3.2 and Mesa GLES
   3.0 where available. Use the same driver, output geometry and scale, scene,
   source, event sequence, settings, durations and seed where available.
   Record versions, hardware, hashes, configuration, commands, timestamps,
   observations and raw captures. Use fresh native controls; historical
   captures are references, not matched performance baselines.
4. Compare representative phases and complete recordings in motion, including
   handoffs and settled endpoints. Judge whether an untrained observer would
   recognize the same effect; record visible differences and the reviewers'
   assessment. Pixel metrics may diagnose differences but are not a parity
   gate. Confirm correct ownership, no stale content, and cleanup separately.
5. Measure native and package on matched representative workloads on each
   backend, including the complete effect path, not just solver time. Match
   driver, output geometry and scale, scene, source, event sequence, settings,
   durations and seed where available. Record warmup, sample counts, measurement
   method and comparable frame-time distributions (including p50/p95), plus
   CPU/GPU cost where measurable. Report raw values and pair-level ratios, not
   only pooled summaries. Liquid retains its strict gate: the package must be
   at least as fast as native on the matched workload. Construction uses the
   practical no-material-regression gate: strict per-metric parity is not
   required; judge paired native/package deltas against observed native/native
   variation controls. An isolated ratio above 1, or a difference within that
   variation, is not by itself a regression; a repeatable, material
   deterioration beyond control variation in frame-time/cadence or resource
   cost fails. Construction performance passes only when matched complete-path
   measurements show no material regression. If controls or data cannot
   distinguish regression from noise, leave performance unqualified rather
   than call it a pass. A missing measurement or incomparable run is not a
   pass. Optimize package-local code and repeat as needed. For Burn, the revised
   closeout gates above supersede this performance qualification and
   optimization requirement.

## Case matrix

For every effect exercise Open, Move, Resize and Close, including interruption
and handoff, concurrent instances and output changes where applicable.
Exercise blur on/off and compositor capture enabled/disabled where the host
and harness expose them; distinguish unavailable configurations from passes.
Record actual selection and whether the package, native path or compositor
fallback rendered each case. Use protected or unusable sources only to verify
the existing safe fallback, never to bypass capture policy.

### Liquid

* Cover opening, translation, resize, retimed opening, interrupted Open-to-Move
  and Open/Move-to-Close, including retained-source continuity and final
  cleanup. Exercise both origin-edge and recentered close.
* Investigate recentered-close authorization using the existing host path.
  Qualify it only when an actual live close is authorized and rendered with
  the correct retained source; otherwise record the pinned compositor and
  host limitation and observed fallback. Do not implement an authorization
  path in the host or assume a newer version supports it without evidence.
* Run the blur/capture combinations and record whether native blur and
  compositor capture actually participate. If unavailable or unsupported,
  document the affected cases rather than treating offscreen replay as proof.

### Burn

* Cover window-local opening, movement, close, interruptions and healing. A
  separate Burn Resize effect was not implemented and is not a visual review
  gate. Exercise repeated windows, concurrent instances, workspace switches,
  output origins and output removal/recreation where applicable.
* Determine whether existing package resources can represent heat and damage
  across window lifetimes on the same output/workspace. Demonstrate persistence
  and isolation only if supported; otherwise document window-local scope.
* Identify the actual background available to the package and compare its
  treatment of wallpaper, lower scene, occlusion and retained fadeout with
  native. Record any unavailable sampling rather than substituting a fake
  background.
* Exercise debris lifetime through close and output retirement. The stock
  source-free current-output continuation has the scoped live evidence above,
  but is not a wallpaper lease or proof of native-equivalent detached paint.
  Claim that equivalence only when ownership, sampling, clock and live evidence
  support it. Apply the common blur and capture matrix, including safe fallback.

### Construction

* Exercise opening, worker carry, movement, intact resize, regional close,
  tiled opening, interruptions and event handoffs. Compare per-region live
  client rendering and staggered implosion in motion, not only settled frames.
* Extend the existing scoped package blur evidence as needed: compare matched
  native and package runs with blur on/off, including changing pre-blur
  opacity where supported, and capture enabled/disabled. State exactly which
  transports and cases were observed; do not conflate the native blur
  baseline with the package receipt.
* Exercise output removal and recreation during an active effect, then
  confirm retirement, correct ownership and resource cleanup without stale
  draws or crashes. If the host or harness cannot establish ownership or
  resource behavior, record that case as unverified rather than passing it.

## Gates and deliverables

For each effect, backend and case, publish a table with **pass**, **fail**,
**unsupported**, or **not run**, the renderer/fallback observed, evidence
links and limitations. For Liquid and Construction, a pass requires the
applicable live lifecycle, blur/capture and output cases, perceptual comparison,
safety/cleanup evidence, and the applicable matched-native performance gate
(strict no-slower-than-native for Liquid; no material regression for
Construction). Burn uses the revised closeout gates above. Offscreen or replay
evidence supports only the scenarios it exercises. Missing hardware, host
capability, harness coverage or timing data remains explicitly unqualified.

Deliver the applicable package and stock-host changes, reproducible commands
and evidence artifacts (observations, matched captures and timing summaries).
Update qualification records only where permitted by the assigned scope,
preserving the distinction between case qualification and native retirement.
Identify every limitation and any remaining unrun gate; do not prescribe
compositor implementations or commits.
