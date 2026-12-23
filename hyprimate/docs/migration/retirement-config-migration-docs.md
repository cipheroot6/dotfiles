# Brief I — Retirement, config migration, and documentation

**Agent:** `mid-level-developer` — mechanical code removal, config changes, docs updates. The migration contract design is straightforward (fallback semantics, backward compatibility).

**Subagents to spawn (via `task`):**
- `intern-developer` × 1: handles the mechanical code removal for each retired effect (remove native renderer from `HyprWindowAnimations.hpp`, `WorkspaceStyleList.hpp`, `config/settings.json`; grep for dangling references). The parent reviews the diff before committing.
- `intern-developer` × 1: handles docs updates (README auto-generated config section, `unified-runtime.md`, `unified-native-matrix.md`, authoring examples). The parent reviews for accuracy.
- No senior subagents needed. The mid-level parent handles the migration contract design and final verification (build + test suite).

## Objective

This is the integration gate session. It depends on Sessions A–H (or runs with documented gaps from partial completion). Its job is to: define concrete retirement criteria, retire qualified native renderers, activate the configuration migration contract, and update all user-facing documentation.

## Prerequisites

Before starting, review the current state of each effect's qualification in `docs/unified-native-matrix.md` and `docs/unified-runtime.md`. Only effects that have passed all gates (as defined below, as relaxed by the accepted waivers below) are eligible for retirement. Effects with open blockers remain native, or retire partially with native fallback retained for the uncovered cases.

## Accepted relaxations and waivers (user decisions, 2026-12-09)

The following relaxations were explicitly accepted during qualification and apply to the criteria below. An effect may retire on the relaxed basis where stated; every gap not listed here remains a gate. Prompt completion alone is not qualification.

