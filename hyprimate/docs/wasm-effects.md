# WASM effects — manifest v2, CPU ABI v1

Use [GLSL](shaders.md) for ordinary rendering and [portable compute](compute.md) for GPU-resident parallel data. WASM CPU passes are optional at the effect level; they are useful for stateful logic or geometry that needs CPU computation. The same package can combine all three. WASM does not give access to the compositor or to OpenGL.

## Build the required runtime and example

Provide the Wasmtime **51** C API SDK (headers and shared library) with Cranelift, for example from the [official v51.0.0 releases](https://github.com/bytecodealliance/wasmtime/releases/tag/v51.0.0), and a WASI SDK in `WASI_SDK_PATH` to generate the built-in `wasm-swarm` package. When usable copies are not found, CMake instead downloads pinned, hash-checked Wasmtime v51.0.0 and WASI SDK 25.0 releases (Linux x86_64/aarch64, network required on first configure) into `build/_hyprimate-sdks/` and uses them through the same variables; installed copies always win. Opt out with `-DHYPRIMATE_FETCH_WASM_SDKS=OFF`, which restores the hard failure when either is missing. Disabling `HYPRIMATE_ENABLE_WASM` is not supported, and there is no native production fallback. Make the Wasmtime shared library available to the dynamic loader when loading the plugin (a fetched copy is found via the plugin's RUNPATH while the build tree survives).

```sh
WASI_SDK_PATH=/opt/wasi-sdk cmake -S . -B build-wasm -G Ninja \
  -DHYPRIMATE_ENABLE_WASM=ON -DWASMTIME_ROOT=/path/to/wasmtime-c-api \
  -DBUILD_TESTING=ON
cmake --build build-wasm --target hyprimate wasm-swarm-package shader-wasm-package-tests shader-wasm-runtime-tests -j2
ctest --test-dir build-wasm -R "^shader-wasm-" --output-on-failure
```

The normal build generates the complete built-in `wasm-swarm` package; `cmake --install` installs it. The combined `wasm-compute` example remains a separately staged package at `build-wasm/wasm-compute/effect.json`; it is not a replacement for the built-in package or a config default. Copy that package directory to any location, and select it using the existing [effect path configuration](shaders.md#select-effects-independently).

For a standalone 1920×1080 submission sample, build `shader-runtime-bench`
and pass `--package build-wasm/wasm-compute/effect.json`. This does not measure
compositor or display latency. Use existing project harnesses for end-to-end
workloads. On Linux, the nested evidence runner can also exercise real rendering
and active plugin unload:

```sh
python tests/nested/wasm_evidence.py /tmp/wasm-evidence \
  --plugin build-wasm/hyprimate.so \
  --package build-wasm/wasm-compute/effect.json --render-node /dev/dri/renderD128
```

Choose the render node expected by the private compute harness. Use `--backend slibs`
to request the raster backend in that same hardware compositor.

To build the same module without CMake, copy the [example package](../examples/shaders/wasm-compute/) into an authoring directory and use Clang with its `wasm32` target plus LLD:

```sh
clang --target=wasm32 -O2 -ffreestanding -I /path/to/hyprimate/examples/shaders \
  -c simulation.c -o simulation.o
wasm-ld --no-entry --export-memory simulation.o -o simulation.wasm
```

Distribute the manifest, `.wasm`, shaders and assets. Only the producer needs Clang. The C header is a convenience: any toolchain producing core `wasm32` with the same wire records, imports, and exported function signatures can author a package. A language runtime that requires WASI or imports libc functions from the host will not load; use a self-contained freestanding build. The production runtime does not load precompiled native code or engine-specific serialized modules from a package.

## Manifest additions

Version `1` is unchanged; version `2` supports the same graphics/compute syntax and adds optional CPU stages:

```json
{
  "version": 2,
  "events": ["open", "close"],
  "wasm": {"path": "simulation.wasm", "abi": 1},
  "passes": [
    {"name": "start", "phase": "initialize", "cpu": "start"},
    {"name": "simulate", "phase": "update", "cpu": "step"},
    {"name": "draw", "fragment": "render.frag", "outputs": ["output"]}
  ]
}
```

* `wasm` declares exactly one package-relative regular file (maximum 512 KiB). The asset path cannot traverse parents or use symlinks. A module with no CPU pass is rejected. Without CPU passes use the ordinary GLSL fragment form, or declare graphics/compute passes as before.
* A CPU pass accepts `name`, `phase`, `cpu`, optional `iterations` (default 1), `parameters` (array of writable parameter names), and `outputs` (ordered declared persistent buffers, fields, or index streams). It cannot specify shaders, GPU inputs/blocks, a mesh, blend, clear, or feedback. Each invocation must publish every output once. Buffers and fields are uploaded in full. Single resources are named directly; ping-pong producers must use `name.write`, with consumers using `name.read`. Each iteration publishes successful writes before the next pass or iteration.
* A named mesh may read WASM-populated vertex or instance buffers. In v2 it can also take bounded `int` parameters for the submitted vertex or immutable index prefix and instance count. The [WASM mesh example](../examples/shaders/wasm-mesh/effect.json) uploads per-instance locations and controls both counts without compute. Build it with `cmake --build build-wasm --target shader-wasm-mesh-example`; load `build-wasm/wasm-mesh/effect.json`.
* A compute kernel may consume the CPU's typed field on either backend, and vertex/fragment shaders can sample the result without a readback.
* Initialization runs once for a newly allocated instance. Update runs at most once per live tick (with the pass iteration count inside it); render uses the last committed simulation state. Captures never execute a CPU pass. Changes to the resource extents replace state; release/cancellation does not call guest code.

### Streamed mesh indices

Declare `"index_stream": {"format": "u16", "capacity": 4096}` on a mesh
instead of a literal `indices` list. `u32` is also supported. A CPU pass
declares the corresponding output as `"mesh.<mesh-name>.indices"`; it must
publish the stream before a raster render pass uses the mesh. The declared
vertex count and storage capacity are fixed and budgeted. An upload updates
the active prefix; no `draw_count` parameter is needed or permitted for
that mesh. An empty upload draws no geometry. `draw_instances` still applies.
Streamed indices cannot be used as shader blocks, compute inputs or
transform-feedback storage.

The [streaming example](../examples/shaders/wasm-indexed/effect.json) changes
which triangle renders without changing its vertex data or index count,
then publishes an empty stream. Build it with
`cmake --build build-wasm --target shader-wasm-indexed-example`; load
`build-wasm/wasm-indexed/effect.json`.

## ABI v1

Declare exports as `() -> i32` and export one unshared `wasm32` linear memory named `memory`. A nonzero result or trap faults the instance. There is no module start function; use an explicit `initialize` pass. Guest linear memory and globals survive between passes for that instance and are not shared across instances. Seed a guest PRNG from the deterministic instance seed; the engine provides no ambient clock or random source.

The module name for the imports is `hyprimate_v1`. Each returns `i32` (zero means success); invalid invocations fault, not an optional status the guest can ignore. All arguments are WebAssembly `i32` interpreted as unsigned offsets, counts, or slots. Pointers must be 4-byte aligned, sizes must fit within the current memory, and no borrowed address survives the import. Structures below use little-endian 32/64-bit integers and IEEE-754 binary32, no host pointers or C++ layout. [The C header](../examples/shaders/hyprimate_wasm_v1.h) is the field-order and enum reference.

| Import | Meaning |
|---|---|
| `frame(ptr)` | Writes a 128-byte `HyprimateFrameV1` with event, phase, iteration, tick, seed, progress, elapsed/delta/duration (seconds), logical geometry/scale, pointer and direction/held/settling flags as supplied by the current event. Geometry/flags not provided by that event retain host defaults. |
| `parameter(index, ptr)` | Writes the current 24-byte `HyprimateParameterV1`. Global indices are by ascending manifest parameter name, regardless of JSON order. Values start at resolved config overrides/defaults and persist when changed by a previous stage. |
| `set_parameter(slot, ptr)` | Reads a 24-byte parameter record. The slot is zero-based within this pass's `parameters`. Type, range, all used floating values, and bool `0` or `1` are checked. |
| `set_parameters(first_slot, ptr, count)` | Reads `count` consecutive 24-byte parameter records starting at `first_slot`; each maps to the corresponding consecutive entry in this pass's `parameters` list. Records are validated and applied in ascending slot order, using the same type, range, finite-float, bool, reserved-word, and unused-word checks as `set_parameter`. The full range and memory span are checked before processing. A failure traps the invocation; earlier records in the batch may already have been applied, and later ones are not processed. Counts as one host call, with the full record span charged to the transfer budget. A zero count is an empty successful batch if its range and pointer pass validation. |
| `output_info(slot, ptr)` | Writes a 24-byte `HyprimateOutputV1` for the corresponding pass output. A field reports `x,y,z` domain, with scalar kind and lanes in the low two bytes of `type`. A buffer reports byte size and zero dimensions/type. An index stream reports storage bytes, `x` vertex count, `y` index capacity, zero `z`, and its 2- or 4-byte element width in `type`. |
| `upload(slot, ptr, bytes)` | Synchronously uploads the entire declared resource. Buffer length is a multiple of four. Fields use x-fastest logical indexing and contiguous 32-bit lanes without physical GPU padding. No readback is provided. |
| `upload_indices(slot, ptr, bytes)` | Publishes one prefix of little-endian unsigned indices to a declared index stream. Byte length must be a multiple of the element width. Each index must be below the mesh vertex count; there is no partial publication on rejection. Pass `ptr=0, bytes=0` for a valid empty publication. |

The parameter record's first word specifies the declared type, the second is reserved zero, and four payload words contain either signed `i32`/bool in the first word or scalar/vector float bits in order. Unused words must be zero. For `set_parameters`, records are tightly packed in ascending slot order, with no padding between 24-byte records; its pointer is 4-byte aligned and the complete `count * 24` byte span must fit in linear memory. A bad batch range, memory span, slot, or record faults the invocation. Since records are applied sequentially, a rejected later record does not roll back earlier parameter changes. JavaScript-style serialized objects, native pointers, and GL object names are never part of the ABI.

## Window pre-paint profile v1

Use `"window_lifecycle": {"version": 1}` only when a window effect needs
to observe or act on geometry before the compositor plans the frame.
It is available to ordinary v2 packages declaring `open`, `move`, `resize`,
or `close`. It is not required for WASM or for window shaders in general.

`window_lifecycle.partial_close_source: true` opts Close into a partially
off-output source. The host isolates the crop, clears its unavailable portion
to transparent, and copies only the nonempty intersection with the snapshot.
The source UV mapping still refers to the original crop. Packages must clip
their source geometry to the available output and account for filtering at the
cut; without this declaration an incomplete crop is refused.

Synchronous lifecycle exports share one 32-million-fuel budget per tick,
including Initialize, Observe and Project. Set
`"window_lifecycle": {"version": 1, "fuel_per_quantum": N}` to request
an integer budget from 1 through 128 million. Zero, fractional and larger
values reject the package; exhaustion traps and retires the instance.
The host-call and transfer limits remain shared and unchanged. This is a
fuel ceiling, not a wall-time guarantee.

The schedule begins with one CPU `initialize` pass followed by two CPU
`update` passes. Their exports are initialize, observe, and project in
that order. Only project stages buffers and updates declared parameters.
A profile can follow these with GPU `update` passes and then
`render` passes. Fullscreen raster updates may only read the authorized
source or package textures and write private textures. Portable kernels
can instead read and write declared persistent fields of fixed or
capture-relative extent. The same pass, iteration, and ping-pong rules
apply. Render can sample those fields directly without a readback.

Before writing `output`, Render may draw into declared transient
single-side textures, including passes with private depth. Each
temporary color attachment must be cleared on its first write in the
phase and produced before it is sampled. No temporary outputs are
allowed after presentation begins. The first `output` pass clears the
private presentation target; later ones preserve it. `output` cannot
borrow a depth attachment.

This profile can stage persistent single-side vertex, instance, and
render uniform buffers, and use fixed indexed topology. Project cannot
upload to fields or dispatch kernels; kernels cannot run during
`initialize` in this profile. Native blur-matte sampling is not
available. The ordinary ordered WASM/compute/raster scheduler remains
available for effects that do not need pre-paint placement.

The optional `drive_body` field permits a bounded **open** placement action.
`motion_trigger` is `selected` or `translation` (raw translation is required
to acquire the latter, not to continue it). `close_placement` is `fixed`
or `recenter`. Optional `edge_frame.open` and `edge_frame.close` select
`screen` or `work_area`, an edge fallback, and for close an optional `side`
(`auto`, `nearest`, `origin`, or one of the four edges). The host resolves
these policies; the guest never receives a window inventory.

For a configurable preference, use `preferred_parameter` instead of
`side`. Name a declared `int` parameter with explicit bounds within
`[-1,4]`. `-1` uses `fallback` (omit it for no default edge), `0` requests
inside, and `1`–`4` prefer Top, Bottom, Left, and Right, respectively.
The host prefers that side when usable, otherwise tries the existing
neighbor-aware edge selection with the same tie-breaker. No usable
edge is reported as `HYPRIMATE_WINDOW_EDGE_NONE`; it does not deny the
effect by itself. Selection reads the immutable configured bank for
that event, not a parameter value written by the guest during a frame.

`"edge_sides": true` instead exposes a read-only **set**, independent of
the selected `edge_frame`. The host resolves the opening goal or closing
body against the output and the same neighbor contact/nearest rules as
the native resolver. Only this fixed-size summary is shared. No neighbor
geometry or inventory crosses the ABI. The set is acquired once per
event and stable in Initialize, Observe, and Project when eligible.

An opening may opt into `"settle_open_fade": true` independently of
body placement. On the first eligible mapped opening, after a valid
Project and before attaching the transformer, Hyprimate finishes the
host's opening fade channel to its own goal. The guest supplies neither
an alpha value nor any control over other opacity channels. Denial,
workspace bypass, failed projection, and replay do not apply this
action. A compositor callback can invalidate that presentation after
settling the host fade; the package still falls back safely, but the
finished host fade cannot be undone.

The [window ABI header](../examples/shaders/hyprimate_window_v1.h) specifies
the little-endian wire layout, import names, offsets, and flag values.
The same store and acquisition seed span compatible selected events; the
new event supplies a separate seed and parameter bank. The profile keeps
`hyprimate_v1.parameter`, `set_parameter` and `output_info`; it replaces
`frame` and both immediate upload imports with `hyprimate_window_v1`:

| Import | Contract |
|---|---|
| `observation(ptr)` | 544 bytes. Zeroed absent fields, monotonic tick, clocks in seconds, authorized body/capture/goal/edge facts and raw motion. Project receives actual post-placement geometry, the same tick, and zero solver delta. |
| `last_promoted_tick(ptr)` | Optional eight-byte read. Returns zero before the first successful owner scratch raster, otherwise that instance's most recently promoted tick. It is not replay permission, scene acceptance, or a display timestamp. |
| `edge_sides()` | Optional zero-argument mask. Bit 0 is `AVAILABLE`; bits 1–4 correspond to the four `HyprimateWindowEdgeV1` values. Bit 5 is `ALONE`, in which case no direction bits are set and the package may choose its own configured sides. Only opted-in modules may import this function. It returns zero without eligible Open/Close data, including Move, Resize, and workspace bypass. |
| `step_result(ptr)` | 48 bytes, once in observe. Decline, draw, native presentation, or completion; a permitted open may drive or release the body. Invalid or unbounded requests do not change the compositor window. |
| `pose_result(ptr)` | 72 bytes, once in project. Capture-local logical bounds, optional finite clip inside them, and progress. To stage an intentionally invisible pose, use a positive admitted damage box and zero draw counts. |
| `stage_output(slot, ptr, bytes)` | Once per declared Project output. A four-byte-aligned finite `f32` prefix exactly covering the active mesh and uniform block consumers. `{0,0}` is the inactive output. |

Records are eight-byte aligned. Keep staged bytes in stable guest-owned
storage through project return (for example a static array in that store).
The host saves offsets and lengths, not addresses. It validates and reborrows
those ranges only after a successful export, and uploads them only on an
authorized owner draw. Each new guest invocation invalidates the previous
leases. An immutable index list is either fully active or inactive; dynamic
nonindexed triangle counts use whole-triangle prefixes.

For a render uniform block, bind the Project buffer by the block name
with `blocks`, and declare it directly as `layout(std140) uniform Name { … }`.
Shaders in a pass using these blocks cannot contain preprocessor directives
or line splices. The active fields must be float scalars, vectors, or
matrices. All staged lanes, including `std140` padding, must be finite.
For one buffer used by multiple nonempty draws, stage a single prefix:
the maximum of the linked block byte sizes and the active vertex data
range. The ordered render passes read that buffer; the GPU Update tail
cannot bind these Project blocks. Replay uses the uploaded committed
buffer, not the latest guest bytes.

A missed owner draw leaves the previous committed pose, raster feedback,
and compute fields unchanged. Only a new authorized owner draw uploads
staged data and runs GPU updates with the staged parameters before
rendering. Capture, replay, and a repeated owner draw of the committed
pose only render; they do not call the guest, promote an observation, or
advance texture or field feedback. Mapped presentation derives `hypr_uv`,
`hypr_domain`, and `hypr_target_size` from the selected receipt, then clips
its raster into the compositor's independently planned target. GLSL
`gl_FragCoord` still describes the physical framebuffer; use the mapped
coordinates to position content relative to the receipt. A closing
window's canvas is output-contained, covers its visible bounds and is
rounded up to 64 px classes so the compositor can reuse one work buffer;
its origin and extent therefore change with the box, and only the mapped
coordinates are stable. A failed
update retires the instance without writing the presentation target.
The compositor must independently authorize mapped and retained sources.
Render recomputes its cleared temporary color and depth surfaces from
the same committed inputs on replay; these surfaces are not persistent
simulation state.
An effect tracking GPU simulation history can keep one proposed history
record with its Project tick. At the next Observe, adopt it only if
`last_promoted_tick` matches; a missed owner draw does not advance it.
Close entry or workspace bypass may revoke replay without forgetting
which tick actually advanced the GPU.

Stock Hyprland 0.57.0 does not expose a finalized snapshot paint extent. A
recentered close is denied unless its entire bilinear footprint fits inside
the authorized isolated crop. Fixed crops still use ordinary close admission.
When compositor headers provide the snapshot geometry, paint accessor and
snapshot-context identity, Hyprimate checks the exact create ABI at build
time and can certify the finalized paint extent for that same monitor
snapshot. Exterior transparency is admitted only when that extent fits the
isolated crop, the backing and original geometry agree, and Hyprimate is the
only loaded plugin:
the patched host can otherwise include a plugin's desktop-derived backdrop.
Unproven cases fall back; no profile samples the monitor snapshot directly.

For native blur a lifecycle package can declare `"blur_mask": true` and
optionally set `window_lifecycle.blur_source` to `"shape"` (default) or
`"window_alpha"`. The latter provides the isolated mapped color source during
matte replay. A posed closing replay receives the host rounded body shape.
Shaders choose their coverage via `hypr_blur_mask` and output it in red.
`window_lifecycle.close_blur` selects `"posed"` (default) or
`"native_unwarped"`. The latter draws the host's native pre-blur rectangle
before the package Close without a closing matte replay; it tracks and erases
the previous and current blur footprints. Either explicit policy requires a
Close event and `blur_mask: true`. A requested posed matte reuses the selected
color pose without stepping WASM or uploading geometry. Synchronous, worker and
normalized-worker mapped pairs are enabled with the `shape` source unless `mapped_blur` is `false`; without `blur_mask` their coverage is the color raster alpha;
normalized replay is permitted only inside this current-owner pair, not as an
arbitrary capture replay. Fixed posed Close requires an authorized retained crop
and original native shape. Hyprland owns backdrop blur and composition; packages
receive no backdrop sampler. Failed pairs use native fallback, and stock lacks
an exact post-composition receipt. Blur capability does not override native
policy, protected-source denial or recentered snapshot proof. See
[Native blur](shaders.md#native-blur) for route and capture restrictions.

The [Liquid candidate](../examples/shaders/wasm-liquid/) demonstrates the
profile with reproducible WASM builds. It remains an opt-in candidate rather
than a qualified replacement for native Liquid.

### Window coordinate and input contract

Body, goal body, capture, rest capture, screen and work-area boxes use
logical pixels as `(x, y, width, height)`. Axes run right and down;
rectangles cover `[x, x + width) × [y, y + height)`. The body is the
client extent; the capture can start outside it and include approved
decoration margins. `goal_body` is the target, not the current placement;
`rest_capture` carries those margins to the goal. Do not assume that either
capture starts at the body origin.

Window-local points subtract `body.xy`; capture-local points subtract
`capture.xy`. Capture UVs also divide by `capture.zw`. For mapped windows,
body/capture and raw motion use the adapter's unoffset logical placement
basis. The adapter applies the workspace and floating presentation offsets
to reach the scene. For a retained Close it reconstructs the logical boxes
from the authorized snapshot placement. When the presented-geometry flag
is set, `presented_body` and `previous_presented_body` already include the
presentation offsets. Do not add those offsets again.

The event-time `pointer` is available only with `POINTER_VALID` and is
expressed in the same basis as `body`, not as UVs or a global pointer
stream. Raw motion boxes require `MOTION_SAMPLE`; `sample_s` is the
observation interval, which can differ from the solver delta. A held Move
or Resize can be stationary, so the held flag alone does not supply a
velocity sample. Valid zero coordinates and zero velocity are distinct
from unavailable inputs.

`hyprimate_window_local_cursor()` and `hyprimate_window_drag_velocity()`
are C helpers over the same v1 observation; they derive the values only
when called by the guest and do not add imports or change the wire layout.
Each returns nonzero for a valid two-component
result and zeros the result when unavailable. The cursor is relative to
the current body in logical pixels, without clamping to its bounds. Drag
velocity is `(motion_body.xy - motion_from_body.xy) / sample_s` in logical
pixels per second for a valid motion sample. It is not a pointer velocity
or the legacy presented-geometry rate.

Convert scene-logical coordinates to output-local device coordinates by
subtracting the output's logical origin and multiplying by its scale
once. A transform belongs at the adapter's device-to-buffer boundary:
project all rectangle corners using the output's actual transform, then
round the low edges down and the high edges up for conservative pixel
coverage. Do not round widths and origins separately or apply an output
transform again to an already transformed target. For sampling, the host
certifies the actual capture mapping; outward-rounded coverage does not
authorize additional source texels.

### First-owner texture storage and optional stepping

An effect with GPU updates can set either of the following options.
`extent_parameters` requires a private raster update writer;
`run_parameter` also works with kernel-only updates.

```json
"gpu_update": {
  "extent_parameters": ["grid_width", "grid_height"],
  "run_parameter": "advance"
}
```

Put `gpu_update` inside `window_lifecycle`. The named extent parameters
must be two distinct positively bounded `int`s declared writable by
Project. Mark every texture in the common-size group with
`"extent": "first_owner"` instead of a fixed size or scale. These must be
persistent, mutable 2D textures, not assets. Write them only in the
private Update tail, and do not mix deferred and other attachments in
the same pass. Until allocation the runtime reserves the worst-case
allowed bytes for the group, including both ping-pong sides. This
reservation and any other storage charges share the same instance budget.

Write both dimensions during every Project until a pose actually
publishes. The first authorized owner draw allocates and zeroes the
group at that pose's dimensions; missed draws cannot choose the size.
The size then remains fixed for the instance, independently of changes
in capture geometry. Use GLSL `textureSize` for the actual latched
dimensions. Unsupported context extents or failed allocation retire the
instance without touching its presentation target.

If used, `run_parameter` names a `bool` which Project must write every
time. A false value skips the entire GPU Update tail, but still permits
allocation, rendering and acknowledgement. For example, a fluid can
prime zeroed storage without a solver step and later keep rendering
without advancing it when model time has not changed.

## Window worker profile v1

For sustained CPU work on a fixed-size mapped translation or a fresh Open, use
`"window_lifecycle": {"version": 1, "worker": {"version": 1}}` with
exactly one event, `"move"` or `"open"`. The schedule starts with exactly one CPU `update`
pass (one iteration, no parameter writes) and continues with ordinary
pre-paint Render passes. The CPU pass may declare persistent single-side
F32 buffers and typed `mesh.<name>.indices` streams together. Meshes may
still use immutable indices instead.
Move does not support driving the window body or settling the Open fade. Open
may opt into `drive_body` and `settle_open_fade`: the host drives to the
validated goal before projecting, and settles fade only after authorization.
Resize, edge or workspace handoffs, retained sources, GPU Update, fields and
environmental access are not supported by worker v1.
For sole-event Open v1, `pose.progress` is a readiness receipt: use exactly
0 during preparation and exactly 1 after finalization, even when that first
finalized pose has empty indices. Readiness is monotonic. The host advances
preparation once per display tick and starts bounded publication slices only
after selecting an authorized ready receipt. Other worker profiles retain
their existing progress semantics.

```json
{"name": "simulate", "phase": "update", "cpu": "simulate", "outputs": ["positions"]}
```

Implement `simulate() -> i32` using
[`hyprimate_window_worker_v1.h`](../examples/shaders/hyprimate_window_worker_v1.h).
The entry returns zero and reads one 8-byte-aligned, little-endian,
568-byte job with `hyprimate_window_worker_v1.job(ptr)`. The job contains
the copied, authorized Project observation, a monotonic serial, and
`advance_s`. `BEGIN` initializes persistent instance memory with zero
advance; subsequent `ADVANCE` calls carry the integration interval.
`observation.delta_s` is zero and `observation.sample_s` is the original
motion sample interval, not the integration interval.

Reply once with the 8-byte result through
`hyprimate_window_worker_v1.result(ptr)`. For `POSE`, call
`hyprimate_window_v1.pose_result(ptr)` and submit one
`hyprimate_window_v1.stage_output(slot, ptr, bytes)` for each declared
output; slot IDs are in pass declaration order. Use `{ptr=0, bytes=0}`
for an empty prefix. Keep nonempty pointers four-byte aligned and all
staged ranges stable through export return.

F32 prefixes contain finite little-endian floats and must cover active
attributes and uniform block ranges exactly. Streamed indices use the
mesh's declared little-endian `u16` or `u32` format. `bytes` is a multiple
of the element width; it selects the active index prefix. Every index
must be below the declared vertex count. An empty index stream draws
nothing. Preserve the intended triangle order in the guest: the runtime
neither sorts nor rewrites it. `output_info` reports an index stream's
byte capacity, vertex count (`x`), index capacity (`y`), and element width
(`type`). This is staged data, not the direct `upload_indices` import.

The worker validates and copies the final ranges into a bounded mailbox.
The compositor borrows the private packet only while staging its owning
draw. `COMPLETE` is terminal and carries no pose or outputs.
`hyprimate_v1.parameter` reads the immutable acquisition parameter bank.
Optional scalar math imports are also available to window lifecycle and worker profiles:
`hyprimate_math_v1.sin`, `cos`, `exp`, and `expm1` have type `(f64) -> f64`;
`atan2`, `hypot`, and `pow` have type `(f64, f64) -> f64`; and `hypot3` has
type `(f64, f64, f64) -> f64`. `atan2` takes `y, x`. The host uses its
native C++ `std` math functions, including the three-argument `std::hypot`;
results can therefore vary between host platforms. All arguments and results
must be finite. The functions access no guest memory and expose no mutable
state. They share a separate limit of 2,097,152 calls per lifecycle tick (shared
across Initialize, Observe and Project), or 131,072 calls per worker quantum,
independent of the ordinary host-call and transfer budgets. Exceeding the
limit or producing a non-finite value traps the call; a worker trap retires
the worker. These imports are not available to legacy profiles. Guest
declarations are in `examples/shaders/hyprimate_math_v1.h`.

A single-operation batch may cost more than a scalar import. Choose batch
sizes that amortize packing and crossing costs for your workload.

`hyprimate_math_v1.batch` has type `(i32, i32, i32, i32) -> ()`:
operation, input byte offset, output byte offset, and count (at most 512).
Operations 1–8 are sin, cos, exp, expm1, atan2(y,x), hypot(x,y),
hypot3(x,y,z), and pow(x,y), respectively. Inputs are tightly packed in
argument order, outputs are one value per operation, and both use
little-endian IEEE-754 binary64. Offsets need not be aligned. Nonempty
input and output ranges must be in bounds and disjoint. For count zero,
the operation must still be valid and both offsets must be at or below
the end of memory; no memory is accessed and overlap is irrelevant.
The full batch must fit the remaining math-operation quota before evaluation.
Each evaluated function counts as one operation, not one batch. Arguments
and results obey the scalar finite-value rules; a trap can leave earlier
outputs written. Memory is borrowed only for the synchronous call.
Scalar and batch imports also share an independent crossing limit equal to
the applicable math-operation limit. Each invocation, including an empty
batch, consumes one crossing; exceeding either limit traps.
The internal Paper fiber test profile uses the same imports with a separate
524,288-call limit per invocation (its witness advances four solver steps at
once); it is not an authorable package profile.

For time-driven Open and Close workers, the host retains up to 50 ms of
unsent integration time and retries accepted-prefix batches in order, using
steps no larger than 1/240 second after preparation. Preparation retries one
pending quantum at a time, with at most 50 ms per quantum. Excess elapsed
time is dropped under sustained load, stretching the effect; a one-time log
and live profiler counters report the discarded seconds and overload events.
If elapsed time exceeds four times the requested duration, the host completes
the event without a worker fault: Open restores the native window and Close
erases the effect. The profiler separately counts these stretch timeouts.
Queued integration is separately limited to 50 ms. Move and Resize retain
their gesture-order backpressure rules.

Worker v3 adds an opt-in Close continuation contract. A package declaring
`"worker": {"version": 3, "continue_open_to_close": true}` must declare both
Open and Close. Its Open worker is paused as soon as Close revokes the mapped
lease; queued speculative Open jobs are discarded. The same guest instance
receives a zero-delta Close ADVANCE with the Close parameter bank and a
`publication` receipt naming the last successfully drawn Open serial. Guests
must restore that exact checkpoint before changing direction. A visible
publication is fenced until an owner draw acknowledges it; transparent Open
preparation does not wait for an acknowledgment.

Window worker v3 packages may opt into presentation checkpoints with
`"presentation_checkpoints": N` in `window_lifecycle`, where N is 3 through 8.
The extended publication record (advertised by
`HYPRIMATE_WINDOW_WORKER_PRESENTATION`) supplies `confirmed_serial`, the newest
confirmed owner draw, and `rollback_serial`, nonzero only for the job starting
a continuation. The guest must restore exactly that serial or return -1. Keep
up to N drawn checkpoints keyed by job serial and retain any pending candidate
separately until `last_drawn_serial` acknowledges it. Prefer discarding
checkpoints older than `retain_from_serial`; zero means no known safe eviction.
If capacity is exhausted, drawing may continue, but a rollback to any discarded
checkpoint must fail rather than restore a different one. Confirmation is exact
with scene receipts and best-effort on stock Hyprland. The host selects only a
confirmed checkpoint no more than two frames behind the latest draw; otherwise
continuation fails closed. Packages without the field keep the original v3
publication layout and behavior.

An opted-in worker may also stage an opaque handoff for Open or Close poses.
When provided, the host retains those bytes with the corresponding owner draw
checkpoint. A continuation can instead rely on its guest-held checkpoint.

`"handoff_bytes": N` in `window_lifecycle` opts into a bounded opaque handoff
of exactly N bytes (1 through 81920). An opted-in Move/Resize worker calls
`hyprimate_window_worker_v3.stage_handoff(ptr, N)` with each pose; an ordinary
Resize lifecycle calls the same import during Project. Only the handoff paired
with a successful owner draw is retained, under that worker serial or Project
tick. A fresh Close worker calls `read_handoff(ptr, N)` during BEGIN: zero
means data were copied, one means no prior handoff, and invalid use traps.
`publication.last_drawn_serial` supplies the source serial for validating the
payload. The producer and consumer own the payload schema and must validate
its contents, including the serial; the host never borrows guest pointers.
An interrupted opted-in motion without a successfully drawn handoff does not
silently become a flat Close. See
[`hyprimate_window_worker_v3.h`](../examples/shaders/hyprimate_window_worker_v3.h)
for the wire declarations.

A v3 motion worker may declare `"normalized": true` inside `worker`. It uses
the v2 normalized current-capture owner route: translated acquisition,
scale-1 isolated sources, one clear-first final indexed mesh pass, and no
read-only replay. Version 2 remains implicitly normalized; existing v3 workers
without this opt-in retain their original fixed-extent semantics.

A v3 Open or Close worker may declare the usual `edge_frame` rules. Its
observation receives the host-resolved `edge` and `edge_frame`, including the
configured fallback and the compositor's neighbor/origin policy. The resolved
edge remains stable through each event; workers must reject an absent required
edge rather than guess an exit.

`"obstacles": true` inside a v3 `worker` grants the optional
`hyprimate_window_worker_v3.obstacles` import. It copies a fixed-size,
8-byte-aligned `HyprimateWindowWorkerObstaclesV3`: a count, zero reserved word,
and up to 32 `(x, y, width, height)` logical-desktop rectangles, with unused
slots zero. It carries no window identity or pixels. Each event receives its
own snapshot, including an interrupted Open-to-Close continuation. Overflow,
nonfinite values, invalid sizes and nonzero padding are rejected. The import is
unavailable unless declared and does not change on read-only rendering.

No native objects, graphics calls, files or host-created guest threads are exposed.

Each admitted run has one independent store and one ordered lane in a
pool of at most four host workers. The limits include 32 queued jobs,
50 ms of queued **integration** work, 16 declared outputs and a
256 KiB packet budget including metadata. The GLES instance reserves
1.125 MiB for the mailbox and adapter in addition to guest memory, plus
twice the declared handoff size for retained incoming and committed copies.
Reservation and ownership limits apply across worker runs. Fuel and
host-call limits apply per worker quantum. A worker quantum gets 32
million fuel units by default. The lifecycle-level `fuel_per_quantum`
also applies to workers; a nested
`"worker": {"version": 1, "fuel_per_quantum": N}` overrides it.
Both accept integers from 1 through 128 million; zero, fractional and larger values reject.
Declare what the step measurably needs plus headroom. An invocation can
continue across at most 16 quanta and has a 750 ms wall deadline; exhausting
either limit retires only that effect. The lane schedules one quantum per run
in round-robin order. New invocations are spaced by at least 2.083334 ms;
continuations do not incur another start delay. The same budget applies to
BEGIN and every ADVANCE. Wall time per quantum depends on the instruction mix
and is not guaranteed. Invalid output, traps, or prolonged lack of progress retire
the effect rather than block the compositor.

The owning compositor frame samples the latest ready serial before
offering work. Until a pose is available Move presents the native window.
Fresh Open instead owns a transparent clear; empty indexed Open packets during
preparation do not promote a pose. The lane validates every Open pose's
readiness (`0` or `1`, never returning to `0` once ready), including poses
not published by a batch. Close before the first visible pose cancels the
worker and uses verified blank-close suppression without solver handoff.
That suppression survives config refresh until the native fadeout ends.
A successful owning raster commits geometry and uploads inside the shader
runtime, including active index counts. Replay uses that scratch-committed
geometry without submitting work, uploading indices or selecting a newer
result. It cannot mint scene acceptance. Incompatible capture, lost source
authorization, cancellation or unload revokes the lease.

Keep four boundaries separate:

1. **Worker ready:** the mailbox published a validated packet.
2. **Scratch raster:** the shader runtime rendered a selected packet into its
   authorized target. Its committed serial and `last_promoted_tick` describe
   this runtime step, not a compositor receipt.
3. **Scene accepted:** an eligible native post-composite callback confirms the
   exact owner generation, source, output, frame and pose serial actually
   drawn into the owning scene. Capture and replay cannot confirm it.
4. **Output committed:** a compositor/backend commit result for that output
   submission; scene acceptance alone says nothing about this result or scanout.

Receipt-dependent Close inherits only the exact scene-accepted checkpoint.
If newer scratch work replaced the sole usable raster/checkpoint, refuse
the handoff rather than use it as a substitute. Stock Hyprland does not
provide the final owning-scene callback required by this route. Ordinary
rendering remains available; interrupted Close requiring that proof fails
closed. A truly previsible Open can still take the separate blank-Close path.

For normalized v3 Move and Resize without continuation declarations, queue
or integration-credit pressure alone does not revoke a verified current
source. The host can redraw the latest authorized scratch pose at the current
extent without uploading it again; before a pose exists it keeps native presentation.
It retains at most three unsent observations with their original frame context,
each capped at 1/60 s of integration, and offers at most one ADVANCE per owner
tick without catch-up. A newer real target can replace an unsent continuous
target within the same gesture phase; stationary observations do not erase a
pending target. Press and release remain ordered. If the bound cannot preserve
that order, the effect retires. Deferred inputs neither extend the 250 ms
progress deadline nor transfer to Close; only exact scene acceptance can
authorize a receipt-dependent handoff.

See the [Paper movement example](../examples/shaders/wasm-paper-worker/)
and the opt-in [Paper Open package](../examples/shaders/wasm-paper-crumple/).


The opt-in [`wasm-cloth-resize`](../examples/shaders/wasm-cloth-resize/) and
[`wasm-cloth`](../examples/shaders/wasm-cloth/) packages use v3 normalized
motion with Cloth-owned drawn-pose handoffs. Resize retains ordered target
segments under bounded integration debt. Earlier v2 Resize fuel measurements
do not qualify the v3 build; its fuel and presentation costs need new evidence.

## Worker scheduling model

This describes the WASM window-worker pool (`src/wasm/WindowWorker.cpp`) and
the two native worker pools that remain until Cloth and Paper retire.

**Threads and ownership.** One `WindowWorkerPool` exists per plugin lifetime.
It starts `clamp(hardware_concurrency / 3, 1, 4)` lane threads and never
grows. Only lane threads touch a worker's Wasmtime Store; admission, offers,
selection, pin release and revocation run on the compositor thread. A Store is
used by exactly one lane thread. Guests cannot create threads, share memory
between Stores, or reach a GL context: lanes never call GL, and the compositor
thread alone consumes published packets.

**Admission.** A run needs a free global store reservation (16 live Stores
across all profiles), a free staging reservation (16) and a free slot on the
least-loaded lane (16 per lane). Any shortage is a refusal: the effect instance
faults with a worker-admission error and is retired; nothing queues for admission.

**Scheduling.** Each lane serves its runs round-robin and gives one fuel
quantum to a runnable run before moving on, so a long step cannot starve a peer
on the same lane beyond one quantum. A step that exceeds its quantum yields
and resumes on a later turn, up to 16 quanta and a 750 ms wall deadline per
invocation. New invocations on a lane are spaced at least 2.083334 ms apart;
the lane sleeps through that gap, so a peer on the same lane can wait up to
that long. Resumptions do not take another start slot. Per-run queues are
bounded: 32 input jobs, 50 ms of queued integration time, and four output
slots. When a run is Paused or revoked its Store is released unless a v3
Open-to-Close continuation still needs it.

**Relation to compositor frames.** Workers run asynchronously. The owning
frame samples the latest ready serial, offers new work and draws; it never
waits for a lane. A late result is simply not selected, and Move presents the
native window until one exists. By contrast, the synchronous lifecycle and
legacy CPU stages run on the compositor thread inside the frame, bounded only
by fuel (32 million by default), 64 host calls and 8 MiB of transfers.

**Bounds.** Fuel per quantum, the 16-quantum and 750 ms invocation limits,
per-quantum host-call, transfer and math budgets, the 50 ms integration bound,
the Store and staging reservations and the lane cap together bound CPU use. A
trap, invalid output, deadline or fuel exhaustion retires only that run. The
wall deadline is checked between polls, not inside a running quantum; a
single quantum is bounded by its fuel, not by wall time.

**Native pools (not WASM; to be retired with their styles).**
Paper's `PaperWorkers` uses `jthread`s with the same
`clamp(hardware_concurrency / 3, 1, 4)` cap, started lazily per simultaneous
window; they never touch GL or window state. Cloth's registry
(`src/window/cloth/ClothWorkers.cpp`) starts one `std::thread` per run with
no cap: the count is bounded only by the number of simultaneously animating
windows. This is an accepted, unbounded exception while Cloth remains native.
Moving Cloth to its WASM package puts it under the lane cap above.

## Continuation declarations

A manifest v2 lifecycle package may declare a `continuations` array. Each
version-1 declaration has an `id`, an `ingress` of `accepted_owner_draw` or
`approved_prepaint_observation`, record `stride`, `lanes`, `packet_records`,
`packet_bytes`, `tick_records`, `tick_bytes`, consumer pass `begin` and `end`,
`max_draws`, and placement `slices`. A lane specifies a four-byte aligned
`offset` and `type` (`f32`, `i32`, `u32`, or `zero`); integer lanes can also
declare both `min` and `max`. Slices name `begin` and `end` passes and one of
`post_wallpaper`, `under_owner`, or `post_windows`. Pass endpoints are inclusive.
The consumer pass group is a separate suffix, distinct from the ordinary
window-lifecycle group. Its simulation is source-free. An optional
`"wallpaper": "original"` grants the render slice the original-wallpaper
sampler when authorized; it requires package `environment.original`,
`approved_prepaint_observation` ingress, `observation_scope: "current_output"`,
and only `post_wallpaper` placement.
See [original and reactive wallpaper](shaders.md#original-and-reactive-wallpaper)
for source eligibility, availability, and coordinate conventions. Optional
`diagnostic_only: true` marks a declaration for private testing, not
compositor admission.

The opt-in `hyprimate_continuation_v1` imports are declared in
[`hyprimate_continuation_v1.h`](../examples/shaders/hyprimate_continuation_v1.h).
Producers can query availability and stage bounded, typed records; eligible
Observe calls can also read host-certified translated geometry. Each consumer
has a separate Store, receives bounded record and metadata batches followed by
bounded progress/completion/interruption notices, and submits a bounded result.
It must read every record before notices and every notice before the result.
The output's scope tags and nonzero stream seed stay fixed for the life of
its Store. Regular and special tags are nonzero when present; both tags zero
denotes the output-wide pinned partition, whose records and notices carry
tag zero. The seed is not derived from hidden records. No guest pointer survives an import. A rejected
candidate retires its Store; replay composites only an already committed,
host-owned layer when its source remains authorized. The compositor must
certify all identities and placement facts before admission. Stock Hyprland
admission is limited to the supported current-output route.

The optional `hyprimate_continuation_v2` producer imports in the same header
add publication receipts without changing the version-1 declaration or
consumer ABI. `stage_records(declaration, batch, count)` takes a nonzero,
strictly increasing 64-bit ID followed immediately by the records. A return
of zero means staged, not accepted; 1 means a duplicate/out-of-order ID or
another batch for that declaration is pending. `can_stage` is only an
availability hint. Invalid calls or packets still fault under the applicable
producer profile.

`publication_result(declaration, ptr)` writes a 16-byte `{id, result,
reserved}` record: initially `{0, PENDING, 0}`, otherwise the last terminal
result. A pending new batch does not hide the previous terminal result;
correlate by ID. At most one batch per producer declaration is pending.
`ACCEPTED` means the broker enqueued the records after the required owner
draw or observation approval, not consumer presentation or display.
`REJECTED` covers discarded or failed publication, `EXPIRED` a staged
batch whose deadline elapsed, and `REVOKED` pending work invalidated by
revocation or cancellation. An already accepted receipt is not rewritten
when later authorization is revoked: queued or mixed continuation state is
separately invalidated as required. Draw promotion and publication receipts
are independent.

Worker producers also have `hyprimate_continuation_v3` imports in the same
header. Before offering eligible work, the host can reserve bounded producer
capacity for the original observation and issue a source token for its
declared ingress. After reading its job, the worker can call
`source_token(declaration, ptr)`; zero means no reservation. The token is
not a publication correlation ID. `stage_records` takes a header containing
both the strictly increasing batch ID and that token, followed by the
records. A return of 1 rejects the token or correlation without staging
records; zero means staged, not accepted. Publication results use the v2
receipt. Worker staging through earlier continuation imports also requires
a host source reservation.

The host retains the original frame, window, progress and event seed rather
than attributing a delayed packet to a newer observation. A reservation is
bounded, revocable and expires after two seconds; it is claimed once, with
each reserved declaration adopted at most once. Approval and adoption
require the exact original live frame and matching host-owned identity and
geometry. A later-frame result cannot borrow a new frame's approval, and the
first Close fadeout is not eligible for this worker reservation. Failure to
reserve, approve or claim it denies publication; it does not by itself deny
the window draw. The subsequent ingress-specific checks still apply.
Neither the token nor a publication receipt authorizes continuation output
or sampling compositor pixels; production continuation admission remains
disabled.

## Budgets and failure handling

The [sandbox audit](migration/wasm-sandbox-audit.md) lists each limit with its enforcing code, hostile-module tests and residual denial-of-service limits (unbounded compilation time and memory, synchronous lifecycle stages, unmetered GPU work).

* Per store: 32 MiB of guest linear memory, 512 KiB of Wasmtime execution stack, at most one store instance, one memory and one table (up to 4,096 elements). A package's own linker reserve for the guest C stack is inside linear memory, not the execution-stack limit. At most 16 admitted stores and 16 prepared modules. Compilation is serialized; preflight caps functions, body bytes and expanded local declarations. Compilation is not hard-deadline scheduled.
* Per live tick including first initialization: 32 million fuel units by default (bounded lifecycle overrides are described above), 64 imports, 8 MiB transferred through imports. These are admission/work limits, not a frame-time guarantee. A failed stage retires the affected runtime state rather than replaying partial output or rolling back guest memory. Active installations remain subject to the existing renderer's eligibility and fallback policy.
* No guest filesystem, network, clock, device, process, WASI, native function pointers or thread capabilities. WASM packages are still **trusted GPU programs**: driver compilation, draws, and even bounded uploads can stall. WASM fuel neither meters GL nor guarantees a deadline. The opt-in window-worker profiles run guest work asynchronously; other CPU stages run synchronously.
* Wasmtime's shared library stays mapped for the life of the compositor once used: Wasmtime installs process-wide trap handlers and has no C API to remove them safely. Keeping only the dependency mapped preserves its bounds-check mitigations. Unloading Hyprimate still releases its engine, modules, instances and GPU resources; restart the compositor to replace the Wasmtime library.
* The GLES instance's 128 MiB admission includes mutable storage, a guest memory reserve, ancillary buffers supplied by adapters, and reserved shared assets for WASM packages. The portable compute device keeps its existing pool limits. This is not yet a global budget for all resources across all packages or outputs.

When debugging, first get the package working as GLSL-only or with constant GPU input, then check buffer/field layouts and lifecycle independently. Read the failing pass name from the diagnostic. Profile the whole animation, not just the module: include preparation, host calls, bytes transferred, actual draw and present. Choose a runtime stage only if it fits the workload; persistent GPU work should usually stay on the GPU.
