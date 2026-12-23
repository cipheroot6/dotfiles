# Brief C — Swarm full event coverage

## Status: complete — accepted outcome

All six acceptance items below are complete within the documented native
window-event scope. The user accepted the two small remaining NVIDIA p95
differences as non-blocking and approved closing this plan.

| Accepted strict-timing exception, RTX 5060 Ti | Package p95 above native |
|---|---:|
| Open, 440×300 | 86.366 µs |
| Move, 440×300 | 4.739 µs |

The original timing gate was not changed: the last timed renderer passes
8/10 NVIDIA p95 cases and 10/10 Mesa timing cases. Plan completion records
the accepted exceptions, **not** a claim that strict NVIDIA timing parity
passed. Marginal angle-math tuning was measured and removed.

Final validation includes 6,145 bitwise CPU-state snapshots per variant
across four math modes and a frozen-source guest, 148 native-raster
comparisons per backend, malformed-input/quota/security tests, 32 live
Move-only workloads, and real two-window Move→Close at scales 1 and 1.25.
The latter verifies fractional device-pixel origins without fallback,
survivor rearming and wallpaper erasure. The retained final package is
byte-identical to that validated package.

The user-approved raster policy permits maximum RGBA error 8/255, mean
per-pixel maximum error 0.25/255, and at most 0.001 of pixels exceeding
5/255; fully empty native frames still require exact-zero output. Binary64
physics/RNG equality, source admission, execution quotas and lifecycle
checks remain unchanged.

