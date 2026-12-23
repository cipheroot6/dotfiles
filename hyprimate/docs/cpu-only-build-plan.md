# CPU-only Hyprimate build: implementation plan

**Goal:** Build and test Hyprimate’s animation models and controller on Linux without Hyprland, Hyprutils, EGL/GLES, or a running compositor. Keep the existing `hyprimate.so` build unchanged by default. This is the first step toward supporting another compositor, not a renderer extraction.

The current core no longer links Jolt, and CMake stages checked-in configuration headers instead of running Python for a normal build. Preserve both properties.

## 1. Split the build into three lanes

Add two options in [`CMakeLists.txt`](../CMakeLists.txt), both defaulting to `ON`:

- `HYPRIMATE_BUILD_HYPRLAND_PLUGIN` controls `hyprimate.so`, Hyprland SDK and executable discovery, the post-link import check, and native-only development targets.
- `HYPRIMATE_BUILD_GLES` controls standalone GLES development targets when `BUILD_TESTING=ON`. It does not disable the production renderers in `hyprimate.so`.

Keep `BUILD_TESTING=OFF` as today. Discover dependencies only in the lane that uses them: Lua in the native lane, EGL and test GL in the GLES lane, and PNG/JSON where the relevant rendering or shader-package targets are built. A CPU-only configure must not probe for any of these.

Keep the per-style `Style.cmake` files as the source of truth. Guard plugin registration and GPU targets within those files; leave CPU sources and tests outside the guards. Keep `PlanetScene.cpp` and its CPU tests independent of the rest of the [Planet Hop build](../src/workspace/planet_hop/Style.cmake). Preserve the default plugin’s source list, flags, diagnostics option, and ABI checks.

## 2. Make `hyprimate-core` usable by a consumer

- Split settings-header staging from native registration-header staging. Export the settings include path and staging dependency through `hyprimate-core` so consumers can link the target and include the controller without adding build-directory paths by hand.
- Declare the actual threading dependency at the core target. Keep Python for existing development checks and snapshot updates; do not add it to the tests-off CPU build.
- Use `window-animations-tests` and `liquid-style-tests` as consumer witnesses. Remove their manual settings-header wiring once the target provides it. Keep the full config-inheritance fixture as a separate codegen check: its native API stand-ins should not define the core’s public boundary.
- Leave Linux profiler sampling and animation behavior unchanged. `/proc` and POSIX clocks do not obstruct another Linux compositor; isolating platform sampling for another OS is separate work.

## 3. Preserve coverage and add a clean CPU CI job

Extend the existing [`dev-check` workflow](../.github/workflows/dev-check.yml) with a separate minimal Linux job. Leave the full host job intact. The CPU job installs the compiler, CMake, Ninja, and Python, but no compositor or graphics development packages.

| Lane | Required coverage |
|---|---|
| CPU | Existing model tests; real Liquid and Paper style tests; window controller/tracker; workspace transition, turn, and inventory; CPU profiler and host-free config checks. Keep Linux-specific CPU fault fixtures runnable on Linux without treating their linker flags as portable requirements. |
| GLES | Existing offscreen materials, renderer, and raw GL tests; Shader package/executor tests; GL allocation-fault wiring. |
| Native | Plugin import checks, mesh ABI, Hyprutils spring comparison, workspace swipe probe, and nested Hyprland checks. Keep ELF-only auxiliary fixtures with native tooling, not in the core contract. |

## 4. Acceptance gates

### Clean CPU configure, build, and test

From the repository root, in a clean Linux environment:

```sh
cmake -S . -B build-cpu -G Ninja \
  -DBUILD_TESTING=ON \
  -DHYPRIMATE_BUILD_HYPRLAND_PLUGIN=OFF \
  -DHYPRIMATE_BUILD_GLES=OFF
cmake --build build-cpu
ctest --test-dir build-cpu --output-on-failure --no-tests=error
```

Require controller, Liquid, and workspace policy tests to be registered and run, not merely a nonempty suite. Inspect the controller and Liquid compiler depfiles and final link lines: no Hyprland, Hyprutils, EGL/GLES, or `config_generated.hpp`. Also configure and build with tests off and Python discovery disabled to verify the production CPU target does not need the generator.

### Preserve the other lanes

Build and run the registered offscreen tests with the plugin off and GLES on. Then build the normal plugin with matched Hyprland headers and executable, confirm the post-link import check runs, and run the existing full development suite and nested Smoke check. If live Hyprland verification is unavailable, report it explicitly; a successful link is not runtime parity.

Document the CPU command and lane boundaries in [ADR 0002](adr/0002-compositor-independent-core.md), not the README. Stop at the build boundary: no new canvas, Smoke extraction, workspace API, or Windows portability work in this change.