- **Paper:** Close-cadence p95 gate left open by decision (averages inside the 4.17 ms budget; shared scheduler unchanged). Criterion 3 is satisfied on averages for Paper.
- **Smoke:** NVIDIA timing accepted (2026-12-04) and Mesa-llvmpipe p95 waived (2026-12-08; no bin distinguishable from native A/A variation, gap is llvmpipe driver/threading overhead). Prompts 16-17 closed on their scoped diagnostic bases (historical-cohort concurrency/memory ratios with no 3% claim; live Open/Close phase-locked with the presentation-clock blocker documented). Criterion 3's Mesa leg is waived for Smoke; the hardware presentation clock, live Move/Resize phase-lock, physical missed-refresh/GPU-peak/VRAM and current-source qualification were **not** waived.
- **Swarm:** fractional-extent variants accepted under the bounded-fringe gate (at most six pixels over 8/255, maximum 128/255) in place of the perceptual gate for 1.25x Move-to-Close; Criterion 1 tolerance is relaxed for those variants only. Fractional extents remain recorded as not qualified for retirement in the matrix until retired under this waiver.
- **Construction:** strict +/-3% parity waived in favor of the adopted no-material-regression gate in absolute frame terms; visual review approved (final crew-carry videos; crane and piece-by-piece side-by-side videos approved 2026-12-11); output-recreation soak accepted with its scoped leak verdict (C++ owners balanced, package GL names/bytes unmeasured and named). Protected capture was **not** waived: the 104 px sentinel column is bounded as a native compositor baseline residual, and capture safety remains unqualified while any sentinel pixel is visible. User decision (2026-12-11): no scoped default flip with native fallback. Retired package-only the same day, after the package covered every case native Construction animated ([cutover record](../unified-runtime.md#construction-package-only-cutover-2026-12-11)).
- **Liquid:** current performance overhead accepted for practical use (Move tuning is not a release blocker absent observable frame problems or reproducible regression); the recentered-Close stock limitation (cannot be authorized from the retained snapshot) is accepted as a permanent documented limitation, with native fallback retained for that case.
- **Burn:** performance qualification superseded by the completed motion review (user approved Open; Close/Move satisfactory); no further optimization or extensive benchmarking is required absent a regression. This does not qualify unsupported routes (capture exclusion and the live-owner protection transition remain as recorded in the closeout).
- **Bubble:** prompt closed on lifecycle and stock-wake witness passes on both drivers; the production output lease and lower-scene refraction/exclusion are restated as blocked on stock Hyprland (no validateScene checkpoint/exclusion fence) and accepted as documented limitations with native fallback. Bubble remains not qualified overall in the matrix.
- **Not waived (examples):** Cloth host-call-budget injection and current private lifecycle evidence; Planet Hop end-to-end performance, animated HUD blur/popups, wide layout and minimum-hardware equivalence; Rotation live popups, non-1x scales, live Mesa session and Mesa timing; Cube physical HDR10 scanout and presentation timing. Closing these needs evidence or a further explicit waiver.

## Retirement criteria (concrete definition)

For an effect to be retired from native, ALL of the following must be met, as relaxed by the accepted waivers above where they apply:

1. **Visual parity:**
   - Package output matches native output within tolerance on the same driver (NVIDIA GLES 3.2 or Mesa GLES 3.0).
   - Tolerance: max RGB delta ≤ 1/255 on covered pixels for "exact" effects; ≤ 4/255 for "approximate" effects (e.g., fluid simulation with non-deterministic noise). Alpha must match exactly.
   - Coverage: all event types the native supports (Open, Close, Move, Resize, and any effect-specific events).
   - Both forward and reverse directions.
   - At least two scales (integral 1.0 and one fractional, e.g., 1.5× or 0.75×).

2. **Lifecycle coverage:**
   - All lifecycle events: init, update, interrupt/cancel, resize, reverse, retire.
   - Capture-replay: replaying a committed frame does not advance simulation state (no new random values, no compute resource swap, no WASM state mutation).
   - Interruption behavior matches native (e.g., interrupted close retains last mapped copy for refraction-based effects).

3. **Performance:**
   - Paired benchmark on the same hardware: package p95 submission ≤ native p95 × 1.03 AND package p95 completion ≤ native p95 × 1.03 (the 3% steady-state margin gate).
   - No missed-refresh regression compared to native.
   - Peak memory within 10% of native (or documented justification for difference).

4. **Resource management:**
   - All GPU resources are properly allocated and retired (no leaks after full lifecycle).
   - WASM linear memory is bounded and returned on retire.
   - No cross-instance contamination in concurrent scenarios.

5. **Safety:**
   - The package respects all compositor safety constraints: protected content, capture-replay restrictions, resource ownership.
   - A hostile or malformed module (if the effect uses WASM) cannot compromise compositor stability.

## Scope

### 1. Retirement of qualified effects
For each effect that passes the criteria above (as relaxed by the accepted waivers, with any uncovered cases retaining native fallback):

1. **Remove or deprecate the native renderer:**
   - Remove the native renderer code from `src/window/<effect>/` or mark it as deprecated/fallback-only.
   - Update `src/window/HyprWindowAnimations.hpp` to remove the native entry (or mark it disabled).
   - Update `src/workspace/WorkspaceStyleList.hpp` for workspace effects.
   - Update `config/settings.json` to remove the native option or mark it as deprecated.

2. **Update the package registration:**
   - Ensure the package is registered in the package loader so it's automatically discovered.
   - Verify that the package's `effect.json` has the correct style name, event mapping, and parameters.

3. **Update documentation:**
   - Update `docs/unified-native-matrix.md`: mark the effect as "retired" with the date and qualifying evidence links.
   - Update `docs/unified-runtime.md`: update the qualification milestone section.
   - Update `docs/configuration.md` (only the auto-generated reference between generation markers) to reflect the new configuration options.

4. **Update authoring examples:**
   - For each retired effect, ensure there is a complete example package in `examples/shaders/` that demonstrates how an external author would implement the same effect.
   - The example should be self-contained and buildable without Hyprimate's native C++ code.

### 2. Configuration migration contract
Status: **active** (Paper defaults to its package under waiver since
2026-12-09; Liquid defaults to its package for qualified cases under waiver
since 2026-12-10; both built-in renderers are retained. Construction is retired
package-only since 2026-12-11, with no backend switch). Implemented in `src/shader/BackendSelection.hpp` (decision + one-time
`FallbackLatch`), `src/window/BackendParameters.hpp` (config accessors + parameter mapping),
wired in `src/plugin/PluginRuntime.cpp`, `src/window/shared/PackageWindowStyle.{hpp,cpp}`,
`src/window/shader/ShaderStyle.hpp`, and `src/workspace/WorkspaceStyleDispatch.cpp`.
Covered by `backend-selection-tests` (`src/shader/tests/BackendSelectionTests.cpp`).

1. **Define the migration path:** done
   - [x] Per-effect, per-case flag: `window.<open|close|movement>.options.<style>.backend`
     (`native|package`) for Liquid, Paper, Cloth, Bubble, Smoke and Burn; Construction's
     keys were removed when it retired package-only. The settings default to `native` except Paper and scoped Liquid (standard-edge Open
     and fixed Close, translated Move). Workspace flags use
     `workspace.options.<rotation|planet_hop|cube|lava>.backend`.
     Case keys win over the shared style key; a case without a bundled package (e.g. bubble
     resize, smoke) stays native even when `package` is selected.
   - [x] Missing/unloadable package: selection is declined and the native renderer serves
     that case; logged once per style/case/package.
   - [x] Runtime fault: the failing style/case/package is latched with a one-time warning;
     later instances fall back and other cases/effects are unaffected. An unpresented
     Open can retry built-in Liquid or Bubble on the same window.
     A changed request or reload clears the latch and may retry the package.
   - [x] Parameter mapping: existing `window.*.options.<style>.*` values map onto the bundled
     package's declared parameters by name (enum options as their package integer codes,
     out-of-range values clamped, undeclared names ignored); explicit `effect_parameters`
     keys win. `mapped_parameters_json()` is the shared mapping entry point.

2. **Implement the migration:** done
   - [x] Backend settings and the generated Wiki configuration reference are updated
     with `tools/generate_config.py`.
   - [x] Parser/selection wiring in `src/` as listed above.
   - [x] Backward compatibility: a config that never mentions `backend` selects the
    settings default and case qualification rules. Liquid's pre-admission Close
    guard rejects recentered placement independently of the backend flag. See the
    [stock result](../unified-runtime.md#scoped-package-default-review-2026-12-10).
   - [x] Fallback warning is one-time per latched style/case/package key.

3. **Document the migration:** partially done
   - [x] The generated Wiki reference documents every `backend` key.
   - [ ] `README.md` section explaining how to switch (README is user-owned; needs explicit
     user request before editing).
   - [x] Parameter mapping and failure behavior documented in the generated key descriptions
     above and in `src/window/BackendParameters.hpp`; per-effect retirement docs still belong
     to Scope 1/3 when an effect is actually retired.

### 3. Documentation updates
1. **docs/configuration.md:**
   - Regenerate only the auto-generated reference between generation markers with `tools/generate_config.py`.
   - Add authoring examples for each retired effect.
   - Document remaining limitations honestly (effects that remain native, known visual differences, performance notes).

2. **`docs/unified-runtime.md`:**
   - Update the qualification milestone section to reflect final status.
   - Ensure the "References and retirement gates" section is concrete (it should define what "qualified" means for each effect type).
   - Document the final state of the unified runtime: which effects are package-based, which remain native, and why.

3. **`docs/unified-native-matrix.md`:**
   - Final update: all effects marked as either "retired" or "native (with reason)".
   - Include links to qualification evidence for each retired effect.

4. **New docs if needed:**
   - `docs/migration/README.md` already exists as the index of briefs. Update it to mark completed sessions.
   - If a new doc is needed (e.g., "Package authoring guide"), create it.

### 4. Final verification
1. **Build the full project** with all retired effects removed and package-based effects active.
2. **Run the full test suite** (or at minimum, all tests that touch the changed code).
3. **Manual smoke test:**
   - Open a window with each retired effect's style. Verify it animates correctly.
   - Close the window. Verify cleanup.
   - Test interruption (resize during animation, close during open).
   - Test with blur enabled and disabled.
   - Test capture (screenshot) during animation.
4. **Verify no native code remains** for retired effects (grep for references to the removed classes/functions).

## Relevant files

### Config
- `config/settings.json` — main config file
- `src/config/` — config parsing (if it exists as a separate module)

### Window animations
- `src/window/HyprWindowAnimations.hpp` — native window animation registry
- `src/window/cloth/`, `src/window/paper/`, `src/window/swarm/`, `src/window/bubble/`, `src/window/smoke/` — native renderers to potentially retire

### Workspace animations
- `src/workspace/WorkspaceStyleList.hpp` — workspace style registry
- `src/workspace/rotation/`, `src/workspace/cube/`, `src/workspace/planet_hop/`, `src/workspace/lava/` — native renderers to potentially retire

### Package runtime
- `src/shader/GlesRuntime.cpp` / `.hpp` — package runtime
- `src/shader/Package.cpp` / `.hpp` — package loading

### Documentation
- `docs/configuration.md` — user-facing configuration reference (generated section only)
- `docs/unified-runtime.md` — runtime qualification milestones
- `docs/unified-native-matrix.md` — capability matrix
- `docs/migration/README.md` — brief index

## Acceptance criteria

1. All effects that passed their session's gates (under the criteria as relaxed above) are retired from native (code removed or deprecated, config updated); uncovered cases of partially retired effects keep native fallback.
2. The configuration migration contract is active: users can switch to package-based effects via config, with graceful fallback.
3. Documentation is complete and accurate: README, unified-runtime.md, unified-native-matrix.md, and authoring examples.
4. The project builds cleanly and all tests pass.
5. Manual smoke test confirms correct behavior for all retired effects.

## Deliverables

1. Updated `config/settings.json` with migration flags.
2. Updated `src/window/HyprWindowAnimations.hpp` and `src/workspace/WorkspaceStyleList.hpp`.
3. Updated `docs/configuration.md` (generated reference only).
4. Updated `docs/unified-runtime.md` and `docs/unified-native-matrix.md`.
5. Final build + test results.
6. Any remaining native code marked as deprecated with a clear comment explaining why it remains.
