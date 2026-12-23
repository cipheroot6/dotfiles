# Package versus native workload timing (RTX 2070 SUPER)

Observational paired timing of WASM package effects against their native renderers, collected with the repository's existing nested-compositor harnesses on 2026-12-07. **This is not a retirement qualification.** It does not pass or fail the 3% gate in [unified-runtime.md](../unified-runtime.md#references-and-retirement-gates); it reports what the available harnesses could measure and what they could not.

## Method

| Item | Value |
|---|---|
| Source | commit `e10082909fbc75a5cb73aa9fcbf0315890d4563c`, exported with `git archive` so other agents' uncommitted edits are excluded. Plugin SHA-256 `cd2123732895a4053b0880640dc9d3113deae04fd7a1e3d0baebd01f56b0485f` (RelWithDebInfo, Wasmtime 51) |
| Harness change | The snapshot's `compute_evidence.py` constants were set to the RTX 2070 SUPER (`ALLOWED_PCI=0000:04:00.0`), matching later commit `17ebdb3` |
| GPU / driver | NVIDIA GeForce RTX 2070 SUPER, 620.73.04, GLES 3.2; kernel 7.3.6-3-cachyos; 12 CPUs |
| Environment control | `bench_env.sh`: CPU governor `performance`, graphics clock locked at 1500 MHz, memory clock 7000 MHz, restored after each workload |
| Lane | Shared machine, **not** quiet: load average 1.8–7.8 across runs (recorded in `progress.log`). The harness refuses to start while `cc1plus`/`ninja`/`clang++` run and I waited for that, but other agents' work, a local inference server and the user's desktop remained. The run was interrupted twice to hand the GPU to other agents (between Smoke and the Construction/Liquid/Lava/Cube block, and between Construction and Liquid) |
| Schedule | 8 pairs per workload; each pair is one fresh private nested compositor with interleaved native/native controls and native/package observations; the harness gates require 100 or more frames per bounded sample |
| Timing scope | Stock `render.pre` to terminal `glFinish`, output-callback cadence, and `thread_cpu`. Not whole-frame, not GPU-only, not physical presentation |
| Seeds | Production seeds and exact animation phases are uncontrolled |

Raw data (91 MB, git-ignored): `.benchmarks/wasm-workloads-2026-12-07/` with the runner scripts. `run1-first-pass/` holds Smoke, Lava and Cube; `run3-rerun/` holds Burn, Construction and Liquid at 2400 ms. The first-pass Burn, Construction and Liquid result trees were dropped from the archive because every pair failed the sample gate (their logs remain).

## Coverage

| Effect | Paired harness | Run? | Notes |
|---|---|---|---|
| Burn | `window_package_bench.py` | Open and Close, 2400 ms | |
| Construction | `window_package_bench.py` | Open and Close, 2400 ms | `effect-unified.json` (all four events) |
| Liquid | `liquid_package_bench.py` | Open only, 2400 ms | Harness profiles Open only. Manifest copy with `close_placement` changed from `fixed` to `recenter`, which the harness requires; no other change |
| Smoke | `smoke_package_bench.py` | Open, Close, Move, Resize | Default workload |
| Lava | `workspace_package_bench.py` | `melt_with_workspace`, `burn_up` | |
| Cube | `workspace_package_bench.py` | `cube_solid`, `cube_inside_out` | |
| Cloth, Paper, Swarm, Bubble, Rotation, Planet Hop | none | **no** | No paired native-versus-package timing harness exists for these; only evidence/replay scripts |
| Complex versus typical configuration | none | **no** | Each harness runs one fixed workload; none has a configuration axis |
| Mesa llvmpipe GLES 3.0, window workloads | `--es30` on `window_package_bench.py` | **no, failed** | The nested Hyprland 0.57.2 aborts (`SIGABRT`) in `CHyprOpenGLImpl::CHyprOpenGLImpl()` at startup under `MESA_GLES_VERSION_OVERRIDE=3.0`, so no sample was collected (`run3-rerun/burn-mesa/000/hyprlandCrashReport*.txt`). Not investigated further. The other harnesses have no Mesa option |
| GPU timers, peak memory, missed-refresh counts per workload | | **no** | GPU timers and memory were not measured. The Lava, Cube and Smoke summaries report late draw intervals (at most 2 per observation; 0 for Smoke and Cube inside-out) and no late presentation intervals; estimated missed refreshes are not available (`null`). Burn, Construction and Liquid late counts were not examined |

## Results

