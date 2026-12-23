# Cloth Open and Close worker

This opt-in ordinary package shares native Cloth's gathered opening, fixed-step
transition solver, settling, opacity and screen-edge Close path. Select the same
`bundled:wasm-cloth-transition` package for both `window.open.effect` and
`window.close.effect`, with event durations set using `effect_duration`. The
native Cloth selection and defaults are unchanged.

The worker prepares Open incrementally. An interrupted Close requires a
checkpoint tied to the exact pose accepted by the owning scene, not just a
ready worker result or successful scratch draw. Close can also take that
checkpoint from Cloth's v3 Move or Resize package. If the checkpoint was not
accepted, or a newer scratch draw replaced it, the plugin declines the
handoff rather than substituting another pose. The checkpoint contains
bounded geometry and solver state, not pixels.
The host supplies the resolved edge and up to 32 validated obstacle rectangles;
the shared selector excludes overlapping windows and the Close exit corridor.

Build with `WASI_SDK_PATH=/path/to/wasi-sdk bash build.sh STAGE/wasm-cloth-transition`
and set `HYPRIMATE_STAGED_SHADER_DIR=STAGE` when building Hyprimate. The worker
requires a scale-1 isolated source; it does not claim a compositor frame-time
bound. `shader-cloth-transition-replay` accepts the staged transition, move,
and resize manifests in that order. `--record-inputs FILE --case open|move|resize`
records a fixed synthetic sequence ending at interrupted Close (default `move`).
`--replay-inputs FILE` uses the case in the recording. No client pixels or
desktop input history are recorded.
`--held-fade-close` interrupts a held translation and a top-left anchored resize
using the same partially transparent synthetic window source on both sides of
the handoff. It checks the exact retired-serial replay and first Close raster,
compares later motion with native Cloth, and verifies clearing and stale-draw
denial at completion. This models one source opacity, not Hyprland's fade clock.
The offscreen comparison is not a native scene or output-commit receipt.
Stock Hyprland does not provide the exact mapped-scene receipt required by
the interrupted handoff.

The private lifecycle witness is `tests/nested/cloth_transition_evidence.py`.
It requires a separate plugin built with
`-DHYPRIMATE_WORKER_RECEIPT_MARKER=ON` and sets
`HYPRIMATE_WINDOW_WORKER_RECEIPT_TRACE` only in its disposable session. The
test-only marker encodes a 32-bit little-endian receipt ID in an 8×4 grid of
4-pixel black/white cells at `(8, 8)`, surrounded by a black border. It is
painted on the actual monitor pass after successful owner acceptance, not in a
capture replay. A captured marker must match a logged handle, worker serial
and Close revision; the first Close and last predecessor are compared exactly
outside the marker rectangle. Missing markers or unmatched handoff serials
fail the witness. Screencopy-ready timestamps are output-copy times, not
physical display scanout. The marker is absent from production builds and must
not be used for pure-render parity measurements.
