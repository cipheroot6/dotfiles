# Cloth normalized Resize worker candidate

This opt-in Resize-only package shares the Move guest and native `MovementStepper`; native Cloth remains the default. Select `bundled:wasm-cloth-resize` for `window.resize.effect` after staging. Clearing the selector leaves native Cloth in place. A denied selected package falls back to compositor presentation, not automatic native Cloth reacquisition.

The v3 guest emits an extent-independent 57×57 grid, with front and back normal copies and sorted U16 triangle indices. The current capture's aspect ratio determines vertex lighting. Each owner-drawn pose carries a Cloth-owned checkpoint for the [Open/Close worker](../wasm-cloth-transition/). The solver retains ordered motion segments when the two-step job allowance is exhausted, rejecting excessive integration debt rather than discarding a reversal. The 128 million fuel value is a configured ceiling, **not a measurement**.

To build, set `WASI_SDK_PATH` and run `bash build.sh STAGE/wasm-cloth-resize`, then configure `HYPRIMATE_STAGED_SHADER_DIR=STAGE`. This route is limited to isolated, unblurred scale-1 mapped sources and starts only on translated resize motion. Fractional scale-1 source boxes are supported. Prior v2 replay and private evidence does not qualify the revised v3 worker; fresh pose/RGBA, fuel/failure and lifecycle evidence is required.