Ratio is package over native. "Range" is the minimum to maximum of the 8 per-pair ratios; "control" is the same statistic for native/native control pairs (the noise floor). The 3% margin is ±0.03.

### Lava and Cube (workspace transitions)

Median of 8 pair ratios with the harness's confidence interval [low, high]. "Within" means the harness's interval fits ±3% and its control gates passed.

| Workload | Metric | Native median ms | Package median ms | Ratio [CI] | Verdict |
|---|---|---|---|---|---|
| Lava melt | draw interval p50 | 16.6644 | 16.6650 | 1.0001 [0.9996, 1.0006] | within |
| | p95 | 16.9472 | 16.9719 | 1.0026 [0.9938, 1.0114] | within |
| | p99 | 17.3124 | 17.4735 | 1.0086 [0.9899, 1.0219] | within |
| | callback interval p50 / p95 / p99 | 16.668 / 16.801 / 16.988 | 16.667 / 16.816 / 16.982 | 1.0000 / 1.0009 / 1.0006 | within / within / inconclusive |
| Lava burn-up | draw interval p50 / p95 / p99 | 16.6615 / 17.0454 / 17.4758 | 16.6630 / 17.0438 / 17.4154 | 1.0002 / 1.0005 / 0.9907 | within / within / inconclusive |
| | callback interval p50 / p95 / p99 | 16.668 / 16.787 / 16.907 | 16.668 / 16.792 / 16.933 | 1.0000 / 1.0007 / 1.0000 | within / within / inconclusive |
| Cube solid | draw interval p50 / p95 / p99 | 16.6651 / 16.9590 / 17.3602 | 16.6645 / 16.9289 / 17.2021 | 1.0001 / 0.9990 / 0.9883 | within / within / inconclusive |
| | callback interval p50 / p95 / p99 | 16.668 / 16.809 / 16.934 | 16.669 / 16.794 / 16.946 | 1.0001 / 0.9988 / 1.0003 | within / within / within |
| Cube inside-out | draw interval p50 / p95 / p99 | 16.6637 / 16.9918 / 17.2728 | 16.6616 / 16.9755 / 17.3695 | 1.0000 / 1.0008 / 1.0050 | within / within / inconclusive |
| | callback interval p50 / p95 / p99 | 16.668 / 16.830 / 16.972 | 16.666 / 16.809 / 16.945 | 1.0000 / 0.9997 / 0.9985 | within / within / inconclusive |

Timestamped presentation intervals were inconclusive for all four workloads (too few retained samples). Submission wall time (`submission_wall_ms`) is reported by the harness as non-comparable: the native and package scopes cover different work.

### Smoke

| Phase | Draw interval p50 / p95 / p99 | Callback interval p50 / p95 / p99 |
|---|---|---|
| Open | 1.0003 within / 1.0032 within / 1.0038 within | 1.0001 within / 1.0006 within / 1.0031 within |
| Close | 1.0005 within / 1.0029 within / 1.0012 inconclusive (CI 0.91–1.17) | 1.0000 within / 1.0024 within / 1.0048 inconclusive |
| Move | 0.9997 within / 0.9995 inconclusive / 1.0091 inconclusive | 0.9999 within / 1.0012 within / 1.0018 inconclusive |
| Resize | 0.9997 within / 1.0009 inconclusive (CI 0.89–1.06) / control gate failed | 1.0000 within / 0.9988 inconclusive / 0.9976 inconclusive |

Package-over-native median ratios; all cadence medians sit within ±1%. Inconclusive means the confidence interval or a control gate did not support a verdict, not that the package was slower. Frame submission CPU (Open) was inconclusive because the same-route control failed (CV 0.20 against a 0.10 limit).

### Burn and Construction (2400 ms)

Per-pair p50/p95 values aggregated across 8 pairs; ratio is the median of per-pair ratios. The harness computes no confidence interval for these two, so only the per-pair range is shown. At least 115 bounded draw samples per group (114 for cadence).

