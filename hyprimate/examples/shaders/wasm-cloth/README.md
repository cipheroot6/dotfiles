# Cloth translated-Move worker candidate

This opt-in Move package runs the shared native `MovementStepper`, including
the 57×57 grid, 1/120 s solver cadence, seeded flutter, delayed snapshots and
return to flat. Native Cloth remains selectable and is still the default.

Worker v3 publishes the last drawn Cloth pose, real-time velocity, alpha and
springiness in a bounded 78,008-byte Cloth checkpoint. Rendering uses the same
binary32 pose as the checkpoint and an indexed, two-sided normalized sheet
with current-capture lighting. This compact representation leaves room for the
checkpoint in the unchanged 256 KiB worker packet. The opt-in
[Open/Close package](../wasm-cloth-transition/) can consume it without
reconstructing a flat sheet. The 128 million fuel setting is a ceiling, not a
measured frame-time guarantee.

Build with `WASI_SDK_PATH=/path/to/wasi-sdk bash build.sh STAGE/wasm-cloth`
and set `HYPRIMATE_STAGED_SHADER_DIR=STAGE`. This route still acquires only
integral, scale-1 translated Move at fixed extents; use
[`wasm-cloth-resize`](../wasm-cloth-resize/) for translated Resize. Prior
v1 Move replays and private compositor captures do not qualify the revised v3
package. Seeded pose/RGBA, fuel/failure and private lifecycle evidence must
be rerun before claiming parity.
