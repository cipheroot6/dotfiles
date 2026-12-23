# Private Hyprland capture timing

`hyprland-0.57.2-capture-timing.patch` targets Hyprland commit
`11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`. It is independent of the
continuation-fence patch, does not change native Smoke, and must not be used in
an ordinary compositor session. The opt-in variable is deliberately private.
Use only the synthetic, isolated VM scene; retain logs and artifacts privately.

For example, from the project root, with the pinned Hyprland dependencies
already available to CMake and a matching plugin/package already built:

```sh
git clone --no-checkout https://github.com/hyprwm/Hyprland.git /var/tmp/hyprland-host-timing
git -C /var/tmp/hyprland-host-timing checkout --detach 11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947
git -C /var/tmp/hyprland-host-timing apply "$PWD/tests/nested/fixtures/continuation_witness/hyprland-0.57.2-capture-timing.patch"
cmake -S /var/tmp/hyprland-host-timing -B /var/tmp/hyprland-host-timing-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build /var/tmp/hyprland-host-timing-build --target Hyprland hyprctl -j 2
flock -n /tmp/hyprimate-compute-timing.lock python tests/nested/private_vkms_hypr_evidence.py \
  --private-capture-timing --smoke-resize-pairs \
  --hyprland /var/tmp/hyprland-host-timing-build/Hyprland \
  --hyprctl /var/tmp/hyprland-host-timing-build/hyprctl/hyprctl \
  --private-libs "$PRIVATE_LIBS" --plugin "$PLUGIN" --smoke-package "$SMOKE_MANIFEST" --timeout 1050
```

`PRIVATE_LIBS` must be an existing directory containing the private host's
matching non-system runtime libraries; `PLUGIN` must be ABI-compatible with
this exact host and `SMOKE_MANIFEST` the package's effect.json. The guest
stages and hashes these artifacts. This patch changes no C++ object layouts.
Do not install the build. The runner's result directory is private; the guest
has no host compositor socket, input, network, home or host GPU access.
Replace `--smoke-resize-pairs` with `--smoke-move-concurrency` for the separate
move workload. Neither is hardware or physical-display evidence.

In each pair, the measured route's `result.json` records the route, phase,
`request_monotonic_ns` and `profile_stop_reply_monotonic_ns`, in the same guest
CLOCK_MONOTONIC domain as the host's `private-capture-timing` lines in the
pair's `hyprland.log`. Select only completed records whose entire interval
lies within that route's request/stop interval; exclude warmups, setup and
cross-boundary samples. The benchmark verifies the aggregate native/package
style route, but these records do not identify an owner or exact animation
frame. Even a single-owner measured interval can contain unrelated captures;
concurrent-owner measurements cannot be attributed per owner. Do not infer an
exact owner, per-frame match, or a complete capture count from this overlap.
A matched owner-level comparison requires additional host-to-fixture identity
and route receipts, not timestamps alone.

`window-snapshot` and `workspace-window-snapshot` cover successful window
snapshot creation after the eligibility checks, including allocation,
begin/end render and pass execution; failed attempts emit no record. Other
snapshot types are not measured. `transformed-source` covers the clear and
nested source pass after work-buffer allocation/binding, before the transformer;
it excludes snapshots and read-only captures. It is emitted for every such
host pass, not only Smoke. The source operation may be absent for a route.

Each record contains `start_ns`, `submit_ns`, and `complete_ns`. The host calls
`glFinish` immediately before `start_ns` and again between submit and complete;
therefore submit minus start is CPU-side elapsed wall time including driver
stalls, while complete minus start is serialized CPU/GPU wall time through
observed GL completion, not a GPU timer-query duration. The first finish drains
prior context commands, and the second waits for the instrumented commands;
both perturb scheduling, synchronization and subsequent frames. Nested
non-snapshot transformed work is included in its outer source scope. Results
from this build are diagnostics and must not be mixed with uninstrumented
latency, throughput, GPU-time, or retirement-gate results. GL completion does
not establish output presentation or a client-visible committed image.