| Workload | Metric | Native p50 / p95 ms | Package p50 / p95 ms | Ratio p50 (range; control range) | Ratio p95 (range; control range) |
|---|---|---|---|---|---|
| Burn open | draw wall | 0.743 / 1.442 | 0.667 / 1.362 | 0.878 (0.79–0.99; 0.84–1.25) | 0.965 (0.68–1.09; 0.74–1.50) |
| | thread CPU | 0.733 / 1.418 | 0.657 / 1.337 | 0.878 (0.79–0.96; 0.86–1.27) | 0.966 (0.69–1.05; 0.81–1.43) |
| | terminal `glFinish` | 0.078 / 0.173 | 0.162 / 0.203 | 2.136 (1.79–2.46; 0.65–1.28) | 1.261 (0.42–5.53; 0.34–6.25) |
| | cadence | 16.664 / 17.221 | 16.659 / 17.182 | 0.9997 (0.9989–1.0009) | 0.992 (0.975–1.025) |
| Burn close | draw wall | 1.360 / 2.250 | 1.560 / 2.314 | **1.174 (1.13–1.23; 0.93–1.12)** | 1.001 (0.96–1.10; 0.83–1.19) |
| | thread CPU | 1.347 / 2.212 | 1.549 / 2.299 | **1.171 (1.14–1.23; 0.93–1.12)** | 1.026 (0.96–1.16; 0.81–1.23) |
| | terminal `glFinish` | 0.161 / 0.602 | 0.572 / 0.668 | 3.536 (3.42–3.86; 0.97–1.07) | 1.310 (0.68–3.35; 0.33–2.95) |
| | cadence | 16.654 / 17.657 | 16.647 / 17.503 | 0.9985 (0.996–1.004) | 0.988 (0.981–1.005) |
| Construction open | draw wall | 0.932 / 1.573 | 0.922 / 1.514 | 0.957 (0.79–1.21; 0.93–1.12) | 1.003 (0.53–1.35; 0.82–1.82) |
| | thread CPU | 0.920 / 1.465 | 0.913 / 1.424 | 0.954 (0.79–1.23; 0.93–1.10) | 1.003 (0.61–1.25; 0.86–1.19) |
| | terminal `glFinish` | 0.135 / 0.453 | 0.114 / 0.268 | 0.902 (0.55–1.19; 0.68–1.40) | 0.841 (0.30–2.78; 0.36–1.91) |
| | cadence | 16.670 / 17.446 | 16.662 / 17.389 | 0.9994 (0.9986–1.0012) | 1.002 (0.965–1.030) |
| Construction close | draw wall | 0.519 / 0.834 | 0.581 / 0.941 | 1.129 (0.92–1.45; 0.85–1.12) | 1.116 (0.91–1.43; 0.83–1.60) |
| | thread CPU | 0.501 / 0.819 | 0.577 / 0.935 | 1.122 (0.93–1.48; 0.85–1.10) | 1.098 (0.99–1.53; 0.73–1.59) |
| | terminal `glFinish` | 0.145 / 0.343 | 0.145 / 0.262 | 1.019 (0.93–1.07; 0.97–1.08) | 1.118 (0.40–3.64; 0.47–4.46) |
| | cadence | 16.664 / 17.117 | 16.662 / 17.112 | 0.9999 (0.9991–1.0012) | 0.9935 (0.982–1.027) |

### Liquid (Open, 2400 ms)

| Metric | Ratio median | Harness CI | Verdict |
|---|---|---|---|
| draw interval p50 / p95 / p99 | 0.9998 / 0.9839 / n/a | [0.9948, 1.0035] / [0.9432, 0.9969] / control gate failed | inconclusive for all three |
| callback interval p50 / p95 / p99 | 1.0005 / 0.9979 / 0.9782 | [0.9999, 1.001] / [0.9838, 0.9999] / [0.9222, 1.0056] | inconclusive for all three |
| timestamped presentation intervals | | | inconclusive (insufficient retained samples) |

The Liquid intervals are cadence, near the 16.67 ms refresh, like the others; the harness marks them inconclusive because the control drift or noise gate did not pass. They do not show a regression.

## Interpretation and bottlenecks

- **Cadence is unaffected where it could be measured.** Every output-callback cadence median ratio is within ±1% across Burn, Construction, Smoke, Lava, Cube and Liquid. The Lava and Cube summaries report at most two late draw intervals per observation and no late presentation intervals. This shows the display loop held 60 Hz, which does not bound CPU cost.
- **Close output-span cost is higher for packages in Burn and Construction.** Burn Close: +17% at p50 (1.36 to 1.56 ms, about +0.20 ms), with the per-pair range (1.13–1.23) entirely above the control range (0.93–1.12); p95 is about even. Construction Close: +12–13% at p50 and +10–12% at p95 (about +0.06 to +0.11 ms), with a per-pair range that overlaps the control range. Burn Open and Construction Open show no excess. These exceed a 3% margin on that metric, but the harness does not gate it, no confidence interval was computed, and seeds are uncontrolled. **No workload here can be called passing or failing the retirement gate.** The cause of each is analyzed below.
- **Same-route controls are noisy on this lane.** Native-versus-native control pair ratios span 0.74–1.50 on p95 draw wall, so small differences on those metrics are not resolvable here.

