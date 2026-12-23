layout(location = 0) out vec4 color;
void main() {
    // The source sampler itself must not expose a monitor-sized texture.
    ivec2 maxCrop = ivec2(ceil(hypr_size * hypr_scale)) + 1;
    if (any(greaterThan(textureSize(hypr_source, 0), maxCrop)) ||
        any(notEqual(hypr_sample_source(vec2(-0.01, 0.5)), vec4(0.0)))) {
        color = vec4(1.0);
        return;
    }
    vec4 source = hypr_sample_source(hypr_window_uv());
    color = source.brga;
}
