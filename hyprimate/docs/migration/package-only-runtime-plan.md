# Plan: a package-only effect runtime in Hyprimate

**Goal:** Any conforming package—bundled or third-party, GLSL-only or WASM—can use the same Hyprimate capabilities. Hyprimate owns capture, scheduling, authorization, and compositing. Packages own the animation. Once an effect is retired, the host never invokes its old built-in renderer.

**Status:** Stock retained Close placement, compositor-owned Close blur, and
explicit window/workspace no-substitution are implemented. Standalone Close
passed on stock NVIDIA and stock Mesa/VKMS. Construction is the first effect
cut over package-only (2026-12-11); the other native renderers and the legacy
automatic fallback remain. See the
[remaining gates](#remaining-gates-for-a-package-only-cutover).

### Retained Close qualification

On stock Hyprland 0.57.2 (`11cbc6c5`), an RTX 2070 SUPER (GLES 3.2), and a
1280×960 untransformed output at scale 1, both independent packages moved the
440×300 client from (72, 96) to (420, 330) without changing the pixels they could
sample. Both had zero interior RGB error, zero changed pixels outside the
presentation tolerance, and an exact erase. The shaders also check the actual
source texture extent and sample beyond the logical source boundary. Each
successful Close copied its crop once (539,904 bytes). The WASM fixture also
trapped a separate Close, submitted no animation frame for it, then ran the
healthy instance of the same package without reload.

The 29 drawn frames in each short profile had draw-interval p95 of 16.76 ms
(GLSL) and 16.73 ms (WASM). Those are nested draw intervals, not physical scanout
timings or a native comparison. Model tests cover fractional placement,
unavailable required placement, optional fixed placement, first-frame failure,
committed replay admission, native fadeout expiry, and protection revocation.
The original nested Mesa route could not initialize an EGL display. Both
independent fixtures later passed on unpatched Hyprland in an isolated KVM/VKMS
guest with Mesa llvmpipe GLES 3.0: zero interior and exterior error, exact
erase, and one 539,904-byte copy per attempt. The WASM arm also passed its
trap/recovery sequence. This qualifies a live compositor route, not physical
GPU scanout. Reproduce with `tests/nested/private_vkms_hypr_evidence.py --plugin
build/hyprimate.so --retained-close /path/to/effect.json --timeout 175` after
building the independent WASM fixture below.

Reproduce with `tests/nested/retained_close_recenter_witness.py OUTPUT --plugin
build/hyprimate.so --render-node /dev/dri/renderD130`. For the WASM route, copy
`tests/nested/fixtures/retained-close-lifecycle/` to a scratch directory, compile
`simulation.c` with `clang --target=wasm32 -O2 -ffreestanding -I examples/shaders`,
and link with `wasm-ld --no-entry --export-memory` as `simulation.wasm` beside the
manifest. Run the same witness with `--package /path/to/effect.json --fault-first`.

The standalone GLSL fixture also passed `--case fractional`, `--case edge`
and `--case fractional-edge` on stock NVIDIA. At 1.25× it recentered a
550×375 device-pixel crop whose near-edge source lay 10 pixels from the right
and bottom edges. Each case copied the crop once, changed no exterior pixels,
and erased exactly. The scale-1 edge arm had zero interior RGB error; the two
1.25× arms had mean error 3.33/255. Scale-one GLSL also passed all eight
output transforms with zero interior and exterior error and exact erase.
The quarter-turn at 1.25× near the edge had mean interior error 3.34/255,
zero exterior change, exact erase, and one 847,344-byte copy. On a quarter-turn,
the WASM fixture trapped without presenting and the next instance passed.
Use `--transform 0` through `--transform 7` with the same witness.

These results cover live placement, not capture re-renders, mirroring, or
worker handoff. Bubble's [stock Close blur](../unified-runtime.md#interrupted-bubble-close-use-blur-on-stock)
is a display substitute for interrupted Close refraction: the compositor
blurs under the package's film without giving the package backdrop pixels.
It is not a grant to retain scene pixels or a capture-exclusion guarantee.

## 1. Define the public contract

Extend the existing manifest and runtime rather than introducing a second package system. A package declares, **per event**, the inputs and operations it requires and which ones are optional. Examples include retained window pixels, output placement, blur coverage, workspace views, and drawing that can outlive its window.

Hyprimate checks the declaration when preparing the package, checks that the current scene can supply it before admitting the event, and revalidates permissions when ownership or output state changes. An optional capability can change what **the same package** draws only if the package explicitly handles its absence. A missing required capability means the event does not run that effect. There is no automatic selection of another renderer.

Installation path, package name, and bundled status grant **no additional privileges**. Keep existing manifest semantics compatible; add a versioned capability where behavior changes. In particular, don’t silently reinterpret existing recentered sampling as a placement request.

## 2. Build generic retained-source placement first

Separate three pieces of state that the current Close path partly couples:

| Piece | What it controls |
|---|---|
| **Source** | The isolated pixels a package may sample, with source-local coordinates. |
| **Placement** | Where Hyprimate puts the rendered result, including offset, bounds, scale, transform, and clipping. |
| **Ownership** | Which window, event instance, output, and frame may use the source and present the result. |

Start by reusing the verified retained-window crop. Expose only the isolated texture, never the monitor framebuffer. A package can render that source at a different position without changing which pixels it can sample. Add the binding and placement path to the shared Close runtime, not to any effect-specific adapter. Reuse the authorized crop for the lifetime of the Close; don’t add a copy or readback per frame.

**First decision gate:** Test an off-center window with asymmetric content using a standalone package. If the existing crop contains the necessary pixels, ship the new placement capability without a new capture path. If real effect-relevant pixels are missing, prototype an owner-only capture at the snapshot producer and require proof of its bounds and provenance. If stock Hyprland cannot supply that proof, report the capability as unavailable on stock. Don’t pass the full framebuffer or treat guessed transparency as captured content.

## 3. Use one admission and presentation model

```mermaid
flowchart LR
    A[Package declares event requirements] --> B[Host checks current scene and grants inputs]
    B -->|Admitted| C[Package stages a frame privately]
    C --> D[Host validates and commits the frame]
    D --> E[Display or replay the committed frame]
    B -->|Denied| F[No package effect]
    C -->|Faulted| F
    D -->|Authorization revoked| F
```

Hyprimate must not suppress the ordinary compositor presentation before it has accepted a usable package frame. A bad frame must not overwrite an already-submitted target. Replay uses a committed result without ticking WASM, stepping simulation, or publishing new continuations. Capture runs under its own authorization; a successful display draw does not authorize export.

On a missing package, runtime fault, or revoked grant, retire the affected instance and release its resources. Other instances keep running. **“No fallback” means no second animation renderer:** Hyprland still owns ordinary display, fadeout, and redaction when an effect cannot run. It does not mean keeping stale package pixels on screen.

### Stock no-substitution evidence

On stock Hyprland 0.57.2 with NVIDIA, the independent
[`first_open_fallback_witness.py`](../../tests/nested/first_open_fallback_witness.py)
observed no built-in or package frames for explicit missing, malformed,
unsupported-event, missing bundled URI, or selectively trapping Open. The
ordinary client remained visible. The same WASM selection drew on later healthy
windows, and an already running sibling continued to draw during a second trap.
Bare style, duration zero, and an automatic missing-bundle request still used
the built-in renderer. Standalone GLSL and WASM recentered Close passed again;
a denied explicit legacy recentered Liquid Close drew neither renderer.

The independent GLSL
[`workspace_admission_witness.py`](../../tests/nested/workspace_admission_witness.py)
observed ordinary Hyprland motion and zero Hyprimate draws for malformed and
missing replacements. Each subsequent valid selection ran only the package.

**Workspace late-fault boundary:** The stock adapter can decline before
admission, but completes Hyprland's motion before admitting its own captured
turn. Its render hook can suppress the native pass before the queued package
pass executes. Once that has happened, a late failure does not run a built-in
effect or replay a stale capture. The existing guard may clear the owned
frame and damage for settled compositor presentation; it cannot resume the
original motion. Closing this gate needs an accepted compositor submission
before suppression, or a host-managed way to retain or requeue ordinary motion
when a queued replacement is rejected. This is not qualified by the
prepare-time denial witness.

## 4. Add the other capabilities through the same model

Don’t bundle all of this into the first change. Give each capability its own host contract and stock verification:

- **Window lifecycle and geometry:** typed Open, Close, Move, and Resize inputs; interruption and handoff using host-validated committed state; explicit resource behavior when size, scale, or context changes. Reuse shared geometry helpers where they fit, but keep the effect’s motion decisions in the package.
- **Blur and scene inputs:** the package supplies coverage or a matte; the compositor samples and blurs the backdrop. Lower-scene sampling is a separate, explicitly authorized input. Blur support must not imply access to backdrop pixels.
- **Workspace and output:** named, bounded scene views and output-scoped placement. Make output recreation, reversal, queued turns, and gestures explicit lifecycle cases. Any draw that outlives its owner needs its own revocable grant, lifetime bound, and cleanup rules.
- **Capture and replay:** keep live display, capture projection, and replay distinct. If stock lacks a reliable exclusion fence or scene receipt, don’t advertise that capability or infer it from a screenshot.

Implement providers by **capability**, not by effect. Unsupported combinations should return a clear reason an author can diagnose without inspecting compositor internals.

### Stock posed Close blur

The `posed_close_blur` declaration makes an existing compositor-owned route
required or optional for a fixed, synchronous Close. In the independent WASM
[`posed_close_blur_witness.py`](../../tests/nested/posed_close_blur_witness.py)
on stock 0.57.2/NVIDIA, blur-off required Close left Hyprland's ordinary
fadeout and drew zero package frames. Blur-off optional Close drew color with
no posed submissions. Blur-on required Close drew 85 paired frames, softened
the lower-window edges, and stopped when the shorter native fadeout expired.
The shader never signaled lower-scene availability; all arms erased exactly.
The same witness deliberately draws past the declared pose into the padded
target; the stock final compositor pass clips that paint, and no sentinel
or residual pixels were observed. The production Bubble witness also passed.
These are display results, not capture-exclusion evidence. Use the witness
with the standalone fixture in `tests/nested/fixtures/posed-close-blur/` and
compile its guest as for the retained Close fixture above.

Follow-up stock reruns of the Bubble backdrop and paired Close blur witnesses
both stopped at a `hyprctl configerrors` IPC read failure before completing
their assertions. They add no production Bubble qualification; the focused
NVIDIA and Mesa lifecycle replays passed.

## 5. Qualify the runtime with independent packages

Write small external fixtures that do not reuse built-in effect code. Use both a GLSL-only fixture and a WASM lifecycle fixture to exercise the public path.

- **Correctness:** asymmetric textures and sentinel pixels prove the package cannot sample outside its source; placement remains correct at fractional origins and scales, across transforms, and near output edges.
- **Lifecycle:** cover interrupted Open/Move/Resize → Close, reload, output removal, and context replacement. Check that replay does not advance state and retired pixels erase cleanly.
- **Authorization and fault isolation:** revoke protection after admission, lock the session, exercise capture and mirroring, and inject malformed packages, traps, and budget exhaustion. Assert no protected pixels escape, no built-in renderer runs, and healthy sibling instances are unaffected.
- **Stock evidence and cost:** witness the actual compositor route on NVIDIA and Mesa where available; label blocked routes separately. Measure copy count, memory, and frame cadence before making a capability the default. Offscreen tests can prove sampling math, but not compositor authorization or presentation.

### Stock lifecycle and protection evidence

The independent [lifecycle witness](../../tests/nested/retained_close_privacy_fault_witness.py)
ran on stock NVIDIA. A real session lock replaced an active retained Close
with the uniform lock surface; unlock succeeded. A separate mapped Open lost
its package draw when `no_screen_share` was enabled. Its ordinary fiducials
returned on the display and were absent in the single inner output capture.
This does not demonstrate revocation after unmap: Hyprland could no longer
address the Close owner. The model covers that revocation path; it is not
live capture or mirror evidence.

Reload, output removal with a surviving output, and replacement of the
removed output eliminated the active Close's test marker. A separate WASM
Close exhausted its fuel and faulted once; an already-running healthy
instance drew another 32 shader frames. These are specific marker/route checks,
not proof of exact backdrop erase during reload, GL context replacement, or
capture replay.

An independent checkpointed v3 Open drew visibly but failed to continue into
Close: one retained crop was copied, then the renderer reported `no authorized
window lifecycle pose`. It drew zero Close frames, used no built-in renderer,
and erased exactly. The result reproduced with outer-only observation (no
inner capture before unmap) and with ordinary native fadeout enabled. Separate
Move/Resize probes drew worker frames but did not qualify interrupted Close.
The independent worker handoff remains unqualified; the Open failure alone
does not establish which admission step rejected the predecessor or prove
that stock Hyprland cannot support any handoff.

## 6. Retire native renderers one at a time

Once the public contract passes independently, migrate each bundled effect as an ordinary consumer. Verify what it ships, which cases it claims, and what happens on a denied or faulting event. Only then remove its production renderer, backend switch, and fallback dispatch. Keep shared simulation code if packages use it, and keep old renderers test-only if needed as parity references. Document obsolete configuration keys rather than silently reinterpreting them.

**First implementation milestone:** a third-party package can recenter a retained Close on stock Hyprland, using only authorized pixels and with no effect-specific host branch. That proves the design before we expand it to blur, scene inputs, or detached drawing.

### Construction package-only cutover

**Status (2026-12-11): done.** Construction runs only from `wasm-construction/effect-unified`; the production native renderer and its backend switch are removed. The coverage below was closed as follows: `window_lifecycle.partial_close_source` for clipped Close; fractional-scale guest paths; native motion admission; and seated Open → Close from the freshly authorized snapshot rather than a synthesized presentation receipt. Admission semantics changed only for Construction (no substitution, no fault latch); Liquid, Paper and Bubble keep the compatibility latch. Citations to `ConstructionLiveStyle.cpp` and `ConstructionStyle.hpp` below refer to the removed renderer. Remaining limits and the stock record: [cutover record](../unified-runtime.md#construction-package-only-cutover-2026-12-11).

**Gate (user decision 2026-12-11):** Do not flip the default until the package covers every case native Construction would animate, with no native renderer substitution. A denied capability leaves ordinary compositor presentation; it does not authorize another renderer (`docs/migration/package-only-runtime-plan.md:62-68,84-99,199-201`).

**Coverage to match**

- **Open:** Native admits positive-duration, usable goal, rest capture and work area; the guest additionally requires integral scale and device-pixel capture edges and a capture enclosing the body (`src/window/construction/ConstructionLiveStyle.cpp:120-130`; `examples/shaders/wasm-construction/simulation.cpp:90-98,342-368`). Fractional scale and nonintegral edges are native-capable gaps; body-excluding reframes require comparison against native output, not assumed parity.
- **Move:** Native admits usable endpoints, valid timing and a real translation without workspace shift; `crew_carry`, `crane` and `piece_by_piece` use their respective motion models. `native` deliberately opts out. The guest additionally rejects fractional scale and some capture/inset changes; alternate variants require a valid authorized output layout (`src/window/construction/ConstructionLiveStyle.cpp:259-261`; `src/window/construction/ConstructionMotionSite.cpp:69-80`; `examples/shaders/wasm-construction/simulation.cpp:112-115,176-196,263-339`).
- **Resize:** The three non-native transports use intact stretch when `MotionSite::admits` sees a real size change; `native` opts out. The guest’s fractional-scale and geometry gates likewise need parity testing (`src/window/construction/ConstructionMotionSite.cpp:69-79`; `examples/shaders/wasm-construction/README.md:8-14`; `examples/shaders/wasm-construction/simulation.cpp:263-326`).
- **Fresh Close:** Native accepts a positive finite scale and a clipped crop when the required source is covered; its test admits an identity, partially off-screen crop at 1.5×. The guest requires scale 1, integral capture and full on-screen enclosure. The host also requires the complete rounded crop inside the snapshot and isolates only that complete rectangle (`src/window/construction/ConstructionCloseSite.cpp:85-107,138-152`; `src/window/construction/tests/ConstructionCloseSiteTests.cpp:278-302`; `examples/shaders/wasm-construction/simulation.cpp:252-257`; `src/window/WindowAnimationsClose.tpp:446-463`; `src/shader/hyprland/WindowRenderer.cpp:517-550`).
- **Retained/regional Close:** Native requires a matching published body/capture and current artwork, and rejects an attached crane; it can use native-seated publication. The guest additionally requires the immediately preceding projected tick to be promoted and matching, and rejects native-seated or unpromoted publication. Determine which of those native-admitted cases can obtain a host-validated predecessor on stock before claiming parity (`src/window/construction/ConstructionLiveStyle.cpp:193-222`; `examples/shaders/wasm-construction/simulation.cpp:225-246`; `examples/shaders/wasm-construction/README.md:29-34`).
- **Shared denials:** Protected mapped and Close sources are denied for both routes; preserve ordinary presentation, not new access. Invalid timing, shifted workspace, changed scope, stale publication and missing layout need case-by-case comparison: a package denial alone does not prove native would animate (`src/window/construction/ConstructionStyle.hpp:55-59`; `src/window/WindowAnimationsMapped.tpp:331-342`; `src/window/WindowAnimationsClose.tpp:250-256`; `examples/shaders/wasm-construction/README.md:25-34`).

**Capabilities and package work**

1. Provide any package a versioned, owner-only source grant describing logical capture, actual isolated device-pixel crop, scale, transform, clipping and source-local mapping. Support fractional origins/scales and clipped crops only where snapshot provenance and bounds prove the exposed pixels; never expose the monitor framebuffer or synthesize missing pixels. Reuse the crop for the event, and revoke it on owner/output/protection changes (`docs/migration/package-only-runtime-plan.md:68-82,129-138`; `src/shader/hyprland/WindowRenderer.cpp:541-550`).
2. Make Construction’s guest and shaders consume that mapping instead of `fixed()`, scale-1 and full-screen tests; emit only authorized Close source faces, including native’s bilinear-edge restriction. Remove guest-only integral-scale restrictions for Open and motion after validating sampling and device alignment. Preserve real body/capture and timing restrictions where native needs them (`examples/shaders/wasm-construction/simulation.cpp:90-115,252-255,342-360,430-445`; `src/window/construction/ConstructionCloseSite.cpp:138-152`).
3. Supply a generic, revocable committed-predecessor/source handoff with owner, output, geometry and presentation provenance, including a verified native-seated identity where available. Let the guest reconstruct regional Close only from that grant. Extend the existing authorized output-layout contract if it cannot represent a native-admitted alternate Move; do not invent output inventory or source pixels (`src/window/shared/PackageWindowStyle.cpp:648-683`; `examples/shaders/wasm-construction/simulation.cpp:176-196,225-246`; `docs/migration/package-only-runtime-plan.md:97-99,133-138,220-225`).
4. Qualify the generic capabilities with independent packages and stock compositor evidence before using them for Construction. If stock cannot prove the necessary source or accepted predecessor, keep the default unchanged and record the unavailable capability; guessed transparency or a display draw is not proof (`docs/migration/package-only-runtime-plan.md:80-82,162-169,189-197`).

**Admission and cutover**

- Represent admission as **admitted / declined / faulted**, including retained handoff and source binding. A guest `DECLINE` or host refusal is per-window, releases its resources and leaves ordinary presentation; it must not latch an event. In particular, replace the unconditional fault notes on false `begin()` for Open, motion and Close, including the retained branch. Real execution faults retain fault latching, but a retired Construction route must never select native as the consequence (`src/window/shared/PackageWindowStyle.cpp:270-296,414-418,614-620,679-697,947-959,1614-1636`; `docs/migration/package-only-runtime-plan.md:97-99`).
- Add `wasm-construction` and its complete manifests, shaders, WASM and atlas to the normal generated-package install loop, respecting staged-package precedence and declaring its model/atlas inputs; atlas generation needs host C++ and libpng. Flip the Open, Close and movement backend defaults only after the gates pass, remove Construction’s native fallback dispatch and obsolete switch as part of retirement, and update generated configuration and user-facing descriptions (`src/window/shader/Style.cmake:11-17,31-53,172-227`; `examples/shaders/wasm-construction/README.md:49-57`; `config/settings.json:122-124`; `docs/migration/package-only-runtime-plan.md:199-201`).
- **Visual scope:** Crew-carry footage has user approval; piece-by-piece footage has no recorded human review, and crane has no recorded approval in that closeout. Do not treat package draw receipts as approval for those variants (`docs/migration/liquid-burn-construction-closeouts.md:471-486,649-660`).
- On stock Hyprland 0.57.2, adapt `tests/nested/liquid_package_evidence.py`, `tests/nested/first_open_fallback_witness.py`, `tests/nested/window_open_lifecycle_evidence.py` and `tests/nested/mapped_package_blur_evidence.py` to run an **unset-backend** Construction arm first: Open, each Move transport, Resize, fresh and retained Close; compare fractional/off-screen Close against native controls; check protected parity, missing and faulting packages with zero native substitution, healthy sibling instances and unaffected other effects. Verify actual package draws, ordinary presentation on denial, cleanup, and visual review separately (`tests/nested/liquid_package_evidence.py:40-76,307-346`; `tests/nested/first_open_fallback_witness.py:114-141,163-184`; `tests/nested/window_open_lifecycle_evidence.py:392-411`; `tests/nested/mapped_package_blur_evidence.py:444-484`; `docs/migration/package-only-runtime-plan.md:162-169`).

### Remaining gates for a package-only cutover

- **Upstream — scene validity and capture exclusion.** The compositor must
  certify the contributors, protection and owner/output generation at the
  same composition checkpoint, revoke that authorization before reuse, and
  exclude the resulting display-only draw from every final capture and mirror
  path. Damage tracking and invalidation are useful for repaint, but cannot
  provide those guarantees. Stock interrupted Bubble Close therefore uses
  blur, not retained refraction. The [Bubble Wiki warning](https://github.com/JustinBacher/hyprimate/wiki/Bubble)
  still applies to refracting Bubble output. Keep Bubble's native default and
  [existing retirement disposition](retirement-config-migration-docs.md#accepted-relaxations-and-waivers-user-decisions-2026-12-09).
- **Upstream — workspace late rejection.** Admission and compositor
  suppression need to be atomic, or the compositor must let the plugin retain
  and requeue ordinary motion. The current stock terminal fallback is settled
  compositor presentation, not resumption of the original transition.
- **Hyprimate qualification.** Diagnose the independent worker continuation
  fault and verify accepted predecessor pixels and non-advancing replay.
  Exact presentation receipts are distinct from the stock best-effort receipt;
  do not turn an unverified pose into an accepted one to make stock pass.
  Context replacement, replay, and capture/mirror paths still need scoped
  evidence; display-only and model tests cannot close those gates.
- **Renderer retirement.** Use the [effect qualification matrix](../unified-native-matrix.md)
  and the [accepted waivers](retirement-config-migration-docs.md#accepted-relaxations-and-waivers-user-decisions-2026-12-09)
  for each effect's remaining scope. Construction is retired package-only.
  Paper's package default still intentionally leaves a selectable native
  fallback, and Liquid's default is limited to qualified cases. Remove neither
  fallback as an incidental
  consequence of the stock witnesses. The package-only goal also requires
  eliminating routing that depends on bundled origin without changing the
  documented behavior of packages that use it today.