## Why Burn and Construction Close cost more

Pooled bounded close-body frames from the 8 pairs (`run3-rerun`), p50 in ms. "Submission" is output-span wall minus the terminal `glFinish` wait.

| Workload / phase | Route | Output span | Terminal `glFinish` | Submission |
|---|---|---|---|---|
| Burn Close | native | 1.300 | 0.145 | 1.131 |
| | package | 1.481 | 0.544 | 0.924 |
| Burn Open | native / package | 0.892 / 0.846 | 0.096 / 0.156 | 0.785 / 0.646 |
| Construction Close | native | 0.522 | 0.143 | 0.360 |
| | package | 0.585 | 0.142 | 0.426 |

**Construction Close is WASM stage CPU.** The terminal wait is equal, and the whole excess is submission (+0.066 ms). The profiler's per-scope CPU (mean per output frame) attributes +0.056 ms to the package's `update` scope, which runs the guest Observe/Project stages; the draw scope is equal (0.092 versus 0.087 ms, native versus package). So about 85% of the gap is the per-frame WASM stage, which native does not have. I did not split it into guest execution versus host calls: the compositor path does not collect `ExecutionStatistics`.

**Burn Close is a GPU-side wait for a per-frame vertex upload, not CPU or WASM cost.** Package submission is *lower* than native (0.924 versus 1.131 ms), and package per-scope CPU is also lower (all attributed scopes 0.22 versus 0.64 ms mean per frame). The whole excess is the terminal wait (+0.40 ms), and it follows the frame timeline: 0.54–0.59 ms for the first 70% of the close body, then 0.25–0.27 ms; native stays at 0.11–0.16 ms.

Evidence for upload as the cause:

- The Burn package stages its sheet vertices from WASM every frame (`project` output `vertices`; `buffers.vertices` is 1,499,008 bytes at stride 56). The runtime copies the staged prefix with `glBufferSubData` into the same `GL_DYNAMIC_COPY` buffer each frame (`src/shader/GlesWindowLifecycle.cpp:1878`, buffer created at `src/shader/GlesInstanceStorage.cpp:725`). Native Burn uses an immutable tessellation with no per-frame grid upload (`src/window/burn/BurnMaterial.cpp:92`) and uploads only the debris vertices (`BurnMaterial.cpp:356`).
- Measured upload per Close frame (offscreen replay of the staged package): about 983 KB for most of the close, falling to 336 bytes at the end. The terminal wait has the same shape.
- A probe on the RTX 2070 SUPER (`shader-burn-package-replay`, patched to `glFinish` around each call; `.benchmarks/.../burn-close-upload-probe.txt`) renders each tick twice: Owner (uploads) and Replay (same draw, no upload). Owner: submit 102–112 µs and finish wait 337–340 µs. Replay: submit 41–48 µs and finish wait 50–54 µs. In the last quarter of the close (336 bytes uploaded) the Owner finish wait is 27 µs. The difference, about 285 µs of GPU-side wait and about 60 µs of submission per 983 KB, is of the same order as the +400 µs seen in the compositor.
- Ablations of the package manifest (close only, 4 pairs each; package terminal `glFinish` p50 against 0.544 ms baseline for the same 4 pairs): ember, fragment and smoke density set to 0, 0.526 ms; `blur_mask` and `close_blur` removed, 0.540 ms; `depth_test` removed, 0.544 ms. None of the instanced particles, the blur matte path, or depth testing is responsible.

What I did not establish: whether the wait is upload bandwidth (983 KB over about 0.3 ms is roughly 3 GB/s, far below PCIe) or implicit synchronization on the reused buffer; the probe has only two upload sizes. It also does not show that upload is the only contributor. The probe is offscreen and unloaded, and its +0.285 ms is smaller than the compositor's +0.40 ms.

Candidate fixes, none implemented or measured: compute the sheet curl in the vertex shader from a few uniforms, as native does, so no per-frame vertex stream is needed; shrink the 56-byte vertex format; orphan or double-buffer the `GL_DYNAMIC_COPY` buffer before each `glBufferSubData`. Each changes the package or runtime and needs the same paired measurement.

