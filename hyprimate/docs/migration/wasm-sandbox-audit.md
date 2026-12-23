# WASM ABI and sandbox audit

Scope: ABI and sandbox portions of [runtime-hardening-wasm-workload.md](runtime-hardening-wasm-workload.md). Benchmarking and worker-pool scheduling are not covered. Line numbers refer to the tree at the time of audit.

## ABI review

| Header | Verdict |
|---|---|
| `examples/shaders/hyprimate_wasm_v1.h` | Complete for the legacy CPU stage: frame, parameters (read, write, batch), output info, buffer/field upload, index upload. All records are fixed-size and little-endian. **Gap fixed:** it had no wire-layout assertions (the host asserted sizes only in `src/shader/GlesWasm.cpp:14-16`, never visible to guest authors). Size and key-offset `_Static_assert`s were added (lines 60-74), plus a header comment stating the versioning rule: layouts, enum values and import signatures are never repurposed; incompatible changes need a new import namespace and manifest ABI version. |
| `examples/shaders/hyprimate_window_worker_v1.h` | Job (568 B) and result (8 B) already asserted. **Fixed:** comment claimed Move only; the host also admits sole-event Open (`docs/wasm-effects.md` worker v1 section). Added the independent-versioning and ownership note. |
| `examples/shaders/hyprimate_window_worker_v3.h` | Publication/obstacle sizes asserted. **Fixed:** added alignment and extension-offset assertions (24 for `confirmed_serial`, 40 for `retain_from_serial`, 8 for `boxes`), and corrected `read_handoff` text: invalid use *traps* (`src/wasm/WasmRuntime.cpp` host callback, "Host operation failed"), it does not return a negative value the guest can ignore. |

Plan capabilities against the ABI: elapsed/delta/progress/direction/geometry/scale/seed (`frame`); parameters read and write; GPU field and buffer uploads; index streams; compute/render resources by declared output slot only; lifecycle events via `event`/`phase`; deterministic seeds. Intentionally absent: native pointers, GL names, files, clocks, environment, threads. "Retire/interrupt/cancel" are host-side events: guest code is not called on release or cancellation (`docs/wasm-effects.md` line 65).

Residual ABI observations (documented, not changed): ABI 1 has no per-import capability/version query; compatibility is by import module name and manifest `abi`. This is adequate while changes are additive in new modules (`hyprimate_window_worker_v3`, `hyprimate_continuation_v2..v4`).

## Sandbox audit

| Mechanism | Enforcement | Result |
|---|---|---|
| Linear memory | Initial minimum ≤ 512 pages (`WasmRuntime.cpp:471-478`); store limiter 32 MiB, one memory (`:1091`); memory64, shared memory, multi-memory off (`:151-170`) | Enforced. Growth beyond cap returns -1 (`guest.c grow_memory`, existing test). |
| Stack | `max_wasm_stack` 512 KiB (`:151`) | Enforced. **New test** `stack_and_direct_memory_traps`: unbounded recursion traps; sibling store unaffected. |
| Tables / instances | Limiter: 4096 elements, 1 instance, 1 table, 1 memory (`:1091`); global 16 modules (`:51`) and 16 stores (`:52`) | Enforced. **New tests** `sandbox_admission_and_tables`, `compilation_and_live_caps`: oversize/extra tables fail instantiation, growth past cap fails, 17th module/store rejected, reservations return on destruction. |
| Fuel | Per-tick 32M default, ≤128M override (`WasmRuntime.hpp:27-28`); workers yield per quantum, cap 16 quanta and 750 ms (`WasmRuntime.cpp:1786,1810,1828`) | Enforced. Existing tests for spin guests and worker deadline; package test now proves exhaustion retires the instance. |
| Host calls / transfer | 64 calls and 8 MiB per tick (`:763,:867`); math 2^21 per lifecycle tick, 131072 per worker quantum (`:634-677`) | Enforced; validated before the host callback runs (alignment, bounds, overflow). |
| Memory ranges | `ptr`/`length` checked against current memory size, with overflow-safe arithmetic (`:866`) | Enforced; existing out-of-range and unaligned tests plus new direct out-of-bounds load. |
| Resource ownership | Slots index the pass's declared output list; parameter writes only to the pass's declared parameters (`src/shader/GlesWasm.cpp`, `GlesWindowLifecycle.cpp:470-510`) | Enforced. A guest cannot name a GL object. |
| Module size | 512 KiB at manifest load (`Package.cpp:149`) and at `prepare` (`:1004`) | Enforced. **New test** at exactly 512 KiB and 512 KiB + 1. |
| Compilation | Pre-scan: ≤4096 bodies, ≤128 KiB per body, ≤4096 locals per function, ≤65536 per module, no start section (`:49-60,292`); parallel compilation off; compiles serialized (`:1029`) | Enforced before the engine sees the bytes. **New tests** cover each preflight limit. |
| Traps / failure | A trap or nonzero status yields an error; the render path sets `faulted` and refuses all further work without touching the target (`GlesRuntime.cpp:856`). Worker `fault` cancels its future and publication receipts (`WasmRuntime.cpp:1690-1730`). | Enforced. **New** `hostile_instances_retire` (`WasmPackageTests.cpp`) runs trap, fuel, host-call budget, bad range, bad alignment, direct out-of-bounds and undeclared-parameter guests through the real render path on native and SLIBS backends: each retires only its own instance, target pixels are untouched, a sibling still renders, no GL error. |

## Confirmed gaps

No runtime-code gap was confirmed: every listed limit is enforced and now has a hostile-module test. The only defects found were ABI header documentation/assertion gaps, fixed above.

## Residual limitations (not fixable by this runtime)

1. **Compilation has no wall-time or process-memory bound.** Preflight bounds size and expansion, but Cranelift time and memory for a 512 KiB module are not metered, and `Module::prepare` runs synchronously. A malicious package can stall the thread that loads it. Packages are trusted-at-install; there is no deadline.
2. **Synchronous lifecycle stages run on the compositor thread** with up to 128M fuel per tick. Fuel is not wall time; instruction mix changes cost. Only the async worker profiles have a wall deadline (750 ms per invocation, checked when polled).
3. **GPU work is not metered.** A shader or draw count in a package can consume GPU time regardless of WASM limits. A bounded upload or compile can also stall the driver.
4. **Wasmtime's trap handler stays mapped for the process lifetime** (see `docs/wasm-effects.md`, Budgets).
5. **Global store/module caps are first-come.** One package can exhaust the 16-store budget and deny later admissions; this is a denial of effect, not of the compositor.

## Verification

Built in `/var/tmp/wasm-audit` (RelWithDebInfo, Wasmtime 51): `shader-wasm-runtime-tests` (including the three new functions), `shader-wasm-package-tests` on the compute package for native and SLIBS (EGL surfaceless, NVIDIA GLES 3.2), `shader-window-worker-tests`. All pass. The edited headers were also compiled as C and C++ for `wasm32`.
