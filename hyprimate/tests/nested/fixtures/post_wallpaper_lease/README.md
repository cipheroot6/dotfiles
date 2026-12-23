# Private PostWallpaper lease fixture

This standalone synthetic fixture is not an effect package, an installed SDK,
or production qualification. It is usable only with the exact private Hyprland
0.57.2 continuation/PostWallpaper experiment, in the disposable single-output
vkms/Mesa guest. Never run this plugin or its layer client in a live compositor.
The existing stock-no-provider and ABI2 source-free controls remain separate.

Build against the **complete matching private SDK**, including its generated
version and protocol headers and the new `PostWallpaperProbeABI.hpp`. Use the
same C++ compiler and runtime as the pinned Hyprland. With that SDK's
`hyprland.pc` on `PKG_CONFIG_PATH`:

```sh
cmake -S tests/nested/fixtures/post_wallpaper_lease -B /var/tmp/post-wallpaper-build \
  -DLAYER_SHELL_XML=/path/to/pinned-hyprland/protocols/wlr-layer-shell-unstable-v1.xml
cmake --build /var/tmp/post-wallpaper-build -j2
```

Build the repository's existing `capture-hold-client` with
`BUILD_TESTING=ON` and `HYPRIMATE_CAPTURE_HOLD_CLIENT=ON`. Supply the matching
private Hyprland, hyprctl, plugin, layer client and capture client to:

```sh
/usr/bin/python tests/nested/post_wallpaper_lease_evidence.py \
  --hyprland /path/to/private/Hyprland --hyprctl /path/to/private/hyprctl \
  --adapter /var/tmp/post-wallpaper-build/post-wallpaper-probe.so \
  --layer-client /var/tmp/post-wallpaper-build/post-wallpaper-layer-client \
  --capture-client /path/to/capture-hold-client \
  --output /var/tmp/post-wallpaper-evidence
```

Repeat `--lib-dir /path/to/private/lib` for non-system ELF dependencies. The
runner needs KVM, QEMU, the host kernel's matching vkms/9p modules, gcc,
cpio, zstd, Mesa software drivers, and the system Python standard library. It
constructs five fresh guests with no host device, display, home, compositor
socket or network exported. Each guest mounts its runtime read-only. The
adapter compiles its own fixed two-tap GLES 3.0 material while the owning EGL
context is current; its context-absent pin control must fail closed.

The baseline never loads the adapter. Every other leg first checks actual A/B
sampled output against an independent bilinear CPU oracle and matches the
Background applied sequence, checkpoint, paint, output and committed
submission. The protected leg keeps the adapter armed through both the
protected and protected-fadeout policies, requires no acquisition or paint,
and checks an unsampled clean image after disarming. The late leg forces
pre-copy revocation after paint and joins independently checked clean pixels
to the exact accepted debt-clearing repair. The capture leg launches the
existing capture client only after checking a sampled commit and its pixels,
then sends exactly one frame request; its first ready frame is checked against
the independent full-screen B oracle and the separately captured unsampled
bounded baseline. The recorded backing identity must be saved and promoted by
a newer clean commit before that same session/frame reads it.

`result.json` is written only after all legs and comparisons pass; per-leg
serial logs contain the evidence and failures. This is virtual software
rendering evidence, not physical-display retirement, Bubble/Burn production
qualification, or permission to weaken protected-content policy.