Raw ablation runs and the probe output are in `.benchmarks/wasm-workloads-2026-12-07/burn-close-ablations/` and `burn-close-upload-probe.txt` (with the patched probe source). The probe and ablations ran from the same pinned snapshot, on a lane shared with other agents; the control pairs in the ablation runs were noisier than in the main run (control output-span p50 1.55–1.74 ms against 1.32 ms).

Disclosure: before pinning it, I ran the unmodified replay twice (its default EGL device, a short offscreen run each). I did not check which GPU it picked, so one of them may have been a GPU other than the RTX 2070 SUPER. The probe results above are from the pinned 2070 run.


### Burn Close: keep the static sheet on the GPU

Burn's per-frame upload was almost entirely the sheet grid, which never changes: of the 17,552 staged vertices, the 96×96 grid is fixed and the vertex shader already computes the curl from `uv` (`burn.vert`). The package now stores the flat quad and grid as immutable buffers loaded once (`sheet-vertices.f32le`) and stages only the detached debris (516 KB buffer). The sheet and debris are three final passes (flat sheet, grid sheet, debris) because a mesh's staged prefix must cover every vertex it draws.

Final passes of a window share one depth buffer: only the pass that clears the colour target now clears depth (`GlesRuntime.cpp`), so later `clear: false` passes depth-test against earlier ones, as one native draw does. Before that rule, each depth-tested pass cleared depth, and debris behind the curled sheet drew in front of it; an earlier trial without the rule failed the native pixel comparison in 12 of 2,188 replay comparisons (largest 558 of about 68,000 covered pixels). With the rule, the stock Burn package replay passes its native comparison at every tick, and a lifecycle test (`lifecycle_final_depth_shared`) fails without it. Only Burn uses depth in a window's final passes.

Replay probe (offscreen, pinned RTX 2070 SUPER, earlier trial): upload per Close frame fell from 983 KB to 0 bytes (336 bytes at the end), and the Owner-frame finish wait from about 340 µs to about 38 µs, equal to the Replay frame (about 48 µs).

Paired benchmark on the same lane and harness (8 pairs, 2400 ms, pooled bounded frames, p50 ms), before and after at the same commit otherwise:

| Burn | Package | Output span | Terminal `glFinish` | Submission | Native span |
|---|---|---|---|---|---|
| Close | before | 1.571 | 0.550 | 1.020 | 1.415 |
| Close | after | 1.265 | 0.268 | 0.960 | 1.426 |
| Open | before | 0.996 | 0.154 | 0.747 | 0.958 |
| Open | after | 1.013 | 0.153 | 0.777 | 0.959 |

- Per-pair Close span ratio (package over native): p50 1.158 before (range 0.80–1.37; native/native control 0.91–1.46) and 0.918 after (0.47–0.99; control 0.81–1.29); p95 1.119 before and 0.942 after. Cadence ratio is 1.00 in all four. These ranges are wide, so the pooled medians carry the result.
- A residual +0.13 ms terminal wait over native remains on Close (0.268 versus 0.134 ms); not investigated. The two extra passes are the likely suspects, unconfirmed.
- Open is unchanged within noise (p50 ratio 0.943 after).

A real-window capture (440×300 fixture, 1280×960 private nested session, blur off, about 12 captured frames per second, fixed plugin seed through a private snapshot hook) of native, the original package and the static-sheet package closing is in `burn-v2-visual/real-window-close-strip*.png`. The original and static-sheet packages look alike frame for frame: the same hole shape and flames at the same stage. Both differ from native much more than from each other (differing pixels above 24 levels at matched offsets: 640–25,000 between the two packages, 6,600–67,000 between native and either package). Native has a ragged flame edge; both packages show a softer dark rectangular halo. That difference is not caused by the static-sheet change: it is the package's source-free scorch continuation (`burn_ground_visual`, drawn by `visual.vert`/`visual.frag` from instance rectangles over the window footprint), which replaces native's wallpaper print. With that continuation's fragment shader set to `discard` in a private copy, the dark and blue field disappears entirely and the remaining sheet, with the same seed, shows a hole and flame edge like native's (`burn-v2-visual/cause-visual-strip.png`). The repository docs already state that the package does not sample wallpaper and is not native-equivalent for this layer (`docs/burn.md`, closeout plan). Removing the continuation, passes and buffers from the manifest instead made the window disappear without a logged reason; that variant is not a valid comparison and I did not diagnose it. Capture timing is not synchronised, so these counts are rough, and a fixed-seed match between native and package sessions is not proven.

## Liquid matched effect-path follow-up (2026-12-09)

