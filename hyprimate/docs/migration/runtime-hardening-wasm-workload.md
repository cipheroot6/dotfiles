# Brief H — Runtime hardening and WASM workload verification

**Status: COMPLETE** (verified 2026-12-08)

All four scopes are complete and documented:
- **Scope 1 (ABI finalization):** Complete. Audit in [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md). All three ABI headers have wire-layout assertions and versioning/ownership comments.
- **Scope 2 (Sandboxing audit):** Complete. Audit in [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md). All 9 mechanisms enforced and hostile-module tests pass (7/7 in `ctest -R "^shader-wasm-"`). Residual DoS limitations documented honestly.
- **Scope 3 (Performance verification):** The original six-effect report ([`performance-workloads.md`](performance-workloads.md)) and later measurements are consolidated in the [12-effect benchmark inventory](../unified-runtime.md#full-workload-benchmark-table-cold-setup-warm-submission-gpu-completion-capture-presentation-cadence). The inventory includes native/package scope, controls, and reasons where metrics remain unavailable; it is not a retirement qualification.
- **Scope 4 (Worker pool scheduling):** Complete. Documented in [`wasm-effects.md`](../wasm-effects.md) section "Worker scheduling model" (lines 609-659). Thread model, admission, scheduling, bounds, and compositor relation all documented. Explicit guarantee: guests cannot create threads, share memory, or reach GL context.

**Verification:** Built in `build-wasm` with Wasmtime 51 + WASI SDK 22; all 7 WASM tests pass in 3.88 seconds.

**Agent:** `senior-developer` for the ABI finalization and sandbox audit portions (security reasoning, ownership semantics). If splitting into separate sessions: the full-workload benchmarking portion can be handled by `intern-developer`.

**Subagents to spawn (via `task`):**
- For the senior parent (ABI / sandbox):
  - No subagents needed for the ABI documentation and sandbox audit themselves — this is reading, reasoning, and writing. The senior parent does it directly.
  - If runtime code changes are needed for ABI gaps or scheduling fixes, spawn a `mid-level-developer` × 1 to implement them once the senior parent has specified the exact changes.
- For the benchmarking portion (can be a separate session with an `intern-developer` parent):
  - `intern-developer` × 2: one for NVIDIA GLES 3.2 full-workload benchmarks (all effects, most complex + typical configs), one for Mesa GLES 3.0 full-workload benchmarks. Each runs the relevant evidence/benchmark scripts and produces benchmark reports with raw data.
  - The intern parent handles: defining the workload set, running benchmarks, reporting percentiles, identifying bottlenecks. No senior subagents needed.

## Objective

Complete the runtime-side work required by the unified animation plan: finalize the WASM host ABI, audit sandboxing and failure isolation, and verify performance across complete animation workloads (not just the combined example). This is the infrastructure track that enables the retirement of native renderers.

## Current state (from docs)

### WASM runtime
- The Wasmtime-enabled plugin passed the link/import check and both mixed-package regressions.
- WASM-only tests cover: invalid signatures (including `v128` in an ABI entry point), expanded-local limits, out-of-range pointers, memory growth, traps, fuel, and host-call/byte budgets.
- The WASM-disabled build passed the targeted manifest, GLSL and compute example cases.
- The combined example made 120 guest entry calls and 840 admitted host calls, with 28,800 validated ABI bytes in both NVIDIA GLES 3.2 and exact Mesa GLES 3.0 runs. Only 1,920 bytes reached GPU uploads. Measured mean inclusive/host time per entry was 4.855/3.532 µs on NVIDIA and 27.119/23.990 µs on Mesa.
- The GLSL-only fade comparison (WASM compiled out vs enabled) showed no material steady-state cost in the offscreen fixture (p50: −0.015 µs, p95: −0.061 µs, p99: +0.140 µs paired median differences).

### Benchmark evidence
- The combined example benchmark (1920×1080, 8 warm-up + 120 measured frames):
  - NVIDIA RTX 5060 Ti, GLES 3.2, native: Prepare 60,713 µs, Instance creation 1,651 µs, First submit 232 µs, Warm submission p50/p95/p99 20.44/25.91/33.73 µs, Mean completed 44.53 µs
  - Mesa llvmpipe, GLES 3.0, SLIBS: Prepare 6,805 µs, Instance creation 216 µs, First submit 31,639 µs, Warm submission p50/p95/p99 2,371/2,651/2,750 µs, Mean completed 2,353 µs
- These are for the combined example only, not full animation workloads.

### Closed items from the plan
- **Full-workload performance:** Benchmarked where the available harnesses permit matched measurements; see the [12-effect benchmark inventory](../unified-runtime.md#full-workload-benchmark-table-cold-setup-warm-submission-gpu-completion-capture-presentation-cadence) for the measured scopes and the remaining gaps.
- ~~**Host ABI finalization:** The plan says "Design a stable, explicitly versioned WASM host ABI" with typed, validated interfaces. The current ABI exists (`hyprimate_wasm_v1.h`) but needs to be reviewed for completeness and stability.~~ — Complete. Audit in [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md). All three headers have wire-layout assertions and versioning comments.
- ~~**Sandboxing audit:** The plan requires linear-memory limits, stack limits, instance limits, execution budgets, host-call validation/budgets, resource ownership validation, module size limits, failure/trap handling, compilation resource limits. The tests cover some of these, but a systematic audit is needed.~~ — Complete. Audit in [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md). All 9 mechanisms enforced; hostile-module tests pass.
- ~~**Worker pool scheduling:** "Determine how existing CPU worker pools and parallel simulation algorithms can be supported without blocking compositor frames or introducing unrestricted concurrency."~~ — Complete. Documented in [`wasm-effects.md`](../wasm-effects.md) "Worker scheduling model" (lines 609-659).

## Scope

### 1. Host ABI finalization
1. **Review the current ABI** (`examples/shaders/hyprimate_wasm_v1.h`, `examples/shaders/hyprimate_window_worker_v1.h`, `examples/shaders/hyprimate_window_worker_v3.h`):
   - Verify all functions are typed and validated.
   - Check that the ABI is versioned and that version bumps are documented.
   - Verify ownership, alignment, data representation, lifetimes, and error behavior are documented for each function.
2. **Gap analysis against the plan requirements:**
   - Reading animation inputs (elapsed time, delta time, progress, direction, geometry, dimensions, scale, parameters)
   - Updating declared parameters
   - Reading/writing permitted CPU-side state
   - Preparing GPU field uploads
   - Updating geometry and instance data
   - Communicating with declared compute and rendering resources
   - Lifecycle events (init, retire, interrupt, cancel, resize, reverse)
   - Deterministic instance seeds
3. **Document the ABI** in `docs/wasm-effects.md` (or a new section):
   - Each function: signature, parameters, return values, error conditions, ownership semantics, alignment requirements, lifetime guarantees.
   - What is NOT exposed (raw native pointers, arbitrary GL object names, unrestricted host memory, native function pointers).
4. **If gaps are found**, implement them in the runtime (`src/wasm/`, `src/shader/`) and update the header files.

### 2. Sandboxing audit
1. **Systematic audit of all sandboxing mechanisms:**
   - Linear-memory limits: what is the max memory per instance? Is it enforced? Can a module grow beyond the limit?
   - Stack limits: what is the max stack depth? Is it enforced? What happens on stack overflow (trap)?
   - Instance limits: how many instances can be created? Is there a global cap? Per-effect cap?
   - Execution budgets: fuel/step limits. What happens when fuel is exhausted? Is the instance retired cleanly?
   - Host-call validation and budgets: what host calls are allowed? Are there per-call and per-frame budgets? What happens when exceeded?
   - Resource ownership validation: can a WASM module access GPU resources it wasn't declared to use? How is this enforced?
   - Module size limits: what is the max module size? Is it enforced at load time?
   - Failure and trap handling: how are traps detected and handled? Does a trap in one instance affect others?
   - Compilation resource limits: what resources are used during compilation? Are they bounded?
2. **Hostile module tests:**
   - Create test WASM modules that attempt to:
     - Exceed memory limits
     - Exhaust fuel with tight loops
     - Make excessive host calls
     - Access out-of-range memory
     - Trap intentionally
   - Verify that each case is handled correctly (instance retired, no compositor crash, other effects unaffected).
3. **Document residual DoS limitations honestly:**
   - The plan says "Document any residual denial-of-service limitations honestly, particularly those inherent in executing developer-authored GPU shaders."
   - A malicious GPU shader can still consume GPU time even if WASM is bounded. Document this limitation.

### 3. Performance verification across complete workloads
1. **Define the workload set:**
   - For each effect that has a package candidate (Cloth, Paper, Swarm, Bubble, Smoke, Liquid, Burn, Construction, Rotation, Cube, Planet Hop, Lava), define the "complete animation workload":
     - The most complex configuration for that effect (e.g., Cloth with max faces, Swarm with 400 agents, Paper at High quality).
     - A typical configuration (e.g., default settings).
   - For each workload, define the test sequence: Open → Move → Resize → Close, with interruptions.
2. **Run paired benchmarks:**
   - For each workload, run native and package in alternating runs on a quiet lane.
   - Measure: p50/p95/p99 submission time, p50/p95/p99 completion time, frame/presentation intervals, CPU simulation time, host call time, upload time, GPU dispatch time, peak memory, missed-refresh counts.
   - Use the 3% steady-state margin gate from `docs/unified-runtime.md#references-and-retirement-gates`.
3. **Report results:**
   - Create a benchmark report (e.g., `docs/migration/performance-workloads.md` or add to `docs/compute-benchmarks.md`).
   - Include: workload description, hardware/driver/GLES version, sample counts, percentiles, confidence intervals, raw data file locations.
4. **Identify bottlenecks:**
   - If any workload exceeds the 3% margin, identify the bottleneck (WASM time, upload time, GPU dispatch, synchronization).
   - Document whether it's a runtime issue (fixable) or an inherent limitation of the approach (e.g., WASM overhead vs native C++).

### 4. Worker pool scheduling
1. **Review the current worker pool implementation:**
   - `src/window/cloth/ClothWorkers.cpp` — Cloth workers
   - `src/window/paper/PaperWorkers.hpp` — Paper workers
   - `src/wasm/WindowWorker.cpp` — WASM worker bridge
   - Any other worker pool code in `src/`.
2. **Determine how parallel execution is bounded:**
   - Are there thread limits? What is the max number of concurrent WASM instances?
   - Is there a shared thread pool or per-instance threads?
   - How are host calls from WASM scheduled relative to compositor frames?
3. **Document the scheduling model:**
   - Write a section in `docs/wasm-effects.md` (or a new doc) describing:
     - Thread model (how many threads, who owns them)
     - Scheduling (when WASM code runs relative to compositor frames)
     - Bounding mechanisms (fuel, host-call budgets, thread limits)
     - What is NOT exposed to WASM (GL contexts, arbitrary threads)
4. **If gaps are found**, implement bounded scheduling and document it.

## Relevant files

### WASM runtime
- `src/wasm/WindowWorker.cpp` / `.hpp` — worker bridge
- `src/wasm/` — all WASM-related source
- `examples/shaders/hyprimate_wasm_v1.h` — host ABI header
- `examples/shaders/hyprimate_window_worker_v1.h` — window worker ABI v1
- `examples/shaders/hyprimate_window_worker_v3.h` — window worker ABI v3

### Shader runtime
- `src/shader/GlesRuntime.cpp` / `.hpp` — main runtime
- `src/shader/GlesRuntimePrivate.hpp` — private implementation
- `src/shader/Package.cpp` / `.hpp` — package loading/validation
- `src/shader/GlesProgram.cpp` — program preparation

### Worker pools
- `src/window/cloth/ClothWorkers.cpp` / `.hpp`
- `src/window/paper/PaperWorkers.hpp`

### Docs
- `docs/wasm-effects.md` — WASM authoring docs (updated with ABI documentation and worker scheduling model)
- `docs/compute-benchmarks.md` — existing benchmark docs
- `docs/unified-runtime.md` — retirement gates (for the 3% margin criterion)

## Acceptance criteria

1. **ABI finalization:** ✅ The host ABI is fully documented with ownership, alignment, lifetimes, and error behavior for every function. All plan-required capabilities are present or documented as intentionally absent. See [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md) and [`wasm-effects.md`](../wasm-effects.md).
2. **Sandboxing audit:** ✅ A systematic audit report exists covering all sandboxing mechanisms. Hostile module tests pass (no compositor crash, clean instance retirement). Residual DoS limitations are documented honestly. See [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md).
3. **Performance verification:** ⚠️ The [12-effect benchmark inventory](../unified-runtime.md#full-workload-benchmark-table-cold-setup-warm-submission-gpu-completion-capture-presentation-cadence) records paired timings, diagnostics and unavailable metrics. The provisional 3% retirement gate is not established across the effects.
4. **Worker pool scheduling:** ✅ The threading/scheduling model is documented. Bounding mechanisms are verified. No GL context is exposed to WASM threads. See [`wasm-effects.md`](../wasm-effects.md) lines 609-659.

## Deliverables

1. ✅ Updated `docs/wasm-effects.md` — complete ABI documentation (lines 1-357), sandboxing model (implicit in ABI), worker pool scheduling (lines 609-659).
2. ✅ Benchmark report: [`performance-workloads.md`](performance-workloads.md) and the [12-effect benchmark inventory](../unified-runtime.md#full-workload-benchmark-table-cold-setup-warm-submission-gpu-completion-capture-presentation-cadence) with raw measurement locations, controls and documented limits.
3. ✅ Sandbox audit report: [`wasm-sandbox-audit.md`](wasm-sandbox-audit.md) — comprehensive audit of all 9 mechanisms with hostile-module tests.
4. ✅ Runtime code changes: Burn Close static-sheet optimization (`src/shader/GlesWindowLifecycle.cpp`, `src/shader/GlesInstanceStorage.cpp`), ABI header assertions (`hyprimate_wasm_v1.h:60-74`, `hyprimate_window_worker_v3.h:49-66`).
