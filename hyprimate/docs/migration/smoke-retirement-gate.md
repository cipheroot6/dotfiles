# Brief E — Smoke retirement gate

**Agent:** `intern-developer` — almost entirely benchmarking and concurrency testing. The workspace capture question is a quick determination from reading the code, not a design decision.

**Subagents to spawn (via `task`):**
- `intern-developer` × 2: one for NVIDIA GLES 3.2 evidence runs (scaled workloads, concurrent workloads, end-to-end cost benchmark), one for Mesa GLES 3.0 evidence runs. Each runs `tests/nested/smoke_package_bench.py` and produces capture directories + observations JSON + benchmark reports.
- The parent handles: workspace capture determination (read code, write up decision), and qualification judgment. No senior subagents needed.

## Objective

Qualify the Smoke package candidate for retirement from native, closing the named open blockers: workspace capture behavior, scaled and concurrent workloads, and end-to-end cost. The package uses ordered raster MRT and ping-pong passes with 3D noise and a fixed first-owner allocation through resize.

## Current state (from docs)

- The Smoke candidate (`examples/shaders/wasm-smoke/`) uses:
  - Ordered raster MRT (multiple render targets) and ping-pong passes
  - 3D noise for procedural fluid
  - Fixed first-owner allocation through resize
- **Qualified so far:**
  - Independent same-driver replay tests retain all 27 solver draws and compare Move, Resize, replay, and Bottom Close on both GLES contexts.
  - Private references also include Open.
  - The native CPU solver test passed.
  - The deterministic material fixture passed on NVIDIA GLES and Mesa forced to GLES 3.0, saving 841 frames per backend. Selected edge, interior, and resize frames compared native against native with 99th-percentile max RGB-channel delta of 1–17 out of 255 over the union of non-backdrop pixels (this is native vs native across drivers, not package parity).
  - The fixture's synchronized 1920×1080 material step plus composite averaged 0.31 ms/frame on NVIDIA and 38.05 ms/frame on software Mesa over five samples (offscreen reference measurements, not compositor timings or qualification thresholds).
- **Open blockers (explicitly stated in `docs/unified-native-matrix.md`):**
  - Workspace capture behavior, scaled and concurrent workloads, and end-to-end cost still gate retirement.
- Native Smoke: CPU `Smoke` controls seeded transit, mass, velocity and lifetime; **GPU raster fluid simulation** uses persistent intermediate textures/passes, distinct from portable compute. Fluid/material and source compositing over a bounded larger-than-window domain.

## Scope

### In scope
1. **Workspace capture behavior:**
   - Smoke is a window style, but the docs mention "workspace capture behavior" as an open blocker.
   - Determine what this means: does Smoke interact with workspace transitions (e.g., when the workspace changes, does the smoke effect need to adapt)?
   - If yes, qualify: Smoke during a workspace transition (forward, reverse, cancel).
   - If no, document that decision.

2. **Scaled workloads:**
   - Qualify Smoke at non-integral scales (e.g., 1.5×, 0.75×) for Open, Move, Resize, and Close.
   - The native smoke uses a "bounded larger-than-window domain" — verify that this domain scales correctly with the window size.
   - Compare against native on both GLES backends.

3. **Concurrent workloads:**
   - Test multiple windows with Smoke simultaneously (e.g., 2, 4, 8 windows).
   - Verify that each instance is independent (no cross-contamination of state or GPU resources).
   - Measure performance under concurrency: p50/p95/p99 submission times, frame/presentation intervals.
   - Compare against native concurrent performance on the same hardware.

4. **End-to-end cost:**
   - Run a full end-to-end benchmark comparing native Smoke vs package Smoke:
     - Cold setup (first frame after plugin load)
     - Warm CPU submission (per-frame WASM + upload time)
     - GPU completion (compute/raster dispatch time)
     - Capture cost (if any)
     - Presentation cadence (frame intervals)
   - Use the 3% steady-state margin gate from `docs/unified-runtime.md#references-and-retirement-gates`: the upper bound of a predeclared confidence interval for the paired effect must fit within 3%.
   - Report p50/p95/p99 separately for submission and completion. Record GPU timer availability, missed-refresh counts, peak memory, and single/concurrent workloads.

5. **Replay verification:**
   - Verify that replaying a committed frame does not advance the simulation (no new noise values consumed, no ping-pong swap, no state mutation).
   - Test with a pending newer frame during replay: the committed frame should be shown, not the staged one.

### Out of scope
- Changing the native Smoke solver or renderer.
- Switching from raster fluid simulation to portable compute (the native uses raster MRT/ping-pong; the package should match that approach).
- Adding new events beyond what native supports.

## Relevant files

### Source
- `src/window/smoke/Smoke.hpp` / `.cpp` — native Smoke solver
- `src/window/smoke/SmokeLiveStyle.cpp` / `.hpp` — native style integration
- `src/window/smoke/SmokeMaterial.cpp` / `.hpp` — material (fluid, source compositing)
- `src/window/smoke/SmokeRenderer.cpp` / `.hpp` — rendering (MRT, ping-pong passes)
- `src/window/smoke/shaders/` — native GLSL shaders
- `src/shader/GlesRuntime.cpp` / `.hpp` — package runtime
- `src/wasm/WindowWorker.cpp` — WASM worker bridge

### Example packages
- `examples/shaders/wasm-smoke/effect.json` + assets

### Tests and harnesses
- `tests/nested/smoke_package_bench.py` — Smoke package benchmark
- `tests/nested/smoke_native_evidence.py` — native Smoke evidence (for reference)
- `build/smoke-material-tests` — material fixture (for native reference)
- `src/window/smoke/tests/` — native Smoke tests (read for reference tolerances)

## Acceptance criteria

For each of the following, produce evidence on **both** NVIDIA GLES 3.2 and Mesa GLES 3.0:

1. **Workspace capture:** Either qualified (if native has a workspace path for Smoke) or documented as out of scope with reasoning.
2. **Scaled workloads:** At least two fractional scales show correct smoke domain scaling and visual output matching native on the same driver.
3. **Concurrent workloads:** At least 4 concurrent Smoke windows show independent instances with no cross-contamination. Performance within acceptable bounds (no degradation beyond 3% vs single-window).
4. **End-to-end cost:** Paired benchmark meets the 3% steady-state margin gate. p50/p95/p99 reported for submission and completion separately. No missed-refresh regression.
5. **Replay:** Committed frame replay does not advance simulation state.

## Deliverables

1. Updated `docs/unified-native-matrix.md` — Smoke section: mark qualified sub-cases, document remaining gaps.
2. Updated `docs/unified-runtime.md` — Smoke section: update qualification status. If all gates pass, mark Smoke as qualified for retirement (pending Session I).
3. New capture directories with observations JSON and contact sheets.
4. Benchmark reports with raw data files.