**Incomplete and unqualified.** Six Mesa pairs completed before the next pair aborted in native Open with a clock stall and only 12 draws. The native A/A observations are noisy; neither these results nor the earlier cadence-only measurements establish the required no-slower-than-native result.

The stock compositor itself reported Mesa llvmpipe, OpenGL ES 3.0, Mesa 26.3.1-arch3.5 in a private KVM/vkms guest. Each completed observation used at least 100 samples, a 440×300 fixture, seed 4471, 2400 ms requested duration, one warmup, and native/package duration-based timing (`natural_timing=false`). Blur and shadows were disabled. Native and package Close used the same centered source, with raw geometry retained and at most half a device pixel of presentation difference admitted.

The cost includes the measured output interval's initial GPU drain and context restoration, plus non-overlapping outside-output acquisition/retirement intervals charged once to their following output. It is synchronized, output-wide, warm-loaded cost—not raw GPU execution time, full-frame latency, or presentation latency. Close retained-source acquisition participates; screenshot/recording work does not participate in these timing samples. Separate visual captures were not mixed into timing.

Values below are **medians of six per-pair percentiles**, not pooled percentiles or confidence-qualified comparisons. Sample totals refer to the completed native/package observations.

| Phase | Native p50 / p95 ms | Package p50 / p95 ms | Native / package samples |
|---|---:|---:|---:|
| Open | 7.08940 / 16.94058 | 6.96946 / 16.84866 | 788 / 786 |
| Move | 4.61346 / 12.29621 | 4.93433 / 12.22347 | 1044 / 1045 |
| Close | 3.02311 / 11.20950 | 2.56073 / 9.84853 | 836 / 849 |

Raw Mesa observations: `/var/tmp/hyprimate-hypr-vkms-vm-xaiqsv0r/evidence/liquid-bench/000` through `005`; the failed attempt is `006`. Earlier short preflights that did not explicitly disable the package's natural timing are not duration-matched comparisons and are excluded.

Earlier NVIDIA GLES 3.2 attempts were incomplete. Preflights reached the live routes, but equal 2.4-second native Open arms produced 141 versus 75 draws; GPU snapshots recorded 36–39% utilization, and a later attempt was rejected by the compiler-activity guard. These are interference/admission blockers, not package performance verdicts. The affected-case rerun below supersedes that coverage gap.

One bounded package-only optimization, conforming `-O3` without LTO or fast-math, reduced guest-call inclusive **wall time** from 33,376,287 to 31,290,850 ns in five interleaved short offscreen probes (about 6%). This includes host callbacks and is not a whole-effect speedup claim. The full GLES 3.0 raster replay passed all four cases with maximum RGB/alpha error 1. Raw probe: `.benchmarks/liquid-p12/compiler-probe.json`. Both affected-case renderer matrices are recorded below; confidence-qualified no-slower-than-native performance is not established.

Separate live visual witnesses: `.benchmarks/liquid-p12/nvidia-visual-2/visual-pairs.png` and `/var/tmp/hyprimate-hypr-vkms-vm-vrqp30_x/evidence/liquid-visual/visual-pairs.png`. They support the requested qualitative resemblance, not pixel-exact fidelity or timing qualification.

### NVIDIA O3 affected-case rerun: one pair, not qualification

The coordinated shared-lock run preserved all twelve Open/Move/Close arm results before yielding the lane to the next live verification series. Reapplying the existing per-pair admission checks accepts all three phases: each arm has 288–290 samples, duration 4800 ms, one warmup, and the same fixture/source/clock rules above. The table includes both native A/A controls; values are per-arm p50 / p95 milliseconds.

| Phase | Native | O3 package | Native control A | Native control B |
|---|---:|---:|---:|---:|
| Open | 1.429209 / 2.906186 | 1.461557 / 2.895326 | 1.492156 / 3.159376 | 1.424419 / 3.203034 |
| Move | 0.938976 / 1.981779 | 1.267175 / 2.592417 | 0.909098 / 1.826615 | 0.975095 / 1.817725 |
| Close | 1.502737 / 3.273042 | 1.141409 / 2.403214 | 1.229865 / 3.431897 | 1.567034 / 3.361860 |

Raw arms: `.benchmarks/liquid-p12/nvidia-o3-affected/000/{open,move,close}/{control_a,control_b,native,package}/result.json`. This single pair does not provide the original eight-pair confidence bound. Move remains observably slower in this pair despite the bounded optimization; Close's A/A control variation also prevents treating its apparent improvement as proof.

### Mesa GLES 3.0 O3 affected-case rerun: one pair, not qualification

