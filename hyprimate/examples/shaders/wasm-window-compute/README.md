# Aperture: pre-paint WASM, compute and GLSL

Build and stage with a WASI SDK:

```sh
WASI_SDK_PATH=/opt/wasi-sdk bash examples/shaders/wasm-window-compute/build.sh /tmp/aperture
```

Select `/tmp/aperture/effect.json` in `window.open.effect` and set
`window.open.effect_duration = 1200`. The distributable is the staged
four-file directory, not the WASI SDK or the Hyprimate source tree.

The guest places the opening window at its approved goal and stages
three parameter values. One portable kernel advances an initially
zero, 64×64 `uvec2` ping-pong field. It retains both cell coverage and a
seeded edge offset. The fragment shader samples that field directly and
modulates the premultiplied window image. There is no CPU field copy
or readback. Only a successful owned draw advances the GPU field;
capture replay samples the committed field, without invoking the guest
or stepping the kernel. The GLES backend is selected by Hyprimate.

See [the pre-paint ABI](../../../docs/wasm-effects.md#window-pre-paint-profile-v1)
and [portable compute](../../../docs/compute.md).
