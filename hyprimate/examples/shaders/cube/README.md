# Cube workspace effect

Select `effect.json` as the external workspace effect. It uses the two full
workspace captures and the travel direction supplied by the normal shader ABI;
no native cube renderer or WASM runtime is required. The native style still
controls the transition curve, duration, and capture policy.

Parameters are `variant` (0 solid, 1 inside-out), `tiltDegrees` (-20 to 20),
and `zoom` (0 to 1). The package defaults to the native solid preset:

```json
{"variant": 0, "tiltDegrees": 0, "zoom": 0.25}
```

The native inside-out preset has a different zoom; changing `variant` alone
cannot change another parameter's default. Select it explicitly:

```json
{"variant": 1, "tiltDegrees": 0, "zoom": 0.45}
```

The single opaque draw generates the native 20-stop rounded solid or six room
faces, retaining their triangle diagonals, lighting, painter order, and signed
clip-space eye depth. Unused fixed-capacity triangles are degenerate.