The corresponding stock llvmpipe/vkms run completed normally under the same shared lock, after the other live series explicitly released it. All three phases pass the existing per-pair admission checks, with 280–290 samples per arm, the same 4800 ms duration and one warmup. Values are per-arm p50 / p95 milliseconds.

| Phase | Native | O3 package | Native control A | Native control B |
|---|---:|---:|---:|---:|
| Open | 4.864231 / 8.919688 | 4.705142 / 7.023060 | 5.337428 / 11.356098 | 4.424032 / 7.813185 |
| Move | 3.276721 / 4.219335 | 3.817563 / 4.940645 | 3.900598 / 7.071686 | 4.008241 / 5.967934 |
| Close | 1.367025 / 3.892229 | 1.656305 / 3.814894 | 4.935306 / 12.652378 | 1.518703 / 4.095445 |

Raw matrix and controls: `/var/tmp/hyprimate-hypr-vkms-vm-ogiq5fei/evidence/liquid-bench/summary.json`, with per-arm results under `000`. The recorded verdict is inconclusive; `performance_qualified=false`. In particular, Close's A/A spread is larger than its package/native difference.

Both renderer case matrices now have the scoped post-optimization observations and 100+ samples per arm. Per the requested bounded scope, no further p95-tail investigation is being pursued: tails are reported, not hidden or converted into an unbounded optimization task. Median Move cost also remains higher in both observed matrices, so this is not merely a p95-outlier caveat. The original no-slower-than-native claim remains unproven; the bounded optimization and affected-case reruns are finished.

## Move-only 17×17 render-lattice experiment (rejected)

A package-only 17×17 Move surface was compared with the existing O3 33×33 package. Physics and conservative bounds were unchanged; Open, Close and Resize retained the full mesh. Native/package live captures on both renderers looked qualitatively equivalent. The candidate passed the five-case GLES 3.0 raster/lifecycle replay, including Move→Resize; it was not pixel-identical at the matte edge.

Only Move was timed: one matched pair per package and renderer, native A/A controls, 4800 ms, one warmup, at least 100 samples per arm, blur/shadows off. All four comparisons passed per-pair admission. Runs shared one exclusive timing lock; NVIDIA ran baseline then candidate, Mesa candidate then baseline. Values are per-arm p50 / p95 milliseconds, not confidence-qualified estimates.

| Renderer | Package | Native | Package cost | Native control A | Native control B | Samples/arm |
|---|---|---:|---:|---:|---:|---:|
| NVIDIA GLES 3.2 | O3 baseline | 0.905 / 1.808 | 1.096 / 1.924 | 0.918 / 1.991 | 0.903 / 1.860 | 288–290 |
| NVIDIA GLES 3.2 | 17×17 candidate | 0.935 / 1.957 | 1.553 / 3.671 | 0.908 / 1.702 | 0.886 / 1.861 | 288–289 |
| Mesa GLES 3.0 | O3 baseline | 3.477 / 4.628 | 4.090 / 5.752 | 3.322 / 5.669 | 3.905 / 8.515 | 284–288 |
| Mesa GLES 3.0 | 17×17 candidate | 3.392 / 5.040 | 3.589 / 5.513 | 3.907 / 8.270 | 3.339 / 4.709 | 287–289 |

**Decision: do not ship the coarser mesh.** NVIDIA's median regressed despite relatively stable native controls; this is not merely a p95 outlier. Mesa's observed improvement does not satisfy the requirement to improve both renderers, and its controls remain noisy. The package was restored to its original O3 implementation; the strict replay oracle remains unchanged, with the new Move→Resize regression case retained. No further tail investigation was pursued.

Raw NVIDIA arms: `.benchmarks/liquid-move-lod/nvidia-{baseline,candidate}/000/move/`. Raw Mesa summaries: `/var/tmp/hyprimate-hypr-vkms-vm-790jb0qa/evidence/liquid-bench/summary.json` (baseline) and `/var/tmp/hyprimate-hypr-vkms-vm-9yzizon3/evidence/liquid-bench/summary.json` (candidate). Visuals: `.benchmarks/liquid-move-lod/visual-nvidia/visual-pairs.png` and `/var/tmp/hyprimate-hypr-vkms-vm-bmuq52qr/evidence/liquid-visual/visual-pairs.png`. Scoped Mesa reproduction uses the existing runner's `--liquid-phase move` forwarding; no new measurement harness was introduced.

## Empty clearing-pass experiment (not retained)

