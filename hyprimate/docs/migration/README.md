# Migration task briefs

These briefs decompose the remaining work in the unified animation runtime plan
(see [unified-runtime.md](../unified-runtime.md) and [unified-native-matrix.md](../unified-native-matrix.md)) into independent agent sessions. Each brief is self-contained: it names the scope, the open blockers from the current docs, the relevant source files and test harnesses, and the acceptance criteria.

Sessions A–H can run in parallel. Session I (retirement and config migration) depends on A–H producing qualified evidence or documented gaps.

| Brief | Scope | Depends on |
|---|---|---|
| [A — Cloth v3 qualification](cloth-v3-qualification.md) | Open/Close/Move/Resize for the v3 Cloth worker packages — **near complete**: fade-on lifecycle/replay pass and held Move-to-Close continuity captured on stock 0.57.2 (prompt 13 closed 2026-12-09); host-call-budget and current private lifecycle gates remain | None |
| [B — Paper crumple extension](paper-crumple-extension.md) | Scale, quality, seed coverage for Paper Open/Close; Move/Resize state handoff — **completed**, see the brief's Outcome | None |
| [C — Swarm full event coverage](swarm-full-coverage.md) | Resize, fractional/scaled placement, workspace motion, RNG continuity across interruptions — **completed** with accepted NVIDIA p95 exceptions (Open/Move 440×300); see the brief's Status | None |
| [D — Bubble integration gaps](bubble-integration-gaps.md) | Production output lease, mapped refraction sampling, wake/vestige independent clocks | None |
| [E — Smoke retirement gate](smoke-retirement-gate.md) | Workspace capture, scaled/concurrent workloads, end-to-end cost — **prompts 15–17 closed in-session**: NVIDIA timing accepted by the user (2026-12-04), Mesa-llvmpipe p95 waived by the user (2026-12-08), concurrency/memory reported diagnostically, live Open/Close phase-locked measured with the presentation-clock blocker documented; retirement sub-gates remain (hardware presentation clock, Move/Resize phase-lock, physical missed-refresh/GPU peak, current-source evidence) | None |
| [F — Liquid/Burn/Construction closeouts](liquid-burn-construction-closeouts.md) | Burn: **motion review complete** (2026-12-08), performance gate superseded. Liquid: recentered Close documented limitation, performance tradeoff accepted. Construction: **visual review approved** and **no-material-regression gate adopted** (2026-12-08); matched performance, output-recreation proof and capture safety remain open — native retained. See the brief's closeout results | None |
| [G — Workspace qualification](workspace-qualification.md) | Rotation, Cube (solid + inside_out), Planet Hop, Lava full event coverage — Lava **complete**; Rotation gap fills/HUD matched (timing remaining); Planet Hop focused material parity **complete** (prompt 18 closed in-session), end-to-end performance unqualified; Cube **in progress** | None |
| [H — Runtime hardening and WASM workload verification](runtime-hardening-wasm-workload.md) | Host ABI finalization, sandbox audit — **complete**; full-workload performance verification **pending** (prompt 22) | None |
| [I — Retirement and config migration](retirement-config-migration-docs.md) | Retire qualified native renderers, activate config migration contract, docs | A–H (or partial with documented gaps) |

## Recommended agent per brief

| Brief | Agent | Rationale |
|---|---|---|
| **A — Cloth v3** | `mid-level-developer` | Queue scheduling fix is a well-scoped race/ownership edit; rest is evidence capture. |
| **B — Paper crumple** | `intern-developer` | Test matrix execution + small handoff edit. Clear contract, no open design decisions. |
| **C — Swarm** | `mid-level-developer` | Fractional placement and workspace motion need understanding of coordinate mapping; RNG continuity is script-driven. |
| **D — Bubble** | `senior-developer` | Two new runtime capabilities (bounded scene capture for refraction, independent clock mechanism) with resource-ownership and synchronization implications. |
| **E — Smoke** | `intern-developer` | Almost entirely benchmarking and concurrency testing. Workspace capture is a quick determination from reading code. |
| **F — Liquid/Burn/Construction** | `senior-developer` (Burn/Liquid portions), `mid-level-developer` (Construction) | Screen-scoped state design and recentered close authorization are safety-relevant runtime changes. Construction is test runs. |
| **G — Workspace qualification** | `senior-developer` (Planet Hop, Lava portions), `mid-level-developer` (Cube, Rotation) | Planet Hop material parity and Lava burn_up capture planes involve shader-level reasoning. Cube/Rotation are validation. |
| **H — Runtime hardening** | `senior-developer` (ABI/sandbox audit), `intern-developer` (full-workload benchmarks) | ABI finalization and sandbox audit require security reasoning. Benchmarks are mechanical execution. |
| **I — Retirement + config migration** | `mid-level-developer` | Mechanical code removal, config changes, docs. Migration contract design is straightforward. |

> **Note:** For briefs with mixed tiers (F, G, H), split the work into separate sessions per sub-scope if using a single agent tier. The senior portions should not be diluted by the mechanical portions.

## Ground rules for all sessions

1. **Read the current docs first.** The state of the world in `docs/unified-runtime.md`, `docs/unified-native-matrix.md`, and the per-style docs (`burn.md`, `lava.md`, `planet-hop.md`, `construction.md`, `paper-crumpling-investigation.md`, `window-continuations.md`, `compute.md`, `wasm-effects.md`, `shaders.md`) is the source of truth for what is qualified and what is open. Do not assume a capability exists because an example package directory exists — verify against the docs and the actual code.
2. **Do not change native defaults.** All work in these briefs produces opt-in package candidates and evidence. Native renderers remain selected by default until Session I retires them.
3. **No changes to README.md** unless explicitly requested (it is user-owned).
4. **Evidence over claims.** Every qualification claim must reference a concrete capture directory, test run, or benchmark output with provenance (driver, GLES version, seed, resolution, plugin hash). Follow the conventions in `docs/unified-native-matrix.md#evidence-and-reproducible-entry-points`.
5. **Do not extend the package format through animation-specific exceptions.** If a capability is missing from the runtime, fix the runtime (or document it as a documented limitation), do not add an effect-specific workaround.
6. **Preserve compositor safety.** Source authorization, protected content, capture-replay isolation, resource ownership, and fallback policies must be preserved. A package that exposes protected pixels or corrupts another effect is a failure regardless of visual quality.
7. **Update the docs as you go.** When you qualify (or document a gap for) an effect, update the relevant section of `docs/unified-native-matrix.md` and `docs/unified-runtime.md` so the next session sees the current state.
