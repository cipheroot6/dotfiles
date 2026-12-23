# Brief B — Paper crumple extension

> **Status: completed (2026-12-01).** All five acceptance criteria are met on NVIDIA GLES 3.2 and Mesa GLES 3.0; see [Outcome](#outcome) for results and the user-approved deviations from this brief's scope.

**Agent:** `intern-developer` — test matrix execution plus a small handoff edit. Clear contract, no open design decisions.

**Subagents to spawn (via `task`):**
- `intern-developer` × 2: one for NVIDIA GLES 3.2 evidence runs (scale/quality/seed matrix), one for Mesa GLES 3.0 evidence runs. Each runs the existing evidence scripts and produces capture directories + observations JSON. The parent verifies results and writes up the qualification summary.
- If a runtime handoff edit is needed, the parent handles it directly (it's small). No senior subagents needed.

## Objective

Extend the Paper crumple package qualification beyond its current scoped coverage (integral scale 1, ≤640 faces, Low/Medium quality) to either full parity with native Paper or a clearly documented scope limit. Close the Move/Resize state handoff gap so that all four window events share a coherent continuation path.

## Current state (from docs)

- The Paper crumple package (`examples/shaders/wasm-paper-crumple/`) uses worker v3 with:
  - Transparent Open preparation
  - Last-successfully-drawn Open checkpoints
  - Close continuation
  - Covers Open and Close at integral scale 1, bounded to 640 physical faces
  - Does not model native adaptive quality
- Move (`examples/shaders/wasm-paper-worker/`) and Resize (`examples/shaders/wasm-paper-resize/`) publish a bounded geometry-only PIH1 v2 handoff only after the matching owner draw succeeds; interrupted Close consumes that displayed grid rather than restarting flat.
- **Qualified so far:**
  - Low and Medium each passed 35 same-serial native/package raster comparisons on NVIDIA GLES 3.2 and actual Mesa GLES 3.0, both paths completing at serial 202.
  - Fresh-flat and interaction-seeded Close passed the original raster limits on both GLES backends, including exact erasure, direct checkpoint reversal, and rejection of malformed/truncated/wrong-serial PIH1 v2 records.
  - A concurrent Low-quality offscreen replay passed on both backends: two distinct synthetic predecessors overlapped, the survivor kept drawing after the first retired, and both erased exactly.
- **Open blockers (explicitly stated in `docs/unified-native-matrix.md`):**
  - Native blur, fractional/scaled capture, High quality, and every seed remain unqualified.
  - Move's private intermediate raster targets and Resize's synchronous producer still do not meet the current worker bridge requirements.
  - Move and Resize do not transfer state to each other.
  - The private 60 Hz lossless-video witness for fresh, visible-Open, active-Move and active-Resize Close predates the exact scene-acceptance gate; it showed recognizable folds but cannot qualify current handoffs.
  - The stock Open-to-Close offscreen replay covers rollback to an earlier draw with a newer worker pose ready but not drawn; actual stock presentation remains unverified.

## Scope

### In scope
1. **Quality and scale extension:**
   - Qualify High quality on both GLES backends (if the solver supports it within the package budget). If High quality exceeds the bounded face limit or performance budget, document the exact threshold and why it cannot be expressed in the package format without changing the runtime.
   - Qualify fractional/scaled capture: run Open/Close at non-integral scales (e.g., 1.5×, 0.75×) and compare against native on the same driver. The native reference uses a 620×620 sheet at integral scale; extend to at least two fractional scales.
   - If fractional scaling requires runtime changes (e.g., face count scaling, UV remapping), implement them in the runtime (not the package) and document the change.

2. **Seed coverage:**
   - The current qualification uses specific seeds. Run a broader seed sweep (at least 10 distinct seeds) on both backends for Open and Close at Low/Medium quality.
   - Verify that the seeded RNG in the WASM worker produces deterministic poses matching native for each seed.

3. **Move/Resize state handoff:**
   - The current design has Move and Resize publish independent PIH1 v2 grids that the crumple package consumes. They do not transfer state to each other (e.g., a Move followed by a Resize starts from the Move's last drawn pose, not from a combined state).
   - Determine whether this is acceptable for visual continuity or whether a unified handoff is needed. If a unified handoff is needed:
     - Design the state transition protocol (which fields are carried, how the grid is updated, how the checkpoint serial advances).
     - Implement it in the worker packages and the runtime bridge.
     - Qualify Move→Resize, Resize→Move, Move→Close, Resize→Close on both backends.
   - If the current independent-handoff design is sufficient for visual continuity (verify with a private compositor witness), document that decision with evidence.

4. **Stock presentation verification:**
   - Run the stock Open-to-Close sequence in a private Hyprland session with the exact scene-acceptance gate (not the synthetic predecessor). Verify that the interrupted Close consumes the correct displayed grid and does not restart flat.
   - Use `tests/nested/paper_close_package_evidence.py` and `tests/nested/paper_delivery.py` if they support this; otherwise extend them.

### Out of scope
- Changing the native Paper solver or renderer.
- Adding new events (minimize, restore, focus).
- Paper with adaptive quality (the native solver adjusts face count based on complexity; the package is bounded to 640 faces). If the gap between bounded and adaptive quality is visually significant, document it as a scoped limitation rather than trying to replicate adaptive quality in WASM.

## Relevant files

### Source
- `src/window/paper/PaperLiveStyle.cpp` / `.hpp` — native Paper style
- `src/window/paper/PaperRenderMesh.cpp` / `.hpp` — mesh management (face splitting/collapsing)
- `src/window/paper/PaperMaterial.cpp` / `.hpp` — material (shadow/light maps, self-occlusion)
- `src/window/paper/PaperWorkers.hpp` — native worker definitions
- `src/shader/GlesRuntime.cpp` / `.hpp` — package runtime
- `src/wasm/WindowWorker.cpp` — WASM worker bridge
- `src/shader/Package.cpp` / `.hpp` — package loading

### Example packages
- `examples/shaders/wasm-paper-crumple/effect.json` + assets (Open/Close)
- `examples/shaders/wasm-paper-worker/effect.json` + assets (Move)
- `examples/shaders/wasm-paper-resize/effect.json` + assets (Resize)

### Tests and harnesses
- `tests/nested/paper_close_package_evidence.py` — Close package evidence
- `tests/nested/paper_delivery.py` — Paper delivery harness
- `tests/nested/paper_cadence.py` — cadence measurement
- `src/window/paper/tests/` — native Paper tests (read for reference tolerances)

## Acceptance criteria

For each of the following, produce evidence on **both** NVIDIA GLES 3.2 and Mesa GLES 3.0:

1. **Quality:** High quality is either qualified (with raster comparison within tolerance) or documented as exceeding the package budget with a concrete measurement showing why.
2. **Scale:** At least two fractional scales are qualified with native/package raster comparison on the same driver. If fractional scaling requires runtime changes, those changes are implemented and tested.
3. **Seeds:** At least 10 distinct seeds show deterministic pose matching between WASM worker and native solver for Open and Close.
4. **Move/Resize handoff:** Either a unified handoff is implemented and qualified, or the independent-handoff design is documented as sufficient with private compositor evidence showing visually continuous transitions.
5. **Stock presentation:** The stock Open-to-Close sequence in a private Hyprland session shows correct interrupted Close behavior (no flat intermediate frame) with fade on and off.

## Deliverables

1. Updated `docs/unified-native-matrix.md` — Paper section: mark qualified sub-cases, document remaining gaps.
2. Updated `docs/unified-runtime.md` — Paper section: update qualification status.
3. New capture directories with observations JSON and contact sheets.
4. If runtime changes are needed (fractional scaling, unified handoff), commit them with clear messages referencing this brief.

## Outcome

Completed 2026-12-01 in `b7589b7`, `85d379f`, `79a1e09` and a follow-up README/Resize commit. Current results live in the Paper sections of [unified-native-matrix.md](../unified-native-matrix.md) and [unified-runtime.md](../unified-runtime.md).

| Criterion | Result |
|---|---|
| 1. Quality | High qualified for seeds 1–10 on both backends after raising the package limit to 1,006 faces (native High topology bound) and adding a safe final flattening phase to the native solver. |
| 2. Scale | 0.75× and 1.5× qualified for crumple Open/Close (Low, seed 41) on both backends. The cross-package Move/Resize→Close bridge remains scale 1. |
| 3. Seeds | Low, Medium and High seeds 1–10 match native per serial on both backends. |
| 4. Move/Resize handoff | Unified PIH1 v3 handoff (geometry + solver snapshot); Move↔Resize continue bit-for-bit; Move→Close and Resize→Close qualified offscreen and live. |
| 5. Stock presentation | Interrupted Open→Close and Move→Close pass live on stock (best-effort) and patched (exact) Hyprland, fade on and off, with no flat frame. |

Deviations from this brief, approved by the user during the session:

- The native Paper solver changed (out of scope above): `PaperInteraction` snapshot/restore and the High final flattening phase. Trajectories that completed before are bit-identical.
- A generic presentation-checkpoint API for every window-worker package (stock best-effort present pairing, exact receipts on a patched host), cooperative worker fuel continuation with an overload stretch policy, and a private Hyprland scene-receipt patch (`tests/nested/fixtures/continuation_witness/hyprland-0.57.2-scene-receipt.patch`, transition aid only).
- A shared-libm cutover for throughput was tried and reverted after a rendered-artifact check; only the inline three-argument `hypot` was kept.

Remaining gaps: Close cadence under CPU load (WASM ≈1.7× native per slice, and native itself exceeds the real-time slice late in Close), and native blur. Paper Move and Resize to Close at fractional scale (0.75, 1.25 and 1.5, fade off and on) is verified in a private nested Hyprland session on NVIDIA and, with snapshot sampling, on Mesa llvmpipe GLES 3.0 in the private vkms guest (lifecycle and visual evidence, not phase-matched parity): see [unified-native-matrix.md](../unified-native-matrix.md). Re-measured 2026-12-06 after the Dec 5 throughput changes: late-Close (serials 1057–1120) is still 1.69–1.71× native, so the gap is unchanged; see the Paper sections of [unified-native-matrix.md](../unified-native-matrix.md).