The candidate preserved required clears and output publication while avoiding shader setup for empty, sampler-free render passes. Simulation, mesh resolution, package assets and nonempty rendering were unchanged. Depth, feedback, workspace-item and continuation passes stayed on their existing paths.

Correctness validation passed all 16 selected GLES, workspace, WASM mesh/index, lifecycle and continuation CTests on the normal software context and actual GLES 3.0. The empty-pass regression covers explicit and implicit final clears, a subsequent nonempty draw, caller GL-state restoration and publication of a cleared ping-pong write bank. The five-case Liquid GLES 3.0 replay passed its original image tolerances, including Move→Resize.

Separate NVIDIA and Mesa live captures were inspected: `.benchmarks/liquid-clear-only/visual-nvidia/visual-pairs.png` and `/var/tmp/hyprimate-hypr-vkms-vm-kluk1d8h/evidence/liquid-visual/visual-pairs.png`. Capture work is separate from timing.

The comparison plugins use the same build inputs except the runtime object containing this change; archive-member comparison confirmed that this was the only changed shader-library object. Both use the unchanged O3 Liquid package. Artifact hashes are in `.benchmarks/liquid-clear-only/artifacts.sha256`. Move-only timing uses the same 4800 ms, one-warmup, 100-sample minimum and native A/A controls as above, with one matched pair per variant and renderer; these bounded observations are not the original confidence-qualified no-slower proof.

All four final Move comparisons passed per-pair admission. Values are per-arm p50 / p95 milliseconds; the A/A controls were not stable enough to establish the original no-slower qualification.

| Renderer | Variant | Native | Package cost | Native control A | Native control B | Samples/arm |
|---|---|---:|---:|---:|---:|---:|
| NVIDIA GLES 3.2 | Baseline | 1.156 / 2.315 | 1.391 / 2.660 | 1.074 / 2.205 | 1.108 / 2.240 | 289–290 |
| NVIDIA GLES 3.2 | Clear-only candidate | 1.110 / 1.824 | 1.432 / 2.447 | 1.149 / 2.182 | 1.066 / 2.292 | 288–290 |
| Mesa GLES 3.0 | Baseline | 4.203 / 12.806 | 4.876 / 10.390 | 4.184 / 11.176 | 4.043 / 11.274 | 284–286 |
| Mesa GLES 3.0 | Clear-only candidate | 3.637 / 6.004 | 5.183 / 13.888 | 2.986 / 4.508 | 3.190 / 4.865 | 279–288 |

**Decision: do not retain the runtime fast path.** Neither renderer showed the required observed median improvement. The noisy controls prevent interpreting these point estimates as a proven regression, but they also do not justify a speedup claim. The runtime was restored, retaining the clear/publication/state regressions. No further p95 investigation was pursued.

The first NVIDIA attempt overlapped another session's failed compositor boots and is excluded from the quiet comparison. After the other sessions explicitly paused, only the affected NVIDIA cases were rerun: `.benchmarks/liquid-clear-only/nvidia-{baseline,candidate}-quiet/000/move/`. Mesa summaries are `/var/tmp/hyprimate-hypr-vkms-vm-nly1yxa3/evidence/liquid-bench/summary.json` (baseline) and `/var/tmp/hyprimate-hypr-vkms-vm-elderfpi/evidence/liquid-bench/summary.json` (candidate).

## Liquid Move performance acceptance

**Accepted for practical use.** The measured fraction-of-a-millisecond Move overhead is an accepted tradeoff for the current Liquid package, not a release blocker. Keep the existing O3 package, full-resolution mesh and runtime; neither rejected experiment is shipped. The recorded visual witnesses and correctness checks support this decision.

This is an explicit acceptance of the known overhead, **not** a claim that native-speed parity or the original confidence-qualified no-slower criterion was achieved. The measurements, noisy A/A controls and p95 observations remain recorded above. Further Move tuning and parity qualification are not being pursued as blockers.

Reopen performance work only for visible jank, missed frame deadlines in normal use, or a material reproducible regression. No additional tooling or p95-outlier investigation is planned merely to close the numerical gap.

## Not done

Cloth, Paper, Swarm, Bubble, Rotation and Planet Hop paired timing; a pixel-exact fix for the Burn Close upload; complex versus typical configurations; GPU timers; peak memory; confidence intervals for Burn and Construction; a quiet lane. Stock Mesa GLES 3.0 window rendering is demonstrated above; the earlier nested-Wayland startup failure is not a universal Mesa blocker. Liquid native-speed qualification remains unproven, but is not a Move release blocker under the acceptance decision above.
