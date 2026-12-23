# Brief A — Cloth v3 qualification

**Agent:** `mid-level-developer` — the queue scheduling fix is a well-scoped race/ownership edit; the rest is evidence capture and comparison.

**Subagents to spawn (via `task`):**
- `intern-developer` × 2: one for NVIDIA GLES 3.2 evidence runs (Open/Close/Move/Resize), one for Mesa GLES 3.0 evidence runs. Each runs the existing evidence scripts (`tests/nested/cloth_move_evidence.py`, `cloth_resize_evidence.py`, `cloth_transition_evidence.py`) and produces capture directories + observations JSON. The parent verifies results and writes up the qualification summary.
- No senior subagents needed. If a queue scheduling fix is required, the parent handles it directly (it's small and well-scoped).

## Objective

Qualify the opt-in Cloth worker packages (Move, Resize, Open/Close transition) against the native Cloth reference on both NVIDIA GLES 3.2 and actual Mesa GLES 3.0, closing the named open blockers. If all gates pass, mark Cloth as qualified for retirement in the docs; otherwise document the exact remaining gaps with evidence.

## Current state (from docs)

- The v3 packages share the native solver:
  - Move: `examples/shaders/wasm-cloth/`
  - Resize: `examples/shaders/wasm-cloth-resize/`
  - Open/Close: `examples/shaders/wasm-cloth-transition/`
- They publish a bounded Cloth-owned checkpoint (last successfully drawn pose + velocity). Open-to-Close retains the last drawn checkpoint rather than speculative work.
- The transition package uses the shared gathered-curtain and screen-edge transition solver, including the bounded obstacle snapshot.
- **Open blockers (explicitly stated in `docs/unified-runtime.md`):**
  - New cross-backend pose/RGBA, fuel/fault, and private NVIDIA lifecycle qualification is still required before claiming parity or retirement.
  - Earlier v1/v2 measurements are historical, not qualification of v3.
  - Held Move/Resize with fade-on coverage remains open: the scripted Move case hit the worker queue limit and fell back before its predecessor check; the fade-on case exhausted the movement worker's queue and lost its predecessor before Close.
  - A held Move recording showed a wallpaper-only frame between the accepted Move and first Close, even though the two owning poses matched. The cross-package worker starts only after the verified snapshot is bound; its pending interval needs the authorized predecessor pose, not a wider image tolerance.
- The native reference is re-deterministic: 1,874 displayed-state samples compared with the frozen fixture (`/tmp/hyprimate-unified-vimZxv/cloth-native-deterministic/`), covering three opening durations, movement/reversal, resize and option changes, movement-to-close handoff, and clear/obstructed closes at each monitor edge.

## Scope

### In scope
1. **Cross-backend pose/RGBA qualification for v3:**
   - Run the Cloth transition package replay on NVIDIA GLES 3.2 and Mesa GLES 3.0 (exact, via `MESA_GLES_VERSION_OVERRIDE=3.0`, `LIBGL_ALWAYS_SOFTWARE=true`).
   - Compare seeded poses and RGBA against the native reference using the tolerances in `src/window/cloth/tests/ClothReplay.md`.
   - Cover: Open, Close, Move, Resize, Open-to-Close handoff, interrupted Open-to-Close, held Move/Resize.
2. **Fuel/fault qualification:**
   - Verify fuel exhaustion, host-call budget exhaustion, and trap handling for the v3 modules on both backends.
   - Confirm a failing module retires the instance through the safe presentation policy without corrupting other effects.
3. **Private NVIDIA lifecycle witnesses:**
   - Run the private Hyprland harness (`tests/nested/cloth_transition_evidence.py`, `cloth_move_evidence.py`, `cloth_resize_evidence.py`) with fade on and off.
   - Cover: fresh Open, fresh Close, interrupted Open-to-Close, held Move→Close, held Resize→Close, Move/Resize interruption of Open.
   - Verify the last-accepted-serial handoff: Close must select the last scene-accepted Move/Resize serial on the same output and owner generation.
4. **Worker queue pressure:**
   - Investigate the queue-limit failures observed in the held Move/Resize fade-on cases. Determine whether this is a scheduling bug, a budget misconfiguration, or an inherent limitation of the v3 worker profile.
   - If fixable within the existing bounded v3 motion scheduling exception (`docs/wasm-effects.md#window-worker-profile-v1`), fix it and re-qualify.
   - If not fixable without changing the worker profile contract, document it as a scoped limitation with evidence.

### Out of scope
- Changing the native Cloth solver or renderer.
- Changing the package manifest format.
- Adding new events (minimize, restore, focus).
- Cloth on fractional/scaled capture beyond what the native reference covers (the native reference uses integral 690×385 resize; match that).

## Relevant files

### Source (read to understand current implementation)
- `src/window/cloth/ClothSimulation.cpp` / `.hpp` — native solver
- `src/window/cloth/ClothWorkers.cpp` / `.hpp` — native worker publication
- `src/window/cloth/ClothPlayback.cpp` — fixed-step playback
- `src/window/shared/SheetRenderer.cpp` — shared sheet rendering
- `src/shader/GlesRuntime.cpp` / `.hpp` — package runtime (WASM stages, compute, raster)
- `src/wasm/WindowWorker.cpp` — WASM worker bridge
- `src/shader/Package.cpp` / `.hpp` — package loading and validation

### Example packages (the candidates under test)
- `examples/shaders/wasm-cloth/effect.json` + assets
- `examples/shaders/wasm-cloth-resize/effect.json` + assets
- `examples/shaders/wasm-cloth-transition/effect.json` + assets

### Tests and harnesses
- `src/window/cloth/tests/ClothTransitionPackageReplay.cpp` — v3 transition replay test
- `src/window/cloth/tests/ClothPackageReplay.cpp` — Move/Resize replay
- `src/window/cloth/tests/ClothReplay.md` — replay procedure and tolerances
- `tests/nested/cloth_transition_evidence.py` — private lifecycle witness
- `tests/nested/cloth_move_evidence.py` — Move evidence
- `tests/nested/cloth_resize_evidence.py` — Resize evidence
- `tests/nested/run.sh --style cloth` — private window visual exploration

## Acceptance criteria

For each of the following, produce evidence (capture directory + observations JSON) on **both** NVIDIA GLES 3.2 and Mesa GLES 3.0:

1. **Pose/RGBA parity:** Seeded pose comparison matches within the tolerances defined in `ClothReplay.md` for Open, Close, Move, Resize, and Open-to-Close handoff.
2. **Lifecycle:** Private Hyprland witnesses show correct event sequencing (Open→Move→Close, Open→Resize→Close, interrupted cases) with the last-accepted-serial handoff. No native fallback during qualified cases.
3. **Fade on/off:** Both fade modes produce visually continuous handoffs within the one-code RGB tolerance for matching poses (as established by the lossless live Open-to-Close sequence).
4. **Fault isolation:** A fuel-exhausted or trapping module retires the instance; the compositor applies the safe fallback; other effects are unaffected.
5. **Queue pressure:** Either the held Move/Resize fade-on cases now pass, or the limitation is documented with a concrete root-cause analysis and evidence of why it cannot be fixed within the v3 profile contract.

## Deliverables

1. Updated `docs/unified-native-matrix.md` — Cloth section: mark qualified sub-cases, document remaining gaps with evidence links.
2. Updated `docs/unified-runtime.md` — Cloth section: update qualification status.
3. New capture directories under `/tmp/hyprimate-cloth-v3-<date>/` (or similar) with observations JSON and contact sheets.
4. If any code changes are needed (e.g., queue scheduling fix), commit them with a clear message referencing this brief.

## Outcome (2026-12-09)

Prompt 13's remaining subgap is closed: the stock Hyprland 0.57.2 fade-on
runs (fresh Close, interrupted Open-to-Close, Move-to-Close, Resize-to-Close)
and the full transition replay passed on 2026-12-08, and the held
Move-to-Close fade-on rerun on 2026-12-09 captured the first confirmed Close
marker immediately after the last accepted Move marker, with same-pose
continuity under the fade-on flat-relative predicate and exact final erasure
outside the receipt marker (NVIDIA GLES 3.2). See the Cloth passage in
[unified-runtime](../unified-runtime.md#references-and-retirement-gates). Still
open and not claimed here: host-call-budget injection and current private
lifecycle evidence. The native implementation remains retained; this brief is
near complete, not a retirement qualification.
