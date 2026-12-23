# Authoring a screen layer

A **screen layer** is state that outlives the window that produced it: wakes, deposits,
afterimages. The window-side guest emits typed records while its animation runs. A second,
screen-side guest simulates them on the monitor's clock and returns bounded draws. The host
owns placement, clipping, lifetime and retirement.

This page is the authoring contract. The wire protocol underneath (continuation ABI v4, see
[window-continuations.md](window-continuations.md)) is unchanged; the SDK hides it so an effect
only has to describe its own simulation and drawing.

## What an author writes

| File | Purpose |
| --- | --- |
| `effect.json` | passes, the record layout and one `screen_layers` entry |
| window guest | builds records from the body animation and emits them |
| screen guest | advances one owner's state and draws it |

Everything else is in [`hyprimate_screen_layer_v1.hpp`](../examples/shaders/hyprimate_screen_layer_v1.hpp).
[`examples/shaders/wasm-bubble`](../examples/shaders/wasm-bubble/) is the reference.

### Manifest

```json
"screen_layers": [{
  "id": "bubble_screen", "begin": "screen_begin",
  "draw": {"begin": "screen_film", "end": "screen_bead", "max_draws": 8},
  "record": {
    "stride": 100, "per_tick": 40,
    "lanes": [{"offset": 0, "type": "u32", "min": 1, "max": 1}, {"offset": 16, "type": "f32"}]
  }
}]
```

`begin` is the screen guest's initialize pass. The update pass (the screen guest's step) must
come next, then the draw passes `draw.begin`..`draw.end`. Declare the draw passes **once**: the
loader copies the range for each additional placement (`@post_windows`) because a placement slice
is a distinct, contiguous pass range, and derives the packet and tick limits from
`stride * per_tick`. `placements` defaults to `["under_owner", "post_windows"]` (the order the hosts expect); the first
uses the passes as written. `lanes` constrain every record the host accepts: a lane outside its type or
bounds rejects the whole packet, so list them all. `screen_layers` and `continuations` are
mutually exclusive.

### Window side

```cpp
screen::Emitter<Record, 40> emitter;

int project(const HyprimateWindowObservationV1 &o) {
    if (!emitter.poll()) return -1;            // retire receipts; false is a protocol fault
    if (emitter.staged(o.tick)) return 0;      // this tick already emitted
    /* ...decide whether there is anything to emit... */
    if (!emitter.ready(/*blocked=*/workspace_in_motion)) { drop_local_state(); return 0; }
    double x, y;
    if (!emitter.capture_centre(x, y)) return -1;
    auto &r = *emitter.add();                  // zeroed; null only when the tick is full
    /* fill r */
    return emitter.flush(o.tick) ? 0 : -1;
}
```

Emission is optional decoration. When the host cannot take a sample (no route, receipts
outstanding, a workspace in motion) `ready()` is false and that tick's records are dropped: never
queued for a later tick, never published under another owner. The body keeps rendering.

### Screen side

```cpp
struct Policy {
    using Record = MyRecord;  using Owner = MyState;
    static constexpr std::size_t MaxOwners = 8, MaxRecords = 40;
    static constexpr bool NeedsSize = true;                  // draw layers need a target size
    static double duration(const Record &r) { return r.duration; }
    static void create(void *storage, std::uint64_t seed) { new (storage) MyState(seed); }
    static void destroy(MyState &s) { s.~MyState(); }
    static bool advance(MyState &, std::uint64_t revision, std::span<const Record>,
                        double delta_s, double progress_s, bool ended, bool cancelled);
    static bool done(const MyState &);                       // nothing left to draw
    static bool present(Layer<Policy> &, const Clock &, const Output &, screen::Present &);
};
screen::Layer<Policy> layer;
extern "C" HYPRIMATE_ENTRY("screen_begin") std::int32_t screen_begin() { return layer.begin(); }
extern "C" HYPRIMATE_ENTRY("screen_step")  std::int32_t screen_step()  { return layer.step(); }
```

`present` iterates owners with `layer.for_each`, appends vertices to a `screen::Vertices` and
draws to a `screen::Frame<MaxDraws>` with `frame.add(token, detached, first, count, clip)`. The
SDK chooses each draw's placement (under its owner while it draws, over the windows once it is
detached), unions the footprint, uploads **only the used vertex prefix** and sets the status.
Draws must lie inside the uploaded prefix; uploading a buffer's full capacity every tick was most
of the guest's per-frame cost.

## What the host guarantees

- Each owner's records arrive in order with its progress; an owner is created on first sight and
  retired when it is finished and `done()`.
- A record that fails its lane constraints, a duplicate or out-of-order publication, or a protocol
  violation fails closed and retires the layer. It never reaches the screen guest.
- Draws are clipped to the footprint and the output, rendered into a footprint-sized layer
  (not an output-sized one), and composited by the host. A guest cannot
  draw outside its declared footprint, read window pixels, or outlive its output.
- On stock Hyprland 0.57.2 v1 draws post-windows only (see
  [the stock host](window-continuations.md#stock-hyprland-host)); a layer that declares an
  under-owner slice still loads and is skipped there.

## Acceptance for a migrated effect

Render the same scenarios through the native effect and the package and compare. Bubble's
harness, `bubble-wake-parity-tests`, reports max, mean and p99.9 pixel difference, the fractions
over 2/255 and 8/255, and draw time p50/p95/p99 with `glFinish` (gates in
[window-continuations.md](window-continuations.md#native-parity-and-draw-time)).