See the [qualification and rendering contract](../unified-runtime.md#swarm-full-event-qualification)
and [capability matrix](../unified-native-matrix.md) for evidence and limits.
Resize alone does not start native Swarm movement; active resize is covered.
Native Swarm has no workspace style, so no workspace animation was added.
Fractional capture extents remain unqualified. The shared target extent helper
accepts them and truncates to whole pixels; the Close bridge and native Swarm
surface retain integral-size constraints. Monitor scale is fixed per lifecycle.
This completion does not authorize native-renderer retirement.

## Original execution brief

**Agent:** `mid-level-developer` — fractional placement and workspace motion require understanding of coordinate mapping in the package runtime; RNG continuity verification is script-driven.

**Subagents to spawn (via `task`):**
- `intern-developer` × 2: one for NVIDIA GLES 3.2 evidence runs (Resize, fractional placement, workspace motion), one for Mesa GLES 3.0 evidence runs. Each runs the existing evidence scripts (`tests/nested/swarm_open_evidence.py`, `swarm_close_evidence.py`, `swarm_move_evidence.py`) and produces capture directories + observations JSON.
- The parent handles: coordinate mapping understanding, RNG continuity verification (script-driven), and any runtime edits for fractional scaling or workspace motion. No senior subagents needed.

## Objective

Qualify the Swarm package candidate for all window events (Open, Close, Move, Resize) and workspace motion, closing the named open blockers: Resize, fractional/scaled placement, and workspace motion. Verify continuous agent state and RNG continuity across interrupted Open-to-Close transitions, and exact docking after translation.

## Baseline state (before implementation)

- The Swarm candidate (`examples/shaders/wasm-swarm/`) has verified:
  - Integral fixed capture and the exact settled endpoint.
  - Seeded standalone replay matched 95 published Open poses and, for a 40-tick held translation followed by release, 139 Move poses with natural regrouping on the same tick, on NVIDIA GLES and actual Mesa GLES 3.0.
  - Eight phase-matched raster samples used the original spider atlas and a premultiplied asymmetric client. Worst channel deltas were 5/255 on NVIDIA and 1/255 on Mesa.
  - Private Open and held-pointer Move runs exercised visible assembly/deformation and exact settled endpoints with no fallback.
  - Fresh and retained Open/Move-to-Close additionally matched native meshes and sampled frames on both drivers.
- Previously open blockers (explicitly stated in `docs/unified-native-matrix.md`), now resolved:
  - Resize, fractional-origin/scaled placement and workspace motion are qualified. Fractional capture extents are not (see Status). Workspace tails do not apply: Swarm has no native workspace style.
  - Swarm needs continuous agents and RNG state across an interrupted open-to-close transition, and exact docking after translation.
  - Its source-over tiles, additive material and destination-alpha sprite passes need a rendering contract as well as bounded instancing.
  - The Open port still needs to publish exact texture, mesh, and blend stages, including the native `2 × rounded width + 2` layer and its standing-half field; the edge-set ABI supplies its seeded spawn sides.
- Native Swarm: CPU seeded flock, spatial interaction and tile homes; fixed 1/120 s steering, up to 400 agents; held drag can wander until release. Rendered as capture tiled among agents plus instanced creature sprite artwork with embedded sprite assets and optional surface presentation.

## Scope

### In scope
1. **Resize qualification:**
   - The native Swarm does not trigger movement on resize alone (resize-only is not a movement trigger), but resize changes the input geometry (capture size, tile layout).
   - Qualify: Open at a resized capture size, Move during a resize, Resize during an active Move, and Close after a resize.
   - Compare against native on both GLES backends with seeded poses and RGBA comparison.
   - Verify that the tile layout adapts correctly to the new capture size without agent state loss.

2. **Fractional/scaled placement:**
   - Qualify Swarm at non-integral scales (e.g., 1.5×, 0.75×) for Open and Close.
   - Verify that agent positions, tile sizes, and sprite scaling are correct at fractional scales.
   - If the package format cannot express fractional scaling without runtime changes, implement those changes in the runtime and document them.

3. **Workspace motion:**
   - The native Swarm is a window style; workspace motion (workspace transition) is a separate event.
   - Determine whether Swarm should participate in workspace transitions at all. If yes:
     - Design the workspace motion behavior (do agents follow the workspace, or do they stay fixed to the window?).
     - Implement it in the package and qualify against native (if native has a workspace motion path for Swarm).
   - If native Swarm does not have a workspace motion path, document that decision.

4. **RNG continuity across interruptions:**
   - Verify that an interrupted Open-to-Close transition preserves agent positions, velocities, and RNG state correctly.
   - The agents should continue from where they left off, not restart from the initial formation.
   - Test: Open → Move (partial) → Close. Verify that the Close animation starts from the current agent positions (not the initial formation).
   - Compare against native on both backends.

5. **Rendering contract:**
   - The docs note that source-over tiles, additive material, and destination-alpha sprite passes need a rendering contract.
   - Document the exact blend modes, layer order, and texture format requirements for each pass.
   - Verify that the package's rendering stages match the native rendering stages in terms of visual output (not necessarily identical GL calls).

6. **Bounded instancing:**
   - Verify that the instance count is bounded by the declared maximum (400 agents) and that the draw count is correctly updated when agents are inactive.
   - Test with fewer than 400 active agents to ensure zero-draw or partial-draw works correctly.

### Out of scope
- Changing the native Swarm solver or renderer.
- Adding new events beyond what native supports.
- Changing the sprite asset format.

## Relevant files

### Source
- `src/window/swarm/Swarm.hpp` / `.cpp` — native Swarm (solver, agents, spatial interaction)
- `src/window/swarm/SwarmRenderer.cpp` / `.hpp` — native rendering (tiles, sprites, instancing)
- `src/window/swarm/SwarmSpriteLoader.cpp` / `.hpp` — sprite asset loading
- `src/window/swarm/SwarmGeometry.hpp` — shared geometry (extracted from native)
- `src/shader/GlesRuntime.cpp` / `.hpp` — package runtime
- `src/wasm/WindowWorker.cpp` — WASM worker bridge

### Example packages
- `examples/shaders/wasm-swarm/effect.json` + assets

### Tests and harnesses
- `tests/nested/swarm_open_evidence.py` — Open evidence
- `tests/nested/swarm_move_evidence.py` — Move evidence
- `tests/nested/swarm_close_evidence.py` — Close evidence
- `src/window/swarm/tests/` — native Swarm tests (read for reference tolerances)

## Acceptance criteria

For each of the following, produce evidence on **both** NVIDIA GLES 3.2 and Mesa GLES 3.0:

1. [x] **Resize:** Open, Move, Resize, and Close at resized capture sizes match native poses within tolerance. No agent state loss during resize.
2. [x] **Fractional scale:** At least two fractional scales show correct agent placement and visual output matching native on the same driver.
3. [x] **Workspace motion:** Either qualified (if native has a workspace path for Swarm) or documented as out of scope with reasoning.
4. [x] **RNG continuity:** Interrupted Open→Move→Close preserves agent state; Close starts from current positions, not initial formation. Matches native on both backends.
5. [x] **Rendering contract:** Documented blend modes and layer order match native visual output.
6. [x] **Bounded instancing:** Instance counts are correct for partial and full agent populations.

## Deliverables

1. Updated `docs/unified-native-matrix.md` — Swarm section: mark qualified sub-cases, document remaining gaps.
2. Updated `docs/unified-runtime.md` — Swarm section: update qualification status.
3. New capture directories with observations JSON and contact sheets.
4. If runtime changes are needed (fractional scaling, workspace motion), commit them with clear messages referencing this brief.
